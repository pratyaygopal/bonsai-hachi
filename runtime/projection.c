#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "projection.h"
#include "weight_source.h"
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define DDR_BASE UINT64_C(0x800000000)
#define DDR_BYTES ((size_t)1 << 31)
#define TILE_START ((size_t)1 << 20)
#define CACHE_START ((size_t)32 << 20)
#define ROW_TILE 4096
#define ENGINES 4
#define REG_STRIDE 65536
#define OUTPUT_OFFSET 32768
static volatile uint32_t *regs;
static bool trit_engine;
static unsigned char *ddr;
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static size_t next_cache = CACHE_START;
static uint64_t calls, jobs, staged, reused, packed_calls;
struct region {
    unsigned major, minor;
    uint64_t ino, offset;
    size_t bytes, base;
    bool packed;
};
static struct region cached[512];
static unsigned count;

static void require(bool ok, const char *why) {
    if (!ok) {
        fprintf(stderr, "Bonsai FPGA: %s (%s)\n", why, strerror(errno));
        exit(1);
    }
}

static void stats(void) {
    fprintf(stderr,
            "Bonsai FPGA projections=%" PRIu64 " launches=%" PRIu64 " staged_bytes=%" PRIu64
            " cache_hit_bytes=%" PRIu64 " packed_projections=%" PRIu64 "\n",
            calls, jobs, staged, reused, packed_calls);
}

static void init(void) {
    const char *node = "/proc/device-tree/reserved-memory/bitnet@800000000";
    char prop[256];
    snprintf(prop, sizeof prop, "%s/reg", node);
    unsigned char reg[17];
    const unsigned char expected[16] = {0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0x80, 0, 0, 0};
    int fd = open(prop, O_RDONLY);
    require(fd >= 0 && read(fd, reg, sizeof reg) == 16 && !memcmp(reg, expected, 16),
            "missing 2 GiB reserved DDR");
    close(fd);
    snprintf(prop, sizeof prop, "%s/no-map", node);
    require(access(prop, F_OK) == 0, "DDR reservation requires no-map");

    glob_t names;
    require(glob("/sys/class/uio/uio*/name", 0, NULL, &names) == 0, "no UIO devices");
    int uio = -1;
    for (size_t i = 0; i < names.gl_pathc; ++i) {
        char name[64];
        fd = open(names.gl_pathv[i], O_RDONLY);
        if (fd < 0)
            continue;
        ssize_t n = read(fd, name, sizeof name - 1);
        close(fd);
        if (n < 1)
            continue;
        name[n] = 0;
        trit_engine = strcmp(name, "bonsai-trit\n") == 0;
        if (!trit_engine && strcmp(name, "bonsai-projection\n"))
            continue;
        unsigned id;
        require(sscanf(names.gl_pathv[i], "/sys/class/uio/uio%u/name", &id) == 1, "invalid UIO path");
        snprintf(prop, sizeof prop, "/dev/uio%u", id);
        uio = open(prop, O_RDWR | O_SYNC);
        break;
    }
    globfree(&names);
    require(uio >= 0 && flock(uio, LOCK_EX | LOCK_NB) == 0,
            "load a Bonsai overlay and acquire exclusive UIO access");
    regs = mmap(NULL, ENGINES * REG_STRIDE, PROT_READ | PROT_WRITE, MAP_SHARED, uio, 0);
    require(regs != MAP_FAILED, "map four-engine control aperture");
    fd = open("/dev/mem", O_RDWR | O_SYNC);
    require(fd >= 0, "open /dev/mem");
    ddr = mmap(NULL, DDR_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, fd, DDR_BASE);
    require(ddr != MAP_FAILED, "map reserved DDR");
    close(fd);
    // BitNet's loader probes this identity before reusing its volatile weights.
    *(volatile uint32_t *)(ddr + DDR_BYTES - 4096) = 0;
    __sync_synchronize();
    for (unsigned e = 0; e < ENGINES; ++e) {
        volatile uint32_t *control = regs + e * (REG_STRIDE / 4);
        require(control[0] & 4, "projection engine busy");
        control[0x10 / 4] = (uint32_t)DDR_BASE;
        control[0x14 / 4] = DDR_BASE >> 32;
    }
    weight_source_init();
    atexit(stats);
    fprintf(stderr, "Bonsai FPGA ready on %s\n", prop);
}

static bool backing(const void *ptr, size_t bytes, struct region *key) {
    // Persist only immutable, file-backed tensors. ggml may recycle anonymous
    // work buffers and virtual addresses between loads.
    FILE *maps = fopen("/proc/self/maps", "r");
    require(maps != NULL, "open process memory map");
    char line[1024], perms[5];
    uintptr_t lo, hi, p = (uintptr_t)ptr;
    bool found = false;
    while (fgets(line, sizeof line, maps)) {
        uint64_t off;
        if (sscanf(line, "%" SCNxPTR "-%" SCNxPTR " %4s %" SCNx64 " %x:%x %" SCNu64, &lo, &hi, perms,
                   &off, &key->major, &key->minor, &key->ino) != 7)
            continue;
        if (p < lo || p >= hi)
            continue;
        if (bytes <= hi - p && key->ino && perms[1] == '-') {
            key->offset = off + p - lo;
            key->bytes = bytes;
            found = true;
        }
        break;
    }
    fclose(maps);
    return found;
}

