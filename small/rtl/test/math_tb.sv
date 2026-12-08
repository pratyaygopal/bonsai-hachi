module test_math;
    bit clk=0,ce=0;
    always #5 clk=~clk;
    logic [31:0] a,b,integer_in;
    logic [63:0] d,e;
    logic [15:0] half_in;
    logic [4:0] opcode;
    wire [63:0] got[0:14];
    wire [31:0] addf,subf,mulf,divf,sqrtf,expf,truncf,widehalf,intf,uintf;
    wire [15:0] narrowhalf; wire cmp;
    bonsai_fp_add add32(clk,ce,1'b0,a,b,addf);
    bonsai_fp_add sub32(clk,ce,1'b1,a,b,subf);
    bonsai_fp_mul mul32(clk,ce,a,b,mulf);
    bonsai_fp_divsqrt div32(clk,ce,a,b,divf);
    bonsai_decode_fsqrt_32ns_32ns_32_16_no_dsp_1 sqrt32(clk,1'b0,ce,b,a,sqrtf);
    bonsai_decode_fexp_32ns_32ns_32_13_full_dsp_1 exp32(clk,1'b0,ce,b,a,expf);
    bonsai_fp_add #(11,52,8) add64(clk,ce,1'b0,d,e,got[6]);
    bonsai_fp_mul #(11,52,9) mul64(clk,ce,d,e,got[7]);
    bonsai_fp_resize #(11,52,8,23) narrow(clk,ce,d,truncf);
    bonsai_fp_resize #(8,23,11,52) widen(clk,ce,a,got[9]);
    bonsai_fp_resize #(8,23,5,10) tohalf(clk,ce,a,narrowhalf);
    bonsai_fp_resize #(5,10,8,23) fromhalf(clk,ce,half_in,widehalf);
    bonsai_int_float signed_int(clk,ce,integer_in,intf);
    bonsai_int_float #(0) unsigned_int(clk,ce,integer_in,uintf);
    bonsai_compare compare(clk,ce,a,b,opcode,cmp);
    assign got[0]=addf; assign got[1]=subf; assign got[2]=mulf; assign got[3]=divf;
    assign got[4]=sqrtf; assign got[5]=expf; assign got[8]=truncf; assign got[10]=narrowhalf;
    assign got[11]=widehalf; assign got[12]=intf; assign got[13]=uintf; assign got[14]=cmp;
    integer latency[0:14];
    reg [63:0] expect_pipe[0:14][0:14],prev[0:14],want;
    integer fd,rc,i,j,k,errors=0;
    function automatic bit nan64(input integer unit,input reg [63:0] x);
        case(unit)
        6,7,9: nan64=&x[62:52] && |x[51:0];
        10: nan64=&x[14:10] && |x[9:0];
        default: nan64=&x[30:23] && |x[22:0];
        endcase
    endfunction
    initial begin
        latency[0]=7; latency[1]=7; latency[2]=4; latency[3]=15; latency[4]=15;
        latency[5]=12; latency[6]=8; latency[7]=9; latency[8]=1; latency[9]=1;
        latency[10]=1; latency[11]=1; latency[12]=5; latency[13]=5; latency[14]=1;
        fd=$fopen("math.hex","r");
        for(i=0;i<4096+14;i=i+1)begin
            @(negedge clk);
            if(i%7==4)begin
                for(j=0;j<15;j=j+1)prev[j]=got[j];
                ce=0; a=~a; d=~d;
                @(negedge clk);
                for(j=0;j<15;j=j+1)if(prev[j]!==got[j])$fatal(1,"stall unit %d",j);
            end
            ce=1;
            if(i<4096)begin
                rc=$fscanf(fd,"%h %h %h %h %h %h %h",a,b,d,e,integer_in,half_in,opcode);
                if(rc!=7)$fatal(1,"input vector %d",i);
            end
            for(j=0;j<15;j=j+1)begin
                for(k=14;k>0;k=k-1)expect_pipe[j][k]=expect_pipe[j][k-1];
                if(i<4096)begin
                    rc=$fscanf(fd,"%h",want);
                    if(rc!=1)$fatal(1,"result vector %d",i);
                    expect_pipe[j][0]=want;
                end
            end
            @(posedge clk); #1;
            for(j=0;j<15;j=j+1)if(i>=latency[j]-1 && i-latency[j]+1<4096)begin
                want=expect_pipe[j][latency[j]-1];
                if(got[j]!==want && !(nan64(j,got[j]) && nan64(j,want)) &&
                   !(j==5 && want>0 && want<32'h7f800000 && (got[j]==want+1 || got[j]+1==want)))begin
                    if(errors<24)$display("unit %d vector %d expected %h got %h",j,i-latency[j]+1,want,got[j]);
                    errors=errors+1;
                end
            end
        end
        if(errors)$fatal(1,"%d arithmetic failures",errors);
        $display("PASS 4096 vectors across 15 arithmetic operations with clock-enable stalls"); $finish;
    end
endmodule
