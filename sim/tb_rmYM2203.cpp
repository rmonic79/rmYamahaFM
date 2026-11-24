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

// tb_rmYM2203 - self-contained bench of rmYM2203: one source, built once per model (-DMODEL=2203|2612|2610|2608 and
// -GMODEL on the RTL, see the Makefile). No external core: every expected value comes from the manufacturer's manuals
// or from the behaviour documented in docs/02-behaviour.md, docs/03-family.md, docs/04-adpcm.md and
// docs/05-opna-2608.md, and each check names its source. The chip runs with one clock and a clock enable every 24
// clocks (the 96 MHz / 4 MHz ratio of the arcade cores it is used in); a bus cycle holds cs_n/wr_n/addr/din for one
// cen period around exactly one enable, and after every data write the bench polls the status until busy is 0.
#include "Vrm.h"
#include "verilated.h"
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

#ifndef MODEL
#error "build with -DMODEL=2203, 2612, 2610 or 2608 (see the Makefile)"
#endif
static const int   NCH       = (MODEL == 2203) ? 3 : 6;
static const int   NSLOT     = 4 * NCH;
static const bool  SIX       = (MODEL != 2203);
static const bool  HAS_SSG   = (MODEL != 2612);
static const bool  HAS_ADPCM = (MODEL == 2610 || MODEL == 2608);
static const bool  HAS_PRESC = (MODEL == 2203 || MODEL == 2608);
static const int   CPS       = (MODEL == 2203) ? 72 : 144;      // cen per sample with the prescaler at /6
static const char* NAME      = (MODEL == 2203) ? "YM2203" : (MODEL == 2612) ? "YM2612" : (MODEL == 2610) ? "YM2610" : "YM2608";

double sc_time_stamp() { return 0; }

static int npass = 0, nfail = 0;
static void chk(const char* id, bool ok, const char* fmt, ...) {
    char buf[1024]; va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    printf("%-4s %s : %s\n", id, ok ? "PASS" : "FAIL", buf); fflush(stdout);
    if (ok) npass++; else nfail++;
}

// ---------------------------------------------------------------------------------------------------------------------
// expected values from the documented laws
// ---------------------------------------------------------------------------------------------------------------------
// detune table (docs/02-behaviour.md, section 6): increment delta for DT 1..3 per key code
static int dt_delta(int kc, int d) {
    static const int t[32][3] = {{0,1,2},{0,1,2},{0,1,2},{0,1,2},{1,2,2},{1,2,3},{1,2,3},{1,2,3},{1,2,4},{1,3,4},{1,3,4},{1,3,5},
                                 {2,4,5},{2,4,6},{2,4,6},{2,5,7},{2,5,8},{3,6,8},{3,6,9},{3,7,10},{4,8,11},{4,8,12},{4,9,13},{5,10,14},
                                 {5,11,16},{6,12,17},{6,13,19},{7,14,20},{8,16,22},{8,16,22},{8,16,22},{8,16,22}};
    return t[kc & 31][d - 1];
}
static int keycode(int blk, int fnum) {
    int f11 = (fnum >> 10) & 1, f10 = (fnum >> 9) & 1, f9 = (fnum >> 8) & 1, f8 = (fnum >> 7) & 1;
    int n3 = f11 ? (f10 | f9 | f8) : (f10 & f9 & f8);
    return (blk << 2) | (f11 << 1) | n3;
}
// period in samples of one operator: 20-bit phase, increment per sample = ((fnum << block) >> 1 +- detune) x MUL
static double exp_period(int fnum, int blk, int mul, int dt) {
    long inc = ((long)fnum << blk) >> 1;
    if (dt >= 1 && dt <= 3) inc += dt_delta(keycode(blk, fnum), dt);
    if (dt >= 5 && dt <= 7) inc -= dt_delta(keycode(blk, fnum), dt - 4);
    inc = (mul == 0) ? inc / 2 : inc * mul;
    return 1048576.0 / (double)inc;
}
// the peak (absolute value) of one carrier whose 14-bit operator value is +-v, at the FM output of the model (docs/03 section 2,
// docs/04 section 5). The arithmetic shifts floor towards -inf, so the negative half-wave is the larger one: on the 2612 the
// 9-bit term of -8168 is -256 (of +8168 it is 255) and the DAC law 16 x floor(5 S / 4) gives 5120; on the 2610/2608 (>>> 1)
// -1021 gives -511.
static int fm_scale(int v) {
    if (MODEL == 2203) return v;
    if (MODEL == 2612) { int t = (v + 31) / 32; return 16 * ((5 * t + 3) / 4); }
    return (v + 1) / 2;
}
// n carriers at full level (8168 each) in phase, peak of the negative half-wave: limiter on the 2203 (docs/02 section 8),
// 9-bit terms on the 2612, >>> 1 on the 2610/2608
static int fm_sum(int n) {
    if (MODEL == 2203) { int x = n * 8168; return x <= 28000 ? x : 28000 + ((x - 28000) >> 4); }
    if (MODEL == 2612) { int s = n * 256; return 16 * ((5 * s + 3) / 4); }
    return n * 4084;
}

