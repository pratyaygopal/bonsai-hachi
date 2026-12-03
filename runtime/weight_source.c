#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#include "weight_source.h"
#include <arpa/inet.h>
#include <endian.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/time.h>
#include <unistd.h>

static int sockfd = -1;
static struct stat model;

static void checked(int good, const char *operation) {
    if (!good) {
        fprintf(stderr, "Bonsai weight source: %s failed\n", operation);
        exit(1);
    }
}

static void transmit(const void *buf, size_t n) {
    const char *p = buf;
    while (n) {
        ssize_t sent = send(sockfd, p, n, MSG_NOSIGNAL);
        checked(sent > 0, "send");
        p += sent;
        n -= sent;
    }
}

void weight_source_init(void) {
    const char *config = getenv("BONSAI_WEIGHT_SOURCE");
    if (!config || !*config)
        return;
    const char *path = getenv("BONSAI_LOCAL_GGUF");
    checked(path && !stat(path, &model), "identify local GGUF");
    FILE *f = fopen(config, "r");
    char local[64], address[64], key[65];
    unsigned port;
    checked(f && fscanf(f, "%63s %63s %u %64s", local, address, &port, key) == 4 && port <= 65535 &&
                strlen(key) == 64,
            "read connection config");
    fclose(f);
    unsigned char token[32];
    for (int i = 0; i < 32; ++i) {
        unsigned byte;
        checked(sscanf(key + 2 * i, "%2x", &byte) == 1, "read session token");
        token[i] = byte;
    }
    struct sockaddr_in addr = {.sin_family = AF_INET, .sin_port = htons(port)};
    struct in_addr pc;
    checked(inet_pton(AF_INET, local, &addr.sin_addr) == 1 && inet_pton(AF_INET, address, &pc) == 1,
            "parse linked IPv4 addresses");
    int listener = socket(AF_INET, SOCK_STREAM, 0);
    struct timeval timeout = {.tv_sec = 30};
    checked(listener >= 0 &&
                setsockopt(listener, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout) == 0 &&
                bind(listener, (void *)&addr, sizeof addr) == 0 && listen(listener, 1) == 0,
            "listen on board link");
    socklen_t addrlen = sizeof addr;
    sockfd = accept(listener, (void *)&addr, &addrlen);
    close(listener);
    checked(sockfd >= 0 && addr.sin_addr.s_addr == pc.s_addr, "accept PC weight source");
    checked(setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout) == 0 &&
                setsockopt(sockfd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout) == 0,
            "set socket timeout");
    unsigned char hello[16];
    checked(recv(sockfd, hello, sizeof hello, MSG_WAITALL) == sizeof hello &&
                memcmp(hello, token, sizeof hello) == 0,
            "verify PC session token");
    transmit(token + 16, 16);
    fprintf(stderr, "Bonsai weight source connected to %s\n", address);
}

int weight_source_matches(unsigned major_id, unsigned minor_id, uint64_t inode) {
    return sockfd >= 0 && major_id == major(model.st_dev) && minor_id == minor(model.st_dev) &&
           inode == model.st_ino;
}

void weight_source_read(uint64_t offset, volatile uint64_t *dst, size_t bytes) {
    unsigned char header[12];
    uint64_t off = htobe64(offset);
    uint32_t len = htonl(bytes);
    memcpy(header, &off, 8);
    memcpy(header + 8, &len, 4);
    transmit(header, sizeof header);
    static uint64_t buf[32768];
    while (bytes) {
        size_t n = bytes < sizeof buf ? bytes : sizeof buf;
        size_t got = 0;
        while (got < n) {
            ssize_t k = recv(sockfd, (char *)buf + got, n - got, 0);
            checked(k > 0, "receive weight block");
            got += k;
        }
        for (size_t i = 0; i < n / 8; ++i)
            *dst++ = buf[i];
        bytes -= n;
    }
}
