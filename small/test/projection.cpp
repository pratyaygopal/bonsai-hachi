// Compile the production modules with their four independent memory ports.
// The fixture lays two row tiles on each port and uses a deterministic input.
#include "../decoder.cpp"
extern "C" void test_projection(WeightBeat *p0,WeightBeat *p1,WeightBeat *p2,WeightBeat *p3,unsigned width) {
#pragma HLS interface m_axi port=p0 bundle=a depth=16384
#pragma HLS interface m_axi port=p1 bundle=b depth=16384
#pragma HLS interface m_axi port=p2 bundle=c depth=16384
#pragma HLS interface m_axi port=p3 bundle=d depth=16384
#pragma HLS interface s_axilite port=return
    float x[6144],out[128];
    Act a[4][96];
#pragma HLS array_partition variable=a complete dim=1
    for(unsigned i=0;i<width;i++) x[i]=i%32==0 ? 127 : (int)((i*31+13)%255)-127;
    quantize(x,width/64,a);
    unsigned best=project(p0,p1,p2,p3,0,a,width,128,out);
    p0[4096]=best;
    for(unsigned i=0;i<128;i++) p0[4097+i]=bits(out[i]);
}
