# 01 — Architecture: one datapath, the state in a bank, the time is there

This document describes the SHAPE of the chip, block by block, with the cost **measured** by
the fitter (Quartus 17.0, Cyclone V 5CSEBA6U23I7, 96 MHz), not estimated. The rules of
behaviour come from docs/02-behaviour.md; the measurement projects are in `quartus/`. The
numbers of the current RTL are in `STATUS.md`.

Ceilings declared at the start, all together: FM section without SSG **ALM ≤ 521 · M10K = 0 ·
DSP ≤ 1 · slack ≥ 0 at 96 MHz · behaviour identical to the reference at every sample**.
Outcome, measured on the whole chip: M10K, DSP, slack and behaviour met; **the area ceiling
is not met** (§9 says why).

## 1. The principle

The chip processes **12 slots per sample, one per tick of the internal clock** (tick = 6 cen
with prescaler /6, 3 with /3, 2 with /2; sample = 12 ticks). At 96 MHz with the chip clock
at 4 MHz a cen is 24 system clocks: **every slot has at least 48 clocks** (worst case, /2)
and 144 with /6. The chip is therefore a **single datapath** (one operator, one phase
generator, one envelope generator, one accumulator) that at every tick reads the state of
the slot from a bank, passes it through a chain of registered stages at 96 MHz and writes it
back. No replica per slot, no multicycle logic: every stage is one short level of logic, and
the timing closes by construction.

The state of the slots sits in **MLAB** (distributed memory in the LABs). Measured in a
dedicated project: 80 bits × 16 words with rotating read-modify-write = **97.3 ALM · 85
registers · 0 M10K · +3.5 ns**, against **326.6 ALM · 685 registers** for the same thing in
flip-flops (12-to-1 read mux and write decoder included). The log-sin and exp tables in
logic = **85 ALM · +5.2 ns** (`quartus/tabtest`).

## 2. The state

### 2.1 Per slot: the bank word

One MLAB of 32 × 140 bits (`rm_bank`): **word A** (address = slot) and **word B** (address =
16 + slot). The bit positions are the `F_*` constants of `rmYM2203_pkg.sv`.

| Word A field | Bits | Written by | Read by |
|---|---|---|---|
| DT/MUL, TL, KS/AR, DR, SR, SL/RR, SSG-EG (registers `$30-$9F`) | 43 | bus, through the pending-write table | PG, EG, operator |
| PG phase, plus the 3-bit clear counter | 20 + 3 | PG | PG, operator |
| envelope: attenuation 10, phase 2, keyed, selected bit, SSG inversion and hold, key-on/off pending 2+2, SSG event kind and counter 2+3 | 30 | EG | EG, operator |
| fnum 11, block 3 (copy of the channel registers taken at the turn), special fnum 11 and block 3 for the CH3 mode | 28 | the turn | PG, EG |
| AM bit of the LFO (six-channel models) | 1 | bus | operator |

| Word B field | Bits | Meaning |
|---|---|---|
| `MOD0` | 14 | output of the operator in the last round |
| `MOD1` | 14 | output one round before |
| `MOD2` | 14 | output two rounds before (six-channel models only: S3 <- S1 in algorithm 5; zero with three channels) |

Only the low bits of the modulator outputs are needed for the modulation (`idx += sum >> 1`
modulo 1024); the feedback of S1 uses `(o1[n-1] + o1[n-2]) >> (10 - FB)` and wants the whole
14 bits.

Depth 16 of the 2203 uses half of the native 32 × 20 MLAB configuration (7 LABs = 70 ALM of
memory plus the 140-bit read register); a six-channel model uses the same 7 LABs at depth 32
(**measured: 100.0 -> 101.6 ALM, +1.6**: the depth is free up to 32). A narrower
organisation (64 × 10, 4 accesses per slot) would save 30 ALM of memory but needs a 4-to-1
write mux on 40 bits (~40 ALM): not worth it, not compiled.

### 2.2 Global (flip-flops)

