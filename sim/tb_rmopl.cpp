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

// tb_rmopl - stand-alone bench of the OPL models (YM3526 = chip 1, YM3812 = chip 2). No other core is needed.
// Usage: Vrm_top_opl numbers | savestate | vectors [vector directory]        (default directory: opl_vectors)
//
// numbers (the RTL as delivered): numbers of the Yamaha manuals and of docs/09, checked directly: sample period, timer
//   periods and status register, tone frequency and full-scale amplitude, key-off, waveform select (YM3812 only), and the
//   six points where the core follows the manual and not the reference core (docs/09 section 11): decay and release
//   speed at rates 48-63 (Table 3-6), key scaling of the rates with NOTE SEL (Table 3-2, p. 13-14), release with the times
//   of the decay (p. 17), CSM (p. 13), the KSL codes (Table 3-4, p. 16), the scale of the feedback (Table 3-8, p. 21).
//   Pages are PDF pages of the YM3812 application manual.
// savestate (the RTL as delivered): a random program on all the 18 operators (rhythm, tremolo, vibrato, running timers), one
//   operator write still pending and one write pulse waiting for its cen; every word of the state is read with the chip
//   stopped in the middle of a frame and loaded into an instance that has run ANOTHER program; the read-back must be
//   identical and the two instances, driven by the same inputs, must then give the same sample, sample strobe, dout and
//   irq_n at every clock. Eight scenarios (position of the stop in the frame, programs, tail). Then every word is left out
//   of the load, one at a time: each one must be detected by at least one scenario.
// vectors (the RTL built with -DRM_OPL_REF, which makes those six points behave as the reference core): every script
//   listed in <dir>/expected.txt is replayed and the stream of events of each chip (samples, irq_n edges, status reads,
//   each with its cen number) is reduced to a CRC-32, which must be equal to the recorded one. The recorded values come
//   from a reference implementation of the two chips, run side by side with this core on the same scripts: they are not
//   produced by this core.
// Script commands (one per line, '#' = comment): rst N, w AA DD, wa AA, wd DD, c N, s N, sync, rd, vol I HH, irq 0|1,
//   mark TEXT ("mark B ..." opens a block and stops the stream, "mark rst" after the reset of the block starts it), rec 0|1.
// Clocks per cen: environment RMOPL_CPC (default 2).
#include "Vrm_top_opl.h"
#include "verilated.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

double sc_time_stamp() { return 0; }
static int CPC = 2;

static uint32_t crc_tab[256];
static void crc_init() { for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : (c >> 1); crc_tab[i] = c; } }
struct Crc { uint32_t c = 0xFFFFFFFFu; uint64_t n = 0; void add(const char* s) { for (; *s; s++) c = crc_tab[(c ^ (uint8_t)*s) & 0xFF] ^ (c >> 8); n++; } uint32_t get() const { return c ^ 0xFFFFFFFFu; } };

