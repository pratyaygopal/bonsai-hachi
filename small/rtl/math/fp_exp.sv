// exp(x) = 2 ** (x * log2(e)). The integer part supplies the exponent.
// Interpolate 2**fraction between adjacent Q1.30 table entries. The 11-bit
// table index bounds linear-interpolation error below 0.25 binary32 ulp.
module bonsai_fp_exp(input wire clk,ce,input wire [31:0] a,output wire [31:0] result);
    reg [23:0] mant1;
    reg [7:0] shift1,shift2;
    reg [56:0] product2;
    reg [39:0] magnitude3;
    wire [7:0] exp_in=a[30:23];
    wire nan=exp_in==255 && |a[22:0];
    wire special=exp_in<100 || exp_in>=134;
    wire [31:0] bypass=nan ? 32'h7fc00000 : exp_in<100 ? 32'h3f800000 :
        a[31] ? 32'h00000000 : 32'h7f800000;
    wire sign3;
    bonsai_delay #(1,3) signs(clk,ce,a[31],sign3);
    always @(posedge clk) if (ce) begin
        mant1<={1'b1,a[22:0]}; shift1<=8'd150-exp_in;
        product2<=mant1*33'h171547653; shift2<=shift1;
        magnitude3<=product2>>shift2;
    end
    reg signed [40:0] power4;
    always @(posedge clk) if (ce) power4<=sign3 ? -$signed({1'b0,magnitude3}) : $signed({1'b0,magnitude3});
    wire [30:0] base5;
    wire [19:0] slope5;
    bonsai_exp_table table_rom(clk,ce,power4[31:21],base5,slope5);
    reg [20:0] frac5;
    reg [40:0] increment6;
    reg [30:0] base6,value7;
    always @(posedge clk) if (ce) begin
        frac5<=power4[20:0];
        increment6<=slope5*frac5; base6<=base5;
        value7<=base6+increment6[40:21];
    end
    wire signed [9:0] biased_exp=$signed(power4[40:32])+10'sd127;
    wire signed [9:0] exp7;
    wire special7; wire [31:0] bypass7,rounded;
    bonsai_delay #(10,3) exponents(clk,ce,biased_exp,exp7);
    bonsai_delay #(33,7) tags(clk,ce,{special,bypass},{special7,bypass7});
    bonsai_round rounder(1'b0,exp7,{value7[30:5],|value7[4:0]},rounded);
    bonsai_delay #(32,5) tail(clk,ce,special7 ? bypass7 : rounded,result);
endmodule
