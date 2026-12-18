// The host and the functional simulation use the same packing and command ABI.
#pragma once
#include "pack.h"
#include <array>
#include <cstring>
#include <vector>

#ifdef BONSAI_XRT
#include <string>
#include <xrt/xrt_bo.h>
#include <xrt/xrt_device.h>
#include <xrt/xrt_kernel.h>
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
        : device(device_id), kernel(device,device.load_xclbin(xclbin),"bonsai_hbm"),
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
        split_weights(image,banks);
#ifdef BONSAI_XRT
        // Embeddings, rotary table and scale vectors are read via the state port.
        state.sync(XCL_BO_SYNC_BO_TO_DEVICE,layout::LAYERS*sizeof(Word),0);
        for (unsigned l=0; l<28; ++l)
            state.sync(XCL_BO_SYNC_BO_TO_DEVICE,layout::ATTN_Q*sizeof(Word),
                       (layout::LAYERS+l*layout::LAYER_STRIDE)*sizeof(Word));
        for (auto &bo:buffers) bo.sync(XCL_BO_SYNC_BO_TO_DEVICE);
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