static size_t weights_location(struct region key, size_t bytes, bool *hit) {
    *hit = false;
    if (!key.ino)
        return TILE_START;
    for (unsigned i = 0; i < count; ++i) {
        struct region *c = &cached[i];
        if (c->major == key.major && c->minor == key.minor && c->ino == key.ino &&
            c->offset == key.offset && c->bytes == key.bytes && c->packed == key.packed) {
            *hit = true;
            reused += bytes;
            return c->base;
        }
    }
    if (count >= 512 || bytes > DDR_BYTES - 4096 - next_cache)
        return TILE_START;
    key.base = next_cache;
    cached[count++] = key;
    next_cache += bytes;
    return key.base;
}

static float fp16(uint16_t h) {
    unsigned e = (h >> 10) & 31, m = h & 1023;
    if (!e)
        return (h & 0x8000 ? -(float)m : (float)m) * 0x1p-24f;
    uint32_t bits = ((uint32_t)(h & 0x8000) << 16) | ((e + 112) << 23) | (m << 13);
    float f;
    memcpy(&f, &bits, 4);
    return f;
}

static void activation(const unsigned char *q8, unsigned groups) {
    // Build in normal RAM. Device memory requires aligned accesses on A53.
    uint64_t buf[272 * 10];
    for (unsigned g = 0; g < groups; ++g) {
        unsigned char *dst = (unsigned char *)(buf + g * 10);
        for (int h = 0; h < 2; ++h, q8 += 34) {
            uint16_t bits;
            memcpy(&bits, q8, 2);
            float scale = fp16(bits);
            memcpy(dst + 32 * h, q8 + 2, 32);
            memcpy(dst + 64 + 4 * h, &scale, 4);
        }
        buf[g * 10 + 9] = 0;
    }
    for (unsigned i = 0; i < groups * 10; ++i)
        ((volatile uint64_t *)ddr)[i] = buf[i];
}

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

static void launch(size_t offset, unsigned groups, unsigned rows, bool compact, float *out) {
    unsigned active = rows < ENGINES ? rows : ENGINES;
    size_t row_bytes = groups * (compact ? 15 : 18);
    for (unsigned e = 0; e < active; ++e) {
        unsigned first = rows * e / active;
        unsigned end = rows * (e + 1) / active;
        volatile uint32_t *control = regs + e * (REG_STRIDE / 4);
        control[0x20 / 4] = (offset + first * row_bytes) / 16;
        control[0x28 / 4] = 0;
        control[0x30 / 4] = OUTPUT_OFFSET / 16 + first;
        control[0x38 / 4] = groups;
        control[0x40 / 4] = end - first;
        if (trit_engine) control[0x48 / 4] = compact;
        __sync_synchronize();
        control[0] = 1;
    }
    double deadline = now() + 5;
    for (unsigned e = 0; e < active; ++e) {
        volatile uint32_t *control = regs + e * (REG_STRIDE / 4);
        for (unsigned polls = 0; !(control[0] & 2); ++polls) {
            if ((polls & 1023) == 0)
                require(now() < deadline, "projection timeout");
        }
    }
    __sync_synchronize();
    for (unsigned i = 0; i < rows; ++i) {
        uint32_t bits = *(volatile uint32_t *)(ddr + OUTPUT_OFFSET + 16 * i);
        memcpy(out + i, &bits, 4);
    }
    jobs += active;
}

bool bonsai_project(const void *weights, unsigned width, unsigned rows, const void *q8, size_t x_stride,
                    unsigned columns, float *out, size_t dst_stride) {
    require(width && width <= 17408 && width % 512 == 0 && rows && columns,
            "unsupported projection dimensions");
    pthread_mutex_lock(&mutex);
    if (!regs)
        init();
    unsigned groups = width / 64;
    size_t native_row = groups * 18;
    struct region source = {0};
    if (!backing(weights, native_row * rows, &source)) source.ino = 0;
    bool served = weight_source_matches(source.major, source.minor, source.ino);
    bool compact = trit_engine && groups % 16 == 0 && served && weight_source_compact();
    source.packed = compact;
    size_t row_bytes = compact ? groups * 15 : native_row;
    bool hit;
    size_t base = weights_location(source, row_bytes * rows, &hit);
    for (unsigned r = 0; r < rows; r += ROW_TILE) {
        unsigned nr = rows - r < ROW_TILE ? rows - r : ROW_TILE;
        size_t offset = base + (base == TILE_START ? 0 : r * row_bytes);
        if (!hit) {
            const unsigned char *src = (const unsigned char *)weights + r * native_row;
            volatile uint64_t *dst = (volatile uint64_t *)(ddr + offset);
            if (served && (compact || weight_source_network())) {
                weight_source_read(source.offset + r * native_row, dst, nr * native_row, compact);
            } else {
                for (size_t i = 0; i < nr * row_bytes / 8; ++i) {
                    uint64_t value;
                    memcpy(&value, src + i * 8, 8);
                    dst[i] = value;
                }
            }
            staged += nr * row_bytes;
        }
        for (unsigned c = 0; c < columns; ++c) {
            activation((const unsigned char *)q8 + c * x_stride, groups);
            launch(offset, groups, nr, compact, (float *)((char *)out + c * dst_stride) + r);
        }
    }
    ++calls;
    if (compact) ++packed_calls;
    pthread_mutex_unlock(&mutex);
    return compact;
}