struct Bench {
    Vrm_top_opl* m = nullptr; uint64_t cens = 0, nsmp = 0; bool smp_seen = false;
    bool on = false, rec = true, irqlog = false; int irq_prev[2] = {-1, -1}; Crc crc[2];
    std::vector<int> hist[2]; bool keep = false;               // samples kept for the numeric checks
    int q[2] = {0, 0};                                         // sample strobes of the previous clock
    void init() {
        if (m) delete m;
        m = new Vrm_top_opl; m->clk = 0; m->rst = 0; m->cen = 0; m->din = 0; m->a0 = 0; m->cs_n = 1; m->wr_n = 1;
        for (int i = 0; i < 4; i++) m->vol[i] = (i == 3) ? 0x1010u : 0x10101010u;
        m->ss_addr = 0; m->ss_wdata = 0; m->ss_we = 0;
        m->eval(); cens = 0; nsmp = 0; on = false; rec = true; irqlog = false; irq_prev[0] = irq_prev[1] = -1; crc[0] = Crc(); crc[1] = Crc();
        hist[0].clear(); hist[1].clear(); q[0] = q[1] = 0;
    }
    int snd(int c) const { return c ? (int)(int16_t)m->d2_snd : (int)(int16_t)m->d1_snd; }
    int irq(int c) const { return c ? m->d2_irq_n : m->d1_irq_n; }
    int dout(int c) const { return c ? m->d2_dout : m->d1_dout; }
    void ev(int c, const char* s) { if (on) crc[c].add(s); }
    void cen1() {
        bool s[2] = {false, false};
        for (int i = 0; i < CPC; i++) {
            m->clk = 0; m->eval(); m->cen = (i == 0); m->clk = 1; m->eval();
            if (m->d1_sample && !q[0]) s[0] = true;
            if (m->d2_sample && !q[1]) s[1] = true;
            q[0] = m->d1_sample; q[1] = m->d2_sample;
        }
        cens++;
        char b[64];
        for (int c = 0; c < 2; c++) if (s[c]) {
            if (rec) { snprintf(b, sizeof b, "S %llu %d\n", (unsigned long long)cens, snd(c)); ev(c, b); }
            if (keep) hist[c].push_back(snd(c));
        }
        if (s[1]) { smp_seen = true; nsmp++; }
        if (irqlog) for (int c = 0; c < 2; c++) if (irq(c) != irq_prev[c]) { snprintf(b, sizeof b, "I %llu %d\n", (unsigned long long)cens, irq(c)); ev(c, b); irq_prev[c] = irq(c); }
    }
    void cen_n(unsigned n) { for (unsigned i = 0; i < n; i++) cen1(); }
    void bus(int a0, int v) { m->a0 = a0; m->din = v; m->cs_n = 0; m->wr_n = 0; cen1(); m->cs_n = 1; m->wr_n = 1; }
    void wr(int a, int d) { bus(0, a); cen_n(16); bus(1, d); cen_n(88); }
    void reset() { m->rst = 1; cen_n(200); m->rst = 0; cen_n(8); }
    void smp_n(unsigned n) { uint64_t t = nsmp + n, g = 0; while (nsmp < t && g++ < 200ull * n + 100000) cen1(); }
    int rd(int c) { m->a0 = 0; m->cs_n = 0; m->wr_n = 1; cen1(); int v = dout(c); m->cs_n = 1; return v; }
    // one script; returns the number of invalid lines (-1: file not found)
    int run(const char* path) {
        FILE* in = fopen(path, "r"); if (!in) return -1;
        init(); char line[512]; int bad = 0;
        while (fgets(line, sizeof line, in)) {
            char* h = strchr(line, '#'); if (h) *h = 0;
            char cmd[32]; unsigned a = 0, b = 0;
            if (sscanf(line, "%31s", cmd) != 1) continue;
            std::string c(cmd);
            if (c == "rst") { sscanf(line, "%*s %u", &a); m->rst = 1; cen_n(a); m->rst = 0; cen_n(8); }
            else if (c == "w") { if (sscanf(line, "%*s %x %x", &a, &b) != 2) { bad++; continue; } wr((int)a, (int)b); }
            else if (c == "wa") { sscanf(line, "%*s %x", &a); bus(0, (int)a); }
            else if (c == "wd") { sscanf(line, "%*s %x", &a); bus(1, (int)a); }
            else if (c == "c") { sscanf(line, "%*s %u", &a); cen_n(a); }
            else if (c == "s") { sscanf(line, "%*s %u", &a); smp_n(a); }
            else if (c == "sync") { smp_seen = false; uint64_t g = 0; while (!smp_seen && g++ < 100000) cen1(); }
            else if (c == "rd") {
                m->a0 = 0; m->cs_n = 0; m->wr_n = 1; cen1();
                for (int k = 0; k < 2; k++) { char t[64]; snprintf(t, sizeof t, "R %llu %02X\n", (unsigned long long)cens, dout(k)); ev(k, t); }
                m->cs_n = 1;
            }
            else if (c == "vol") { if (sscanf(line, "%*s %u %x", &a, &b) != 2 || a > 13) { bad++; continue; } m->vol[a / 4] = (m->vol[a / 4] & ~(0xFFu << (8 * (a % 4)))) | ((b & 0xFFu) << (8 * (a % 4))); }
            else if (c == "rec") { sscanf(line, "%*s %u", &a); rec = a != 0; }
            else if (c == "irq") { sscanf(line, "%*s %u", &a); irqlog = a != 0; irq_prev[0] = irq_prev[1] = -1; }
            else if (c == "mark") { char t[32] = ""; sscanf(line, "%*s %31s", t); if (!strcmp(t, "rst")) on = true; else if (!strcmp(t, "B")) on = false; }
            else bad++;
        }
        fclose(in); return bad;
    }
};

static int g_fail = 0, g_tests = 0;
static void check(bool ok, const char* name, const char* fmt, long long a, long long b) {
    g_tests++; if (!ok) g_fail++;
    printf("%-4s %-58s ", ok ? "ok" : "FAIL", name); printf(fmt, a, b); printf("\n");
}

