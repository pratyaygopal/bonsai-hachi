# PC reference

Validated on an AMD Ryzen 7 7840HS with the pinned `Q2_0` GGUF and upstream
llama.cpp commit in [the source lock](../sources.env). Both source archives
passed their pinned SHA-256 checks. The CPU runtime used four threads.

| Check | Result |
| --- | --- |
| `./run.sh host probe` | ` Paris` for `The capital of France is` |
| `./run.sh host chat` | `4` for `What is 2 + 2? Answer with just the number.` |

The probe exited normally after one greedy token. The chat test used the
model's template, disabled reasoning, and exited via `/exit`. The CLI uses a
loopback listener internally, so it needs permission to create a local socket.
