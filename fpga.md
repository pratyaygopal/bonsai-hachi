# FPGA port notes

The [KV260](https://docs.amd.com/r/en-US/ds986-kv260-starter-kit/Product-Details)
has 4 GiB of physical DDR. The current BitNet design assumes its entire model,
KV cache, and scratch area fit inside one 2 GiB reserved DDR region. The smallest
[published Bonsai 2.5 27B file](https://huggingface.co/prism-ml/Ternary-Bonsai-2.5-27B-GGUF/tree/main)
is about 5.99 GB by file size, before activation and attention storage. Changing
the board clock or re-encoding that file into BitNet's radix-3 layout does not
solve the capacity problem.

The pinned GGUF reports `qwen35`, 64 blocks, hidden size 5,120, FFN size 17,408,
24 query heads and four KV heads. It uses full attention every fourth layer
and gated delta-net state in the other 48. The 851 tensors contain 7,557,120,000
bytes of `Q2_0` data and 104,953,856 bytes of F32 data. It has distinct input
embedding and output weight tensors. Prism's metadata describes an explicitly
signed, normalized Walsh–Hadamard rotation over 1,024 input lanes and separate
inverse-rotated embedding weights.

An FPGA implementation would need a weight source beyond on-board DDR. It
would also need a new scheduler for recurrent and full attention, and a
projection path that applies the rotation and group scales. First verify
one rotated projection against the pinned runtime using actual model tensors.
Then measure sustained transfer to the FPGA while double buffering weight
tiles. Only after measuring transfer is it useful to compare the projection
speedup with the total cost of reading weights on every decode step.

For example, even an ideal 1 Gb/s external Ethernet link carries at most
125 MB/s before protocol overhead. Streaming one 5.99 GB checkpoint pass at
that rate takes about 48 seconds. This is an illustration assuming a full
pass over the file at each step. Caching some weights on the board reduces
external traffic, while compute, protocol overhead, and memory contention add
to it. That tradeoff favors a larger DDR target for fully resident interactive
27B inference.