// ---------------------------------------------------------------- numbers
// The points where the core follows the Yamaha manual. The envelope is observed through a full-scale carrier (channel 0,
// operator 2, MULTI 15): the output is 0 or -1 once the attenuation reaches 768 envelope steps (72 dB; one step = 0.09375 dB), so
// the number of samples from the event to the last sample outside 0 / -1 is 768 / (steps per sample), within half a period of the tone.
static int fall_time(Bench& b, int c, int blk, int F, int ksr, int nts, int dr, int sl, int rr, bool release) {
    b.init(); b.reset(); b.wr(0x08, nts << 6);
    b.wr(0x20, 0x21); b.wr(0x40, 0x3F); b.wr(0x60, 0x00); b.wr(0x80, 0x0F);
    b.wr(0x23, 0x20 | (ksr << 4) | 0x0F); b.wr(0x43, 0x00); b.wr(0x63, 0xF0 | dr); b.wr(0x83, (sl << 4) | rr);
    b.wr(0xC0, 0x00); b.wr(0xA0, F & 255);
    if (release) { b.wr(0xB0, 0x20 | (blk << 2) | (F >> 8)); b.smp_n(60); }
    b.wr(0xB0, (release ? 0x00 : 0x20) | (blk << 2) | (F >> 8));
    b.hist[c].clear(); b.keep = true; b.smp_n(1300); b.keep = false;
    int last = -1; for (size_t i = 0; i < b.hist[c].size(); i++) { int v = b.hist[c][i]; if (v > 0 || v < -1) last = (int)i; }
    return last + 1;
}
static void manual(Bench& b) {
    static const char* NM[2] = {"YM3526", "YM3812"}; char nm[120];
    for (int c = 0; c < 2; c++) {
        // Table 3-6, decay at rates 48..63: 1, 2, 4, 8 steps per sample at 48, 52, 56, 60 and x 5/4, 6/4, 7/4 in between; all the
        // rates through KSR 0 (Rks = N / 4, N = 2 x block + F-number bit): blocks 1, 3, 5, 7 with F-number 3FF give Rks 0..3
        for (int k = 0; k < 4; k++) for (int r4 = 12; r4 <= 15; r4++) {
            int blk = 1 + 2 * k, rate = 4 * r4 + k; int num = (rate >= 60) ? 32 : (4 + (rate & 3)) << ((rate - 48) >> 2);    // steps per 4 samples
            int exp = (768 * 4 + num - 1) / num, tol = 6 + exp / 40 + (k == 0 ? 17 : 0);
            int t = fall_time(b, c, blk, 0x3FF, 0, 0, 0, 0, r4, true);
            snprintf(nm, sizeof nm, "%s release, rate %d (RR %d, block %d, KSR 0): samples to -72 dB", NM[c], rate, r4, blk);
            check(t >= exp - tol && t <= exp + tol, nm, "%lld (expected %lld)", t, exp);
        }
        // Table 3-2 and NOTE SEL (p. 13-14): KSR 1 -> Rks = N; N = 2 x block + second F-number bit (NOTE SEL 0) or first (NOTE SEL 1)
        for (int v = 0; v < 4; v++) {
            int F = (v & 1) ? 0x2FF : 0x1FF, nts = v >> 1; int fbit = nts ? (F >> 9) & 1 : (F >> 8) & 1; int rate = 44 + 2 + fbit;
            int exp = (768 * 8 + (4 + (rate & 3)) - 1) / (4 + (rate & 3)), tol = 36 + 4;
            int t = fall_time(b, c, 1, F, 1, nts, 0, 0, 11, true);
            snprintf(nm, sizeof nm, "%s key scaling, F-number %03X NOTE SEL %d KSR 1 (rate %d)", NM[c], F, nts, rate);
            check(t >= exp - tol && t <= exp + tol, nm, "%lld (expected %lld)", t, exp);
        }
        // p. 17: the decay has the same times (DR 12 down to SL 15, from the key-on), and RR 0 does not release
        { int t = fall_time(b, c, 1, 0x3FF, 0, 0, 12, 15, 15, false); snprintf(nm, sizeof nm, "%s decay, rate 48 (DR 12, block 1): samples to -72 dB", NM[c]); check(t >= 768 - 25 && t <= 768 + 25, nm, "%lld (expected %lld)", t, 768); }
        { int t = fall_time(b, c, 1, 0x3FF, 0, 0, 0, 0, 0, true); snprintf(nm, sizeof nm, "%s RR 0: no release (still sounding after 1300 samples)", NM[c]); check(t >= 1290, nm, "%lld (expected %lld)", t, 1300); }
        // Table 3-4 (p. 16): KSL 01 = 3 dB/octave, 10 = 1.5 dB/octave, 11 = 6 dB/octave. At block 7 with F-number 3C0 the
        // 6 dB/octave value is 42 dB, so the three codes must give, sample by sample, the output of TL 28, 14 and 56 with
        // KSL 0 (TL has 0.75 dB steps)
        for (int k = 1; k <= 3; k++) {
            static const int TLQ[4] = {0, 28, 14, 56}; std::vector<int> h[2];
            for (int v = 0; v < 2; v++) {
                b.init(); b.reset();
                b.wr(0x20, 0x21); b.wr(0x40, 0x3F); b.wr(0x60, 0x00); b.wr(0x80, 0x0F);
                b.wr(0x23, 0x21); b.wr(0x43, v ? TLQ[k] : (k << 6)); b.wr(0x63, 0xF0); b.wr(0x83, 0x0F);
                b.wr(0xC0, 0x00); b.wr(0xA0, 0xC0); b.wr(0xB0, 0x20 | (7 << 2) | 3);
                b.smp_n(50); b.hist[c].clear(); b.keep = true; b.smp_n(300); b.keep = false; h[v] = b.hist[c];
            }
            int diff = (h[0].size() == h[1].size()) ? 0 : 1, mx = 0;
            for (size_t i = 0; i < h[0].size() && i < h[1].size(); i++) { if (h[0][i] != h[1][i]) diff++; if (h[0][i] > mx) mx = h[0][i]; }
            snprintf(nm, sizeof nm, "%s KSL %d (%s dB/octave), block 7, F-number 3C0 = TL %d", NM[c], k, k == 1 ? "3" : k == 2 ? "1.5" : "6", TLQ[k]);
            check(diff == 0 && mx > 0, nm, "%lld different samples of 300, peak %lld", diff, mx);
        }
        // Table 3-8 (p. 21): FB 1..7 = pi/16 .. 4 pi for a full-scale output, that is the phase of operator 1 receives the sum
        // of its last two outputs >> (9 - FB) (1024 = one period). Operator 1 alone at full level (CON 1; operator 2 never
        // attacks and gives 0 in its positive half, -1 in the negative one), one phase step per sample. The sine is first read
        // from the chip with FB 0; then, with every FB, each sample must be the sine at phase + feedback, the feedback computed
        // from the two samples before it, for exactly one position of the two operators. The same search with the sum
        // >> (10 - FB), the scale of the reference, must find no position
        {
            auto cap = [&](int fb, unsigned n) {
                b.init(); b.reset();
                b.wr(0x20, 0x21); b.wr(0x40, 0x00); b.wr(0x60, 0xF0); b.wr(0x80, 0x0F);
                b.wr(0x23, 0x21); b.wr(0x43, 0x3F); b.wr(0x63, 0x00); b.wr(0x83, 0x0F);
                b.wr(0xC0, (fb << 1) | 1); b.wr(0xA0, 0x00); b.wr(0xB0, 0x20 | (1 << 2) | 2);
                b.smp_n(100); b.hist[c].clear(); b.keep = true; b.smp_n(n); b.keep = false; return b.hist[c];
            };
            std::vector<int> t = cap(0, 2200); static int S[1024]; bool tab = t.size() >= 2200; size_t n0 = 0;
            for (size_t i = 0; tab && i + 1024 < t.size(); i++) if (t[i] != t[i + 1024]) tab = false;
            for (size_t i = 1; tab && i < 1100; i++) if (t[i - 1] < -1 && t[i] > 0) { n0 = i; break; }
            if (n0 == 0) tab = false;
            for (int i = 0; tab && i < 256; i++) {                     // the -1 of operator 2 can fall on one end only
                int a = t[n0 + i], d = t[n0 + 511 - i], s = a > d ? a : d;
                S[i] = S[511 - i] = s; S[512 + i] = S[1023 - i] = -s - 1;
            }
            snprintf(nm, sizeof nm, "%s sine read from the chip (FB 0): period 1024 samples, peak", NM[c]);
            check(tab && S[255] == 4084, nm, "%lld (expected %lld)", tab ? S[255] : -1, 4084);
            for (int fb = 1; tab && fb <= 7; fb++) {
                std::vector<int> h = cap(fb, 1500); int found[2] = {0, 0};
                for (int sc = 0; sc < 2; sc++) {                       // 0: the manual, 1: the scale of the reference
                    const int sh = 9 - fb + sc;
                    for (int p0 = 0; p0 < 1024; p0++) for (int q0 = 0; q0 < 1024; q0++) {
                        bool ok = h.size() >= 1500;
                        for (size_t n = 2; ok && n < h.size(); n++) {
                            const int z0 = (((q0 + (int)n) & 1023) >= 512) ? -1 : 0, z1 = (((q0 + (int)n - 1) & 1023) >= 512) ? -1 : 0,
                                      z2 = (((q0 + (int)n - 2) & 1023) >= 512) ? -1 : 0;
                            const int f = ((h[n - 1] - z1) + (h[n - 2] - z2)) >> sh;
                            ok = (h[n] - z0) == S[(p0 + (int)n + f) & 1023];
                        }
                        if (ok) found[sc]++;
                    }
                }
                snprintf(nm, sizeof nm, "%s feedback %d: sum of the last two outputs >> %d", NM[c], fb, 9 - fb);
                check(found[0] == 1 && found[1] == 0, nm, "positions that fit: %lld (expected 1); with the scale of the reference: %lld", found[0], found[1]);
            }
        }
        // CSM (p. 13): with every channel keyed off, each overflow of timer 1 keys every slot on for one sample
        for (int csm = 0; csm < 2; csm++) {
            b.init(); b.reset();
            b.wr(0x20, 0x21); b.wr(0x40, 0x3F); b.wr(0x60, 0x00); b.wr(0x80, 0x0F);
            b.wr(0x23, 0x2F); b.wr(0x43, 0x00); b.wr(0x63, 0xF0); b.wr(0x83, 0x06);
            b.wr(0xC0, 0x00); b.wr(0xA0, 0xFF); b.wr(0xB0, (5 << 2) | 3);
            b.wr(0x08, csm << 7); b.wr(0x02, 0xF0); b.wr(0x04, 0x41);              // timer 1 every 64 samples, its interrupt masked
            b.hist[c].clear(); b.keep = true; b.smp_n(600); b.keep = false;
            int mx = 0; for (int v : b.hist[c]) { int a = v < 0 ? -v : v; if (a > mx) mx = a; }
            snprintf(nm, sizeof nm, "%s CSM %d, no key-on written: peak", NM[c], csm);
            if (csm) check(mx >= 4000, nm, "%lld (expected at least %lld)", mx, 4000); else check(mx <= 1, nm, "%lld (expected at most %lld)", mx, 1);
        }
    }
}
static void numbers() {
    Bench b; static const char* NM[2] = {"YM3526", "YM3812"}; char nm[96];
    // sample period: 72 cen (fM / 72: 49716 Hz at 3.579545 MHz)
    b.init(); b.reset();
    { uint64_t c0 = 0, c1 = 0; b.smp_n(1); c0 = b.cens; b.smp_n(100); c1 = b.cens; check(c1 - c0 == 7200, "sample period (cen per 100 samples)", "%lld (expected %lld)", (long long)(c1 - c0), 7200); }
    for (int c = 0; c < 2; c++) {
        // timers: period (256 - N) * 4 * 72 cen for timer 1 (80 us steps) and (256 - N) * 16 * 72 cen for timer 2 (320 us steps)
        for (int t = 1; t <= 2; t++) {
            int N = (t == 1) ? 200 : 250; long long per = (256 - N) * (t == 1 ? 288 : 1152);
            b.init(); b.reset(); b.wr(t == 1 ? 0x02 : 0x03, N); b.wr(0x04, t == 1 ? 0x01 : 0x02);
            uint64_t e[3]; bool ok = true;
            for (int k = 0; k < 3; k++) {
                uint64_t g = 0; while (b.irq(c) && g++ < 4000000) b.cen1();
                e[k] = b.cens; ok = ok && g < 4000000;
                if (k == 0) { int st = b.rd(c); snprintf(nm, sizeof nm, "%s timer %d status after overflow", NM[c], t); check(st == (t == 1 ? 0xC6 : 0xA6), nm, "%02llX (expected %02llX)", st, t == 1 ? 0xC6 : 0xA6); }
                b.bus(0, 0x04); b.cen_n(16); b.bus(1, 0x80);                 // clear the flags: the timer keeps running
                g = 0; while (!b.irq(c) && g++ < 1000) b.cen1();
            }
            snprintf(nm, sizeof nm, "%s timer %d period (cen)", NM[c], t);
            check(ok && (long long)(e[2] - e[1]) == per, nm, "%lld (expected %lld)", (long long)(e[2] - e[1]), per);
            { int st = b.rd(c); snprintf(nm, sizeof nm, "%s status with no flag", NM[c]); if (t == 1) check(st == 0x06, nm, "%02llX (expected %02llX)", st, 0x06); }
        }
        // tone: F-number 512, block 4, MULTI 1 -> 128 samples per period (fM / 72 / 128 = 388.4 Hz); TL 0, full sine: +4084 / -4085
        b.init(); b.reset();
        b.wr(0x20, 0x21); b.wr(0x40, 0x3F); b.wr(0x60, 0x00); b.wr(0x80, 0x0F);             // operator 1 silent
        b.wr(0x23, 0x21); b.wr(0x43, 0x00); b.wr(0x63, 0xF0); b.wr(0x83, 0x0F);             // operator 2: sustained, instant attack
        b.wr(0xC0, 0x00); b.wr(0xA0, 0x00); b.wr(0xB0, 0x20 | (4 << 2) | 2);
        b.smp_n(50); b.keep = true; b.smp_n(600); b.keep = false;
        {
            std::vector<int>& h = b.hist[c]; bool per = h.size() >= 512; int mx = -99999, mn = 99999; int ch = 0;
            for (size_t i = 0; i + 128 < h.size(); i++) if (h[i] != h[i + 128]) per = false;
            for (size_t i = 0; i < h.size(); i++) { if (h[i] > mx) mx = h[i]; if (h[i] < mn) mn = h[i]; }
            for (size_t i = 1; i < 129 && i < h.size(); i++) if ((h[i - 1] < 0) != (h[i] < 0)) ch++;
            snprintf(nm, sizeof nm, "%s tone period 128 samples, one cycle per period", NM[c]); check(per && ch == 2, nm, "periodic %lld, sign changes %lld", per, ch);
            snprintf(nm, sizeof nm, "%s full-scale positive peak", NM[c]); check(mx == 4084, nm, "%lld (expected %lld)", mx, 4084);
            snprintf(nm, sizeof nm, "%s full-scale negative peak", NM[c]); check(mn == -4085, nm, "%lld (expected %lld)", mn, -4085);
        }
        // key-off with RR 15: silent (0 or -1) well within 100 samples
        b.wr(0xB0, (4 << 2) | 2); b.smp_n(100); b.hist[c].clear(); b.keep = true; b.smp_n(200); b.keep = false;
        { int mx = 0; for (int v : b.hist[c]) { int a = v < 0 ? -v : v; if (a > mx) mx = a; } snprintf(nm, sizeof nm, "%s silent after key-off", NM[c]); check(mx <= 1, nm, "largest magnitude %lld (limit %lld)", mx, 1); }
        // waveform select: half sine on the YM3812 (no negative half), ignored by the YM3526
        b.init(); b.reset(); b.wr(0x01, 0x20);
        b.wr(0x20, 0x21); b.wr(0x40, 0x3F); b.wr(0x60, 0x00); b.wr(0x80, 0x0F);
        b.wr(0x23, 0x21); b.wr(0x43, 0x00); b.wr(0x63, 0xF0); b.wr(0x83, 0x0F); b.wr(0xE3, 0x01);
        b.wr(0xC0, 0x00); b.wr(0xA0, 0x00); b.wr(0xB0, 0x20 | (4 << 2) | 2);
        b.smp_n(50); b.keep = true; b.smp_n(300); b.keep = false;
        { int mn = 99999; for (int v : b.hist[c]) if (v < mn) mn = v; snprintf(nm, sizeof nm, "%s waveform 1 (half sine): negative peak", NM[c]); check(mn == (c ? 0 : -4085), nm, "%lld (expected %lld)", mn, c ? 0 : -4085); }
    }
    manual(b);
    delete b.m;
}

