# Bonsai 1.7B on Alveo U55C

[Build and simulation results](../../results/u55c.md)

The kernel runs all 28 layers, the tied vocabulary head, greedy selection and token feedback. It accepts the same packed checkpoint and 32,768-token context as the Kria build. The host allocates five XRT buffers using the linked kernel's argument group IDs.

| Kernel argument | HBM channels | AXI width | Contents |
| --- | --- | ---: | --- |
| `state` | 0–3, contiguous | 128 bits | Embedding table, norm scales, rotary table, KV cache and token mailboxes |
| `p0` | 4 | 256 bits | First quarter of each projection |
| `p1` | 6 | 256 bits | Second quarter |
| `p2` | 8 | 256 bits | Third quarter |
| `p3` | 10 | 256 bits | Fourth quarter |

For each 16-row tile and 64-input group, a reader consumes one beat of FP16 scales followed by eight beats of ternary codes. Two dot products run per code beat. All four readers execute concurrently. The original readers use 18 narrower beats for the same work. The host splits the projection weights once per invocation. After loading, only prompt and result mailboxes cross PCIe.

## Deploy on hft03

Open the Guacamole terminal when your group has the card. From a fresh checkout, run:

```bash
GIT_LFS_SKIP_SMUDGE=1 git clone --depth 1 -b feature/u55c-hbm https://github.com/pratyaygopal/bonsai-hachi.git
cd bonsai-hachi
./deploy-hft.sh
```

From an existing checkout under your home directory, you can use the same command sequence as Kyle’s HFT demo. Set `repo` to the directory you cloned. Each script resolves files relative to its own location.

```bash
repo=~/bonsai-hachi
git -C "$repo" pull --ff-only
bash "$repo/prepare-model.sh"
# When your group has the card:
bash "$repo/demo.sh" probe
bash "$repo/demo.sh" chatbot 128
```

`prepare-model.sh` needs no card. It checks the local model, downloads the pinned checkpoint and matching NumPy wheel as needed, and stages new outputs until all three release digests pass. If an older run printed `weights.bin: FAILED`, running it again after the update repairs the generated files. The 32K FP32 rotary-position table comes from the checksum-verified release image. Earlier packers calculated it with host NumPy math, which can change individual bytes depending on CPU instructions.

