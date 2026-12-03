# Bonsai FPGA accelerator on Kria KV260

The programmable logic implements Q2_0 × Q8_0 matrix–vector products used by
the pinned Ternary Bonsai 2.5 27B checkpoint. Four independent projection
engines read high DDR over HP0–HP3. Each engine decodes the original 18-byte
blocks into 64 weight codes, computes two 32-lane signed integer dot products,
applies the two activation scales and the FP16 weight scale, and accumulates
FP32 row outputs. The four engines split output rows. Prompt tokens reuse the
same weight tile. The implementation supports all three input widths in this
GGUF (5,120, 6,144 and 17,408). Floating-point reduction order differs from
the ARM implementation.

The ARM cores execute the signed 1,024-wide Walsh–Hadamard transforms,
activation quantization, embeddings, the 48 gated delta-net blocks' recurrent
operations, the 16 full-attention blocks' attention operations, normalization
and sampling. The chat runtime uses full sequence resets for this Qwen3.5
hybrid when recurrent rollback snapshots are disabled. This avoids an
upstream two-token capability probe on each chat startup. The FPGA chat launcher
disables intermediate prompt checkpoints so short prompts fit in one model
pass. Revising an earlier turn can require replaying its history. The runtime submits
the dense Q2_0 projections in these blocks and the vocabulary projection to
the FPGA. Device access is exclusive. A
failed hardware launch ends the run.

## Weights and throughput

The GGUF has 7,557,120,000 Q2_0 bytes. Its input embedding accounts for
357,580,800 bytes and consumes only selected rows. The remaining
**7,199,539,200 bytes** are dense projection weights used in a regular decode
step. A BitNet-rate target of 9.499 tokens/s therefore calls for **68.39 GB/s**
of packed projection weights for single-stream autoregressive generation.
This excludes activation traffic and all F32 tensors. The K26's 64-bit,
2,400 Mb/s DDR4 interface peaks at 19.2 GB/s across all ports combined.
Even an idealized fully resident Q2_0 projection pass at that peak gives
2.67 tokens/s. The K26 has 4 GiB of DDR and also needs memory for Linux,
activations and recurrent state. [AMD K26 data sheet](https://docs.amd.com/r/en-US/ds987-k26-som/Functional-Overview-and-Block-Diagram)

The driver stages packed weight tiles into the existing 2 GiB reserved
region at 0x800000000. It keeps immutable file-backed matrices in the region
until the cache is full. Remaining matrices are streamed through a scratch
tile. Cached entries live for one process. Starting Bonsai invalidates
BitNet's volatile DDR identity so its next launch reloads its own weights.

Standalone runs read weights from the board's microSD. The PC weight server
can instead send Q2_0 blocks over the direct Ethernet cable. The board retains
the GGUF for its metadata and other tensors. The PC verifies the locked file,
connects to the board on the direct IPv4 link and exchanges a temporary
session token. It serves only byte ranges of the open GGUF
and exits when the remote run ends. Use this mode on the direct board link.
The KV260 runs inference in both modes.

## Rebuild and install

On the build PC, use the pinned checkpoint, Vivado and Vitis 2026.1, the
AArch64 Linux toolchain and a KV260 configured with the BitNet 2 GiB no-map
reservation. The board used here already has that reservation.

```sh
./fetch.sh
./build.sh kv260
./build.sh fpga
./hardware/build.sh
./runtime/build-check.sh
./deploy.sh ubuntu@BOARD_IP
./hardware/deploy.sh ubuntu@BOARD_IP
```

The final command verifies artifacts, switches the active FPGA slot and
checks the UIO device. After a reboot, use `sudo ./hardware/activate.sh`
from the board's `~/bonsai-kv260` directory. To return to BitNet, run
`sudo xmutil unloadapp && sudo xmutil loadapp bitnet-control` on the board,
then use its existing chat launcher.

## Run on the board

```sh
cd ~/bonsai-kv260
sudo ./build/pl/check assets/*.gguf
./run.sh fpga probe
./run.sh fpga bench
./run.sh fpga chat
```

The check compares FPGA rows against the independently built upstream ARM
Q2_0 kernel, with two activation columns and a partial tile at every width.
The benchmark asks for four greedy tokens and allows the model to stop at
EOS. llama.cpp reports prompt evaluation separately from decode.

To use the PC as the weight source, run the following **on the PC**. This
uses Python 3.11 or newer, OpenSSH and the existing board install. The
environment variable `BONSAI_SSH_CONFIG` can select a specific SSH config.

```sh
./runtime/weight-stream.py ubuntu@BOARD_IP bench
./runtime/weight-stream.py ubuntu@BOARD_IP chat
```
