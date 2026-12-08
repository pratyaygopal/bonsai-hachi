// Two restoring binary digits per stage, one new binary32 result per clock.
// Root consumes two radicand bits per digit. Divide starts with a normalized
// quotient in [1,2) and brings down zeroes to obtain its fractional digits.
module bonsai_fp_divsqrt #(parameter ROOT=0)(
    input wire clk,ce, input wire [31:0] a,b, output wire [31:0] result
);
    wire [7:0] ea=a[30:23],eb=b[30:23];
    wire [23:0] ma={1'b1,a[22:0]}, mb={1'b1,b[22:0]};
    wire signed [9:0] unbiased=$signed({2'b0,ea})-10'sd127;
    wire odd=unbiased[0], less=ma<mb;
    wire [53:0] radicand=odd ? {ma,30'd0} : {1'b0,ma,29'd0};
    wire [24:0] numerator=less ? {ma,1'b0} : {1'b0,ma};
    wire nan_a=(&ea) && (|a[22:0]),nan_b=(&eb) && (|b[22:0]);
    wire sign=ROOT ? a[31] : a[31]^b[31];
    wire invalid=ROOT ? nan_a || (a[31] && ea!=0) :
        nan_a || nan_b || ((&ea) && (&eb)) || (ea==0 && eb==0);
    wire special=ea==0 || (&ea) || (ROOT ? a[31] : eb==0 || (&eb));
    wire inf_result=ROOT ? (&ea) : (&ea) || eb==0;
    wire [31:0] bypass=invalid ? 32'h7fc00000 : {sign,{8{inf_result}},23'b0};
    wire signed [9:0] exponent=ROOT ? (unbiased>>>1)+10'sd127 :
        $signed({2'b0,ea})-$signed({2'b0,eb})+10'sd127-$signed({1'b0,less});
    reg [26:0] digits[0:13];
    reg [28:0] remainder_stage[0:13];
    reg [51:0] rad[0:13];
    reg [23:0] divisor[0:13];
    always @(posedge clk) if (ce) begin
        digits[0]<=1;
        remainder_stage[0]<=ROOT ? radicand[53:52]-1'b1 : numerator-mb;
        rad[0]<=radicand[51:0]; divisor[0]<=mb;
    end
    for(genvar i=0;i<13;i=i+1) begin: pair
        wire [28:0] brought1=ROOT ? (remainder_stage[i]<<2)|rad[i][51:50] : remainder_stage[i]<<1;
        wire [28:0] trial1=ROOT ? {digits[i],2'b01} : {5'b0,divisor[i]};
        wire bit1=brought1>=trial1;
        wire [28:0] rem1=bit1 ? brought1-trial1 : brought1;
        wire [26:0] q1={digits[i][25:0],bit1};
        wire [28:0] brought2=ROOT ? (rem1<<2)|rad[i][49:48] : rem1<<1;
        wire [28:0] trial2=ROOT ? {q1,2'b01} : {5'b0,divisor[i]};
        wire bit2=brought2>=trial2;
        always @(posedge clk) if (ce) begin
            digits[i+1]<={q1[25:0],bit2};
            remainder_stage[i+1]<=bit2 ? brought2-trial2 : brought2;
            rad[i+1]<=rad[i]<<4; divisor[i+1]<=divisor[i];
        end
    end
    wire sign14,special14;
    wire signed [9:0] exp14;
    wire [31:0] bypass14,rounded;
    bonsai_delay #(44,14) tags(clk,ce,{sign,special,exponent,bypass},{sign14,special14,exp14,bypass14});
    bonsai_round rounder(sign14,exp14,{digits[13][26:1],digits[13][0] || (|remainder_stage[13])},rounded);
    bonsai_delay #(32,1) tail(clk,ce,special14 ? bypass14 : rounded,result);
endmodule
