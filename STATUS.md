# Status — rmYamahaFM

Updated 2026-12-15 (release 1.1). Every number below was measured; the RTL tag of each Quartus build is given
where it differs from the current one.

## 1. The models

| `MODEL` | FM channels | Blocks | State | Verification against the reference (private tree) |
|---|---|---|---|---|
| `YM2203` | 3 | SSG, timers, I/O ports, prescaler | complete, on hardware in an arcade core | whole suite identical at every sample except 25 samples after resets shorter than 72 cycles (out of specification); 81 scenarios, 393 M clocks, 87 s |
| `YM2612` | 6 | stereo, LFO, DAC on channel 6 | complete | gate of 38 direct probes identical; save state 774,240 clocks identical with negative controls |
| `YM3438` | 6 | as the 2612 | declared | no reference distinguishes it from the 2612: differences unknown |
| `YM2610` | 4 of 6 (mask) | SSG (U = 8), ADPCM-A, ADPCM-B | complete | 65 probes identical, 6 corner cases declared with their residue, 3 negative controls; save state 377 words |
| `YM2610B` | 6 | as the 2610 without the mask | declared | not measured separately |
| `YM2608` | 6 | SSG, I/O ports, prescaler, rhythm (ROM as an input), ADPCM-B, `$29`/`$110`, status 1 | complete from the manual | no reference exists: 6 probes against this project's YM2610 and the manual, 2 negative controls; save state 379 words |
| `YMF288` | 6 | as the 2608 without ADPCM-B and ports | declared | not measured |
| `YM2151` | 8 | stereo, LFO, noise, timers, CT1/CT2 (no SSG, no ADPCM) | complete, open points declared | docs/07-opm-2151.md §13: probes D1-D44 identical on the RTL of 2026-11-29 except the declared cases; noise block rewritten after that: 28 cases x 2 LFRQ values identical on the current RTL, model of the block 998 runs identical; save state 597 words, 1,337,897 clocks at 96 MHz identical |
| `YM3812`, `YM3526` | 9 (two operators each) | rhythm mode, tremolo, vibrato, timers; waveform select on the YM3812; optional per-voice volume (`HAS_VOL`) | complete | compared at every clock (sample, sample strobe, `irq_n`, `dout`) with the six points of docs/09-opl-behaviour.md §11 switched to the reference (`RM_OPL_REF`): 226 scripts, 8,341 blocks on both models, 0 differences, including the write pulse on each clock of the chip clock period (859 blocks) and the reset released at each of the 72 offsets of the frame; per-voice volume against the volume inputs of the reference, 160 blocks, 0 differences; on the RTL as delivered, 24 random runs that avoid the six points, 0 differences; save state 114 / 96 words (117 / 99 with `HAS_VOL`), every word detected when left out |

## 2. The public bench (`sim/`, Verilator, no external core)

One source, four builds. Every check carries its source (`sim/README.md`). Results of
2026-11-25, on the RTL before the YM2151 was added:

| Model | Checks | Result |
|---|---|---|
| YM2203 | A1-A13, B1-B5, C1-C12, D1-D5, E1, F1-F3, I1-I4 | **43 PASS, 0 FAIL** |
| YM2612 | A1-A2, A6-A10, B1-B5, C1-C5 (no detune), C8-C12, D1-D5, E1, G1-G4, I1-I4 | **36 PASS, 0 FAIL** |
| YM2610 | all of the above with the SSG, G5 (channel mask), H1-H9 | **50 PASS, 0 FAIL** |
| YM2608 | all of the above with ports and prescaler, G5-G6 (SCH, `$110`), H1-H9 (rhythm, ADPCM-B of part 1) | **56 PASS, 0 FAIL** |

The bench was run again on the current RTL on 2026-12-10, after the OPL section was added, with the same results
(43, 36, 50 and 56 PASS, 0 FAIL). What ties the intermediate versions: after the YM2151 was added
(2026-11-27) the private YM2203 suite and the YM2612, YM2610 and YM2608 gates were run with the results
they had before, and from that commit to the current one the C++ Verilator generates for each of the four
models is identical, file for file (paths and line numbers of assertion messages aside). The public bench
has no YM2151 checks.

