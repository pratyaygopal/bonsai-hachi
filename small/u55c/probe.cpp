// Probe the XRT-managed Bonsai kernel without allocating or loading the model.
#include <xrt/xrt_device.h>
#include <xrt/xrt_kernel.h>
#include <cstring>
#include <exception>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>

int main(int argc, char **argv) try {
    if (argc != 3) throw std::runtime_error("usage: probe PCI-BDF image.xclbin");
    xrt::device device{std::string(argv[1])};
    auto uuid = device.load_xclbin(argv[2]);
    if (std::memcmp(device.get_xclbin_uuid().get(), uuid.get(), sizeof(uuid.get())) != 0)
        throw std::runtime_error("loaded image UUID mismatch");
    xrt::kernel kernel(device, uuid, "bonsai_hbm");
    std::set<int> groups;
    for (int arg = 0; arg < 5; ++arg) {
        int group = kernel.group_id(arg);
        if (group < 0 || !groups.insert(group).second)
            throw std::runtime_error("expected five separate HBM argument groups");
        std::cout << "Argument " << arg << " HBM group " << group << '\n';
    }
    std::cout << "PROBE PASS bonsai_hbm on " << argv[1] << '\n';
    return 0;
} catch (const std::exception &err) {
    std::cerr << err.what() << '\n';
    return 1;
}
