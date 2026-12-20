// The board design's top (milestone 4): the PS (from the block design
// fpga/build.tcl makes, "ps_wrapper"), the 74.25 MHz pixel clock made from
// pl_clk0 (100 MHz), and pf8_board_core: the registers on M_AXI_HPM0_FPD,
// the GPU, the display buffer and scanout, whose video goes into the
// DisplayPort controller's live input. docs/video-hardware.md explains it.
module pf8_board ();
    logic        pl_clk, pl_resetn;
    logic [15:0] awaddr, araddr;
    logic        awvalid, awready, wvalid, wready, bvalid, bready, arvalid, arready, rvalid, rready;
    logic [31:0] wdata, rdata;
    logic [3:0]  wstrb;
    logic [1:0]  bresp, rresp;
    logic [2:0]  awprot, arprot;
    logic        pix_clk, locked, hsync, vsync, de;
    logic [35:0] pixel;

    ps_wrapper ps (
        .pl_clk(pl_clk), .pl_resetn(pl_resetn),
        .M_AXI_awaddr(awaddr), .M_AXI_awprot(awprot), .M_AXI_awvalid(awvalid), .M_AXI_awready(awready),
        .M_AXI_wdata(wdata), .M_AXI_wstrb(wstrb), .M_AXI_wvalid(wvalid), .M_AXI_wready(wready),
        .M_AXI_bresp(bresp), .M_AXI_bvalid(bvalid), .M_AXI_bready(bready),
        .M_AXI_araddr(araddr), .M_AXI_arprot(arprot), .M_AXI_arvalid(arvalid), .M_AXI_arready(arready),
        .M_AXI_rdata(rdata), .M_AXI_rresp(rresp), .M_AXI_rvalid(rvalid), .M_AXI_rready(rready),
        .dp_video_in_clk(pix_clk),
        .dp_live_video_in_hsync(hsync), .dp_live_video_in_vsync(vsync),
        .dp_live_video_in_de(de), .dp_live_video_in_pixel1(pixel));

    // 74.25 MHz from 100 MHz: VCO = 100 x 37.125 / 4 = 928.125 MHz (within
    // the 800-1600 MHz this chip allows), then / 12.5 = 74.25 MHz exactly.
    logic fb, pix_unbuf;
    MMCME4_BASE #(
        .CLKIN1_PERIOD(10.0), .DIVCLK_DIVIDE(4), .CLKFBOUT_MULT_F(37.125), .CLKOUT0_DIVIDE_F(12.5)
    ) mmcm (
        .CLKIN1(pl_clk), .RST(!pl_resetn), .PWRDWN(1'b0),
        .CLKFBOUT(fb), .CLKFBIN(fb), .CLKOUT0(pix_unbuf), .LOCKED(locked),
        .CLKFBOUTB(), .CLKOUT0B(), .CLKOUT1(), .CLKOUT1B(), .CLKOUT2(), .CLKOUT2B(),
        .CLKOUT3(), .CLKOUT3B(), .CLKOUT4(), .CLKOUT5(), .CLKOUT6());
    BUFG pix_buf (.I(pix_unbuf), .O(pix_clk));

    logic [1:0] pix_rst;   // the pixel side's reset: held while the clock is not locked
    always_ff @(posedge pix_clk or negedge locked)
        if (!locked) pix_rst <= 2'b11;
        else         pix_rst <= {pix_rst[0], 1'b0};

    pf8_board_core core (
        .clk(pl_clk), .rst_n(pl_resetn),
        .awaddr, .awvalid, .awready, .wdata, .wstrb, .wvalid, .wready, .bresp, .bvalid, .bready,
        .araddr, .arvalid, .arready, .rdata, .rresp, .rvalid, .rready,
        .pclk(pix_clk), .preset(pix_rst[1]), .locked,
        .hsync, .vsync, .de, .pixel);
endmodule
