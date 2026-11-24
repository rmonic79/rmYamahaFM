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

// rmtest_2608 - MEASUREMENT project of the YM2608 model (MODEL = "YM2608": six stereo FM channels, SSG with I/O ports
// and prescaler, rhythm section = the ADPCM-A block with the rhythm ROM and the table of the six instruments as inputs,
// ADPCM-B of part 1 with the memories outside), with every port registered at the pins, save state included, so that
// the fitter reports the numbers of the chip alone (ALM, M10K that must be 0, DSP <= 5, slack >= 0 at 96 MHz).
module rmtest_2608(
    input  logic        clk,
    input  logic        rst,
    input  logic        cen,
    input  logic [7:0]  din,
    input  logic [1:0]  addr,
    input  logic        cs_n,
    input  logic        wr_n,
    input  logic [7:0]  ioa_in,
    input  logic [7:0]  iob_in,
    input  logic [7:0]  adpcma_data,
    input  logic [7:0]  adpcmb_data,
    input  logic [143:0] rhy_start,
    input  logic [143:0] rhy_end,
    input  logic [9:0]  ss_addr,
    input  logic [31:0] ss_wdata,
    input  logic        ss_we,
    output logic [7:0]  dout,
    output logic        irq_n,
    output logic [7:0]  ioa_out, iob_out,
    output logic        ioa_oe, iob_oe,
    output logic [9:0]  psg_a, psg_b, psg_c,
    output logic [4:0]  psg_lvl_a, psg_lvl_b, psg_lvl_c,
    output logic [11:0] psg_snd,
    output logic [15:0] fm_snd, snd, snd_left, snd_right,
    output logic        snd_sample,
    output logic [19:0] adpcma_addr,
    output logic [3:0]  adpcma_bank,
    output logic        adpcma_roe_n,
    output logic [23:0] adpcmb_addr,
    output logic        adpcmb_roe_n,
    output logic [31:0] ss_rdata
);
    // every input registered once at the pins, every output registered once on the way out
    logic        rst_q, cen_q, cs_q, wr_q, sswe_q;
    logic [1:0]  addr_q;
    logic [7:0]  din_q, ia_q, ib_q, da_q, db_q;
    logic [9:0]  ssa_q;
    logic [31:0] ssw_q;
    logic [143:0] rs_q, re_q;
    always_ff @(posedge clk) begin
        rst_q <= rst; cen_q <= cen; addr_q <= addr; cs_q <= cs_n; wr_q <= wr_n; sswe_q <= ss_we;
        din_q <= din; ia_q <= ioa_in; ib_q <= iob_in; da_q <= adpcma_data; db_q <= adpcmb_data; ssa_q <= ss_addr; ssw_q <= ss_wdata;
        rs_q <= rhy_start; re_q <= rhy_end;
    end
    logic [7:0]  dout_w, ioa_w, iob_w;
    logic [9:0]  pa_w, pb_w, pc_w;
    logic [4:0]  pla_w, plb_w, plc_w;
    logic        irq_w, oea_w, oeb_w, smp_w, roea_w, roeb_w;
    logic [11:0] psnd_w;
    logic [15:0] fm_w, snd_w, l_w, r_w;
    logic [19:0] aa_w; logic [3:0] ab_w; logic [23:0] ba_w;
    logic [31:0] ssr_w;
    rmYM2203 #(.MODEL("YM2608"), .HAS_SSG(1)) u_chip(
        .rhy_start(rs_q), .rhy_end(re_q),
        .clk(clk), .rst(rst_q), .cen(cen_q), .din(din_q), .addr(addr_q), .cs_n(cs_q), .wr_n(wr_q),
        .dout(dout_w), .irq_n(irq_w), .ioa_in(ia_q), .iob_in(ib_q), .ioa_out(ioa_w), .iob_out(iob_w), .ioa_oe(oea_w), .iob_oe(oeb_w),
        .psg_a(pa_w), .psg_b(pb_w), .psg_c(pc_w), .psg_lvl_a(pla_w), .psg_lvl_b(plb_w), .psg_lvl_c(plc_w), .psg_snd(psnd_w), .fm_snd(fm_w), .snd(snd_w), .snd_left(l_w), .snd_right(r_w), .snd_sample(smp_w),
        .adpcma_addr(aa_w), .adpcma_bank(ab_w), .adpcma_roe_n(roea_w), .adpcma_data(da_q),
        .adpcmb_addr(ba_w), .adpcmb_roe_n(roeb_w), .adpcmb_data(db_q),
        .ss_addr(ssa_q), .ss_wdata(ssw_q), .ss_we(sswe_q), .ss_rdata(ssr_w));
    always_ff @(posedge clk) begin
        dout <= dout_w; irq_n <= irq_w; ioa_out <= ioa_w; iob_out <= iob_w; ioa_oe <= oea_w; iob_oe <= oeb_w;
        psg_a <= pa_w; psg_b <= pb_w; psg_c <= pc_w; psg_lvl_a <= pla_w; psg_lvl_b <= plb_w; psg_lvl_c <= plc_w; psg_snd <= psnd_w; fm_snd <= fm_w; snd <= snd_w; snd_left <= l_w; snd_right <= r_w; snd_sample <= smp_w;
        adpcma_addr <= aa_w; adpcma_bank <= ab_w; adpcma_roe_n <= roea_w; adpcmb_addr <= ba_w; adpcmb_roe_n <= roeb_w;
        ss_rdata <= ssr_w;
    end
endmodule
