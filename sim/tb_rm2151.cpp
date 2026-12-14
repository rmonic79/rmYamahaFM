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

// sim/tb_rm2151.cpp - the YM2151 reset and timer bench (added in 1.1): the rmYM2151 wrapper alone, no reference model.
// Everything is scheduled in numbers of cen, so at any clock / cen ratio the inputs are the same cen by cen; the samples
// are counted at the pulses of snd_sample.
//   R1  power-on with no reset at all: with only the routing ($20-$27 = C7) and the note ($28-$2F = 4A) written, and no
//       key-on, the output stays at zero
//   R2  the same after a reset given while cen is stopped
//   R3  a voice is playing; after a reset of each kind (one clock with no cen inside, and 1 to 300 cen), at 16 phases,
//       the output stays at zero
//   R4  after each kind of start the same voice gives the same sample sequence as after a 300-cen reset
//   R5  documented behaviour of the clock / cen ratio (docs/07-opm-2151.md, section 15): 26 or more clocks per cen give
//       the same sequence as 27; 13 to 25 give it one sample later; below 13 the output is zero
//   R6  timer periods: between two interrupts timer A takes 64 x (1024 - NA) cen and timer B
//       1024 x (256 - NB) cen, the figures of the data sheet
// Exit code 0 = PASS.
#include "Vrm_top_2151.h"
#include "verilated.h"
#include <cstdio>
#include <cstdarg>
#include <cstdint>
#include <vector>
#include <string>
double sc_time_stamp() { return 0; }
static void pl(const char* f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); putchar(10); fflush(stdout); }
static int g_pass = 0, g_fail = 0;
static void verdict(const char* id, bool ok, const char* f, ...) {
    printf("%-4s %s : ", id, ok ? "PASS" : "FAIL"); va_list a; va_start(a, f); vprintf(f, a); va_end(a); putchar(10); fflush(stdout);
    if (ok) ++g_pass; else ++g_fail;
}

struct Sim {
    Vrm_top_2151* t; int mode; uint32_t S, add, mod, acc = 0; uint64_t n = 0, cens = 0; bool cen_on = true, psmp = false, rec = false;
    std::vector<int> smp;
    Sim(int mode_, uint32_t S_, uint32_t add_ = 0, uint32_t mod_ = 1) : mode(mode_), S(S_), add(add_), mod(mod_) {
        t = new Vrm_top_2151; t->clk = 0; t->rst = 0; t->cen = 0; t->din = 0; t->a0 = 0; t->cs_n = 1; t->wr_n = 1; t->eval();
    }
    ~Sim() { t->final(); delete t; }
    void step() {
        bool cen = false;
        if (cen_on) { if (mode == 0) cen = (n % S) == 0; else { acc += add; cen = acc >= mod; if (cen) acc -= mod; } }
        t->cen = cen; t->clk = 0; t->eval();
        const bool s = t->snd_sample;
        if (s && !psmp && rec) smp.push_back(int(int16_t(t->snd_left)));
        psmp = s;
        t->clk = 1; t->eval(); ++n; if (cen) ++cens;
    }
    void wcens(uint64_t k) { const uint64_t e = cens + k; while (cens < e) step(); }
    void wr(int a0, int d) { t->a0 = a0; t->din = uint8_t(d); t->cs_n = 0; t->wr_n = 0; wcens(3); t->cs_n = 1; t->wr_n = 1; wcens(2); }
    void reg(int a, int d) { wr(0, a); wcens(8); wr(1, d); wcens(80); }      // 80 cen: beyond the busy time
    void routing() { for (int ch = 0; ch < 8; ++ch) { reg(0x20 + ch, 0xC7); reg(0x28 + ch, 0x4A); } }
    void voice() {                    // channel 0, four carriers, one audible, note 4A, instant attack
        reg(0x20, 0xC7); reg(0x28, 0x4A); reg(0x30, 0x00);
        for (int o = 0; o < 4; ++o) { const int b = o * 8;
            reg(0x40 + b, 0x01); reg(0x60 + b, o == 3 ? 0x00 : 0x7F); reg(0x80 + b, 0x1F); reg(0xA0 + b, 0x00); reg(0xC0 + b, 0x00); reg(0xE0 + b, 0x0F); }
        reg(0x08, 0x78);
    }
    void collect(int k, long lim = 40000000) { rec = true; long g = 0; while (int(smp.size()) < k && g++ < lim) step(); }
};
static std::vector<int> run_voice(int mode, uint32_t S, uint32_t add, uint32_t mod, int nsmp) {
    Sim s(mode, S, add, mod);
    s.t->rst = 1; s.wcens(300); s.t->rst = 0; s.rec = true;
    s.wcens(200); s.voice(); s.collect(nsmp, 6000000);
    return s.smp;
}
static int nonzero(const std::vector<int>& v) { int nz = 0; for (int x : v) if (x) ++nz; return nz; }
// v[i] == ref[i - d] for every valid i: v comes out d samples AFTER the reference
static bool same_shift(const std::vector<int>& v, const std::vector<int>& ref, int d, int need) {
    int cmp = 0;
    for (int i = 0; i < int(v.size()); ++i) { const int j = i - d; if (j < 0 || j >= int(ref.size())) continue; ++cmp; if (v[i] != ref[j]) return false; }
    return cmp >= need;
}

