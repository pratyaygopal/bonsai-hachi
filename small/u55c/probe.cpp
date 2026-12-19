// Probe the XRT-managed Bonsai kernel without allocating or loading the model.
#include "kernel.h"
#include <string>

int main(int argc, char **argv) try {
    if (argc != 3) throw std::runtime_error("usage: probe PCI-BDF image.xclbin");
    xrt::device device{std::string(argv[1])};
    open_bonsai_kernel(device, argv[2]);
    return 0;
} catch (const std::exception &err) {
    report_bonsai_xrt_error(err);
    return 1;
}
