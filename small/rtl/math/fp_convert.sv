// Resize an IEEE encoding. Round discarded mantissa bits to nearest-even.
// Arithmetic units follow the FPGA's flush-to-zero convention.
module bonsai_fp_resize #(parameter EI=8,FI=23,EO=11,FO=52)(
    input wire clk,ce,input wire [EI+FI:0] a,output reg [EO+FO:0] result
);
    wire [EI-1:0] exp_in=a[FI+:EI];
    wire sign=a[EI+FI];
    wire [FO:0] retained;
    if (FI>FO) begin
        wire [FO:0] upper={1'b0,a[FI-1 -: FO]};
        wire guard_bit=a[FI-FO-1];
        wire sticky=|a[FI-FO-2:0];
        assign retained=upper+(guard_bit && (sticky || upper[0]));
    end else assign retained={1'b0,a[FI-1:0],{(FO-FI){1'b0}}};
    wire signed [12:0] adjusted=$signed({1'b0,exp_in})+((1<<(EO-1))-(1<<(EI-1)))+$signed({1'b0,retained[FO]});
    always @(posedge clk) if (ce) begin
        if (&exp_in) result<={sign,{EO{1'b1}},(|a[FI-1:0]),{(FO-1){1'b0}}};
        else if (exp_in==0 || adjusted<=0) result<={sign,{(EO+FO){1'b0}}};
        else if (adjusted>=(1<<EO)-1) result<={sign,{EO{1'b1}},{FO{1'b0}}};
        else result<={sign,adjusted[EO-1:0],retained[FO-1:0]};
    end
endmodule

module bonsai_int_float #(parameter SIGNED_INPUT=1)(
    input wire clk,ce,input wire [31:0] a,output wire [31:0] result
);
    reg [31:0] abs1,abs2,norm3;
    reg sign1;
    wire [5:0] zeros;
    reg [5:0] zeros2;
    reg [7:0] exp3;
    always @(posedge clk) if (ce) begin
        sign1<=SIGNED_INPUT && a[31];
        abs1<=SIGNED_INPUT && a[31] ? -a : a;
        abs2<=abs1; zeros2<=zeros;
        norm3<=abs2<<zeros2; exp3<=8'd158-zeros2;
    end
    bonsai_lzc #(32) clz(abs1,zeros);
    wire sign3;
    wire [31:0] rounded;
    bonsai_delay #(1,2) tags(clk,ce,sign1,sign3);
    bonsai_round rounder(sign3,{2'b0,exp3},{norm3[31:6],|norm3[5:0]},rounded);
    bonsai_delay #(32,2) tail(clk,ce,rounded,result);
endmodule

module bonsai_compare(input wire clk,ce,input wire [31:0] a,b,input wire [4:0] opcode,output reg result);
    wire unordered=(a[30:23]==255 && |a[22:0]) || (b[30:23]==255 && |b[22:0]);
    wire [31:0] x=a[30:23]==0 ? 32'd0 : a;
    wire [31:0] y=b[30:23]==0 ? 32'd0 : b;
    wire eq=x==y;
    wire less=x[31]!=y[31] ? x[31] : x[31] ? x>y : x<y;
    always @(posedge clk) if (ce) case(opcode)
        1: result<=!unordered && eq;
        2: result<=!unordered && !less && !eq;
        3: result<=!unordered && !less;
        4: result<=!unordered && less;
        5: result<=!unordered && (less || eq);
        6: result<=!unordered && !eq;
        8: result<=unordered;
        default: result<=!unordered && eq;
    endcase
endmodule
