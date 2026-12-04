# Build Bonsai 1.7B on the Linux host

Run these commands on the x86-64 build PC. The working configuration used Ubuntu 24.04, Python 3.12 and AMD 2026.1 tools. Install Vivado with support for `xck26-sfvc784-2LV-c`, XSim, Vitis HLS and the AArch64 Linux cross-toolchain. Python 3.11 or newer is needed for the checkpoint packer's `hashlib.file_digest`.

```bash
sudo apt update
sudo apt install build-essential cmake ninja-build git curl python3-venv rsync openssh-client
git clone git@github.com:pratyaygopal/bonsai-hachi.git
cd bonsai-hachi
export XILINX_ROOT=/tools/Xilinx/2026.1
export CROSS_COMPILE="$XILINX_ROOT/gnu/aarch64/lin/aarch64-linux/bin/aarch64-linux-gnu-"
"$XILINX_ROOT/Vivado/bin/vivado" -version
"$XILINX_ROOT/Vitis/bin/vitis-run" --version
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
grep -F 'All user specified timing constraints are met.' build/small/hardware/timing.rpt
(cd build/small/hardware && sha256sum -c firmware.sha256)
```

The script runs the full-model C tests and projection and attention Verilog co-simulation before HLS synthesis of the complete kernel, Vivado implementation and packaging. Simulation logs are in `build/small/`. The default hardware directory contains `vivado.log`, `timing.rpt`, `utilization.rpt` and `firmware/bonsai-32k/`. Deployment checks source receipts, RTL pass reports, timing and firmware hashes. The reference build closed at 185 MHz. [Recorded board results](../results/context32k.md)

Continue with [KV260 board setup](setup-kria.md).