// ---------------------------------------------------------------------------------------------------------------------
// the chip on the bench
// ---------------------------------------------------------------------------------------------------------------------
struct Chip {
    Vrm* m;
    static const int CEN_DIV = 24;
    int cen_cnt = 0; bool stopped = false;
    uint64_t cycle = 0, cens = 0, samples = 0, rise_cens = 0; int smp_prev = 0;
    std::vector<uint8_t> romA, romB;
    std::vector<int> rf, rl, rr; std::vector<unsigned> rp; bool rec_on = false;   // per sample: FM value, left, right, SSG sum
    std::vector<std::pair<uint64_t, uint32_t>> fa, fb; bool fetch_log = false; int roea_prev = 1, roeb_prev = 1;
    Chip* mirror = nullptr; uint64_t mism = 0;        // a second instance driven with the same inputs and compared on every clock
    std::string first_mism;                            // where the first difference was seen
    std::function<void()> on_clock;
    Chip() : m(new Vrm) { if (HAS_ADPCM) { romA.assign(1u << 24, 0); romB.assign(1u << 24, 0); } idle(); }
    ~Chip() { delete m; }
    void idle() {
        m->clk = 0; m->rst = 0; m->cen = 0; m->din = 0; m->addr = 0; m->cs_n = 1; m->wr_n = 1; m->ioa_in = 0; m->iob_in = 0;
        m->adpcma_data = 0; m->adpcmb_data = 0; m->ss_addr = 0; m->ss_wdata = 0; m->ss_we = 0;
        for (int i = 0; i < 5; i++) { m->rhy_start[i] = 0; m->rhy_end[i] = 0; }
    }
    // ADPCM memories as zero-latency ROMs: the data follows the address in the same cycle
    void feed() {
        if (!HAS_ADPCM) return;
        uint32_t a = ((uint32_t)m->adpcma_bank << 20) | (m->adpcma_addr & 0xFFFFF);
        m->adpcma_data = romA[a & 0xFFFFFF]; m->adpcmb_data = romB[m->adpcmb_addr & 0xFFFFFF];
    }
    void half(int clk) { m->clk = clk; m->eval(); feed(); m->eval(); }
    int fmv() const { return (MODEL == 2203) ? (int16_t)m->fm_snd : (int16_t)m->snd_left; }
    static bool same(const Vrm* a, const Vrm* b) {
        return a->fm_snd == b->fm_snd && a->snd == b->snd && a->snd_left == b->snd_left && a->snd_right == b->snd_right &&
               a->snd_sample == b->snd_sample && a->irq_n == b->irq_n && a->dout == b->dout && a->ioa_out == b->ioa_out &&
               a->iob_out == b->iob_out && a->ioa_oe == b->ioa_oe && a->iob_oe == b->iob_oe && a->psg_snd == b->psg_snd &&
               a->psg_lvl_a == b->psg_lvl_a && a->psg_lvl_b == b->psg_lvl_b && a->psg_lvl_c == b->psg_lvl_c &&
               a->adpcma_addr == b->adpcma_addr && a->adpcma_bank == b->adpcma_bank && a->adpcma_roe_n == b->adpcma_roe_n &&
               a->adpcmb_addr == b->adpcmb_addr && a->adpcmb_roe_n == b->adpcmb_roe_n;
    }
    void step() {
        if (mirror) {
            Vrm* s = mirror->m;
            s->din = m->din; s->addr = m->addr; s->cs_n = m->cs_n; s->wr_n = m->wr_n; s->rst = m->rst; s->ioa_in = m->ioa_in; s->iob_in = m->iob_in;
            for (int i = 0; i < 5; i++) { s->rhy_start[i] = m->rhy_start[i]; s->rhy_end[i] = m->rhy_end[i]; }
            s->ss_addr = 0; s->ss_we = 0; s->ss_wdata = 0;
        }
        half(0); if (mirror) mirror->half(0);
        m->cen = (!stopped && cen_cnt == 0) ? 1 : 0;
        if (mirror) mirror->m->cen = m->cen;
        half(1);
        if (mirror) {
            mirror->half(1);
            if (!same(m, mirror->m)) {
                if (mism == 0) {
                    char t[400]; Vrm* a = m; Vrm* b = mirror->m;
                    snprintf(t, sizeof t, "cen %llu sample %llu:%s%s%s%s%s%s%s%s%s", (unsigned long long)cens, (unsigned long long)samples,
                             a->fm_snd != b->fm_snd ? " fm_snd" : "", a->snd_left != b->snd_left || a->snd_right != b->snd_right ? " L/R" : "",
                             a->snd_sample != b->snd_sample ? " snd_sample" : "", a->irq_n != b->irq_n ? " irq_n" : "", a->dout != b->dout ? " dout" : "",
                             a->psg_snd != b->psg_snd || a->psg_lvl_a != b->psg_lvl_a || a->psg_lvl_b != b->psg_lvl_b || a->psg_lvl_c != b->psg_lvl_c ? " psg" : "",
                             a->ioa_out != b->ioa_out || a->iob_out != b->iob_out || a->ioa_oe != b->ioa_oe || a->iob_oe != b->iob_oe ? " ports" : "",
                             a->adpcma_addr != b->adpcma_addr || a->adpcma_bank != b->adpcma_bank || a->adpcma_roe_n != b->adpcma_roe_n ? " adpcma" : "",
                             a->adpcmb_addr != b->adpcmb_addr || a->adpcmb_roe_n != b->adpcmb_roe_n ? " adpcmb" : "");
                    first_mism = t;
                }
                mism++;
            }
        }
        if (on_clock) on_clock();
        if (m->cen) cens++;
        if (m->snd_sample && !smp_prev) {
            rise_cens = cens; samples++;
            if (rec_on) { rf.push_back(fmv()); rl.push_back((int16_t)m->snd_left); rr.push_back((int16_t)m->snd_right); rp.push_back(m->psg_snd); }
        }
        smp_prev = m->snd_sample;
        if (fetch_log) {
            if (!m->adpcma_roe_n && roea_prev) fa.push_back({cens, ((uint32_t)m->adpcma_bank << 20) | (uint32_t)m->adpcma_addr});
            if (!m->adpcmb_roe_n && roeb_prev) fb.push_back({cens, (uint32_t)m->adpcmb_addr});
        }
        roea_prev = m->adpcma_roe_n; roeb_prev = m->adpcmb_roe_n;
        if (!stopped) cen_cnt = (cen_cnt + 1 >= CEN_DIV) ? 0 : cen_cnt + 1;
        cycle++;
    }
    void align() { while (cen_cnt != 1) step(); }
    // one bus cycle: a = 0 address / 1 data (part 0), 2 address / 3 data (part 1, A1 = 1); a read returns dout at the enable
    int bus(int a, int d, bool write) {
        align();
        m->addr = a; m->din = d; m->cs_n = 0; m->wr_n = write ? 0 : 1;
        int r = 0;
        for (int i = 0; i < CEN_DIV; i++) { step(); if (m->cen) r = m->dout; }
        m->cs_n = 1; m->wr_n = 1;
        return r;
    }
    void wr(int reg, int val, int part = 0) {
        bus(part ? 2 : 0, reg, true); bus(part ? 3 : 1, val, true);
        for (int i = 0; i < 400; i++) if (!(bus(0, 0, false) & 0x80)) break;
    }
    int status(int part = 0) { return bus(part ? 2 : 0, 0, false); }
    int rd(int reg, int part = 0) { bus(part ? 2 : 0, reg, true); return bus(part ? 3 : 1, 0, false); }
    void wait_cens(uint64_t n) { uint64_t t = cens + n; while (cens < t) step(); }
    void wait_samples(uint64_t n) { uint64_t t = samples + n; while (samples < t) step(); }
    void reset(int ncen) { m->rst = 1; wait_cens(ncen); m->rst = 0; }
    void start() { idle(); reset(MODEL == 2203 ? 100 : 600); }
    // data write whose enable falls at cen `phase` of the sample (0 = the rising edge of snd_sample); address written first
    void wr_at_phase(int reg, int val, int phase, int part = 0) {
        bus(part ? 2 : 0, reg, true);
        uint64_t s = samples; while (samples == s) step();
        while (!(cens == rise_cens + (uint64_t)phase - 1 && cen_cnt == 1)) step();
        bus(part ? 3 : 1, val, true);
    }
    void rec_start() { rf.clear(); rl.clear(); rr.clear(); rp.clear(); rec_on = true; }
    void rec_stop() { rec_on = false; }
    // ---- FM helpers: operator o = 0 S1, 1 S2, 2 S3, 3 S4 (register offsets +0, +8, +4, +12: manual table 2-2)
    void op(int ch, int o, int dt, int mul, int tl, int ks, int ar, int dr, int sr, int sl, int rr_, int ssg, int am = 0) {
        static const int ofs[4] = {0, 8, 4, 12}; int part = ch / 3, a = ofs[o] + (ch % 3);
        wr(0x30 + a, (dt << 4) | mul, part); wr(0x40 + a, tl, part); wr(0x50 + a, (ks << 6) | ar, part);
        wr(0x60 + a, (am << 7) | dr, part); wr(0x70 + a, sr, part); wr(0x80 + a, (sl << 4) | rr_, part); wr(0x90 + a, ssg, part);
    }
    void freq(int ch, int fnum, int blk) { int part = ch / 3, c = ch % 3; wr(0xA4 + c, (blk << 3) | (fnum >> 8), part); wr(0xA0 + c, fnum & 0xFF, part); }
    void alg(int ch, int fb, int a) { wr(0xB0 + (ch % 3), (fb << 3) | a, ch / 3); }
    void pan(int ch, int v) { wr(0xB4 + (ch % 3), v, ch / 3); }
    static int konbyte(int ch, int slots) { return (slots << 4) | ((ch >= 3) ? (4 | (ch - 3)) : ch); }
    void keyon(int ch, int slots = 0xF) { wr(0x28, konbyte(ch, slots)); }
    void keyoff(int ch) { wr(0x28, konbyte(ch, 0)); }
    // one audible operator (S4) in algorithm 7, the other three at TL 127 (silent)
    void carrier(int ch, int fnum, int blk, int tl4 = 0, int ar = 31, int dr = 0, int sl = 0, int rr_ = 15, int mul = 1, int dt = 0, int ssg = 0, int am = 0) {
        for (int o = 0; o < 4; o++) op(ch, o, (o == 3) ? dt : 0, (o == 3) ? mul : 1, (o == 3) ? tl4 : 127, 0, ar, dr, 0, sl, rr_, (o == 3) ? ssg : 0, (o == 3) ? am : 0);
        alg(ch, 0, 7); freq(ch, fnum, blk); if (SIX) pan(ch, 0xC0);
    }
    // ---- ADPCM helpers
    void set_rhy(int v, uint32_t start, uint32_t end) {   // 2608: instrument v at bits [24 v +: 24] of rhy_start / rhy_end
        for (int b = 0; b < 24; b++) {
            int bit = 24 * v + b; uint32_t mk = 1u << (bit & 31);
            if ((start >> b) & 1) m->rhy_start[bit >> 5] |= mk; else m->rhy_start[bit >> 5] &= ~mk;
            if ((end >> b) & 1) m->rhy_end[bit >> 5] |= mk; else m->rhy_end[bit >> 5] &= ~mk;
        }
    }
    // ---- save state: the chip stopped (cen at 0), one read within 12 clocks, writes 12 clocks apart
    uint32_t ss_read(uint32_t a) { m->ss_addr = a; for (int i = 0; i < 12; i++) step(); return m->ss_rdata; }
    void ss_write(uint32_t a, uint32_t d) { m->ss_addr = a; m->ss_wdata = d; m->ss_we = 1; step(); m->ss_we = 0; for (int i = 0; i < 12; i++) step(); }
};

// zero-crossing period (samples) with linear interpolation; ncyc = cycles counted
static double period(const std::vector<int>& x, size_t from, size_t to, int& ncyc) {
    std::vector<double> z;
    for (size_t i = from + 1; i < to && i < x.size(); i++)
        if (x[i - 1] < 0 && x[i] >= 0) z.push_back((double)(i - 1) + (double)(-x[i - 1]) / (double)(x[i] - x[i - 1]));
    if (z.size() < 3) { ncyc = 0; return -1; }
    ncyc = (int)z.size() - 1; return (z.back() - z.front()) / ncyc;
}
// spread of the consecutive cycle lengths in a window
static double jitter(const std::vector<int>& x, size_t from, size_t to) {
    std::vector<double> z;
    for (size_t i = from + 1; i < to && i < x.size(); i++)
        if (x[i - 1] < 0 && x[i] >= 0) z.push_back((double)(i - 1) + (double)(-x[i - 1]) / (double)(x[i] - x[i - 1]));
    if (z.size() < 4) return -1;
    double mn = 1e9, mx = -1e9;
    for (size_t i = 1; i < z.size(); i++) { double p = z[i] - z[i - 1]; mn = std::min(mn, p); mx = std::max(mx, p); }
    return mx - mn;
}
static int peak(const std::vector<int>& x, size_t from, size_t to) { int p = 0; for (size_t i = from; i < to && i < x.size(); i++) p = std::max(p, std::abs(x[i])); return p; }
static int vmax(const std::vector<int>& x, size_t from, size_t to) { int p = INT32_MIN; for (size_t i = from; i < to && i < x.size(); i++) p = std::max(p, x[i]); return p; }
static int vmin(const std::vector<int>& x, size_t from, size_t to) { int p = INT32_MAX; for (size_t i = from; i < to && i < x.size(); i++) p = std::min(p, x[i]); return p; }

