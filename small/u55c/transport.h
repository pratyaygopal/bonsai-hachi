// The host and the functional simulation use the same packing and command ABI.
#pragma once
#include "pack.h"
#include <array>
#include <cstdlib>
#include <fstream>
#include <string>
#include <stdexcept>
#include <cstring>
#include <vector>

#ifdef BONSAI_XRT
#include <algorithm>
#include <cstdio>
#include <xrt/xrt_bo.h>
#include "kernel.h"
#endif

class HbmDecoder {
#ifdef BONSAI_XRT
    xrt::device device;
    xrt::kernel kernel;
    xrt::bo state;
    std::array<xrt::bo,4> buffers;
#else
    std::array<std::vector<WeightBeat>,4> storage;
#endif
    std::array<WeightBeat*,4> banks;

public:
#ifdef BONSAI_XRT
    HbmDecoder(const std::string &device_id, const char *xclbin)
        : device(device_id), kernel(open_bonsai_kernel(device,xclbin)),
          state(device,(size_t(CountWord)+1)*sizeof(Word),kernel.group_id(0)) {
        for (unsigned p=0; p<4; ++p) {
            buffers[p]=xrt::bo(device,BankBytes,kernel.group_id(p+1));
            banks[p]=buffers[p].map<WeightBeat*>();
        }
    }

    Word *state_mapping() { return state.map<Word*>(); }
#else
    HbmDecoder() {
        for (unsigned p=0; p<4; ++p) {
            storage[p].resize(BankBytes/sizeof(WeightBeat));
            banks[p]=storage[p].data();
        }
    }
#endif
    void load(const Word *image) {
        if (const char *dir=std::getenv("BONSAI_BANK_DIR")) {
            for (unsigned p=0; p<banks.size(); ++p) {
                auto path=std::string(dir)+"/weights"+std::to_string(p)+".bin";
                std::ifstream in(path, std::ios::binary);
                if (!in.read(reinterpret_cast<char *>(banks[p]), BankBytes) ||
                    in.peek() != std::ifstream::traits_type::eof())
                    throw std::runtime_error("invalid bank image: "+path);
            }
        } else {
            split_weights(image,banks);
        }
#ifdef BONSAI_XRT
        const char *verify_flag = std::getenv("BONSAI_VERIFY_UPLOAD");
        const bool verify = verify_flag && std::string(verify_flag) == "1";
        std::vector<unsigned char> expected(verify ? 1024 * 1024 : 0);
        auto upload = [&](xrt::bo &bo, size_t offset, size_t bytes) {
            bo.sync(XCL_BO_SYNC_BO_TO_DEVICE, bytes, offset);
            if (!verify) return;
            auto *mapped = bo.map<unsigned char *>();
            for (size_t pos = offset; pos < offset + bytes; pos += expected.size()) {
                size_t n = std::min(expected.size(), offset + bytes - pos);
                std::memcpy(expected.data(), mapped + pos, n);
                bo.sync(XCL_BO_SYNC_BO_FROM_DEVICE, n, pos);
                if (std::memcmp(expected.data(), mapped + pos, n) != 0)
                    throw std::runtime_error("HBM readback mismatch at device address " +
                                             std::to_string(bo.address() + pos));
            }
        };
        upload(state, 0, layout::LAYERS * sizeof(Word));
        for (unsigned l = 0; l < 28; ++l)
            upload(state, (layout::LAYERS + l * layout::LAYER_STRIDE) * sizeof(Word),
                   layout::ATTN_Q * sizeof(Word));
        for (auto &bo : buffers) upload(bo, 0, BankBytes);
        if (verify) std::fprintf(stderr, "HBM model upload and readback PASS\n");
#endif
    }

    void run(Word *mem,unsigned start,unsigned prompt,unsigned outputs) {
#ifdef BONSAI_XRT
        state.sync(XCL_BO_SYNC_BO_TO_DEVICE,prompt*sizeof(Word),layout::MAIL*sizeof(Word));
        auto job=kernel(state,buffers[0],buffers[1],buffers[2],buffers[3],start,prompt,outputs);
        if (job.wait()!=ERT_CMD_STATE_COMPLETED) throw std::runtime_error("U55C kernel failed");
        state.sync(XCL_BO_SYNC_BO_FROM_DEVICE,sizeof(Word),CountWord*sizeof(Word));
        unsigned count=static_cast<unsigned>(mem[CountWord]);
        if (count>outputs) throw std::runtime_error("invalid U55C output count");
        if (count) state.sync(XCL_BO_SYNC_BO_FROM_DEVICE,count*sizeof(Word),OutputBase*sizeof(Word));
#else
        bonsai_hbm(mem,banks[0],banks[1],banks[2],banks[3],start,prompt,outputs);
#endif
    }
};