`demo.sh probe` loads the image on the live user function, checks the loaded UUID and opens the managed Bonsai kernel and its five distinct memory groups. It works before preparing the model. `demo.sh` alone uploads the model, reads back the uploaded regions and checks output IDs `25 16`. `demo.sh bench` runs the 8- and 32-token benchmarks. Chat and benchmark requests reuse the same loaded kernel and HBM buffers for the session. `demo.sh chatbot` defaults to 32 output tokens per reply, matching Kyle’s command. The single-command launcher retains its 128-token default. [Kyle’s HFT demo](https://github.com/kyleStadler1/fpga_transformer/blob/09d36bc51ed6a0db78fa675fe3d731d209149810/DEMO.md)

The launcher checks the live shell on PCIe user function `0000:83:00.1`, prepares the pinned weights and tokenizer, compiles the XRT host, and checks for output IDs `25 16`. After the smoke test, type a message at `You>` and read the streamed reply at `Bonsai>`. Chat includes earlier turns as context. Use `/clear` to start over or `/exit` to quit. Set `BONSAI_HFT_BDF` to select a different compatible card.

Replies default to 128 generated tokens. Run `./deploy-hft.sh --tokens 512` to set a different limit, or `./deploy-hft.sh --tokens max` to use the remaining context. Generation also stops at EOS. Use `./deploy-hft.sh --smoke` for the numeric card check alone.

The first run needs HTTPS, Python 3.10–3.12, curl, a C/C++17 toolchain and about 2 GiB of available disk. The launcher builds the tokenizer once and obtains CMake and Ninja locally if needed. The card host needs the XRT development files under `/opt/xilinx/xrt` (override with `XILINX_XRT`). To finish model and tokenizer preparation before your card slot, run `./deploy-hft.sh --prepare` from the clone.

## Generate tokens

Use a U55C with XRT and the `xilinx_u55c_gen3x16_xdma_3_202210_1` shell. Obtain the [hardware image](../../artifacts/u55c/bonsai_hbm.xclbin) and verify its checksum from the repository root.

```bash
(cd artifacts/u55c && sha256sum -c bonsai_hbm.xclbin.sha256)
source /opt/xilinx/xrt/setup.sh
```

Follow the checkpoint section of the [host setup](../../docs/setup-host.md) to generate `build/small/layout.h`, `weights.bin` and `vocab.gguf`. The U55C needs the x86 host libraries for tokenization and the llama.cpp reference. The `./build.sh kv260` cross-build is optional for this target. With the packed weights and layout available, the numeric runner needs only XRT and a C++17 compiler.

```bash
small/u55c/host-build.sh
build/small/xrt-runner artifacts/u55c/bonsai_hbm.xclbin build/small/weights.bin 2 16
```

Prompt ID 16 should produce `25 16`. Device index 0 is the default. Set `BONSAI_XRT_DEVICE` to an XRT index or PCIe user-function address to select another card. The runner also accepts a space-separated prompt on standard input using `--stdin` in place of the prompt IDs. To tokenize text, run chat, and compare the two numeric benchmark prompts with the CPU oracle, build the repository's host utilities.

```bash
small/host-build.sh
small/demo.py --u55c artifacts/u55c/bonsai_hbm.xclbin --tokens 32 chat 'What is 2 + 2?'
small/demo.py --u55c artifacts/u55c/bonsai_hbm.xclbin --bitnet-prompts bench
```

## Rebuild the hardware image

Source the Vivado and Vitis 2025.1 settings and set `PLATFORM` to the absolute path of the U55C development platform's `.xpfm`. The build reads the generated 32K layout header, compiles the HLS kernel, links against the XDMA shell and checks the packaged HBM assignments and routed clock. The outputs are `build/u55c/bonsai_hbm.xclbin`, its SHA-256 file, and `xclbin-info.txt`. [AMD U55C development platform](https://www.amd.com/en/support/downloads/alveo-downloads.html/accelerators/alveo/u55c.html)

```bash
small/u55c/build.sh
```

## Simulate without a card

The C simulator uses the host's bank packing and the U55C kernel. The functional comparison runs the 8- and 32-token benchmark prompts and an arithmetic chat prompt against the pinned llama.cpp.

```bash
small/host-build.sh
small/u55c/host-build.sh sim
small/demo.py --u55c-sim --bitnet-prompts verify
```

With Vitis 2025.1, XSim and the U55C device license available, the following commands compare the two projection datapaths at the same 5 ns clock. Each test checks 128 individual rows and the winner against the GGUF for input widths 2,048 and 6,144. The full-kernel test reads the `.xo` produced by the hardware build, runs its packaged RTL and vendor floating-point models against independent AXI memory slaves, and checks the greedy output and mailbox canary.

```bash
mkdir -p build/u55c
(cd build/u55c && BONSAI_U55C=baseline vitis-run --mode hls --tcl ../../small/test/rtl.tcl)
(cd build/u55c && BONSAI_U55C=1 vitis-run --mode hls --tcl ../../small/test/rtl.tcl)
small/u55c/test/run.sh
```

For a faster full-kernel simulation, Verilator can run the same AXI testbench using the XO's scheduled RTL and latency settings. The simulation uses AMD's Floating-Point Operator 7.1 C model for arithmetic and native binary16 conversions with subnormal flushing. Set `BONSAI_FPO_DIR` if the model library is installed outside `$XILINX_VITIS/lnx64/tools/fpo_v7_1`. The comparison model accepts one burst at a time on each port and returns one beat per cycle within a burst. Git LFS stores the prebuilt XO used by these commands.

```bash
small/u55c/test/verilate.sh artifacts/u55c/bonsai_hbm.xo
BONSAI_TEST_OUTPUTS=2 small/u55c/test/verilate.sh artifacts/u55c/bonsai_hbm.xo
```

The long-context C regression also checks a 520-token prompt and a 300-token continuation. Build its mailbox driver fixture and run it from the repository root.

```bash
g++ -O2 -std=gnu++17 -Ibuild/small small/runner.cpp small/test/token_budget.cpp -o build/small/token-budget
python3 small/test/long_context.py --u55c
```
