# Deploy and run the Bonsai 1.7B chatbot

Start with the verified image from [host setup](setup-host.md) and a board that passed [DDR reservation verification](setup-kria.md). Commands marked PC run from the clone root. Commands marked board run over SSH or on the serial console.

## Deploy from the PC

```bash
board=ubuntu@kria.local
export BONSAI_HW_DIR="${BONSAI_HW_DIR:-$PWD/build/small/hardware-rtl}"
./small/deploy.sh "$board"
```

Use your board's SSH destination. If you set `CROSS_COMPILE` or `BONSAI_HW_DIR` for a custom installation, use the same environment for deployment. For a private SSH configuration file, export `BONSAI_SSH_CONFIG` with its absolute path. The SSH skill shows how to reuse an authenticated connection. [Kria SSH skill](../.agents/skills/ssh-kria/SKILL.md)

The script cross-builds the ARM binaries, checks the simulation and firmware receipts, stages and hashes the files on the board, then activates `bonsai-32k` using `sudo`. If it reports the FPGA device is in use, finish the active inference and retry. A successful run identifies the UIO device and installs the runtime at `~/bonsai-kv260/small`. Its final line gives the directory containing the previous installation.

## Smoke-test and chat on the board

```bash
cd ~/bonsai-kv260/small
grep -lx bonsai-32k /sys/class/uio/uio*/name
./demo.py --tokens 4 chat 'What is 2 + 2? Answer with just the number.'
./demo.py chat
```

The smoke test on the measured build returned `4` and EOS. Interactive chat streams until EOS or the remaining context is exhausted. Use `/clear` to clear history and `/exit` to quit. The first run loads the weights into reserved DDR. After a reboot, run `cd ~/bonsai-kv260/small && sudo ./activate.sh` before starting chat.

## Check generated tokens from the PC

```bash
./small/demo.py --board "$board" --bitnet-prompts bench
```

This runs two repetitions each at 8 and 32 prompt tokens. It compares the board's generated IDs with the host llama.cpp reference and prints decode throughput separately from prefill. Standalone board chat uses the small vocabulary already deployed. To run the optional CPU reference on the board too, copy the full checkpoint there and select it explicitly from the PC.

```bash
scp assets/bonsai-1.7b.gguf "$board:bonsai-kv260/small/"
./small/demo.py --board "$board" --reference board --bitnet-prompts verify
```

The pinned board results and the long-context test conditions are in the [32K measurement report](../results/context32k.md).