`make lint`, current RTL, 2026-12-15: no warning on the seven models (2203, 2612, 2610, 2608, 2151, 3812, 3526) with
the waivers of `lint.vlt`.

The OPL models have their own bench (`make test_opl`, `sim/tb_rmopl.cpp`, both chips in one build). Results of
2026-12-15 on the current RTL:

| Part | RTL | Result |
|---|---|---|
| numbers of the manuals (sample period, timers and status, tone, peaks, key-off, waveform select; decay and release at rates 48-63, rate key scaling with NOTE SEL, release = decay, RR 0, CSM; the three KSL codes against the equivalent TL; the feedback of operator 1 at FB 1-7, each sample computed from the two before it) | as delivered | **91 PASS, 0 FAIL** |
| save state (8 scenarios per chip, then every word left out in turn: 99 of 99 on the YM3526, 117 of 117 on the YM3812) | as delivered | **18 PASS, 0 FAIL** |
| vectors recorded from the reference (10 scripts, both chips) | built with `-DRM_OPL_REF` | **10 PASS, 0 FAIL** |

### 2.1 Note on A2 (YM2612, YM2610)

Every check passes on the four models. One check deserves a note:

**A2 — prescaler addresses on the models without prescaler pins.** The YM2612 and YM2610 manuals do
not document `$2D`, `$2E` and `$2F`. The core honours them exactly as the YM2203 does (after `$2F`
the sample period is 48 cen instead of 144, after `$2D` it is 144 again), and the check verifies
that behaviour. It is `[NO MANUFACTURER SOURCE]`, decided on 2026-11-25 and listed in section 4; a
real chip settles it. No program for those chips is known to write the three addresses.

## 3. Size and speed (Quartus 17.0, Cyclone V 5CSEBA6U23I7, 96 MHz, ports registered at the pins)

| Project | Configuration | Build | ALM (chip) | by entity | Registers | M10K | DSP | Setup 100 °C / −40 °C | Hold |
|---|---|---|---|---|---|---|---|---|---|
| `rmtest` | YM2203 with SSG, save state | 2026-11-25 (recognition settings in the source, none in the `.qsf`; tournament selection) | **2086.8** | SSG 480.6, FM section 1404.8 (bank 70.0 MLAB, EG 164.7), top the rest | 1805 | **0** | **1** | **+0.957 / +0.676 ns** | +0.259 |
| `rmtest_noss` | YM2203 with SSG, `HAS_SS = 0` | 2026-11-10 | 1232.4 | SSG 207.9, FM section 930.1 | — | 0 | 1 | +1.503 / +1.286 | — |
| `rmtest_fm` | YM2203 FM only, save state | 2026-10-03 | 1549.6 | — | — | 0 | 1 | +1.319 / +1.142 | +0.259 |
| `rmtest_2612` | YM2612, save state | 2026-10-03 | 2341.1 | — | — | 0 | 1 | +0.688 / +0.656 | +0.255 |
| `rmtest_2610` | YM2610, save state | 2026-11-25 (recognition settings in the source, none in the `.qsf`; tournament selection) | 5559.4 | ADPCM-A 1758.6, SSG 474.1, the rest FM and ADPCM-B | 4950 | **0** | **3** | **+0.795 / +0.375 ns** (the build before the tournament: +0.321 / −0.086; earlier builds +0.750 / +0.490 and +0.041) | +0.247 |
| `rmtest_2610noss` | YM2610, `HAS_SS = 0` | 2026-10-07 | 3019 | chip 2838: ADPCM-A 800, SSG 209 | — | 0 | 3 | +1.063 / +0.626 | +0.241 |
| `rmtest_2608` | YM2608, save state | 2026-10-07 | 5924 | chip 5511: FM ~2300, rhythm 1628, ADPCM-B ~680, SSG 484 | — | 0 | 3 | +0.678 / +0.495 | +0.259 |
| `rmtest_2151` | YM2151 through the `rmYM2151` wrapper, save state | 2026-12-14, release 1.1 (2026-11-29 without the wrapper: 3826.4 (project 4003.5), 3233 registers, +0.866 / +0.814, hold +0.109) | 3834.8 (project 4014) | wrapper 18.9, chip 3815.9, FM section 3643.8 | 3273 | 0 | 1 | +0.538 / +0.751 | +0.223 |

