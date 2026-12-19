// Open the managed Bonsai CU once per invocation and check the live HBM mapping.
#pragma once
#include <xrt/xrt_device.h>
#include <xrt/xrt_kernel.h>
#include <cerrno>
#include <cstring>
#include <string>
#include <system_error>
#include <iostream>
#include <set>
#include <stdexcept>

inline xrt::kernel open_bonsai_kernel(xrt::device &device, const char *image) {
    auto uuid = device.load_xclbin(image);
    if (std::memcmp(device.get_xclbin_uuid().get(), uuid.get(), sizeof(uuid.get())) != 0)
        throw std::runtime_error("loaded image UUID mismatch");
    xrt::kernel kernel(device, uuid, "bonsai_hbm");
    std::set<int> groups;
    for (int arg = 0; arg < 5; ++arg) {
        int group = kernel.group_id(arg);
        if (group < 0 || !groups.insert(group).second)
            throw std::runtime_error("expected five separate HBM argument groups");
        std::cerr << "Argument " << arg << " HBM group " << group << '\n';
    }
    std::cerr << "PROBE PASS bonsai_hbm\n";
    return kernel;
}

inline void report_bonsai_xrt_error(const std::exception &error) {
    std::cerr << error.what() << '\n';
    const auto *system_error = dynamic_cast<const std::system_error *>(&error);
    const std::string reason(error.what());
    if ((system_error && system_error->code().value() == EBUSY) ||
        reason.find("busy") != std::string::npos || reason.find("EBUSY") != std::string::npos)
        std::cerr << "XRT reports the card is busy. Exit any previous chatbot with /quit "
                     "and confirm your group has the card before retrying.\n";
}
