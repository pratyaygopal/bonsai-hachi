"""Check the hardware target, HBM connections and signoff clock of a U55C build."""
import argparse
import re
from pathlib import Path


def require(pattern, text, label):
    match = re.search(pattern, text, flags=re.MULTILINE | re.IGNORECASE)
    if match is None:
        raise ValueError(f"missing or unexpected {label}")
    return match


def check(info, timing):
    require(r"^\s*Content:\s*Bitstream\s*$", info, "hardware bitstream")
    require(r"^\s*Platform VBNV:\s*xilinx_u55c_gen3x16_xdma_3_202210_1\s*$", info, "shell")
    require(r"^Instance:\s*bonsai_hbm_1\s*$", info, "compute unit")
    require(r"^\s*Name:\s*DATA_CLK\s+Index:\s*\d+\s+Type:\s*DATA\s+Frequency:\s*200 MHz", info, "data clock")
    groups = {name: body for name, body in re.findall(
        r"^\s*Argument:\s*(\w+)\s*\n((?:[ \t]+(?:Register Offset|Port|Memory):[^\n]*\n)+)",
        info, flags=re.MULTILINE)}
    for arg, expected in {"state": [0, 1, 2, 3], "p0": [4], "p1": [6], "p2": [8], "p3": [10]}.items():
        actual = [int(n) for n in re.findall(r"Memory:\s*HBM\[(\d+)\]", groups.get(arg, ""))]
        if actual != expected:
            raise ValueError(f"{arg} reports HBM {actual}, expected {expected}")

    require(r"^All user specified timing constraints are met\.", timing, "routed timing closure")
    require(r"^\s*clk_kernel_00_unbuffered_net\s+\{[^}]+\}\s+5\.000\s+200\.000\s*$",
            timing, "routed 5 ns kernel clock")
    print("PASS U55C hardware bitstream, five HBM connections, 200 MHz routed timing")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("info", type=Path)
    parser.add_argument("timing", type=Path)
    args = parser.parse_args()
    try:
        check(args.info.read_text(), args.timing.read_text())
    except (OSError, ValueError) as err:
        parser.exit(1, f"{err}\n")