- OPL models, builds of 2026-12-15, after the correction of the KSL codes and of the feedback (recognition settings in
  the source), chip instance: `rmtest_3812` (YM3812, save state) **1409.0** ALM, 977 registers, 0 M10K, 1 DSP, setup
  +1.394 / +1.303 ns, hold +0.330; `rmtest_3526` (YM3526, save state) 1397.9 ALM, 962 registers, +1.189 / +1.468 ns, hold +0.315;
  `rmtest_3812noss` (`HAS_SS = 0`) 715.5 ALM, 815 registers, +1.863 / +1.619 ns; `rmtest_3812vol` (`HAS_VOL = 1`, volumes
  from pins) 1479.4 ALM, 1061 registers, 2 DSP, +0.990 / +0.773 ns; `rmtest_3812volk` (`HAS_VOL = 1`, volumes tied to 1)
  1452.3 ALM, 2 DSP, +1.498 / +1.174 ns. (The builds of 2026-12-10, before the correction: 1401.7, 1390.4, 713.1, 1489.4,
  1454.2 ALM.) The OPN/OPM
  section is not in these netlists; with `HAS_VOL = 0` the volume control costs nothing.
- When the OPL section was added (2026-12-10) the five earlier models were compiled with the RTL before and after, same
  project files: fit reports identical to the last decimal (chip instance 2080.9, 2328.6, 5589.7, 5533.8, 3826.4 ALM for
  the YM2203, YM2612, YM2610, YM2608, YM2151; same registers, same setup and hold slack at both corners). These figures
  are those of the RTL of that day and differ from the rows above where a row was measured on an earlier RTL.
- The save state costs about 854 ALM on the YM2203 (2086.8 against 1232.4, measured in different builds) and about 2540 on the YM2610 (5559.4 against 3019).
- Critical path of the YM2610, 2026-11-25: the build with the settings in the source gave −0.086 ns at −40 °C on
  `k -> ssg_hd_q` (ten LUT levels: the SSG-EG mode of the slot in turn chosen among the pending register writes by
  a serial search for the largest remaining count). The search is now a tournament: the four matches and the six
  pairwise compares in parallel, one AND per entry, the same winner by construction (largest count, lowest index on
  ties). Suites and bench unchanged to the sample; the rebuild gives +0.795 / +0.375 ns, 5559.4 ALM.
- Zero M10K comes from the source: `AUTO_ROM_RECOGNITION OFF` and `AUTO_SHIFT_REGISTER_RECOGNITION OFF` are module
  attributes (`altera_attribute`) on every module, and the measurement projects carry no such setting. Proof of
  2026-11-25: `rmtest` and `rmtest_2610` rebuilt without the two lines in the `.qsf`, 0 M10K; the same builds with
  only `romstyle = "logic"` on the table registers gave 2 M10K (Quartus 17 ignores it on `case`-inferred ROMs).
- The slack oscillates by about ±0.5 ns between compilations of almost equal netlists: the margin
  declared is the minimum measured.
- The −40 °C path of `rmtest` at +0.059 ns is in the FM section (`fslot -> ssg_hd_q`), whose RTL
  did not change in that build; the previous build of the same project gave +0.666 / +0.337.
- Ceilings set at the start: M10K 0, DSP 1 (3 with ADPCM), slack >= 0 at 96 MHz: **met on every
  variant**. Area ceiling (704 ALM for the whole YM2203, 521 for its FM section): **not met**;
  docs/01-architecture.md §9 says why and what shape would meet it.
- The two Quartus settings `AUTO_ROM_RECOGNITION OFF` and `AUTO_SHIFT_REGISTER_RECOGNITION OFF`
  are part of the zero-M10K result (docs/01 §9.1): an integrator must carry them into the host
  project.

## 4. Open points, declared