static int timer_period(Chip& c, int bit, int clr);   // defined with the timer tests, used by the busy test too

// ---------------------------------------------------------------------------------------------------------------------
// A. clock, prescaler, busy, status, ports (docs/02 sections 1, 3; manual: register map, prescaler table 2-1)
// ---------------------------------------------------------------------------------------------------------------------
static int sample_period(Chip& c) {   // cen between two rising edges of snd_sample, the third interval after the call
    int p = 0;
    for (int k = 0; k < 3; k++) { uint64_t s = c.samples; while (c.samples == s) c.step(); uint64_t c0 = c.rise_cens; s = c.samples; while (c.samples == s) c.step(); p = (int)(c.rise_cens - c0); }
    return p;
}
static void test_clock(Chip& c) {
    c.start();
    int p = sample_period(c);
    chk("A1", p == CPS, "sample period after reset %d cen (expected %d = %d slots x 6 cen, prescaler /6)", p, CPS, NSLOT);
    if (HAS_PRESC) {
        c.bus(0, 0x2E, true); int p3 = sample_period(c);
        chk("A2", p3 == CPS / 2, "address $2E written: FM /3, sample period %d cen (expected %d)", p3, CPS / 2);
        c.bus(0, 0x2F, true); int p2 = sample_period(c);
        chk("A3", p2 == CPS / 3, "address $2F written: FM /2, sample period %d cen (expected %d)", p2, CPS / 3);
        c.bus(0, 0x2D, true); int p6 = sample_period(c);
        chk("A4", p6 == CPS, "address $2D written after $2F: back to /6, %d cen (expected %d)", p6, CPS);
        c.bus(0, 0x2E, true); c.bus(0, 0x2D, true); int pq = sample_period(c);
        chk("A5", pq == CPS / 2, "$2D after $2E stays at /3: %d cen (expected %d; measured behaviour, docs/02 section 1: /6 needs $2F then $2D)", pq, CPS / 2);
        c.bus(0, 0x2F, true); c.bus(0, 0x2D, true);
    } else {
        c.bus(0, 0x2F, true); int px = sample_period(c); c.bus(0, 0x2D, true); int pr = sample_period(c);
        chk("A2", px == CPS / 3 && pr == CPS, "prescaler addresses on the %s, which has no prescaler pins: not documented by its manual, honoured like the YM2203 [NO MANUFACTURER SOURCE]: %d cen after $2F (expected %d = /2), %d after $2D (expected %d = /6)", NAME, px, CPS / 3, pr, CPS);
    }
    // the pulse lasts one tick (6 cen at /6), measured from a fresh reset
    c.start();
    uint64_t s = c.samples; while (c.samples == s) c.step(); uint64_t c0 = c.cens; while (c.m->snd_sample) c.step(); int w = (int)(c.cens - c0);
    chk("A6", w == 6, "snd_sample high for %d cen (expected 6, one tick)", w);
}
static void test_busy(Chip& c) {
    c.start();
    // address write: never busy
    c.bus(0, 0x24, true);
    c.align(); c.m->addr = 0; c.m->cs_n = 0; c.m->wr_n = 1;
    int busy_addr = 0; for (int i = 0; i < 3 * Chip::CEN_DIV; i++) { c.step(); if (c.m->cen && (c.m->dout & 0x80)) busy_addr++; }
    chk("A7", busy_addr == 0, "busy after an address write: %d enables with bit 7 set (expected 0)", busy_addr);
    // data write: busy from its enable for 32 ticks (docs/02 section 3: 192 cen at /6 for a write in the first cen of a tick, 189 at phase 3)
    c.align(); c.m->addr = 1; c.m->din = 0x00; c.m->wr_n = 0;
    do c.step(); while (!c.m->cen);
    uint64_t w0 = c.cens; c.m->wr_n = 1; c.m->addr = 0;
    int dur = -1;
    for (int i = 0; i < 300 * Chip::CEN_DIV; i++) { c.step(); if (c.m->cen && !(c.m->dout & 0x80)) { dur = (int)(c.cens - w0); break; } }
    c.m->cs_n = 1;
    chk("A8", dur >= 186 && dur <= 194, "busy after a data write: %d cen (expected 32 ticks: 187..192 at /6 depending on the phase of the write)", dur);
    // writes during busy are accepted (docs/02 section 3): two writes without a wait, the second one counts
    c.start();
    c.bus(0, 0x24, true); c.bus(1, 0x80, true); c.bus(1, 0xC0, true);   // NA high byte = 0xC0 wins -> NA = 768, period 256 samples
    c.bus(0, 0x27, true); c.bus(1, 0x05, true);
    int pa = timer_period(c, 1, 0x15);
    chk("A9", pa == 256, "write during busy accepted: timer A period %d samples with the second of two back-to-back writes (expected 256 = 1024 - 768)", pa);
}
static void test_status_ports(Chip& c) {
    c.start();
    // idle dout is zero
    c.wait_cens(5);
    chk("A10", c.m->dout == 0 && c.status() == 0 && c.m->irq_n == 1, "after reset: dout idle %02X, status %02X, irq_n %d (expected 00, 00, 1)", c.m->dout, c.status(), c.m->irq_n);
    if (HAS_SSG) {
        c.wr(0x00, 0x55); c.wr(0x01, 0xFF);
        int r0 = c.rd(0x00), r1 = c.rd(0x01), r0b = c.rd(0xA0);
        chk("A11", r0 == 0x55 && r1 == 0x0F && r0b == 0x55, "SSG register read-back: R0 %02X (wrote 55), R1 %02X (4 bits of coarse period, wrote FF), address $A0 reads register 0: %02X (docs/02 section 3)", r0, r1, r0b);
    }
    if (HAS_PRESC) {   // I/O ports exist on the YM2203 and the YM2608 (manual: $07 direction bits, $0E/$0F data)
        c.m->ioa_in = 0x3C; c.m->iob_in = 0xC3;
        c.wr(0x07, 0x00);
        int ia_in = c.rd(0x0E), ib_in = c.rd(0x0F);
        c.wr(0x07, 0xC0); c.wr(0x0E, 0xA5); c.wr(0x0F, 0x5A);
        c.wait_cens(2);
        int oea = c.m->ioa_oe, oeb = c.m->iob_oe, oa = c.m->ioa_out, ob = c.m->iob_out;
        int ia_out = c.rd(0x0E), ib_out = c.rd(0x0F);
        chk("A12", ia_in == 0x3C && ib_in == 0xC3 && oea == 1 && oeb == 1 && oa == 0xA5 && ob == 0x5A && ia_out == 0xA5 && ib_out == 0x5A,
            "I/O ports: input mode reads the pins (%02X %02X), output mode drives %02X/%02X with oe %d/%d and reads back the registers (%02X %02X)",
            ia_in, ib_in, oa, ob, oea, oeb, ia_out, ib_out);
        c.wr(0x07, 0x00); c.wait_cens(2);
        chk("A13", c.m->ioa_oe == 0 && c.m->ioa_out == 0xA5, "back to input: oe %d, the output register still holds %02X (measured: the register drives the pin with oe low too)", c.m->ioa_oe, c.m->ioa_out);
    }
}
// ---------------------------------------------------------------------------------------------------------------------
// B. timers and interrupt (manual: $24-$27, tA = 72 (1024 - NA) / fM, tB = 1152 (256 - NB) / fM; docs/02 section 4)
// ---------------------------------------------------------------------------------------------------------------------
// samples between two flag events (the status read once per sample, just after the strobe), the flag cleared with $27 = `clr`
static int timer_period(Chip& c, int bit, int clr) {
    uint64_t t1 = 0, t2 = 0; bool got1 = false;
    for (int i = 0; i < 4000 && !t2; i++) {
        c.wait_samples(1); int st = c.status();
        if (st & bit) { if (!got1) { got1 = true; t1 = c.samples; c.wr(0x27, clr); } else if (c.samples > t1 + 2) t2 = c.samples; }
    }
    return (got1 && t2) ? (int)(t2 - t1) : -1;
}
static void test_timers(Chip& c) {
    c.start();
    c.wr(0x24, 1000 >> 2); c.wr(0x25, 1000 & 3); c.wr(0x27, 0x05);
    int pa = timer_period(c, 1, 0x15);
    chk("B1", pa == 24, "timer A, NA = 1000: flag period %d samples (expected 1024 - NA = 24: one step per sample)", pa);
    c.wr(0x24, 960 >> 2); c.wr(0x25, 960 & 3); c.wr(0x27, 0x15);
    int pa2 = timer_period(c, 1, 0x15);
    chk("B2", pa2 == 64, "timer A, NA = 960: flag period %d samples (expected 64)", pa2);
    c.wr(0x27, 0x30);
    c.wr(0x26, 250); c.wr(0x27, 0x0A);
    int pb = timer_period(c, 2, 0x2A);
    chk("B3", pb == 96, "timer B, NB = 250: flag period %d samples (expected 16 x (256 - NB) = 96: one step every 16 samples)", pb);
    // IRQ: low with the flag set and the enable on, high after the flag reset
    c.wr(0x27, 0x30); c.wr(0x24, 1023 >> 2); c.wr(0x25, 1023 & 3); c.wr(0x27, 0x05);
    int st = 0; for (int i = 0; i < 20 && !(st & 1); i++) { c.wait_samples(1); st = c.status(); }
    int irq_low = c.m->irq_n;
    c.wr(0x27, 0x10); c.wait_samples(1);
    int irq_after = c.m->irq_n, st_after = c.status();
    chk("B4", (st & 1) == 1 && irq_low == 0 && irq_after == 1 && (st_after & 1) == 0, "IRQ: flag A %d with irq_n %d; after $27 bit 4 flag %d, irq_n %d (expected 1, 0, 0, 1)", st & 1, irq_low, st_after & 1, irq_after);
    // enable off: the measured chip sets the flag anyway and masks only the IRQ (docs/02 section 4, differs from the OPNA manual)
    c.wr(0x27, 0x30); c.wr(0x27, 0x01);
    st = 0; for (int i = 0; i < 20 && !(st & 1); i++) { c.wait_samples(1); st = c.status(); }
    chk("B5", (st & 1) == 1 && c.m->irq_n == 1, "timer A with ENABLE = 0: flag %d, irq_n %d (expected 1 and 1: flag set, interrupt masked; measured behaviour)", st & 1, c.m->irq_n);
    c.wr(0x27, 0x30);
}
// ---------------------------------------------------------------------------------------------------------------------
// C. the FM operator: pitch, level, algorithms, limiter (manual: F-Number formula, TL 0.75 dB steps, algorithms; docs/02 sections 6-8)
// ---------------------------------------------------------------------------------------------------------------------
static int fm_ch0() { return (MODEL == 2610) ? 1 : 0; }   // the first audible channel (the 2610 masks channels 0 and 3)
static void test_pitch(Chip& c) {
    struct Case { int fnum, blk, mul, dt; } cases[] = {{1024, 4, 1, 0}, {512, 4, 1, 0}, {1024, 4, 2, 0}, {1024, 4, 0, 0}, {1024, 5, 1, 0}, {1024, 4, 1, 1}, {1024, 4, 1, 5}};
    double tol = (MODEL == 2612) ? 0.15 : 0.02;   // the 9-bit DAC of the 2612 flattens the zero crossings
    double p_dt0 = 0;
    int id = 1;
    for (auto& k : cases) {
        if (MODEL == 2612 && k.dt) continue;
        c.start(); if (MODEL == 2608) c.wr(0x29, 0x80);
        c.carrier(fm_ch0(), k.fnum, k.blk, 0, 31, 0, 0, 15, k.mul, k.dt);
        c.keyon(fm_ch0());
        double ex = exp_period(k.fnum, k.blk, k.mul, k.dt);
        c.wait_samples(60); c.rec_start(); c.wait_samples((uint64_t)(20 * ex) + 10); c.rec_stop();
        int n; double p = period(c.rf, 0, c.rf.size(), n);
        char id_s[8]; snprintf(id_s, sizeof id_s, "C%d", id++);
        if (k.dt == 0) {
            chk(id_s, n >= 15 && std::fabs(p - ex) < tol, "fnum %d block %d MUL %d: period %.4f samples over %d cycles (expected %.4f = 2^20 / increment, increment = (fnum << block) >> 1 x MUL)", k.fnum, k.blk, k.mul, p, n, ex);
            if (k.fnum == 1024 && k.blk == 4 && k.mul == 1) p_dt0 = p;
        } else {
            double d = p - p_dt0, exd = ex - exp_period(k.fnum, k.blk, 1, 0);
            chk(id_s, n >= 15 && std::fabs(d - exd) < 0.012, "detune DT %d at key code %d: period %.4f, %+.4f against DT 0 (expected %+.4f: delta %d on the increment, docs/02 section 6)", k.dt, keycode(k.blk, k.fnum), p, d, exd, dt_delta(keycode(k.blk, k.fnum), k.dt & 3));
        }
        c.keyoff(fm_ch0());
    }
}
static void test_levels(Chip& c) {
    int tls[4] = {0, 8, 16, 24}; int got[4];
    for (int i = 0; i < 4; i++) {
        c.start(); if (MODEL == 2608) c.wr(0x29, 0x80);
        c.carrier(fm_ch0(), 1024, 4, tls[i]); c.keyon(fm_ch0());
        c.wait_samples(60); c.rec_start(); c.wait_samples(300); c.rec_stop();
        got[i] = peak(c.rf, 0, c.rf.size());
    }
    bool ok = true; for (int i = 0; i < 4; i++) ok &= (got[i] == fm_scale(8168 >> (tls[i] / 8)));
    chk("C8", ok, "TL 0/8/16/24: peaks %d %d %d %d (expected %d %d %d %d: 8 steps of 0.75 dB halve the amplitude; operator maximum 8168 through the output law of the %s, negative half-wave)",
        got[0], got[1], got[2], got[3], fm_scale(8168), fm_scale(4084), fm_scale(2042), fm_scale(1021), NAME);
}
static void keyon_in_phase(Chip& c, int ch) {   // the four slots start in the same round: on the 2203 the write must fall after the S4 cut-off
    if (MODEL == 2203) c.wr_at_phase(0x28, Chip::konbyte(ch, 0xF), 62); else c.keyon(ch);
}
static void test_algorithms(Chip& c) {
    int ch = fm_ch0();
    auto run = [&](int a, int tl1, int tl2, int tl3, int tl4) {
        c.start(); if (MODEL == 2608) c.wr(0x29, 0x80);
        int tl[4] = {tl1, tl2, tl3, tl4};
        for (int o = 0; o < 4; o++) c.op(ch, o, 0, 1, tl[o], 0, 31, 0, 0, 0, 15, 0);
        c.alg(ch, 0, a); c.freq(ch, 1024, 4); if (SIX) c.pan(ch, 0xC0);
        keyon_in_phase(c, ch);
        c.wait_samples(60); c.rec_start(); c.wait_samples(300); c.rec_stop();
        return peak(c.rf, 0, c.rf.size());
    };
    int p0 = run(0, 0, 0, 0, 127);
    chk("C9", p0 == 0, "algorithm 0 with S4 at TL 127: peak %d (expected 0: S4 is the only carrier, S1-S3 only modulate)", p0);
    int p7a = run(7, 0, 0, 0, 127);
    chk("C10", p7a == fm_sum(3), "algorithm 7, S1-S3 at TL 0 and S4 at 127: peak %d (expected %d: three carriers in phase)", p7a, fm_sum(3));
    int p4 = run(4, 127, 0, 127, 0);
    chk("C11", p4 == fm_sum(2), "algorithm 4 (S1->S2, S3->S4) with the modulators silent: peak %d (expected %d: two carriers)", p4, fm_sum(2));
    int p7 = run(7, 0, 0, 0, 0);
    chk("C12", p7 == fm_sum(4), "algorithm 7, four carriers at TL 0: peak %d (expected %d%s)", p7, fm_sum(4),
        (MODEL == 2203) ? ": 4 x 8168 = 32672 through the limiter 28000 + (x - 28000) >> 4, docs/02 section 8" : "");
}
// ---------------------------------------------------------------------------------------------------------------------
// D. the envelope (manual: SL weights 24/12/6/3 dB, rates; docs/02 sections 5 and 10)
// ---------------------------------------------------------------------------------------------------------------------
static void test_envelope(Chip& c) {
    int ch = fm_ch0();
    // key-on latency (docs/02 section 5: the note sounds 4 pulses after the write, 5 after the cut-off)
    c.start(); if (MODEL == 2608) c.wr(0x29, 0x80);
    c.carrier(ch, 1024, 4);
    c.rec_start(); uint64_t s0 = c.samples; c.keyon(ch); c.wait_samples(12); c.rec_stop();
    int first = -1; for (size_t i = 0; i < c.rf.size(); i++) if (c.rf[i] != 0) { first = (int)i; break; }
    (void)s0;
    chk("D1", first >= 3 && first <= 7, "key-on: first non-zero sample %d pulses after the write (expected 4 to 6 on the YM2203: effect at the third round after the registration plus the output latency; one less with 24 slots)", first);
    // SL: AR 31, DR 20, SL 8 (24 dB), SR 0: the level settles 32 TL steps below the peak
    c.start(); if (MODEL == 2608) c.wr(0x29, 0x80);
    c.carrier(ch, 1024, 4, 0, 31, 20, 8, 15); c.keyon(ch);
    c.rec_start(); c.wait_samples(2600); c.rec_stop();
    int pk0 = peak(c.rf, 8, 140), pks = peak(c.rf, 2300, 2560);
    int ex = fm_scale(8168 >> 4);
    bool mono = true; int prev = INT32_MAX;
    for (size_t i = 8; i + 128 <= 2560; i += 128) { int p = peak(c.rf, i, i + 128); if (p > prev) mono = false; prev = p; }
    chk("D2", pk0 >= (int)(0.9 * fm_scale(8168)) && pks <= ex && pks >= (int)(0.94 * ex) && mono,
        "decay to SL 8: attack peak %d, sustained peak %d (expected %d = 24 dB below the maximum %d, the SL weights 24/12/6/3 dB; the step may overshoot by up to 2 units), per-cycle peaks non-increasing: %s", pk0, pks, ex, fm_scale(8168), mono ? "yes" : "no");
    // release: RR 15 = rate 62, 8 units every 3 samples from the sustain level 256: mute (attenuation >= 832) after about
    // 220 samples, 1023 after about 290
    c.rec_start(); c.keyoff(ch); c.wait_samples(360); c.rec_stop();
    int tail = peak(c.rf, 300, 360), early = peak(c.rf, 100, 160);
    chk("D3", tail == 0 && early > 0 && c.rf[0] != 0, "key-off with RR 15: output %d at 100..160 samples after, %d at 300..360 (expected > 0 and 0: rate 62, 8 units every 3 samples, mute after about 220 samples)", early, tail);
    // DR 0 holds the level
    c.start(); if (MODEL == 2608) c.wr(0x29, 0x80);
    c.carrier(ch, 1024, 4, 0, 31, 0, 15, 15); c.keyon(ch);
    c.wait_samples(60); c.rec_start(); c.wait_samples(2000); c.rec_stop();
    int ph = peak(c.rf, 1800, 2000);
    chk("D4", ph == fm_scale(8168), "DR 0: peak after 2000 samples %d (expected %d: no decay)", ph, fm_scale(8168));
    // SSG-EG mode 8: the envelope repeats (decay x 4, restart at attenuation 512, about every 1000 samples at DR 20);
    // with SSG-EG off the note decays once and the per-half-period peaks never rise (docs/02 section 10)
    auto bursts = [&](int ssg) {
        c.start(); if (MODEL == 2608) c.wr(0x29, 0x80);
        c.carrier(ch, 1024, 4, 0, 31, 20, 15, 15, 1, 0, ssg); c.keyon(ch);
        c.wait_samples(40); c.rec_start(); c.wait_samples(4000); c.rec_stop();
        int n = 0, prev = -1;
        for (size_t i = 0; i + 64 <= c.rf.size(); i += 64) { int p = peak(c.rf, i, i + 64); if (prev >= 0 && p > 2 * prev && p > fm_scale(8168) / 8) n++; prev = p; }
        return n;
    };
    int b8 = bursts(0x08), b0 = bursts(0x00);
    chk("D5", b8 >= 3 && b0 == 0, "SSG-EG mode 8 (repeat) with DR 20: %d restarts of the envelope in 4000 samples (expected >= 3); SSG-EG off: %d (expected 0: the note decays once)", b8, b0);
}
// ---------------------------------------------------------------------------------------------------------------------
// E. CH3 mode (manual table 2-1C: S1 <- $A9/$AD, S3 <- $A8/$AC, S2 <- $AA/$AE, S4 <- $A2/$A6; docs/02 section 11)
// ---------------------------------------------------------------------------------------------------------------------
static void test_ch3(Chip& c) {
    double tol = (MODEL == 2612) ? 0.15 : 0.02;
    c.start(); if (MODEL == 2608) c.wr(0x29, 0x80);
    // S1 of channel 3 audible (algorithm 7, feedback 0), the others silent
    for (int o = 0; o < 4; o++) c.op(2, o, 0, 1, (o == 0) ? 0 : 127, 0, 31, 0, 0, 0, 15, 0);
    c.alg(2, 0, 7); c.freq(2, 1024, 4); if (SIX) c.pan(2, 0xC0);
    c.wr(0xAD, (4 << 3) | (512 >> 8)); c.wr(0xA9, 512 & 0xFF);   // special fnum of S1: 512, block 4
    c.keyon(2);
    c.wait_samples(60); c.rec_start(); c.wait_samples(2600); c.rec_stop();
    int n1; double p1 = period(c.rf, 0, c.rf.size(), n1);
    c.wr(0x27, 0x40);
    c.wait_samples(60); c.rec_start(); c.wait_samples(5200); c.rec_stop();
    int n2; double p2 = period(c.rf, 0, c.rf.size(), n2);
    c.wr(0x27, 0x00);
    c.wait_samples(60); c.rec_start(); c.wait_samples(2600); c.rec_stop();
    int n3; double p3 = period(c.rf, 0, c.rf.size(), n3);
    chk("E1", std::fabs(p1 - 128) < tol && std::fabs(p2 - 256) < tol && std::fabs(p3 - 128) < tol,
        "CH3 mode: S1 of channel 3 at period %.3f (channel fnum 1024), %.3f with $27 = $40 (its own fnum $A9/$AD = 512), %.3f back in normal mode (expected 128, 256, 128)", p1, p2, p3);
}
// ---------------------------------------------------------------------------------------------------------------------
// F. the SSG inside the chip (docs/02 section 12, docs/04 section 6)
// ---------------------------------------------------------------------------------------------------------------------
static int ssg_toggle(Chip& c) {   // cen between changes of psg_lvl_a (the most frequent interval)
    std::vector<int> iv; int prev = c.m->psg_lvl_a; uint64_t last = 0;
    uint64_t t = c.cens + 6000;
    while (c.cens < t) { c.step(); if (c.m->psg_lvl_a != prev) { if (last) iv.push_back((int)(c.cens - last)); last = c.cens; prev = c.m->psg_lvl_a; } }
    if (iv.size() < 4) return -1;
    std::sort(iv.begin(), iv.end()); return iv[iv.size() / 2];
}
static void test_ssg(Chip& c) {
    c.start();
    c.wr(0x00, 16); c.wr(0x01, 0); c.wr(0x08, 0x0F); c.wr(0x07, 0x3E);
    int ex6 = (MODEL == 2610) ? 32 * 16 : 16 * 16;
    int t6 = ssg_toggle(c);
    chk("F1", t6 == ex6, "SSG tone A, period 16: output toggles every %d cen (expected %d: %s)", t6, ex6,
        (MODEL == 2610) ? "the SSG inside the 2610 works in the unit U = 8, one edge every 32 TP cen" : "one SSG enable every 4 cen at /6, one edge every 16 TP cen");
    if (HAS_PRESC) {
        c.bus(0, 0x2F, true); int t2 = ssg_toggle(c);
        chk("F2", t2 == 4 * 16, "SSG with the prescaler at /2 ($2F): toggles every %d cen (expected %d: one enable every cen)", t2, 4 * 16);
        c.bus(0, 0x2D, true);
    }
    // the SSG sum in the mixed output (2203: snd = fm + psg << 3; 2610: L and R; 2608: the SSG has its own analogue pin, not L/R)
    for (int i = 0; i < 2000 && c.m->psg_snd == 0; i++) c.step();
    int ps = c.m->psg_snd, sl = (int16_t)c.m->snd_left, sn = (int16_t)c.m->snd;
    if (MODEL == 2203) chk("F3", ps != 0 && sn == (ps << 3), "SSG in the mix: psg_snd %d, snd %d (expected psg << 3 with the FM silent)", ps, sn);
    if (MODEL == 2610) chk("F3", ps != 0 && sl == (ps << 3), "SSG in L/R: psg_snd %d, snd_left %d (expected psg << 3: docs/04 section 6)", ps, sl);
    if (MODEL == 2608) chk("F3", ps != 0 && sl == 0, "SSG not in L/R on the 2608: psg_snd %d, snd_left %d (expected 0: the SSG leaves from its own pin, OPNA manual)", ps, sl);
}
// ---------------------------------------------------------------------------------------------------------------------
// G. six-channel models: pan, DAC, LFO, channel mask, SCH (docs/03 sections 2 and 2-bis, docs/04 section 5, docs/05)
// ---------------------------------------------------------------------------------------------------------------------
static void test_six(Chip& c) {
    int ch = fm_ch0();
    auto lr = [&](int panv, int& pl, int& pr, bool& eq) {
        c.start(); if (MODEL == 2608) c.wr(0x29, 0x80);
        c.carrier(ch, 1024, 4); c.pan(ch, panv); c.keyon(ch);
        c.wait_samples(60); c.rec_start(); c.wait_samples(300); c.rec_stop();
        pl = peak(c.rl, 0, c.rl.size()); pr = peak(c.rr, 0, c.rr.size());
        eq = true; for (size_t i = 0; i < c.rl.size(); i++) if (c.rl[i] != c.rr[i]) eq = false;
    };
    int l1, r1, l2, r2, l3, r3; bool e1, e2, e3;
    lr(0x80, l1, r1, e1); lr(0x40, l2, r2, e2); lr(0xC0, l3, r3, e3);
    chk("G1", l1 > 0 && r1 == 0 && l2 == 0 && r2 > 0 && l3 > 0 && e3, "pan: L only -> peaks %d/%d, R only -> %d/%d, both -> %d/%d and identical sides (%s)", l1, r1, l2, r2, l3, r3, e3 ? "yes" : "no");
    if (MODEL == 2612) {
        c.start(); c.wr(0x2B, 0x80); c.wr(0x2A, 0xC0); c.wait_samples(10);
        int a_l = (int16_t)c.m->snd_left, a_r = (int16_t)c.m->snd_right;
        c.wr(0x2A, 0x40); c.wait_samples(10);
        int b_l = (int16_t)c.m->snd_left;
        c.wr(0x2B, 0x00); c.wait_samples(10);
        int z = (int16_t)c.m->snd_left;
        chk("G2", a_l == 2576 && a_r == 2576 && b_l == -2544 && z == 0, "DAC on channel 6: data C0 -> %d / %d, data 40 -> %d, DAC off -> %d (expected 2576, 2576, -2544, 0: 16 x floor(5 v9 / 4) with v9 = {~d7, d6..0, 1}, pan on at reset)", a_l, a_r, b_l, z);
    }
    // LFO: PM at PMS 7 makes the period wander, AM at AMS 3 makes the amplitude wander; both off: constant
    auto lfo = [&](bool on, int pms, int ams, int am, double& jit, int& pk_spread) {
        c.start(); if (MODEL == 2608) c.wr(0x29, 0x80);
        c.carrier(ch, 1024, 4, 0, 31, 0, 0, 15, 1, 0, 0, am); c.pan(ch, 0xC0 | (ams << 4) | pms);
        c.wr(0x22, on ? 0x0F : 0x00); c.keyon(ch);
        c.wait_samples(100); c.rec_start(); c.wait_samples(2600); c.rec_stop();
        jit = jitter(c.rf, 0, c.rf.size());
        int mn = INT32_MAX, mx = 0;
        for (size_t i = 0; i + 128 <= c.rf.size(); i += 128) { int p = peak(c.rf, i, i + 128); mn = std::min(mn, p); mx = std::max(mx, p); }
        pk_spread = mx - mn;
    };
    double j_on, j_off, j_am; int s_on, s_off, s_am;
    lfo(true, 7, 0, 0, j_on, s_on); lfo(false, 7, 3, 1, j_off, s_off); lfo(true, 0, 3, 1, j_am, s_am);
    chk("G3", j_on >= 8 && j_off <= 2, "LFO PM, PMS 7 at f 7: cycle lengths spread over %.2f samples (expected >= 8); LFO off: %.2f (expected <= 2)", j_on, j_off);
    chk("G4", s_am >= fm_scale(8168) / 5 && s_off == 0, "LFO AM, AMS 3 with the AM bit: per-cycle peak spread %d (expected >= %d); LFO off: %d (expected 0)", s_am, fm_scale(8168) / 5, s_off);
    if (MODEL == 2610) {
        c.start(); c.carrier(0, 1024, 4); c.keyon(0); c.wait_samples(60); c.rec_start(); c.wait_samples(200); c.rec_stop();
        int p0 = peak(c.rl, 0, c.rl.size());
        c.start(); c.carrier(3, 1024, 4); c.keyon(3); c.wait_samples(60); c.rec_start(); c.wait_samples(200); c.rec_stop();
        int p3 = peak(c.rl, 0, c.rl.size());
        chk("G5", p0 == 0 && p3 == 0, "YM2610 channel mask: channels 1 and 4 of the register map are silent (peaks %d, %d; the manual has four FM channels: 2 and 3 of each part)", p0, p3);
    }
    if (MODEL == 2608) {
        c.start(); c.carrier(3, 1024, 4); c.keyon(3); c.wait_samples(60); c.rec_start(); c.wait_samples(200); c.rec_stop();
        int p_off = peak(c.rl, 0, c.rl.size());
        c.wr(0x29, 0x80); c.keyon(3); c.wait_samples(60); c.rec_start(); c.wait_samples(200); c.rec_stop();
        int p_on = peak(c.rl, 0, c.rl.size());
        chk("G5", p_off == 0 && p_on == fm_scale(8168), "YM2608 SCH ($29 bit 7): key-on of channel 4 ignored with SCH = 0 (peak %d), accepted with SCH = 1 (peak %d, expected %d)", p_off, p_on, fm_scale(8168));
        // $110: IRQ RESET clears the timer flags, a mask forces a flag to 0; $29 enables gate the IRQ
        c.start(); c.wr(0x29, 0x9E);                      // SCH, all IRQ enables but timer A
        c.wr(0x24, 1000 >> 2); c.wr(0x25, 1000 & 3); c.wr(0x27, 0x05);
        int st = 0; for (int i = 0; i < 40 && !(st & 1); i++) { c.wait_samples(1); st = c.status(); }
        int irq_masked = c.m->irq_n;                      // flag set, EN TA = 0: no interrupt
        c.wr(0x27, 0x04); int st_kept = c.status();       // timer stopped, the flag stays
        c.wr(0x10, 0x80, 1); int st_rst = c.status();     // IRQ RESET: every flag to 0
        c.wr(0x10, 0x01, 1); c.wr(0x27, 0x05); c.wait_samples(60); int st_mask = c.status();   // MASK TA: the flag cannot rise
        c.wr(0x10, 0x00, 1); st = 0; for (int i = 0; i < 40 && !(st & 1); i++) { c.wait_samples(1); st = c.status(); }
        int irq_still = c.m->irq_n;
        c.wr(0x29, 0x9F); c.wait_cens(2); int irq_en = c.m->irq_n;
        chk("G6", (st_kept & 1) == 1 && (st_rst & 1) == 0 && (st_mask & 1) == 0 && (st & 1) == 1 && irq_masked == 1 && irq_still == 1 && irq_en == 0,
            "YM2608 flags: flag A %d with EN TA = 0 and irq_n %d; $110 IRQ RESET clears it (%d); MASK TA holds it at 0 for 60 samples (%d); unmasked it returns (%d) with irq_n %d; EN TA = 1 -> irq_n %d (OPNA manual $29 / $110)",
            st_kept & 1, irq_masked, st_rst & 1, st_mask & 1, st & 1, irq_still, irq_en);
    }
}
// ---------------------------------------------------------------------------------------------------------------------
// H. ADPCM-A / rhythm and ADPCM-B (docs/04 sections 2 and 4, docs/05 sections 5 and 10)
// ---------------------------------------------------------------------------------------------------------------------
static void adpcma_voice0(Chip& c, int atl, int acl) {   // voice 0 (2610) or bass drum (2608): bytes 0x000..0x0FF of the memory
    if (MODEL == 2610) {
        c.wr(0x1C, 0x3F); c.wr(0x1C, 0x00); c.wr(0x01, atl, 1); c.wr(0x08, acl, 1);
        c.wr(0x10, 0x00, 1); c.wr(0x18, 0x00, 1); c.wr(0x20, 0x00, 1); c.wr(0x28, 0x00, 1);
        c.wr(0x00, 0x01, 1);
    } else {
        c.set_rhy(0, 0x000000, 0x0000FF); c.wr(0x11, atl); c.wr(0x18, acl); c.wr(0x10, 0x01);
    }
}
static void test_adpcm(Chip& c) {
    const char* blk = (MODEL == 2610) ? "ADPCM-A voice 0" : "rhythm BD";
    for (uint32_t i = 0; i < 0x100; i++) c.romA[i] = 0x7F;
    c.start();
    c.fetch_log = true; c.rec_start(); uint64_t s0 = c.samples;
    adpcma_voice0(c, 0x3F, 0xDF);
    c.wait_samples(1700); c.rec_stop(); c.fetch_log = false;
    bool dist = true, addr_ok = c.fa.size() == 512;
    for (size_t i = 1; i < c.fa.size(); i++) if (c.fa[i].first - c.fa[i - 1].first != 432) dist = false;
    for (size_t i = 0; i < c.fa.size() && i < 512; i++) if (c.fa[i].second != i / 2) addr_ok = false;
    chk("H1", c.fa.size() == 512 && dist && addr_ok, "%s, region 0x000..0x0FF: %zu memory accesses (expected 512: every byte read twice, one per nibble), all 432 cen apart (%s), addresses 0..255 in order (%s)",
        blk, c.fa.size(), dist ? "yes" : "no", addr_ok ? "yes" : "no");
    int mx = vmax(c.rl, 0, c.rl.size()), mn = vmin(c.rl, 0, c.rl.size());
    int tail_z = peak(c.rl, c.rl.size() - 40, c.rl.size());
    chk("H2", mx == 10041 && mn == -11057 && tail_z == 0, "%s with byte 7F at full level: output extremes %d / %d (expected 10041 / -11057: 49-step table, 12-bit wrap, floor(acc x 29 / 4)), silent after the end (%d)", blk, mx, mn, tail_z);
    if (MODEL == 2610) {
        int st1 = c.status(1);
        chk("H3", (st1 & 1) == 1, "ADPCM-A end flag A0 in status 1 after the region: %02X (bit 0 expected 1)", st1);
        c.wr(0x1C, 0x01); int st2 = c.status(1); c.wr(0x1C, 0x00);
        chk("H4", (st2 & 1) == 0, "flag A0 cleared by $1C bit 0: %02X", st2);
    } else {
        int st1 = c.status(1);
        chk("H3", (st1 & 0x3F) == 0, "YM2608 status 1 after the rhythm sample: %02X (expected no end flag: the OPNA manual has none for the rhythm)", st1);
    }
    // levels: ATL 2F (16 steps = 12 dB) quarters the output (docs/04 section 2: 2508 / -2770)
    c.start(); c.rec_start();
    adpcma_voice0(c, 0x2F, 0xDF);
    c.wait_samples(400); c.rec_stop();
    int mx2 = vmax(c.rl, 0, c.rl.size()), mn2 = vmin(c.rl, 0, c.rl.size());
    chk("H5", mx2 == 2508 && mn2 == -2770, "%s at total level 2F: extremes %d / %d (expected 2508 / -2770: 16 steps of 0.75 dB, the attenuation applied before the output scale)", blk, mx2, mn2);
    (void)s0;
    // ADPCM-B: 256 bytes of nibble 4 at Delta-N FFFF (one nibble per sample): the decoder rises monotonically to saturation.
    // When stopped the block reads its memory once per tick at the current address (docs/04 section 4): the fetch list is
    // therefore indexed from the first access at address 1 (k), the two fetches of byte 0 being k-2 and k-1. The recording
    // starts at the START write: the first two samples after a chip reset carry the sample in progress (docs/02 section 2).
    for (uint32_t i = 0; i < 0x100; i++) c.romB[i] = 0x44;
    size_t k = 0;
    auto play_b = [&](int level, bool repeat) {
        c.start(); c.fa.clear(); c.fb.clear();
        if (MODEL == 2610) {
            c.wr(0x11, 0xC0); c.wr(0x12, 0); c.wr(0x13, 0); c.wr(0x14, 0); c.wr(0x15, 0); c.wr(0x19, 0xFF); c.wr(0x1A, 0xFF); c.wr(0x1B, level);
            c.wr(0x1C, 0x80); c.wr(0x1C, 0x00); c.rec_start(); c.fetch_log = true; c.wr(0x10, repeat ? 0x90 : 0x80);
        } else {
            c.wr(0x01, 0xC1, 1); c.wr(0x02, 0, 1); c.wr(0x03, 0, 1); c.wr(0x04, 7, 1); c.wr(0x05, 0, 1); c.wr(0x0C, 0xFF, 1); c.wr(0x0D, 0, 1);
            c.wr(0x09, 0xFF, 1); c.wr(0x0A, 0xFF, 1); c.wr(0x0B, level, 1); c.wr(0x10, 0x80, 1); c.wr(0x10, 0x18, 1);
            c.rec_start(); c.fetch_log = true; c.wr(0x00, repeat ? 0xB0 : 0xA0, 1);
        }
        c.wait_samples(200); int st_mid = c.status(1);
        c.wait_samples(500); c.rec_stop(); c.fetch_log = false;
        k = 0; for (size_t i = 0; i < c.fb.size(); i++) if (c.fb[i].second == 1) { k = i; break; }
        return st_mid;
    };
    int st_mid = play_b(0xFF, false);
    bool addr_b = (k >= 2) && (c.fb.size() >= k - 2 + 512);
    for (size_t j = 0; addr_b && j < 512; j++) if (c.fb[k - 2 + j].second != j / 2) addr_b = false;
    bool mono = true; std::string dip;
    for (size_t i = 1; i < c.rl.size(); i++) if (c.rl[i] < c.rl[i - 1]) { if (mono) { char t[96]; snprintf(t, sizeof t, " (first decrease at sample %zu: %d -> %d)", i, c.rl[i - 1], c.rl[i]); dip = t; } mono = false; }
    int fin = c.rl.empty() ? -1 : c.rl.back();
    int st_end = c.status(1);
    chk("H6", addr_b && mono && fin == 16319, "ADPCM-B, 256 bytes of nibble 4 at Delta-N FFFF: 512 fetches at addresses 0..255, two per byte (%s), output non-decreasing from the START (%s%s), final value %d (expected 16319 = 32767 x 255 >> 9: the predictor saturates, output = value x level >> 9)",
        addr_b ? "yes" : "no", mono ? "yes" : "no", dip.c_str(), fin);
    if (MODEL == 2610) chk("H7", (st_end & 0x80) == 0x80, "ADPCM-B end flag (status 1 bit 7) after the region: %02X", st_end);
    else chk("H7", (st_mid & 0x20) == 0x20 && (st_end & 0x24) == 0x04, "YM2608 status 1: PCM BUSY during the synthesis (%02X), EOS set and PCM BUSY clear after the end (%02X)", st_mid, st_end);
    play_b(0x7F, false);
    int fin2 = c.rl.empty() ? -1 : c.rl.back();
    chk("H8", fin2 == 8127, "ADPCM-B level 7F: final value %d (expected 8127 = 32767 x 127 >> 9: linear level)", fin2);
    play_b(0xFF, true);
    bool wrapped = false; for (size_t j = 512; k >= 2 && k - 2 + j < c.fb.size(); j++) if (c.fb[k - 2 + j].second == 0) wrapped = true;
    int st_rep = c.status(1);
    chk("H9", wrapped && ((MODEL == 2610) ? (st_rep & 0x80) == 0 : (st_rep & 0x04) == 0), "ADPCM-B with REPEAT: %zu accesses in 700 samples, the address returns to 0 after the 512 fetches (%s), no end flag (status 1 %02X)", c.fb.size(), wrapped ? "yes" : "no", st_rep);
}
// ---------------------------------------------------------------------------------------------------------------------
// I. reset, save state, determinism
// ---------------------------------------------------------------------------------------------------------------------
static std::vector<int> channels() {
    if (MODEL == 2203) return {0, 1, 2};
    if (MODEL == 2610) return {1, 2, 4, 5};
    return {0, 1, 2, 3, 4, 5};
}
// a scene with everything on, left mid-stream with two writes still in flight
static void scene(Chip& c) {
    c.start();
    if (MODEL == 2608) c.wr(0x29, 0x9F);
    std::vector<int> ch = channels();
    for (size_t i = 0; i < ch.size(); i++) {
        for (int o = 0; o < 4; o++) c.op(ch[i], o, o, 1 + o, (o == 3) ? 0 : (0x10 + 8 * o), 1, 31 - 2 * o, 10 + o, 4, 3, 8, 0, (int)(i & 1));
        c.alg(ch[i], 3, (int)(i % 8)); c.freq(ch[i], 600 + 150 * (int)i, 3 + (int)(i % 3));
        if (SIX) c.pan(ch[i], 0xC0 | (((int)i % 4) << 4) | ((int)i % 8));
    }
    if (SIX) c.wr(0x22, 0x0F);
    if (HAS_SSG) {
        c.wr(0x00, 0x40); c.wr(0x01, 0x01); c.wr(0x02, 0x80); c.wr(0x03, 0x00); c.wr(0x04, 0xC0); c.wr(0x05, 0x02); c.wr(0x06, 0x0A);
        c.wr(0x07, HAS_PRESC ? 0x78 : 0x38); c.wr(0x08, 0x10); c.wr(0x09, 0x0C); c.wr(0x0A, 0x0F); c.wr(0x0B, 0x40); c.wr(0x0C, 0x01); c.wr(0x0D, 0x0E);
        if (HAS_PRESC) c.wr(0x0E, 0x5A);
    }
    c.wr(0x24, 0xF0); c.wr(0x25, 0x01); c.wr(0x26, 0xF8); c.wr(0x27, 0x0F);
    if (HAS_ADPCM) {
        for (uint32_t i = 0; i < 0x200; i++) c.romA[i] = (uint8_t)(i * 37 + 11);
        for (uint32_t i = 0; i < 0x100; i++) { c.romA[0x1000 + i] = (uint8_t)(i * 53 + 7); c.romB[i] = (uint8_t)(i * 29 + 3); }
        if (MODEL == 2610) {
            c.wr(0x1C, 0x3F); c.wr(0x1C, 0x00); c.wr(0x01, 0x3F, 1);
            c.wr(0x08, 0xDF, 1); c.wr(0x10, 0x00, 1); c.wr(0x18, 0x00, 1); c.wr(0x20, 0x01, 1); c.wr(0x28, 0x00, 1);
            c.wr(0x09, 0xCF, 1); c.wr(0x11, 0x10, 1); c.wr(0x19, 0x00, 1); c.wr(0x21, 0x10, 1); c.wr(0x29, 0x00, 1);
            c.wr(0x00, 0x03, 1);
            c.wr(0x11, 0xC0); c.wr(0x12, 0); c.wr(0x13, 0); c.wr(0x14, 0); c.wr(0x15, 0); c.wr(0x19, 0x00); c.wr(0x1A, 0x80); c.wr(0x1B, 0xFF);
            c.wr(0x1C, 0x80); c.wr(0x1C, 0x00); c.wr(0x10, 0x90);
        } else {
            c.set_rhy(0, 0x000000, 0x0001FF); c.set_rhy(1, 0x001000, 0x0010FF);
            c.wr(0x11, 0x3F); c.wr(0x18, 0xDF); c.wr(0x19, 0xCF); c.wr(0x10, 0x03);
            c.wr(0x01, 0xC1, 1); c.wr(0x02, 0, 1); c.wr(0x03, 0, 1); c.wr(0x04, 7, 1); c.wr(0x05, 0, 1); c.wr(0x0C, 0xFF, 1); c.wr(0x0D, 0, 1);
            c.wr(0x09, 0x00, 1); c.wr(0x0A, 0x80, 1); c.wr(0x0B, 0xFF, 1); c.wr(0x10, 0x18, 1); c.wr(0x00, 0xB0, 1);
        }
    }
    for (int x : ch) c.keyon(x);
    c.wait_samples(300);
    // two writes without waiting for busy: TL of S4 of the first channel and the key-off of the second
    c.bus(ch[0] >= 3 ? 2 : 0, 0x4C + (ch[0] % 3), true); c.bus(ch[0] >= 3 ? 3 : 1, 0x10, true);
    c.bus(0, 0x28, true); c.bus(1, Chip::konbyte(ch[1], 0), true);
    c.wait_cens(37);
}
static std::vector<uint32_t> ss_addrs() {
    std::vector<uint32_t> v; int BB = (MODEL == 2203) ? 16 : 32, GW = 2 * BB - 4;
    for (int s = 0; s < NSLOT; s++) for (int p = 0; p < 5; p++) v.push_back((uint32_t)((s << 3) | p));
    for (int s = 0; s < NSLOT; s++) for (int p = 0; p < 5; p++) v.push_back((uint32_t)(((BB + s) << 3) | p));
    if (SIX) for (int w = GW - 4; w < GW - 1; w++) for (int p = 0; p < 8; p++) v.push_back((uint32_t)((w << 3) | p));
    for (int w = GW; w < GW + 4; w++) for (int p = 0; p < 8; p++) v.push_back((uint32_t)((w << 3) | p));
    if (HAS_SSG) for (int w = 0; w < 15; w++) v.push_back(0x200u | w);
    for (int w = 0; w < ((MODEL == 2608) ? 5 : 4); w++) v.push_back(0x220u | w);
    if (HAS_ADPCM) { for (int w = 0; w < ((MODEL == 2608) ? 13 : 12); w++) v.push_back(0x230u + w); for (int w = 0; w < 43; w++) v.push_back(0x240u + w); }
    return v;
}
static void test_reset(Chip& c) {
    scene(c);
    if (HAS_PRESC) c.bus(0, 0x2F, true);
    c.wait_samples(5);
    c.reset(MODEL == 2203 ? 100 : 600);
    // after the reset the FM, the ADPCM sections and the ports are silent. The accumulator and the output register are
    // not cleared by the reset (docs/02 section 2): the sample closed before the reset and the one in progress still come
    // out, so the first two samples after the release are not judged. The SSG sits at its reset level and is subtracted
    // from the mix where it enters it.
    int pk_fm = 0, pk_mix = 0, psg = 0, first = 0;
    for (int i = 0; i < 20; i++) {
        c.wait_samples(1);
        int ssg_in_mix = (HAS_SSG && MODEL != 2608) ? ((int)c.m->psg_snd << 3) : 0;
        if (i == 0) first = (int16_t)c.m->fm_snd;
        if (i < 2) continue;
        pk_fm = std::max(pk_fm, std::abs((int16_t)c.m->fm_snd)); pk_mix = std::max(pk_mix, std::abs((int16_t)c.m->snd_left - ssg_in_mix)); psg = c.m->psg_snd;
    }
    int st = c.status();
    int p = sample_period(c);
    chk("I1", pk_fm == 0 && pk_mix == 0 && st == 0 && c.m->irq_n == 1 && c.m->ioa_oe == 0 && p == CPS,
        "reset with everything playing: FM output %d from the third sample on (first sample %d: the sample in progress at the reset still comes out), mix without the SSG term %d (SSG at its reset level %d), status %02X, irq_n %d, port A oe %d, sample period %d cen (expected 0, -, 0, -, 00, 1, 0, %d: registers cleared, prescaler back to /6)",
        pk_fm, first, pk_mix, psg, st, c.m->irq_n, c.m->ioa_oe, p, CPS);
}
static std::string ss_detail;   // addresses of the words that read back differently, and the first differing clock
static void ss_round(bool negative, int& readback_bad, uint64_t& mism, size_t& nwords) {
    Chip a; scene(a);
    a.stopped = true;
    std::vector<uint32_t> L = ss_addrs(); std::vector<uint32_t> val(L.size());
    for (size_t i = 0; i < L.size(); i++) val[i] = a.ss_read(L[i]);
    nwords = L.size();
    // the fresh instance: powered up, reset, released and left running for 20 cen before it is stopped (the ADPCM-A sees
    // the reset with a delay of 10 cen and would clear a voice state written before that delay has run out: docs/06)
    Chip b; b.start(); b.wait_cens(20); b.stopped = true;
    if (HAS_ADPCM) { b.romA = a.romA; b.romB = a.romB; }
    // the registered copies of the bus inputs are part of the saved state: the fresh instance sees the same idle bus
    b.m->addr = a.m->addr; b.m->din = a.m->din; b.m->ioa_in = a.m->ioa_in; b.m->iob_in = a.m->iob_in;
    for (int i = 0; i < 5; i++) { b.m->rhy_start[i] = a.m->rhy_start[i]; b.m->rhy_end[i] = a.m->rhy_end[i]; }
    for (int i = 0; i < 4; i++) b.step();
    uint32_t skip = negative ? (uint32_t)((3 * NCH + fm_ch0()) << 3) : 0xFFFFFFFFu;   // word A, piece 0, of the S4 slot of the first playing channel
    for (size_t i = 0; i < L.size(); i++) if (L[i] != skip) b.ss_write(L[i], val[i]);
    readback_bad = 0; ss_detail.clear();
    for (size_t i = 0; i < L.size(); i++) if (L[i] != skip) {
        uint32_t r = b.ss_read(L[i]);
        if (r != val[i]) { readback_bad++; if (readback_bad <= 12) { char t[64]; snprintf(t, sizeof t, " %03X:%08X/%08X", L[i], val[i], r); ss_detail += t; } }
    }
    a.mirror = &b; a.mism = 0; a.stopped = false;
    std::vector<int> ch = channels();
    a.wait_samples(40);
    a.keyoff(ch[0]); a.freq(ch[2], 900, 4); a.keyon(ch[2]);
    if (HAS_SSG) { a.wr(0x08, 0x0A); a.wr(0x0D, 0x0A); }
    a.wr(0x27, 0x3F); a.alg(ch[1], 2, 5); a.wr(0x4C + (ch[1] % 3), 0x20, ch[1] / 3);
    a.wait_samples(1500);
    mism = a.mism; a.mirror = nullptr;
    if (mism) ss_detail += " | first difference at " + a.first_mism;
}
static void test_savestate() {
    int rb; uint64_t mism; size_t nw;
    ss_round(false, rb, mism, nw);
    chk("I2", rb == 0 && mism == 0, "save state: %zu words read mid-stream and loaded into a fresh instance, read-back different in %d, then %llu clocks differ on any output over the following 1540 samples with new writes (expected 0 and 0)%s%s", nw, rb, (unsigned long long)mism,
        (rb || mism) ? "; detail (addr:saved/read):" : "", (rb || mism) ? ss_detail.c_str() : "");
    ss_round(true, rb, mism, nw);
    chk("I3", mism > 0, "negative control: one word left out of the restore (word A of a playing slot) -> %llu clocks differ (expected > 0: the test sees a missing word)", (unsigned long long)mism);
}
static uint64_t fingerprint() {
    Chip c; uint64_t h = 1469598103934665603ull;
    c.on_clock = [&]() {
        uint64_t v = ((uint64_t)c.m->snd_left << 48) ^ ((uint64_t)c.m->snd_right << 32) ^ ((uint64_t)c.m->fm_snd << 16) ^ (uint64_t)c.m->psg_snd ^ ((uint64_t)c.m->dout << 56) ^ ((uint64_t)c.m->irq_n << 40) ^ ((uint64_t)c.m->snd_sample << 41);
        h ^= v; h *= 1099511628211ull;
    };
    scene(c); c.wait_samples(300);
    return h;
}
static void test_determinism() {
    uint64_t f1 = fingerprint(), f2 = fingerprint();
    chk("I4", f1 == f2, "two identical runs of the whole scene: fingerprint %016llx = %016llx", (unsigned long long)f1, (unsigned long long)f2);
}

int main(int argc, char** argv) {
    Verilated::commandArgs(argc, argv);
    printf("rmYamahaFM - self-contained bench, model %s (%d FM channels, %d slots)\n", NAME, NCH, NSLOT);
    { Chip c; test_clock(c); test_busy(c); test_status_ports(c); test_timers(c); }
    { Chip c; test_pitch(c); test_levels(c); test_algorithms(c); test_envelope(c); test_ch3(c); }
    if (HAS_SSG) { Chip c; test_ssg(c); }
    if (SIX) { Chip c; test_six(c); }
    if (HAS_ADPCM) { Chip c; test_adpcm(c); }
    { Chip c; test_reset(c); }
    test_savestate();
    test_determinism();
    printf("%s: %d PASS, %d FAIL\n", NAME, npass, nfail);
    return nfail ? 1 : 0;
}