// ---------------------------------------------------------------- save state
struct Ss {
    Vrm_top_opl* m = nullptr; int k = 0; int chip = 2;
    void init() {
        m = new Vrm_top_opl; m->clk = 0; m->rst = 0; m->cen = 0; m->din = 0; m->a0 = 0; m->cs_n = 1; m->wr_n = 1;
        m->ss_addr = 0; m->ss_wdata = 0; m->ss_we = 0;
        // all the volumes different (8 + 3 k for voice k), so that the volume registers too change from one slot to the next
        for (int i = 0; i < 4; i++) { uint32_t w = 0; for (int j = 0; j < 4 && 4 * i + j < 14; j++) w |= (uint32_t)(8 + 3 * (4 * i + j)) << (8 * j); m->vol[i] = w; }
        m->eval();
    }
    void clk1(bool cen) { m->clk = 0; m->eval(); m->cen = cen; m->clk = 1; m->eval(); }
    void step() { clk1(k == 0); k = (k + 1) % CPC; }                      // one clock; the cen is the first clock of every group of CPC
    void idle(int n) { for (int i = 0; i < n; i++) clk1(false); }         // chip stopped
    void cen_n(int n) { for (int i = 0; i < n * CPC; i++) step(); }
    void bus(int a0, int d) { m->a0 = a0; m->din = d; m->cs_n = 0; m->wr_n = 0; cen_n(1); m->cs_n = 1; m->wr_n = 1; }
    void wr(int reg, int val) { bus(0, reg); cen_n(16); bus(1, val); cen_n(88); }
    void reset() { m->rst = 1; cen_n(200); m->rst = 0; cen_n(8); }
    int snd() const { return chip == 1 ? (int)(int16_t)m->d1_snd : (int)(int16_t)m->d2_snd; }
    int smp() const { return chip == 1 ? m->d1_sample : m->d2_sample; }
    int dout() const { return chip == 1 ? m->d1_dout : m->d2_dout; }
    int irq() const { return chip == 1 ? m->d1_irq_n : m->d2_irq_n; }
    uint32_t ssr() const { return chip == 1 ? m->d1_ss_rdata : m->d2_ss_rdata; }
};
static const int SS_OFFS[18] = {0, 1, 2, 3, 4, 5, 8, 9, 10, 11, 12, 13, 16, 17, 18, 19, 20, 21};
static uint32_t g_lcg;
static int rnd(int n) { g_lcg = g_lcg * 1664525u + 1013904223u; return (int)((g_lcg >> 8) % (uint32_t)n); }
static void ss_prog(Ss& b, uint32_t seed, int frames) {
    g_lcg = seed; b.reset();
    b.wr(0x01, 0x20); b.wr(0x08, rnd(4) << 6); b.wr(0xBD, 0x20 | (rnd(4) << 6) | rnd(32));
    for (int s = 0; s < 18; s++) {
        int o = SS_OFFS[s];
        b.wr(0x20 + o, rnd(256)); b.wr(0x40 + o, (rnd(4) << 6) | rnd(24)); b.wr(0x60 + o, ((8 + rnd(8)) << 4) | (1 + rnd(4)));
        b.wr(0x80 + o, (rnd(16) << 4) | (1 + rnd(4))); b.wr(0xE0 + o, rnd(4));
    }
    for (int c = 0; c < 9; c++) { b.wr(0xC0 + c, rnd(16)); b.wr(0xA0 + c, rnd(256)); b.wr(0xB0 + c, 0x20 | rnd(32)); }
    b.wr(0x02, 0xF0 + rnd(16)); b.wr(0x03, 0xFC + rnd(4)); b.wr(0x04, 0x03);
    b.cen_n(72 * frames + rnd(72));
}
// the words of the save state: all those that exist (a word that does not exist reads back zero after a write of all ones).
// State structure from $000, operator registers from $100 (two parts per slot; on the YM3526 the second one, the waveform, does
// not exist), channel registers from $140, phase from $160, envelope from $180, feedback history from $1A0, bus front end and
// volume registers from $1C0 (docs/10-opl-design.md section 9); slots and channels that do not exist are not saved
static std::vector<int> ss_addrs(int chip) {
    Ss P; P.chip = chip; P.init(); P.reset(); P.idle(50); std::vector<int> v;
    for (int a = 0; a < 1024; a++) {
        if (a >= 0x100 && a < 0x140 && a - 0x100 >= 36) continue;
        if (a >= 0x140 && a < 0x1C0) { int lim = ((a & 0x1E0) == 0x140 || (a & 0x1E0) == 0x1A0) ? 9 : 18; if ((a & 0x1F) >= lim) continue; }
        P.m->ss_addr = a; P.m->ss_wdata = 0xFFFFFFFFu; P.m->ss_we = 1; P.idle(1); P.m->ss_we = 0; P.idle(11);
        if (P.ssr() != 0) v.push_back(a);
    }
    delete P.m; return v;
}
// one run: true if the load and the tail are identical; skip = address left out of the load (-1 = none)
static bool ss_run(int chip, int skip, const std::vector<int>& addrs, int sc, bool verbose) {
    Ss A; A.chip = chip; A.init(); ss_prog(A, 0x00012345u + 977u * (uint32_t)sc, 400); A.cen_n(sc & 3);
    A.bus(0, 0x43); A.cen_n(3); A.bus(1, 0x15); A.cen_n(5);            // operator write still pending
    if (CPC > 1) { A.step(); A.m->a0 = 0; A.m->din = 0x63; A.m->cs_n = 0; A.m->wr_n = 0; A.step(); A.m->cs_n = 1; A.m->wr_n = 1; }   // pulse on a clock without cen
    A.idle(300);
    std::vector<uint32_t> vals;
    for (int a : addrs) { A.m->ss_addr = a; A.idle(12); vals.push_back(A.ssr()); }
    A.m->ss_addr = 0;
    Ss N; N.chip = chip; N.init(); ss_prog(N, 0x9E3779B9u + 31u * (uint32_t)sc, 300); N.step(); N.idle(100);
    for (size_t i = 0; i < addrs.size(); i++) {
        if (addrs[i] == skip) continue;
        N.m->ss_addr = addrs[i]; N.m->ss_wdata = vals[i]; N.m->ss_we = 1; N.idle(1); N.m->ss_we = 0; N.idle(11);
    }
    N.m->ss_addr = 0; N.m->din = A.m->din; N.m->a0 = A.m->a0; N.m->cs_n = A.m->cs_n; N.m->wr_n = A.m->wr_n;
    N.idle(20); A.idle(20);
    int nrd = 0;
    for (size_t i = 0; i < addrs.size(); i++) {
        N.m->ss_addr = addrs[i]; N.idle(12);
        if (addrs[i] == skip) continue;
        if (N.ssr() != vals[i]) { nrd++; if (verbose && nrd <= 8) printf("     read-back differs: address %03X saved %08X read %08X\n", addrs[i], vals[i], N.ssr()); }
    }
    N.m->ss_addr = 0; N.idle(20); A.idle(20);
    uint64_t ncmp = 0, ndiff = 0; N.k = A.k;
    auto both_step = [&]() {
        N.m->din = A.m->din; N.m->a0 = A.m->a0; N.m->cs_n = A.m->cs_n; N.m->wr_n = A.m->wr_n; N.m->rst = A.m->rst;
        A.step(); N.step(); ncmp++;
        if (N.snd() != A.snd() || N.smp() != A.smp() || N.dout() != A.dout() || N.irq() != A.irq()) ndiff++;
    };
    auto both_cen = [&](int n) { for (int i = 0; i < n * CPC; i++) both_step(); };
    auto both_bus = [&](int a0, int d) { while (A.k != 0) both_step(); A.m->a0 = a0; A.m->din = d; A.m->cs_n = 0; A.m->wr_n = 0; both_cen(1); A.m->cs_n = 1; A.m->wr_n = 1; };
    auto both_wr = [&](int reg, int val) { both_bus(0, reg); both_cen(16); both_bus(1, val); both_cen(88); };
    auto both_rd = [&]() { while (A.k != 0) both_step(); A.m->a0 = 0; A.m->cs_n = 0; A.m->wr_n = 1; both_cen(2); A.m->cs_n = 1; both_cen(2); };
    both_cen(2);                                                       // the waiting write pulse takes its cen
    both_bus(1, 0xF5);                                                 // data without address: it goes to the register of the address that was waiting
    both_cen(72 * 40); both_rd();
    both_wr(0xB0, 0x0A); both_wr(0xB4, 0x11); if (!(sc & 4)) both_wr(0xBD, 0xFF);       // scenarios 4-7: the rhythm voices are not keyed again
    both_cen(72 * 300);
    both_wr(0x04, 0x80); both_rd(); both_wr(0xB0, 0x2A); if (!(sc & 4)) both_wr(0xBD, 0x00); both_wr(0x04, 0x63);
    both_cen(72 * 400); both_rd();
    bool ok = (ndiff == 0 && nrd == 0);
    if (verbose) {
        char nm[96]; snprintf(nm, sizeof nm, "%s save state, scenario %d: read-back and tail", chip == 1 ? "YM3526" : "YM3812", sc);
        check(ok, nm, "%lld clocks compared, %lld different", (long long)ncmp, (long long)ndiff);
    }
    delete A.m; delete N.m;
    return ok;
}
static void savestate() {
    const int NSC = 8;
    for (int chip = 1; chip <= 2; chip++) {
        std::vector<int> addrs = ss_addrs(chip);
        bool ok = true; for (int sc = 0; sc < NSC; sc++) ok = ss_run(chip, -1, addrs, sc, true) && ok;
        int det = 0; std::string miss;
        if (ok) for (int a : addrs) {
            bool d = false;
            for (int sc = 0; sc < NSC && !d; sc++) if (!ss_run(chip, a, addrs, sc, false)) d = true;
            if (d) det++; else { char b[8]; snprintf(b, sizeof b, " %03X", a); miss += b; }
        }
        char nm[96]; snprintf(nm, sizeof nm, "%s save state: words detected when left out", chip == 1 ? "YM3526" : "YM3812");
        check(ok && det == (int)addrs.size(), nm, "%lld of %lld", det, (long long)addrs.size());
        if (!miss.empty()) printf("     not detected:%s\n", miss.c_str());
    }
}

