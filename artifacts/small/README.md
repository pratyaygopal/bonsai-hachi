# Bonsai 1.7B rotary table

`rope-f32le.xz` holds the 32,768 × 64 pairs of little-endian FP32 cosine and sine values used by the released decoder. The source is bytes 87,375,872 through 104,153,087 inclusive of the verified packed image, starting at `layout::ROPE * 16`. The uncompressed table has SHA-256 `8c1f8f542a140d1566e8566394e17936c42f7e3ade7285fe646bd7c12815b59d`.

The original packer computed the table using the GGUF YaRN parameters. With the pinned NumPy 1.26.4 x86-64 wheel, disabling AVX-512 changed 32 FP32 entries on the build host. Sharing the reference table preserves the original full-image checksum on hosts with different CPU math implementations. [Original table calculation](https://github.com/pratyaygopal/bonsai-hachi/blob/37d824e3d32b8979fbe3f9684d37b171ed94fc2e/small/pack.py#L74-L86) · [Packed image digests](../../small/u55c/model.sha256)
