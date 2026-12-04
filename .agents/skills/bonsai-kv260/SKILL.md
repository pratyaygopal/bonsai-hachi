---
name: bonsai-kv260
description: Build, verify, deploy and benchmark the autonomous 1.7B Bonsai FPGA decoder on a Kria KV260.
---

# Bring up the Bonsai decoder

Work from the Bonsai repo root. The autonomous 32K design lives under `small/`. The root-level `hardware/`, `runtime/` and `deploy.sh` serve the earlier 27B design.

- For a rebuild, follow [host setup](../../../docs/setup-host.md). Pack the pinned checkpoint before running `./small/build-hw.sh` because the generated layout is compiled into the kernel. The build runs full-model simulation and RTL co-simulation before generating the hardware image.
- For a fresh board, follow [board setup](../../../docs/setup-kria.md). Verify the live two-GiB reservation as root. A passing BitNet reservation can be reused.
- For an authorized deployment, follow [runtime setup](../../../docs/setup-runtime.md). Use `small/deploy.sh` with the matching hardware directory so the script checks source hashes, RTL pass reports and post-route timing before switching the slot. After activation, look up `bonsai-32k` in sysfs because UIO numbers vary.
- For a performance comparison, run the numeric benchmark with `--bitnet-prompts`. Record prompt length, output count, prefill time, decode throughput and token agreement. The full-window boundary measurement uses a synthetic KV history. See the [reference measurements](../../../results/context32k.md) for the comparable workloads.
