// Execute the production self-attention for two query heads per KV head.
// The test address map places layer zero at word zero.
#include "../decoder.cpp"
extern "C" void test_attention(Word *mem,unsigned pos) {
#pragma HLS interface m_axi port=mem bundle=ddr depth=266240
#pragma HLS interface s_axilite port=return
    float q[2048],k[1024],v[1024],out[2048];
    const unsigned stride=kv_words(516),io=stride*8;
    read_floats(mem,io,q,2048);
    read_floats(mem,io+512,k,1024);
    read_floats(mem,io+768,v,1024);
    attend(mem,0,pos,q,k,v,out,stride);
    write_floats(mem,io+1024,out,2048);
}
