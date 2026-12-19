#pragma once
namespace layout {
constexpr unsigned CONTEXT = 32768;
constexpr unsigned EXACT_PREFIX = 512;
constexpr unsigned HEAD = 0;
constexpr unsigned FINAL_NORM = 5460480;
constexpr unsigned ROPE = 5460992;
constexpr unsigned LAYERS = 6509568;
constexpr unsigned ATTN_NORM = 0;
constexpr unsigned ATTN_Q_NORM = 512;
constexpr unsigned ATTN_K_NORM = 544;
constexpr unsigned FFN_NORM = 576;
constexpr unsigned ATTN_Q = 1088;
constexpr unsigned ATTN_K = 74816;
constexpr unsigned ATTN_V = 111680;
constexpr unsigned ATTN_OUTPUT = 148544;
constexpr unsigned FFN_GATE = 222272;
constexpr unsigned FFN_UP = 443456;
constexpr unsigned FFN_DOWN = 664640;
constexpr unsigned LAYER_STRIDE = 885824;
constexpr unsigned KV = 31312640;
constexpr unsigned MAIL = 132582144;
}