// ---------------------------------------------------------------- vectors
static void vectors(const std::string& dir) {
    FILE* f = fopen((dir + "/expected.txt").c_str(), "r");
    if (!f) { printf("FAIL %s/expected.txt not found\n", dir.c_str()); g_fail++; g_tests++; return; }
    char line[256]; Bench b;
    while (fgets(line, sizeof line, f)) {
        char name[64]; unsigned long long n1 = 0, n2 = 0; unsigned c1 = 0, c2 = 0;
        if (line[0] == '#' || sscanf(line, "%63s %llu %x %llu %x", name, &n1, &c1, &n2, &c2) != 5) continue;
        int bad = b.run((dir + "/" + name + ".txt").c_str());
        bool ok = bad == 0 && b.crc[0].n == n1 && b.crc[0].get() == c1 && b.crc[1].n == n2 && b.crc[1].get() == c2;
        g_tests++; if (!ok) g_fail++;
        printf("%-4s vector %-12s YM3526 %llu events crc %08X (expected %llu, %08X); YM3812 %llu events crc %08X (expected %llu, %08X)%s\n", ok ? "ok" : "FAIL", name,
            (unsigned long long)b.crc[0].n, b.crc[0].get(), n1, c1, (unsigned long long)b.crc[1].n, b.crc[1].get(), n2, c2, bad ? " [script error]" : "");
    }
    fclose(f); if (b.m) delete b.m;
}

int main(int argc, char** argv) {
    Verilated::commandArgs(argc, argv);
    if (getenv("RMOPL_CPC")) CPC = atoi(getenv("RMOPL_CPC"));
    crc_init();
    std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "numbers") numbers();
    else if (mode == "savestate") savestate();
    else if (mode == "vectors") vectors(argc > 2 ? argv[2] : "opl_vectors");
    else { fprintf(stderr, "usage: Vrm_top_opl numbers | savestate | vectors [vector directory]\n"); return 2; }
    printf("%d checks, %d failed -> %s\n", g_tests, g_fail, g_fail ? "FAIL" : "PASS");
    return g_fail ? 1 : 0;
}
