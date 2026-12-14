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

// sim/rm_top_2151.sv - top of the YM2151 reset bench (tb_rm2151.cpp): the rmYM2151 wrapper alone, no reference model.
module rm_top_2151 (
    input  logic        clk, rst, cen,
    input  logic [7:0]  din,
    input  logic        a0, cs_n, wr_n,
    output logic [7:0]  dout,
    output logic [15:0] snd_left, snd_right,
    output logic        snd_sample, irq_n, ct1, ct2
);
    /* verilator lint_off PINCONNECTEMPTY */
    rmYM2151 #(.MODEL("YM2151"), .HAS_SSG(1'b0), .HAS_SS(1'b1)) u_dut(
        .clk(clk), .rst(rst), .cen(cen), .din(din), .addr({1'b0, a0}), .cs_n(cs_n), .wr_n(wr_n), .dout(dout), .irq_n(irq_n),
        .ct1(ct1), .ct2(ct2),
        .ioa_in(8'h00), .iob_in(8'h00), .ioa_out(), .iob_out(), .ioa_oe(), .iob_oe(),
        .psg_a(), .psg_b(), .psg_c(), .psg_lvl_a(), .psg_lvl_b(), .psg_lvl_c(), .psg_snd(), .fm_snd(), .snd(),
        .snd_left(snd_left), .snd_right(snd_right), .snd_sample(snd_sample),
        .adpcma_addr(), .adpcma_bank(), .adpcma_roe_n(), .adpcma_data(8'h00), .rhy_start('0), .rhy_end('0),
        .adpcmb_addr(), .adpcmb_roe_n(), .adpcmb_data(8'h00),
        .ss_addr('0), .ss_wdata('0), .ss_we(1'b0), .ss_rdata(), .ch_vol('0));
    /* verilator lint_on PINCONNECTEMPTY */
endmodule
