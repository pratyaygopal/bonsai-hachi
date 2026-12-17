`timescale 1ns/1ps
// One outstanding burst per port. An accepted burst delivers one beat per cycle
// while RREADY stays high. Memory and control clocks are synchronous in this model.
module read_bank #(parameter PORT=0, W=128)(
    input clk, arvalid, input [63:0] addr, input [7:0] len, input [2:0] size,
    output arready, input rready, output reg valid=0, output last,
    output reg [W-1:0] data);
    import "DPI-C" function void read_beat(int port,longint unsigned addr,output bit [255:0] data);
    reg [63:0] next_addr;
    reg [7:0] left;
    bit [255:0] fetched;
    assign arready=!valid;
    assign last=valid && left==0;
    always @(posedge clk) begin
        if(arready && arvalid) begin
            if(size!=$clog2(W/8) || addr[11:0]+(len+1)*(W/8)>4096) $fatal(1,"AXI read burst");
            read_beat(PORT,addr,fetched);
            data<=fetched[W-1:0]; next_addr<=addr+W/8; left<=len; valid<=1;
        end else if(valid && rready) begin
            if(last) valid<=0;
            else begin
                read_beat(PORT,next_addr,fetched);
                data<=fetched[W-1:0]; next_addr<=next_addr+W/8; left<=left-1;
            end
        end
    end
endmodule

module decode_tb;
    import "DPI-C" function void init_memory(string filename,int outputs);
    import "DPI-C" function void write_state(longint unsigned addr,bit [127:0] data,int unsigned mask);
    import "DPI-C" function int check_output(int outputs);
    bit clk=0, resetn=0;
    always #2.5 clk=!clk;
    integer cycles=0;
    always @(posedge clk) begin
        cycles<=cycles+1;
        if(cycles%100000==0) $display("cycle %0d",cycles);
        if(cycles>25000000) $fatal(1,"kernel timeout");
    end

`define READ_BUS(n,w,p) \
    wire arvalid_``n, arready_``n, rready_``n, rvalid_``n, rlast_``n; \
    wire [63:0] araddr_``n; wire [7:0] arlen_``n; wire [2:0] arsize_``n; wire [w-1:0] rdata_``n; \
    read_bank #(p,w) bank_``n(clk,arvalid_``n,araddr_``n,arlen_``n,arsize_``n,arready_``n,rready_``n,rvalid_``n,rlast_``n,rdata_``n);
    `READ_BUS(state_mem,128,0)
    `READ_BUS(weights0,256,1)
    `READ_BUS(weights1,256,2)
    `READ_BUS(weights2,256,3)
    `READ_BUS(weights3,256,4)
`define READ_PINS(n) \
    .m_axi_``n``_ARVALID(arvalid_``n), .m_axi_``n``_ARREADY(arready_``n), \
    .m_axi_``n``_ARADDR(araddr_``n), .m_axi_``n``_ARLEN(arlen_``n), .m_axi_``n``_ARSIZE(arsize_``n), \
    .m_axi_``n``_RREADY(rready_``n), .m_axi_``n``_RVALID(rvalid_``n), \
    .m_axi_``n``_RDATA(rdata_``n), .m_axi_``n``_RLAST(rlast_``n), .m_axi_``n``_RRESP(2'b00), .m_axi_``n``_RID(1'b0)
    wire awvalid,wvalid,wlast,bready,irq;
    wire [63:0] awaddr;
    wire [7:0] awlen;
    wire [127:0] wdata;
    wire [15:0] wstrb;
    bit writing=0,bvalid=0;
    reg [63:0] write_addr;
    reg [7:0] write_left;
    wire awready=!writing && !bvalid;
    always @(posedge clk) begin
        if(awvalid && awready) begin
            write_addr<=awaddr; write_left<=awlen; writing<=1;
        end
        if(writing && wvalid) begin
            if(wlast!=(write_left==0)) $fatal(1,"AXI write burst");
            write_state(write_addr,wdata,wstrb);
            write_addr<=write_addr+16; write_left<=write_left-1;
            if(wlast) begin writing<=0; bvalid<=1; end
        end
        if(bvalid && bready) bvalid<=0;
    end
    bit ctl_aw=0,ctl_w=0;
    reg [6:0] ctl_addr;
    reg [31:0] ctl_data;
    wire ctl_ar,ctl_wr,ctl_b;
    bonsai_hbm dut(.ap_clk(clk),.ap_rst_n(resetn),.interrupt(irq),
        `READ_PINS(state_mem), `READ_PINS(weights0), `READ_PINS(weights1), `READ_PINS(weights2), `READ_PINS(weights3),
        .m_axi_state_mem_AWVALID(awvalid),.m_axi_state_mem_AWREADY(awready),
        .m_axi_state_mem_AWADDR(awaddr),.m_axi_state_mem_AWLEN(awlen),
        .m_axi_state_mem_WVALID(wvalid),.m_axi_state_mem_WREADY(writing),
        .m_axi_state_mem_WDATA(wdata),.m_axi_state_mem_WSTRB(wstrb),.m_axi_state_mem_WLAST(wlast),
        .m_axi_state_mem_BVALID(bvalid),.m_axi_state_mem_BREADY(bready),.m_axi_state_mem_BRESP(2'b00),.m_axi_state_mem_BID(1'b0),
        .s_axi_control_AWVALID(ctl_aw),.s_axi_control_AWADDR(ctl_addr),.s_axi_control_AWREADY(ctl_ar),
        .s_axi_control_WVALID(ctl_w),.s_axi_control_WDATA(ctl_data),.s_axi_control_WSTRB(4'hf),.s_axi_control_WREADY(ctl_wr),
        .s_axi_control_BVALID(ctl_b),.s_axi_control_BREADY(1'b1),.s_axi_control_ARVALID(1'b0),.s_axi_control_RREADY(1'b1));

    task automatic write_reg(input integer addr,input integer value);
        @(negedge clk);
        ctl_aw=1; ctl_addr=addr;
        do @(posedge clk); while(!ctl_ar);
        @(negedge clk); ctl_aw=0; ctl_w=1; ctl_data=value;
        do @(posedge clk); while(!ctl_wr);
        @(negedge clk); ctl_w=0;
        do @(posedge clk); while(!ctl_b);
    endtask

    string path;
    int outputs;
    longint unsigned base;
    initial begin
        if(!$value$plusargs("weights=%s",path)) $fatal(1,"weight image required");
        if(!$value$plusargs("outputs=%d",outputs)) outputs=1;
        if(outputs!=1 && outputs!=2) $fatal(1,"fixture supports one or two output IDs");
        init_memory(path,outputs);
        repeat(16) @(negedge clk);
        resetn=1;
        for(int i=0;i<5;i++) begin
            base=i ? (i+1)*64'h40000000 : 0;
            write_reg('h10+12*i,base[31:0]);
            write_reg('h14+12*i,base[63:32]);
        end
        write_reg('h4c,0); write_reg('h54,1); write_reg('h5c,outputs);
        write_reg(4,1); write_reg(8,1); write_reg(0,1);
        wait(irq);
        if(!check_output(outputs)) $fatal(1,"generated token or canary mismatch");
        $display("PASS full XO RTL, prompt [16], %0d checked output IDs, %0d clocks",outputs,cycles);
        $finish;
    end
endmodule