| Block | Bits |
|---|---|
| sequence: cen divider, tick, phase in the sample, prescaler | ~22 |
| EG counter: 15-bit linear counter plus the round phase (mod 3) | 17 |
| timer A: load 10, counter 10, flag; timer B: load 8, counter 8, prescaler 4, flag; enables and loads | 46 |
| bus: address latch 8, busy, key-on buffer (channel, operators, values), CH3 mode | ~45 |
| channel registers: fnum/block/high-byte latch per channel and for the three CH3 indices | 120 |
| pending-write table: 4 entries (valid, kind, slot, data, count, "from before the reset") | ~100 |
| I/O ports: `$07`, `$0E`, `$0F` | 24 |
| datapath pipeline: phase, index, log-sin, attenuation, exp, shift, sign, increment, accumulator, output | ~150 |

### 2.3 Derived, not stored

Key code (from fnum/block), rate (from R, key code and KS), the mask of the EG counter,
the pattern index, the SL level, the sign and the quarter of the sine wave.

## 3. The stream of a slot, clock by clock

Time: T cen per tick (6/3/2), 12 ticks per round; `c = T·tick + cit` is the cen inside the
round, `c = 0` the cen of the rising edge of `snd_sample`. The **turn** of slot k is the cen
(tick k, cit 1): there the key-on and the pending writes are snapshotted (a write seen in
that same cen does not enter), and from there the stream of the slot starts (counter `sus`
= 1 at the internal cen of the turn):

| `sus` | What happens |
|---|---|
| 2..7 | merge of up to three pending writes into their target words (read A, write A the clock after) |
| 8..10 | reads of the B words: the slot (feedback), modulator 1, modulator 2; the modulator sum is formed as they come out |
| 11..18 | word A of the slot on the bank output; PM of the LFO in stages (11..13, six channels) |
| 12..13 | EG: attack rate, sustain rate (one `rm_rate` used three times) |
| 14..17 | EG in four stages: rate and snapshot of the globals · selected bit and increments · the step and the transitions · SSG threshold, key-on/off, output. PG in parallel: increment with detune (14), × MUL in the DSP (15..16), new phase (18, cleared when the clear counter is 1) |
| 19 | write of word A (envelope, phase, counters, copies of fnum) |
| 16..24 | operator: modulator sum or feedback (16), index from the phase just computed (19), log-sin (20), sum with TL, envelope and AM (21), exp base (22), exp sum (23), shift and sign (24) |
| 25 | accumulation if the slot is a carrier; write of word B |
| 26 | close of the sample at the last slot of the round |
| 27..29 | save-state window of the bank (also every 4 clocks when the stream is idle, `sus` 63) |

30 clocks of the 48 available with prescaler /2. **Every stage is one function**: no sum
follows a table in the same clock, and no table follows a sum. The measured critical paths
are inside single stages (the attack shifter plus sum plus clamp of the EG, the 17 × 4
multiplier in the DSP, the 14-18-bit sums), and the pipeline registers sit where they sit for
that reason.

**The stages do not touch the behaviour.** The whole datapath of a slot lives inside its
tick: the results are written back before the end of the tick and consumed (output,
modulators) on cen boundaries. A system clock more or less inside the tick is invisible at
the pins, which change only on cen. The latencies of the envelope and of the registers are
latencies in ROUNDS and in cen, decided by the model of docs/02, not by the number of stages
at 96 MHz.

## 4. Writes of the bus and the key-on: "at the turn of the slot"

A data write to `$30-$B3` goes into a **table of four pending entries** and is merged into
the word of the target slot at a turn, when the word is read and written anyway: no extra
port on the bank. The measured latencies (docs/02, "Latencies per register") are reproduced
by the moment of the merge: each entry is armed at the measured consumption tick (turn + o)
and merges `D = 12·(n-1) - o` ticks later, where n is the number of samples from the write
to the first one that changes:

| Register | TL | AR, DR, SR, RR, DT, SSG-EG | KS, MUL | SL | FB | ALG |
|---|---|---|---|---|---|---|
| D (ticks, 12 slots) | 20 | 23 | 22 | 11 | 12 | 0 |

The bytes with two fields of different latency (`$3x` DT/MUL, `$5x` KS/AR, `$8x` SL/RR,
`$Bx` FB/ALG) take two entries. The class of the register is decoded once, at the write; the
consumption tick and the base of the count are computed from the address ahead of time and
registered (the address is stable for at least one cen before the data arrives): without
this the setup margin of the chip fell to +0.068 ns.

