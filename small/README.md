# Bonsai 1.7B decoder

The shared decoder, checkpoint packer, and llama.cpp reference utilities live here. The U55C kernel runs greedy generation for 28 layers with a 32,768-position context. Its four projection readers use independent HBM channels.

For interactive chat, start with the [hft03 runbook](../DEMO.md). For HBM mappings, hardware builds, and simulation, see the [U55C developer guide](u55c/README.md).
