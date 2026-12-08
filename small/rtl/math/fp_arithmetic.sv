// Pipelined binary32/binary64 arithmetic. Subnormal arithmetic inputs and
// underflow results flush to signed zero, as in the reference FPGA operator.
module bonsai_delay #(parameter WIDTH=32, STAGES=1)(
    input wire clk, ce, input wire [WIDTH-1:0] in, output wire [WIDTH-1:0] out
);
    if (STAGES==0) assign out=in;
    else begin
        reg [WIDTH-1:0] pipe [0:STAGES-1];
        always @(posedge clk) if (ce) begin
            pipe[0]<=in;
            for (integer i=1;i<STAGES;i=i+1) pipe[i]<=pipe[i-1];
        end
        assign out=pipe[STAGES-1];
    end
endmodule

// Input is normalized with an implicit one, two rounding bits and sticky.
module bonsai_round #(parameter E=8,F=23)(
    input wire sign, input wire signed [E+1:0] exponent,
    input wire [F+3:0] value, output wire [E+F:0] out
);
    wire bump=value[2] && (|value[1:0] || value[3]);
    wire [F+1:0] rounded={1'b0,value[F+3:3]}+bump;
    wire signed [E+1:0] exp_out=exponent+$signed({1'b0,rounded[F+1]});
    assign out= !value[F+3] || exp_out<=0 ? {sign,{(E+F){1'b0}}} :
        exp_out >= (1<<E)-1 ? {sign,{E{1'b1}},{F{1'b0}}} :
        {sign, exp_out[E-1:0],rounded[F-1:0]};
endmodule

// Binary search on power-of-two groups, including non-power-of-two widths.
module bonsai_lzc #(parameter WIDTH=27, CW=$clog2(WIDTH+1))(
    input wire [WIDTH-1:0] value, output wire [CW-1:0] count
);
    localparam N=1<<CW;
    wire [N-1:0] scan [0:CW];
    assign scan[0]={value,{(N-WIDTH){1'b0}}};
    for (genvar s=0;s<CW;s=s+1) begin
        localparam SHIFT=N>>(s+1);
        assign count[CW-1-s]=~|scan[s][N-1 -: SHIFT];
        assign scan[s+1]=count[CW-1-s] ? scan[s]<<SHIFT : scan[s];
    end
endmodule

module bonsai_fp_add #(parameter E=8,F=23,LATENCY=7)(
    input wire clk, ce, sub, input wire [E+F:0] a,b, output wire [E+F:0] result
);
    localparam W=E+F+1, M=F+4;
    wire [E-1:0] ea=a[F+:E], eb=b[F+:E];
    wire sa=a[E+F], sb=b[E+F]^sub;
    wire swap=a[E+F-1:0]<b[E+F-1:0];
    wire nan_a=(&ea) && (|a[F-1:0]), nan_b=(&eb) && (|b[F-1:0]);
    reg [M-1:0] large1,small1;
    reg [E-1:0] distance1,exp1;
    reg opposite1,sign1,special1;
    reg [W-1:0] bypass1;
    wire [F-1:0] frac_large=swap ? b[F-1:0] : a[F-1:0];
    wire [F-1:0] frac_small=swap ? a[F-1:0] : b[F-1:0];
    always @(posedge clk) if (ce) begin
        large1<={1'b1,frac_large,3'b0};
        small1<={1'b1,frac_small,3'b0};
        distance1<=swap ? eb-ea : ea-eb;
        exp1<=swap ? eb : ea;
        sign1<=swap ? sb : sa;
        opposite1<=sa^sb;
        special1<=ea==0 || eb==0 || (&ea) || (&eb);
        if (nan_a || nan_b || ((&ea) && (&eb) && sa!=sb))
            bypass1<={1'b0,{E{1'b1}},1'b1,{(F-1){1'b0}}};
        else if (ea==0 && eb==0) bypass1<={sa&sb,{(W-1){1'b0}}};
        else if (swap) bypass1<={sb,b[W-2:0]};
        else bypass1<=a;
    end
    wire [M-1:0] shifted=small1>>distance1;
    wire lost=|(small1 & ~({M{1'b1}}<<distance1));
    reg [M-1:0] large2,small2;
    reg opposite2;
    always @(posedge clk) if (ce) begin
        large2<=large1;
        small2<=shifted | lost;
        opposite2<=opposite1;
    end
    reg [M:0] sum3;
    always @(posedge clk) if (ce)
        sum3<=opposite2 ? {1'b0,large2}-small2 : {1'b0,large2}+small2;
    wire [$clog2(M+1)-1:0] leading;
    bonsai_lzc #(M) clz(sum3[M-1:0],leading);
    reg [M:0] sum4;
    reg [$clog2(M+1)-1:0] leading4;
    wire [E-1:0] exp4;
    bonsai_delay #(E,3) exp_pipe(clk,ce,exp1,exp4);
    always @(posedge clk) if (ce) begin sum4<=sum3; leading4<=leading; end
    reg [M-1:0] norm5;
    reg signed [E+1:0] exp5;
    always @(posedge clk) if (ce) begin
        norm5<=sum4[M] ? (sum4[M:1] | sum4[0]) : sum4[M-1:0]<<leading4;
        exp5<=sum4[M] ? {2'b0,exp4}+1'b1 : {2'b0,exp4}-leading4;
    end
    wire sign5,special5;
    wire [W-1:0] bypass5,rounded;
    bonsai_delay #(W+2,4) tags(clk,ce,{sign1,special1,bypass1},{sign5,special5,bypass5});
    bonsai_round #(E,F) rounder(norm5==0 ? 1'b0 : sign5, exp5,norm5,rounded);
    bonsai_delay #(W,LATENCY-5) tail(clk,ce,special5 ? bypass5 : rounded,result);
endmodule

module bonsai_fp_mul #(parameter E=8,F=23,LATENCY=4)(
    input wire clk,ce,input wire [E+F:0] a,b, output wire [E+F:0] result
);
    localparam W=E+F+1, BIAS=(1<<(E-1))-1;
    wire [E-1:0] ea=a[F+:E],eb=b[F+:E];
    wire sign=a[W-1]^b[W-1];
    wire exceptional=ea==0 || eb==0 || (&ea) || (&eb);
    wire nan=((&ea) && (|a[F-1:0] || eb==0)) || ((&eb) && (|b[F-1:0] || ea==0));
    wire [W-1:0] bypass=nan ? {1'b0,{E{1'b1}},1'b1,{(F-1){1'b0}}} :
        {sign,{E{(&ea)||(&eb)}},{F{1'b0}}};
    reg [F:0] ma,mb;
    reg signed [E+1:0] exp1,exp2,exp3;
    reg [2*F+1:0] product;
    always @(posedge clk) if (ce) begin
        ma<={1'b1,a[F-1:0]}; mb<={1'b1,b[F-1:0]};
        exp1<={2'b0,ea}+{2'b0,eb}-BIAS;
        product<=ma*mb; exp2<=exp1;
    end
    wire carry=product[2*F+1];
    reg [F+3:0] norm3;
    always @(posedge clk) if (ce) begin
        norm3<=carry ? {product[2*F+1:F-1],|product[F-2:0]} :
                       {product[2*F:F-2],|product[F-3:0]};
        exp3<=exp2+$signed({1'b0,carry});
    end
    wire sign3,special3;
    wire [W-1:0] bypass3,rounded;
    bonsai_delay #(W+2,3) tags(clk,ce,{sign,exceptional,bypass},{sign3,special3,bypass3});
    bonsai_round #(E,F) rounder(sign3,exp3,norm3,rounded);
    bonsai_delay #(W,LATENCY-3) tail(clk,ce,special3 ? bypass3 : rounded,result);
endmodule