The **key-on** (`$28`) has a single buffer (channel, operators, values), consumed at the turn
of each slot of the channel; any data write replaces it, so a key-on not yet consumed is
lost (measured). The edge, not the level, matters: writing 1 on a slot already on does
nothing. The effect of the key-on on the envelope is three rounds after its registration,
with the phase cleared at the PG of the round +2 (with 24 slots everything is one round
earlier, docs/03-family.md). The **CH3 mode** (`$27`) is snapshotted at the tick after the
turn of the three slots of channel 3 that it affects.

The **fnum/block** registers of the channels and the three special ones of the CH3 mode live
in flip-flops, written at the bus; every slot takes its copy at its own turn (fields `F_FNUM`,
`F_BLK`, `F_FNUM2`, `F_BLK2` of word A) and the PG and EG use the copy from the next round
(from the same round with 24 slots).

## 5. Output

The sum of the carriers of round Y (slots 0..11) passes through the limiter and is emitted at
the falling edge of the sample pulse of round Y+1; `snd_sample` is high for tick 0. The
limiter is one adder: `(x >> 4) + 26250` or `(x >> 4) - 26250 (+1 if the low bits are not
zero)` beyond ±28000 (docs/02, "Output format"). Six-channel models: stereo stage, pan,
9-bit terms and the `16·floor(5·S/4)` law of the 2612, full resolution on the 2610/2608
(docs/03-family.md).

The accumulator and the output are **not cleared by reset**: under reset the operators do
not contribute and the chain keeps flowing (the sample already closed comes out, then the
one in progress with the contributions accumulated before the reset, then zero).

## 6. The top (`rmYM2203.sv`)