int main(int argc, char** argv) {
    Verilated::commandArgs(argc, argv);
    const int N = 400;
    {
        Sim s(0, 27); s.wcens(400); s.routing(); s.collect(300);
        verdict("R1", s.smp.size() == 300 && nonzero(s.smp) == 0, "power-on with no reset, routing and note only: %d non-zero samples of %zu (expected 0)", nonzero(s.smp), s.smp.size());
    }
    {
        Sim s(0, 27); s.cen_on = false; s.t->rst = 1; for (int i = 0; i < 2000; ++i) s.step(); s.t->rst = 0; s.cen_on = true;
        s.wcens(400); s.routing(); s.collect(300);
        verdict("R2", s.smp.size() == 300 && nonzero(s.smp) == 0, "reset of 2000 clocks with cen stopped: %d non-zero samples of %zu (expected 0)", nonzero(s.smp), s.smp.size());
    }
    {
        const int Rs[] = {-1, 1, 2, 4, 8, 16, 32, 48, 64, 72, 80, 126, 127, 128, 300};      // -1 = one clock, no cen inside
        int runs = 0, dirty = 0;
        for (int R : Rs) for (int ph = 0; ph < 16; ++ph) {
            Sim s(0, 27); s.t->rst = 1; s.wcens(300); s.t->rst = 0; s.wcens(200); s.voice(); s.wcens(64 * 40);
            for (int i = 0; i < ph * 5 + 1; ++i) s.step();
            if (R < 0) { while (s.n % 27 != 5) s.step(); s.t->rst = 1; s.step(); s.t->rst = 0; }
            else { s.t->rst = 1; s.wcens(R); s.t->rst = 0; }
            s.wcens(400); s.routing(); s.collect(300);
            ++runs; if (s.smp.size() != 300 || nonzero(s.smp)) ++dirty;
        }
        verdict("R3", dirty == 0, "a voice playing, then a reset of 15 kinds at 16 phases: %d runs, %d with a non-zero output afterwards (expected 0)", runs, dirty);
    }
    const std::vector<int> ref = run_voice(0, 27, 0, 1, N);
    {
        int okc = 0;
        for (int sc = 0; sc < 4; ++sc) {
            Sim s(0, 27);
            if (sc == 1) { s.cen_on = false; s.t->rst = 1; for (int i = 0; i < 2000; ++i) s.step(); s.t->rst = 0; s.cen_on = true; }
            if (sc == 2) { s.wcens(50); s.t->rst = 1; s.wcens(4); s.t->rst = 0; }
            if (sc == 3) { s.t->rst = 1; s.wcens(300); s.t->rst = 0; }
            s.wcens(500); s.rec = true; s.voice(); s.collect(N + 40, 6000000);
            bool found = false; for (int d = -40; d <= 40 && !found; ++d) found = same_shift(s.smp, ref, d, N - 60);
            if (found && nonzero(s.smp) > 300) ++okc;
        }
        verdict("R4", okc == 4 && nonzero(ref) > 300, "the same voice after no reset, a reset with cen stopped, a 4-cen reset, a 300-cen reset: %d of 4 give the reference sequence", okc);
    }
    {
        struct P { const char* name; int mode; uint32_t S, add, mod; int want; };      // want: 0 = same, 1 = one sample later, -1 = silent
        const P ps[] = { {"1", 0, 1, 0, 1, -1}, {"4", 0, 4, 0, 1, -1}, {"8", 0, 8, 0, 1, -1}, {"12", 0, 12, 0, 1, -1}, {"13", 0, 13, 0, 1, 1},
                         {"14", 0, 14, 0, 1, 1}, {"13/14 (105/1408)", 1, 0, 105, 1408, 1}, {"20", 0, 20, 0, 1, 1}, {"25", 0, 25, 0, 1, 1},
                         {"26", 0, 26, 0, 1, 0}, {"28", 0, 28, 0, 1, 0}, {"40", 0, 40, 0, 1, 0}, {"54", 0, 54, 0, 1, 0} };
        int okc = 0, tot = 0; std::string bad;
        for (const P& p : ps) {
            const std::vector<int> v = run_voice(p.mode, p.S, p.add, p.mod, N);
            const bool ok = p.want < 0 ? (nonzero(v) == 0) : (v.size() == ref.size() && nonzero(v) > 300 && same_shift(v, ref, p.want, N - 10));
            ++tot; if (ok) ++okc; else { bad += " "; bad += p.name; }
        }
        verdict("R5", okc == tot, "clock / cen ratios 1 to 54: %d of %d as documented (silent below 13, one sample later from 13 to 25, equal from 26)%s%s", okc, tot, bad.empty() ? "" : "; not as documented:", bad.c_str());
    }
    {
        int okc = 0, tot = 0; std::string bad;
        for (int tb = 0; tb < 2; ++tb) for (int NV : (tb ? std::vector<int>{200, 128, 255, 0} : std::vector<int>{800, 1000, 1016, 512, 0})) {
            const long want = tb ? 1024L * (256 - NV) : 64L * (1024 - NV);
            Sim s(0, 27); s.t->rst = 1; s.wcens(300); s.t->rst = 0; s.wcens(200);
            const int ctl = tb ? 0x2A : 0x15;                  // load, interrupt enable and flag reset of the timer
            if (tb) s.reg(0x12, NV); else { s.reg(0x10, NV >> 2); s.reg(0x11, NV & 3); }
            s.reg(0x14, ctl);
            uint64_t last = 0; bool pirq = s.t->irq_n; int got = 0, good = 0; const uint64_t lim = s.cens + 7ull * uint64_t(want + 2048);
            while (got < 6 && s.cens < lim) {                  // after every interrupt $14 is written again, as a program does
                s.step(); bool irq = s.t->irq_n;
                if (!irq && pirq) { if (last && long(s.cens - last) == want) ++good; last = s.cens; ++got; s.reg(0x14, ctl); irq = s.t->irq_n; }
                pirq = irq;
            }
            ++tot; if (got == 6 && good == 5) ++okc; else { bad += tb ? " B/" : " A/"; bad += std::to_string(NV); }
        }
        verdict("R6", okc == tot, "timer periods between interrupts, in cen: A = 64 x (1024 - NA) for NA 800, 1000, 1016, 512, 0 and B = 1024 x (256 - NB) for NB 200, 128, 255, 0: %d of %d exact%s%s", okc, tot, bad.empty() ? "" : "; wrong:", bad.c_str());
    }
    pl("# result: %d PASS, %d FAIL", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