Behaviour (YM2203, docs/02-behaviour.md §13):
- resets shorter than 72 cycles (out of the manufacturer's specification): the reference
  resets slot by slot and plays with a mixed state; not reproduced (the 25 samples of the suite);
- power-up: resets shorter than 20 cycles from power-up; an immediate write of the algorithm
  after a 72 or 100-cycle reset (the reference sums the flushing operators without modulation);
- the first step of a re-entered decay (SL raised in steady state): the two references disagree
  with each other; the manual is silent;
- the phase of the SSG divider at a prescaler transition towards the faster mode;
- **the SSG tone pitch inside the chip**: the measured core (and the reference) toggles every
  16 TP cen at /6, one octave above the formula of the OPNA manual (f = φM / (64 TP)); kept as
  measured, to settle on a real chip (also listed in rmYamahaSSG_PSG);
- `[TO MEASURE]`: busy with /2 and /3 at one-cen steps; the ceiling of the operator attenuation;
  the limiter above 98016; the latency of DR, SR, SL and SSG-EG writes.

Facts taken from a reference without a manufacturer source, kept by the author's decision, first
things to measure on a real chip: the envelope engine (docs/02 §10), the CH3 and CSM details
(§11), the detune table (§6; the OPNA manual has Table 2-6: to compare), the output limiter (§8),
the LFO algorithm of the six-channel models (docs/03 §2-bis), the ADPCM-B adaptation law
(docs/04 §4).

Six-channel models (docs/03-family.md §4): the power-up blip of the reference (one sample at
1136) not reproduced; one or two residual samples of the reference at a reset with a note in
progress; CSM and CH3 mode with 24 slots not probed directly; the random scene `m30` still
diverges from sample 348 on (SSG-EG changed with a note in progress, timers with `$27` written
often: not isolated); the output beyond 16 bits with 24 full carriers; YM3438 differences
unknown.

YM2610 (docs/04-adpcm.md): six corner cases in the gate at their expected residue (START written
in the last cen of a sample; chip reset in the very clock of a memory access; `dout` on the edge of
a flag; an extra 24-cen access of the reference at specific reset phases; direct writes lost by the
reference's bus); RMPX; the exact point of the mix sum in the round; the status read with several
voices; channels 0 and 3 masked by choice (the reference plays them).

YM2608 (docs/05-opna-2608.md §§9-10): everything the manual leaves unknown (rhythm ROM contents and
decoding, rhythm sampling frequency, level law and weight in the mix, ID code, effects of SCH = 0
beyond the key-on, prescaler on rhythm and ADPCM, OPO format); not implemented: recording and CPU
access to the ADPCM-B memory, DA/AD, BRDY, ZERO.

Prescaler addresses on the YM2612 and the YM2610 (`[NO MANUFACTURER SOURCE]`): their manuals do not
document `$2D`, `$2E` and `$2F`; the core honours them like the YM2203 (public bench check A2
verifies it). To be measured on a real chip.

YM2151 (docs/07-opm-2151.md §14): the CSM bit is stored without effect (the reference ignores it, no source
describes it); TEST register and serial DAC pins not implemented; octave below 0 reached through PM, the
point at which KC/KF are taken and the PM wave of W = 3 assumed; one LFO write case (D24r) unexplained;
the first noise samples after a key-on at NFRQ 28-31 not probed again after the noise block was rewritten;
not repeated on the current RTL: probes D1-D44, the save state at 48 MHz and its negative controls. Nearly
the whole model is `[NO MANUFACTURER SOURCE]`: the catalogue sheet gives pins and register names only.

YM3812 / YM3526 (docs/09-opl-behaviour.md §11, docs/10-opl-design.md): on six points the reference departs from the
Yamaha manual and the core follows the manual (rate key scaling with NOTE SEL, decay and release speed at rates 48-63,
release rate, CSM, the KSL codes, the scale of the feedback); four details of those points are choices, because the
manual does not give them (the position of the doubled steps inside four samples, the instant NOTE SEL is read, the
length of the CSM key, which outputs the feedback sums). The tremolo and
vibrato rates (3.70 Hz, 6.07 Hz) and the behaviour with out-of-specification bus timing are those of the reference.
The TEST bits of `$01` and the serial output pins for the external DAC are not implemented (the output is the 16-bit
sample). To be confirmed on a real chip: everything marked `[NO MANUFACTURER SOURCE]` in docs/08-opl-sources.md §6.

## 5. History

| Date | What |
|---|---|
| 2026-09-05 | project started: sources classified, differential bench against a black-box YM2203 reference, first measurements (clock, prescaler, busy, timers, operator) |
| 2026-09-08 | algorithms, modulation, feedback closed (0 mismatches on 16,500 blind samples) |
| 2026-09-23/24 | architecture measured block by block in Quartus before the RTL (docs/01 §9.1) |
| 2026-09-24 | envelope engine closed: 1139 fitted recordings and 25 blind ones at 0 mismatches |
| 2026-09-27 | the RTL as built; fnum per slot; SSG-EG rules; chip measured: 1339 ALM, +0.839 / +0.636 ns |
| 2026-09-28 | reset without a mask (reset history); close SSG writes; register latencies under reset; two latencies of the algorithm; power-up; area reordering |
| 2026-10-01 | save state inside the chip, gate `probe_ss` with negative controls |
| 2026-10-02 | YM2612: 24 slots, stereo stage, DAC, per-channel key-on; gate of 19 probes |
| 2026-10-03 | LFO (AM, PM) measured and staged; YM2612 gate 38 probes; 2203 suite in 87 s |
| 2026-10-03/07 | YM2610: ADPCM-A and ADPCM-B measured and written, channel mask, SSG in unit U = 8, save state; YM2608 from the OPNA manual, rhythm ROM as an input |
| 2026-11-10 | SSG levels from the datasheet (exact 5-bit steps, 10-bit voltages); `rmtest` 2077.7 ALM, +0.396 / +0.059 ns |
| 2026-11-24 | public release prepared: English documents, self-contained bench for the four models, measurement projects |
| 2026-11-25 | recognition settings moved into the source as module attributes (0 M10K with no project setting); prescaler addresses on the models without pins documented as honoured; SSG-EG pending-write selection turned into a tournament (YM2610 from −0.086 to +0.375 ns at −40 °C) |
| 2026-11-26/29 | YM2151 (OPM): measured at the pins of a reference and written as a model of the same core; noise generator and noise byte rewritten on 2026-11-29 |
| 2026-12-09/10 | YM3812 (OPL2) and YM3526 (OPL): a section of their own inside the same core, measured on a reference at every clock, the Yamaha manual followed where the reference departs from it, per-voice volume, save state; the five earlier models identical to the last decimal after the fitter |
| 2026-12-14 | release 1.1 — YM2151: the `rmYM2151` wrapper with the internal reset. Found by a clock-level comparison with a software model of the chip and confirmed here: the operator state went to rest only with a reset seen for 40 ticks while the clock enable ran, so after power-on with no reset, a reset with the clock enable stopped or a short one the chip played at full scale as soon as the channels were routed. The wrapper holds the chip in reset for 127 clock enables; with a proper reset the outputs are identical at every clock, the save-state map is unchanged (the count in bits 10-4 of word `0x224`). `rmYM2203.sv` and the other models are untouched. New public bench `make test_2151` (six checks). Three known behaviours documented and left as they are (`docs/07-opm-2151.md`, section 15): one sample of latency with 13 to 25 clocks per clock enable, no output below 13, no power-on mask on the YM2151 |
| 2026-12-14 | release 1.1, timer A — YM2151: the period of timer A was one step (64 chip clocks) longer than the data sheet says (64 x (1024 - NA + 1) instead of 64 x (1024 - NA)): the reload after an overflow did not count a step. Found by comparing the writes of a sound program with those of a software emulation, confirmed here (14,400 chip clocks instead of 14,336 with NA = 800) and corrected: one expression in `rmYM2203.sv`, constant for the other models. The first overflow after a load and timer B are unchanged. New check R6 in `make test_2151` (six checks). The six projects of the other models (`rmtest`, `rmtest_2612`, `rmtest_2610`, `rmtest_2608`, `rmtest_3812`, `rmtest_3526`) rebuilt with the new file: fit reports identical to the earlier ones |
| 2026-12-15 | release 1.1, OPL — YM3812 and YM3526: the KSL codes 01 and 10 and the scale of the feedback now follow the Yamaha manual (Tables 3-4 and 3-8) instead of the reference: 01 = 3 dB/octave, 10 = 1.5 dB/octave; feedback = the 14-bit sum of the last two outputs of operator 1 `>> (9 - FB)`, where it was the sum truncated to 13 bits `>> (10 - FB)`. Found on the music of a game by replaying the same register writes, voice by voice, on the core and on an independent software implementation of the chip. The comparison with the reference (macro `RM_OPL_REF`) is unchanged; public bench: 22 new checks |
