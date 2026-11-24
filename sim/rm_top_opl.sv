// This file is part of rmYamahaFM, the Yamaha FM sound chips (OPN, OPM and OPL) in SystemVerilog.
// Copyright (c) 2026 Umberto Parisi (rmonic79)
//
// rmYamahaFM is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
// License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any
// later version. It is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the
// implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
// more details: LICENSE in the root of the repository, or <https://www.gnu.org/licenses/>.
//
// A commercial license, for use without the obligations of the GPL (for example in closed-source products), is
// available from the author, who can also be contacted for other licensing needs.

// rm_top_opl - top of the stand-alone bench of the OPL models: rmYM2203 with MODEL "YM3526" (d1) and "YM3812" (d2), both with
// the save state and with the per-voice volume control (HAS_VOL = 1) driven by the bench. No other core is needed.
module rm_top_opl(
    input  logic        clk,
    input  logic        rst,
    input  logic        cen,
    input  logic [7:0]  din,
    input  logic        a0,
    input  logic        cs_n,
    input  logic        wr_n,
    input  logic [111:0] vol,
    input  logic [9:0]  ss_addr,
    input  logic [31:0] ss_wdata,
    input  logic        ss_we,
    output logic [7:0]  d1_dout,
    output logic        d1_irq_n,
    output logic        d1_sample,
    output logic signed [15:0] d1_snd,
    output logic [31:0] d1_ss_rdata,
    output logic [7:0]  d2_dout,
    output logic        d2_irq_n,
    output logic        d2_sample,
    output logic signed [15:0] d2_snd,
    output logic [31:0] d2_ss_rdata
);
    /* verilator lint_off PINCONNECTEMPTY */
    rmYM2203 #(.MODEL("YM3526"), .HAS_SSG(1'b0), .HAS_SS(1'b1), .HAS_VOL(1'b1)) u_d1(
        .clk(clk), .rst(rst), .cen(cen), .din(din), .addr({1'b0, a0}), .cs_n(cs_n), .wr_n(wr_n), .dout(d1_dout), .irq_n(d1_irq_n),
        .ct1(), .ct2(), .ioa_in(8'h00), .iob_in(8'h00), .ioa_out(), .iob_out(), .ioa_oe(), .iob_oe(),
        .psg_a(), .psg_b(), .psg_c(), .psg_lvl_a(), .psg_lvl_b(), .psg_lvl_c(), .psg_snd(), .fm_snd(), .snd(d1_snd),
        .snd_left(), .snd_right(), .snd_sample(d1_sample),
        .adpcma_addr(), .adpcma_bank(), .adpcma_roe_n(), .adpcma_data(8'h00), .rhy_start('0), .rhy_end('0),
        .adpcmb_addr(), .adpcmb_roe_n(), .adpcmb_data(8'h00),
        .ss_addr(ss_addr), .ss_wdata(ss_wdata), .ss_we(ss_we), .ss_rdata(d1_ss_rdata), .ch_vol(vol));
    rmYM2203 #(.MODEL("YM3812"), .HAS_SSG(1'b0), .HAS_SS(1'b1), .HAS_VOL(1'b1)) u_d2(
        .clk(clk), .rst(rst), .cen(cen), .din(din), .addr({1'b0, a0}), .cs_n(cs_n), .wr_n(wr_n), .dout(d2_dout), .irq_n(d2_irq_n),
        .ct1(), .ct2(), .ioa_in(8'h00), .iob_in(8'h00), .ioa_out(), .iob_out(), .ioa_oe(), .iob_oe(),
        .psg_a(), .psg_b(), .psg_c(), .psg_lvl_a(), .psg_lvl_b(), .psg_lvl_c(), .psg_snd(), .fm_snd(), .snd(d2_snd),
        .snd_left(), .snd_right(), .snd_sample(d2_sample),
        .adpcma_addr(), .adpcma_bank(), .adpcma_roe_n(), .adpcma_data(8'h00), .rhy_start('0), .rhy_end('0),
        .adpcmb_addr(), .adpcmb_roe_n(), .adpcmb_data(8'h00),
        .ss_addr(ss_addr), .ss_wdata(ss_wdata), .ss_we(ss_we), .ss_rdata(d2_ss_rdata), .ch_vol(vol));
    /* verilator lint_on PINCONNECTEMPTY */
endmodule