Bus registered by one clock; the internal state changes at the clock after the cen. Busy
from the cen of the data write for 32 ticks. `dout` registered and cleared with `cs_n`
high. Timers A and B with the load one step after the write, IRQ with the enable transparent
to the registered bus and the flag reset one clock later. The prescaler is valid from the cen
of the address write (`$2D`: FM /6, SSG /4; `$2E`: /3 and /2; `$2F`: /2 and /1). The SSG is
an instance of `rmYM2149` (`STANDALONE = 0`): its registers are written at the cen of the
bus, with a pending-data window for writes that arrive close together (docs/02, "Close SSG
writes"); `snd` = FM + SSG << 3 in 16 bits with wrap-around; the I/O ports are registered once
on the way out. Save state through `ss_addr/ss_wdata/ss_we/ss_rdata` (docs/06-save-state.md).

## 7. Reset without a mask

The reference prepares the contribution of every slot ahead of time (carriers one cen before
the sum, envelope phase and step ten ticks before, routing twelve ticks before, state twenty
ticks before), and the reset acts at each of those instants (docs/02, "The reset window").
This core computes everything at the turn of the slot; to give the same outputs it keeps the
**history of the reset** sampled at every start of tick (`rh`, 21 flip-flops with 12 slots,
33 with 24) and applies at the turn:

| Condition at the turn | Effect |
|---|---|
| turn under reset (`under`) | carriers chosen with algorithm 0; key-on frozen on the state |
| `rh[10]` | phase at zero; envelope step with the counter at zero |
| `rh[12]` | routing with algorithm 0 and feedback 0 (through the copies cleared by `flush_clr`) |
| `rh[8]` | at the end of the turn word A goes to rest (with the fnum copies of the turn and, out of reset, the registered key-on) |
| `rh[NSLOT + 8]` | the slot is already at rest: normal stream |

The streams do not stop under reset. Three things have a copy that lasts as long as needed:
ALG and FB of the channel (`sh_alg` for the carriers, `sh_algr` and `sh_fb` for the routing,
written together with the bank and read in place of the S4 word), the snapshotted CH3 mode,
and the envelope counter (it keeps counting under reset for the normal turns of the first
ten ticks; at the first clock after the release it restarts from the reset value). The
copies of ALG, FB and mode are cleared 12 ticks after the first sample under reset, or at
the release if that comes first. SSG-EG modes 8 and C with a held note: one extra
contribution (phase zero, attenuation zero) at the turn after the rest, carried by the bit
`F_SIL` of the word at rest.

**Pending writes under reset.** The table is not cleared by the reset. At the start of the
first tick under reset the entries not yet taken (count greater than the delay D of their
field) drop, and the others are marked "from before the reset"; countdown and merge
continue. Such an entry does not merge into a slot already gone to rest (its previous turn
was j ticks ago: at rest if `rh[8 + j]` is set); FB and ALG entries from before the reset do
not merge after `rh[12]`.

**Power-up.** The first tick does not enter the history (`pu_tick`), and for the first six
turns (S1 and S3 of round 0 with 12 slots, `PU_N = 2·NCH`) the output of the operator is
zero, for the modulation memory and for the accumulator: with the bank starting at zero
(attenuation 0, phase 0) the three S4 would give 25 each in the first round, the 75 measured
at the first sample (docs/02).

## 8. The family: channels = depth of the bank

The structure has nothing per slot outside the bank. A six-channel model (24 slots) is the
same datapath with a bank of 32 words (the same 7 LABs), `NCH` as a `generate` parameter
(slot = 4·NCH, 5-bit slot counter, 24 ticks per sample = 144 cen), the LFO under `generate`
(one counter and two small tables: AM on the envelope, PM on the PG increment, plus
AMS/PMS/L/R per channel), and the ADPCM blocks hung on the output under `generate`. Compiling
the 2203 variant none of this exists in the silicon (checked on the cell count:
docs/03-family.md). The time per slot in the 2612 is 6 cen of 7.67 MHz ≈ 75 clocks at 96
MHz: the datapath fits with the same margin.

## 9. Area and timing: how the shape was measured, and why the area ceiling is not met

### 9.1 The structural measurement (2026-09-23/24)

Before the RTL, every block was written as real logic (the functions of docs/02),
instantiated once, driven by LFSRs with **independent stimuli between instances of the same
function** (with the same inputs Quartus merges the common logic and the per-entity numbers
are false: the first compilation gave a masked EG at 54 ALM against 103 for its twin, and
the numbers were thrown away), outputs reduced by XOR into one register per entity. Functional
check BEFORE the measurement (a C++ reference written from the formulas): operator 200,000
vectors, serial operator 25,000, PG 50,000, EG 200,000, limiter 25,000 samples: 0 errors.
Validity control: the tables alone = 80.5 ALM against 85.0 in their own project (−5%,
internal entity without pins): it agrees.

| Entity ("ALMs needed") | ALM v2 | ALM v5 | setup slack v5 |
|---|---|---|---|
| tables (log-sin + exp) | 80.5 | 82.2 | +5.56 |
| operator, barrel shifter, 5 stages | 161.8 | 155.7 | +3.69 |
| **operator, serial shifters** (latency ≤ 33 clocks) | 151.5 | **143.3** | **+5.50** |
| **PG with the multiplier in the DSP** | 47.5 | **45.4** | **+5.50** |
| PG with the multiplier in logic | 75.9 | 69.0 | +4.95 |
| **EG, 4 stages, trailing zeros of the counter** | 103.6 | **96.1** | **+3.41** |
| EG, 4 stages, mask per slot | 108.6 | 103.3 | +3.42 |
| **accumulator with the one-adder limiter** | 43.8 | **33.2** | **+6.47** |
| **control** (bus, busy, prescaler, sequence, timers, key-on, ports, EG counter, pending write) | 103.1 | **106.3** | **+4.74** |
| **bank 130 × 16 in MLAB** | 70.8 | **70.8** | **+3.46** |

Whole project v5: setup +3.414 ns (slow 100 °C), +3.283 (slow −40 °C); hold +0.293; 1 DSP;
0 M10K; 958 registers. Structural sum of the chosen forms: **495 ALM**, against the ceiling
of 521; glue not measured +30..50, measurement-only registers −15..20: estimate 510-530.

Alternatives measured and rejected, so as not to measure them again: the bank in flip-flops
(326.6 against 97.3 ALM); the MUL multiplier in logic (+28 ALM against the DSP, −0.55 ns);
the EG mask with global trailing zeros against the mask per slot (equal in ns, +7 ALM for the
mask per slot); the barrel operator against the serial one (+10 ALM, −1.8 ns); the limiter
with absolute value (+13.7 ALM); the EG combinational in one clock (slack −2.9 ns; two stages:
+1.5; four: +3.4). The exp table in base + delta form (base 32 × 10 bits, delta 256 × 6 bits,
bit-exact by construction) is worth −5.9 ALM and 0 ns: it is in the core.

Two traps noted: without `AUTO_SHIFT_REGISTER_RECOGNITION OFF` Quartus moved a 36-bit
pipeline chain into one M10K; without `AUTO_ROM_RECOGNITION OFF` the log-sin and exp tables end up
in 2 M10K. Since 2026-11-25 both settings are module attributes in the RTL (`altera_attribute` on
`rmYM2203`, `rm_fm`, `rm_bank`, `rm_eg`, `rm_adpcma`, `rm_adpcmb`), so no project setting is needed:
`rmtest` and `rmtest_2610` rebuilt without the two lines in the `.qsf` give 0 M10K. The `romstyle`
attribute alone on the table registers is not enough: Quartus 17 ignores it on the ROMs it infers from
`case` statements (measured: 2 M10K).

### 9.2 The RTL as built, and what it cost

The form of §3 was written around the latencies measured at clock level (docs/02), which
decide the sequence. The whole chip, measured in `quartus/rmtest` (with SSG) and
`quartus/rmtest_fm` (FM alone), 96 MHz, setup at the slow corners 100 °C / −40 °C:

| RTL | What changed | ALM chip | ALM FM | setup chip | setup FM |
|---|---|---|---|---|---|
| `789df615` | first complete RTL | 1339.0 | 1076.8 | +0.839 / +0.636 | +0.837 / +0.707 |
| `d35dbcd5` | word B written at zero outside the 28 output bits; word A fields without readers at zero; the 125-flip-flop latch of word A removed (word A stays on the bank output from clock 12 to 19) | 1290.6 | 1043.3 | +1.171 / +1.008 | +1.387 / +1.231 |
| `d0b55527` | compact pending-write table (class decoded once, one counter per entry) | 1265.7 | 1027.2 | +0.632 / +0.068 | +0.839 / +0.270 |
| `a2842723` | consumption tick and count base computed ahead of the data | 1257.2 | 1031.8 | +1.546 / +1.473 | +1.737 / +1.795 |
| `75c3a01e` | SSG inside the 2203: close writes (pending window) | 1286.9 | — | +1.791 / +1.467 | — |
| `059f0f3d` | reset without a mask: pending table under reset, two copies of ALG, power-up (§7) | 1351.2 | 1067.3 | +1.531 / +1.301 | +1.454 / +0.957 |
| `6c665196` | EG without stage copies (one `rm_rate` used three times, one look-ahead used twice, one adder for the step), compact key-on buffer, modulator sum formed as the B words leave the bank, a single EG counter; then the pending effects registered once and the step addend registered: the stage-3 sum works from registers | see `STATUS.md` | | | |

Then the save state (docs/06-save-state.md: chip 1204.7 -> 2051.9 ALM, its cost being a
selector per loadable register bit plus the read selectors), the six-channel models, the LFO
(71 ALM once staged, docs/03-family.md), the ADPCM sections and the SSG levels from the
datasheet. The numbers of the current RTL for every project are in `STATUS.md`.

**Lesson of the timing.** Removing the stage copies lengthened the path bank -> pending
effects -> step: in the FM-only project the setup fell to −0.001 ns while the chip project
gave +0.420. The slack is read on both projects at every round, and the minimum measured is
the margin declared. The slack oscillates by ±0.5 ns between compilations of almost equal
netlists.

### 9.3 Why the area ceiling is not met with this architecture

The ceiling was set for an implementation that keeps the running state and the tables in
block memory. Here the state is in MLAB (70 ALM) and the tables are in logic (85 ALM): 155
ALM that such an implementation does not pay, and that is the price of M10K = 0. The rest
(bus, timers, sequence, envelope, phase, operator, accumulator, register latencies) spends
about twice the structural estimate of §9.1, and the cause is the **"everything at the
turn"** form: it forces the latencies that in the silicon are positions along a chain to be
rebuilt with a table of pending writes (4 entries, 100 flip-flops plus the decoding) and
with copies (fnum 148 flip-flops, key-on 37), and the reset to be replayed from a history.

**The form that fits (not built).** The reset measurements say where the stages are: the
register latencies measured (TL 20 ticks, rates 23, KS and MUL 22, DT 23, FB 12, ALG 0) are
the same positions. A datapath that computes the state of the slot 20 ticks before the sum,
the phase 10 ticks before and the operator at the turn, with the values in transit kept in
the bank, needs neither the pending-write table nor the reset history: latency and flushing
come out of the position of the stages. It is a rewrite of `rm_fm`, with today's suite as
the judge; the user chose timing margin over area, and that is the state of the core.
