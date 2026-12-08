# Build Bonsai 1.7B on the Linux host

Run these commands on the x86-64 build PC. The working configuration used Ubuntu 24.04, Python 3.12 and AMD 2026.1 tools. Install Vivado with support for `xck26-sfvc784-2LV-c` and the AArch64 Linux cross-toolchain. Python 3.11 or newer is needed for the checkpoint packer's `hashlib.file_digest`.

```bash
sudo apt update
sudo apt install build-essential cmake ninja-build git curl python3-venv rsync openssh-client iverilog verilator
git clone git@github.com:pratyaygopal/bonsai-hachi.git
cd bonsai-hachi
export XILINX_ROOT=/tools/Xilinx/2026.1
export CROSS_COMPILE="$XILINX_ROOT/gnu/aarch64/lin/aarch64-linux/bin/aarch64-linux-gnu-"
"$XILINX_ROOT/Vivado/bin/vivado" -version
"${CROSS_COMPILE}g++" --version
```

Set both variables to your installation paths if they differ. The Vivado installation also supplies `bootgen` and `dtc` for packaging.

## Fetch and pack the checkpoint

Run from the clone root in the same shell. The fetch scripts verify the pinned checksums. The two builds extract the pinned llama.cpp tree and provide static libraries for the host and ARM tokenizer and CPU reference.

```bash
./fetch.sh llama
./small/fetch.sh
./build.sh host
./build.sh kv260
python3 -m venv build/setup-venv
source build/setup-venv/bin/activate
python -m pip install 'numpy==1.26.4' tqdm pyyaml requests
python small/pack.py
printf '%s  %s\n' bc2682f0287863809549a18e1e85921da595bf1ad4e396120a15192edac0e671 build/small/weights.bin | sha256sum -c -
```

Packing writes `build/small/weights.bin`, `layout.h`, and the standalone tokenizer vocabulary. The packer imports its GGUF reader from the pinned llama.cpp checkout. Use NumPy 1.26.4 to reproduce the precomputed rotary table in the 501,002,240-byte reference image. A different NumPy version can change the checksum. The root `fetch.sh` with no arguments also fetches the separate 27B model.

## Simulate, synthesize and package

```bash
./small/build-hw.sh
grep -F 'All user specified timing constraints are met.' build/small/hardware-rtl/timing.rpt
(cd build/small/hardware-rtl && sha256sum -c firmware.sha256)
```

The default build compares floating-point RTL with NumPy, runs the full decoder on the packed weights in Verilator, then synthesizes, routes and packages the KV260 design in Vivado. `build/small/hardware-rtl/` contains simulation logs, timing and utilization reports, and the firmware. For the original Vitis HLS flow, install Vitis HLS and XSim and run `./small/build-hw.sh --hls`. [Portable core and interfaces](../small/rtl/README.md) · [RTL verification and measurements](../results/rtl.md)

Continue with [KV260 board setup](setup-kria.md).
