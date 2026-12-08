# Portable Bonsai 1.7B decoder

The synthesis top is `bonsai_decode`. Compile `schedule/*.v` and `math/*.sv` as one design. The core has one clock (`ap_clk`), an active-low reset (`ap_rst_n`), a 32-bit AXI4-Lite control slave, an interrupt, and four 128-bit AXI4 masters with 64-bit byte addresses. All four masters access the same backing memory. A different platform supplies the clock, reset, control bus and coherent view of that memory. The KV260 shell alone uses Vivado board IP.

The Verilog under `schedule/` preserves the controller, projection engines, attention pipeline, cache, and stream FIFOs from the measured 32K build. It is a checked-in derivative of the Vitis 2026.1 schedule. The arithmetic under `math/` implements floating-point operations in synthesizable SystemVerilog. It uses inferred memory, adders, multipliers and pipelined restoring division and square root. The exponential uses base-two range reduction and table interpolation. Clock enables preserve pipeline state under backpressure. Neither the simulation nor the synthesis of the decoder requires HLS, floating-point IP cores, encrypted netlists, or vendor simulation libraries.

## Simulate on Linux

Follow the [host setup](../../docs/setup-host.md) through checkpoint packing. Install Verilator, Icarus Verilog, GNU Make and a C++ compiler. Run from the repository root with NumPy available to `python3`.

```sh
sudo apt install verilator iverilog
./small/rtl/verify.sh
```

The arithmetic test checks results and clock-enable stalls against NumPy. The complete decoder test loads the real 501,002,240-byte weight image, writes control registers over AXI-Lite and serves DDR traffic on all four ports. It checks output IDs and the output canary against the pinned one-token prompt. The simulation uses the generated layout header only for the test driver. The RTL itself contains the fixed 32K layout.

For a vendor-independent synthesis check, run Yosys with deferred elaboration so it specializes the AXI adapters to the configured bus widths.

```sh
yosys -p 'read_verilog -defer -sv small/rtl/math/*.sv small/rtl/schedule/*.v; hierarchy -check -top bonsai_decode; proc; check -assert'
```

## Build for the KV260

```sh
export BONSAI_HW_DIR="$PWD/build/small/hardware-rtl"
./small/rtl/build.sh
./small/deploy.sh ubuntu@kria.local
```

The build repeats simulation, synthesizes and routes the complete KV260 system, checks setup and hold timing, and packages the overlay. Deployment compares the RTL simulation and implementation source hashes and verifies the firmware and timing reports. The main build entry point `./small/build-hw.sh` also compiles the host tokenizer used for PC-driven chat and benchmarks. Runtime register offsets, packed weights and the [chat and benchmark commands](../../docs/setup-runtime.md) are shared with the original build.

## Integrate another board

Supply four AXI memory slaves or an interconnect with sufficient aggregate bandwidth. Allow bursts of up to 64 beats per master and AXI backpressure. Connect the interrupt or poll the control register. The test driver in [decode.cpp](test/decode.cpp) is an executable example of the interface.

Set the four 64-bit pointer registers at offsets `0x10`, `0x1c`, `0x28` and `0x34` to the same 16-byte aligned memory base. The KV260 uses `0x800000000`. Reserve a 2 GiB aperture, load the packed image at its base, and write one prompt ID per 16-byte word at `layout::MAIL`. Program the absolute start position at `0x40`, prompt length at `0x48`, output budget at `0x50`, then write 1 to `0x00`. When the done bit (bit 1) is set, read the count at `CountWord` and IDs starting at `OutputBase`. These word indices are defined in [decoder.h](../decoder.h). Synchronize CPU caches as required by the target interconnect.
