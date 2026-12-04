// Execute the production self-attention for two query heads per KV head.
// The test address map places layer zero at word zero.
#include "../decoder.cpp"
extern "C" void test_attention(Word *mem,unsigned pos) {
#pragma HLS interface m_axi port=mem bundle=ddr depth=133120
#pragma HLS interface s_axilite port=return
    float q[2048],k[1024],v[1024],out[2048];
    const unsigned io=Context*512;
    read_floats(mem,io,q,2048);
    read_floats(mem,io+512,k,1024);
    read_floats(mem,io+768,v,1024);
    attend(mem,0,pos,q,k,v,out);
    write_floats(mem,io+1024,out,2048);
}
