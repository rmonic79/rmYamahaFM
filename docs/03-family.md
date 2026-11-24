# 03 — The OPN family as compile-time variants

One core (`rtl/rmYM2203_fm.sv`, `rtl/rmYM2203.sv`, `rtl/rmYM2203_pkg.sv`, plus the ADPCM
blocks) and one parameter, `MODEL`, on the top level: the differences between the chips are
derived `localparam`s and `generate` blocks, so the logic of one model does not enter the
synthesis of another. The YM2203 (three channels, twelve slots) is the verified reference
point; the six-channel models change ONLY what was measured. Every fact below carries the
name of the probe that measured it (bench `sim/tb_rm12.cpp` of the private verification
tree, the YM2612 reference as a black box at the pins; gate `run_gate12`).

## 1. Models, parameters, state

| `MODEL` | FM channels | SSG | Ports | Prescaler | Stereo / pan | LFO | DAC ch 6 | ADPCM | State |
|---|---|---|---|---|---|---|---|---|---|
| `"YM2203"` | 3 | yes | yes | yes | no | no | no | no | **verified**: the whole suite agrees with the reference sample by sample, except 25 samples after resets shorter than the 72 cycles the manual requires |
| `"YM2612"` | 6 | no | no | not documented: the chip honours the writes to `$2D`-`$2F` like the YM2203 `[NO MANUFACTURER SOURCE]`, to measure on a real chip | yes | **yes** (AM and PM measured, §2-bis) | yes | no | **gate PASS** (32 direct probes); reset with a note in progress and the random scene `m30` open (§4) |
| `"YM3438"` | 6 | no | no | as the YM2612 | yes | as 2612 | yes | no | = 2612: no reference distinguishes them, the differences are **[UNKNOWN]** |
| `"YM2610"` | 4 (channels 1, 2, 4, 5) | yes | no | not documented: honours `$2D`-`$2F` like the YM2203 `[NO MANUFACTURER SOURCE]` | yes | yes | no | A (6 voices) + B | **implemented and measured** on the YM2610 reference: ADPCM-A/B, full-resolution FM, channel mask, SSG in unit U = 8 (docs/04-adpcm.md), complete save state (docs/06-save-state.md); gate 65 PASS + 6 declared corner cases; Quartus 5791 ALM / 0 M10K / 3 DSP / positive slack (3019 ALM without save state) |
| `"YM2610B"` | 6 | yes | no | as the YM2610 | yes | yes | no | A + B | as the 2610 without the mask (`FM_CH_MASK` full); not measured separately (the reference is a 2610) |
| `"YM2608"` | 6 | yes | yes | yes | yes | yes | no | A (rhythm ROM) + B | **implemented from the OPNA manual** (docs/05-opna-2608.md): rhythm = the ADPCM-A block with the ROM and the instrument table as inputs, ADPCM-B of part 1 (synthesis from external memory only), `$29` / `$110` / status 1, SSG outside L/R; no reference: gate against our own 2610 and the manual (6 PASS + 2 negative controls); the `[ASSUMED]` items in docs/05 §10 |
| `"YMF288"` | 6 | yes | no | yes | yes | yes | no | A (ROM) | as the 2608 |
| `"YM2151"` | 8 | no | no | no (`$2D`-`$2F` are KC registers) | yes | its own | no | no | OPM: **implemented and measured** on a YM2151 reference, docs/07-opm-2151.md; noise on the last operator; `HAS_SSG` = 0 |

Derived parameters (in `rmYM2203.sv`): `IS_2203`, `NCH_FM` (3/6/8), `F_SSG`, `F_IO`,
`F_PRESC`, `F_LFO`, `F_STEREO`, `F_ADPCM_A`, `F_ADPCM_B`, `F_DAC`, `F_OPNA`, `F_FMFULL`,
`FM_CH_MASK`. `HAS_SSG` and `HAS_SS` stay as top-level parameters.

**Prescaler addresses on the models without prescaler pins.** The YM2612 and YM2610 manuals do not document
`$2D`, `$2E` and `$2F`; the core honours them exactly as the YM2203 does (`[NO MANUFACTURER SOURCE]`, decided
2026-11-25, to be measured on a real chip). The public bench check A2 verifies this behaviour on those models.

## 2. What changes with 24 slots (measured on the YM2612 reference, 2026-10-01/02)

The tick stays at 6 cen, the round has 24 slots (144 cen per sample: `m1`). Slot order =
register order (`$x0 S1, $x4 S3, $x8 S2, $xC S4`, position `op*NCH + channel`), as with
twelve (`m26`: TL deadlines per operator "slot + 16").

| Fact | Measurement | Where in the core |
|---|---|---|
| Sample window: the sum of a channel is done at the turn of its S4 slot (tick 18+c) with S1 and S3 of THIS round and S2 and S4 of the round BEFORE (the operator values are available between 6 and 12 ticks after their turn) | `m26`, `m28` (S1/S3 alone audible one sample before S2/S4) | `g_stereo_out`: registers `t1 t3 t2c t2p t4` |
| The sample leaves at tick 2 (phase 12 of the sample), not at the falling edge of the strobe (phase 6) | `m24` | port `emit_cen` of `rm_fm` |
| Every carrier enters with 9 bits (output >>> 5); the quantisation `16 * floor(5 * S / 4)` is on the SUM of the terms of one side; no limiter seen | `m29` (four carriers: the sum of the truncated values), `m24` (ch 1 + ch 5), `m7`/`m8` (one carrier, a whole period, 256 DAC values) | `g_stereo_acc`, `g_stereo_out` |
| Pan L/R on at reset; the pan is snapshotted at the turn of the S3 slot of the channel (deadline tick 6+c) | `m30y3`, `m39` | `pan_lq/pan_rq` |
| DAC of channel 6: 9-bit value `{~d7, d6..0, 1}` stored (0 at reset: on without data it sounds 0), snapshotted at the turn of the S1 slot of channel 6 (tick 5), replaces the sum of the channel | `m3`, `m5`, `m25`, `m30y3` | `dac_d`, `dac_q`, `dac_on_q` |
| Key-on per CHANNEL: the write of `$28` is taken at the turn of the S4 slot of the channel (deadline tick 17+c, a write in tick t is consumed by the turns >= t+2), holds for the four slots from the following turn; effect (ATT phase, PG cleared) and key-off IN the round of the registration | `m13`, `m19`, `m28`, `m34` | `kp_wait`, `KON_FAST` in `rm_eg` |
| Operator registers: consumed at tick `slot + o + 12` and merged `12 - o` ticks later (at the turn of the slot), that is one round earlier than with twelve slots in terms of rounds; SL: `slot + 13`, merge 11 later | `m16`, `m19`, `m26` (TL, MUL, SL, RR) | `rm_fuse_class`, `fuse_d` |
| FB: channel register armed at once (D 0); ALG: merged at the turn of the S4 slot (deadline tick 17+c) because the carrier mask applies to the sum | `m16` (FB), `m38` (ALG 2->5 and 5->2) | `rm_fuse_class`, `chsum` |
| fnum/block: the copy taken at the turn counts in the same round (with twelve slots from the round after) | `m14`, `m16` | `fnum_k/blk_k` |
| Modulation links: S2<-S1 output of the round before; S3<-S1 ALG 1 round before, ALG 5 TWO rounds before (new field `MOD2`); S3<-S2 last output; S4<-S1 last; S4<-S2 (ALG 3) round before; S4<-S3 last; feedback of S1 as the 2203 | `m31`, `m32`, `m33` | `mA_fld/mB_fld`, `F_MOD2` |
| Clock of the EG counter at tick 12; slots 0..11 of the same window see the state AFTER the following pulse | `m23`, `m34` (release steps per position) | `eg_pulse`, `egcnt_k`, `gtick` |
| Busy: 32 ticks from the data write | `m4` | top |

Two EG defects found with the YM2612 reference and **confirmed on the YM2203 reference**
(hence corrected in the common core, valid for the 2203): (a) SL raised above the current
level in steady state -> the envelope re-enters decay (`m20`; 2203: `probe_slraise`); (b)
SSG-EG switched off on an inverted note -> the note stays mute until the key-off, and the
inversion stays until a key-on/off changes it (`m36`, `m37`; 2203: `probe_ssgoff`, gap 0
after the correction). The complete 2203 suite on the corrected tag gives the same gap table
as before (reset shorter than 72 cen only).

## 2-bis. LFO (measured on the YM2612 reference, 2026-10-03; probes `m40`-`m51`, all direct)

> `[MEASURED, no manufacturer source — 2026-11-10]` the bit-exact algorithm of the LFO (the
> AM triangle and its AMS reductions, the per-bit PM table with its truncations, the 12-bit
> `fnum*2` with wrap-around) is measured on the YM2612 reference; the OPNA manual gives the
> AMS/PMS depths and the LFO frequencies, to transcribe and compare. Kept as it is by the
> author's decision; it closes with a measurement on the real chip.

Valid for the six-channel models (`NCH == 6`); with three channels the LFO signals are
constant at zero. Every row has the probe that measured it and the one that keeps it in the
gate.

| Fact `[MEASURED]` | Measurement | In the core |
|---|---|---|
| 7-bit position advancing every N samples, N = {109, 78, 72, 68, 63, 45, 9, 6} for `$22[2:0]` (the catalogue values 108..5 PLUS ONE: with 108..5 the core runs one sample early after a few steps) | `m40`, `m44` (periods), `m45` (f 0..5, first step of the reference at sample N+3 from the write) | `lfo_pos`, `lfo_cnt`, `lfo_period` in `g_stereo_regs` |
| The prescaler steps at tick 1, cen 1 of the round (the sample strobe is at tick 0): a write of `$22` up to 4 cen after the strobe already counts in the same round, from 5 cen on in the round after; the moment of the write inside the round changes nothing else | `m57` (write at x = 0..17 cen from the strobe: first step at sample 7 for x <= 4, 8 from 5 on; with the step at tick 12 the core depended on the tick of the write, `m56`) | `lfo_cen` in the top (`tick == 1 && cit == 1`) |
| The reference reads the position for the AM 4 ticks after the turn of the slot and for the PM about 1 tick after: the S4 slots of channels 5 and 6 (ticks 22, 23) feel the AM step one sample before channels 1..4, while for the PM all channels feel it in the same sample; here it is read at the turn, so for the AM slots 0, 22 and 23 look one step ahead when the prescaler is about to wrap, for the PM nobody does | `m56` (channels 1, 4, 5, 6 with the write at 8 different ticks: 7 against 8), `m53` (AM + PM on S4 of every channel and on S1 of channels 1 and 6: 0 differences; with the PM early on slots 22/23 or on slot 0, 27 and 37 samples remained) | `lfo_pos_k` (AM), `lfo_pos_p` (PM), `lfo_wrap` |
| With `$22[3] = 0` position and prescaler stay at zero; at switch-on the position starts from 0 (no attenuation in the first step). Tried and rejected: start from 0x7E/0x7F/0x7A with the catalogue periods | `m41`, `m42`, `m43` | idem |
| AM: triangle 0..126, `2*pos` below 64 and `2*(127-pos)` above; reduced by AMS (3 whole, 2 half, 1 one eighth, 0 none) and added to the attenuation of the operator in EG units (10 bits) if bit 7 of `$60-$6E` is 1; enters the round together with TL and EG (sus 19) | `m42` (attenuation per step), `m43` (f 7: AMS 0..3 and AM bit 0/1; f 6: AMS 3; 0 different samples out of 6200), `m45` | `lfo_tri`, `lfo_am`, `tleg_q`; bit `F_AM` of word A, written with the merge of DR |
| PM: sign = `pos[6]`, quarter `q = pos[5] ? ~pos[4:2] : pos[4:2]` (0..7); table `T[PMS][q]` for q = 2..7 (q 0 and 1 are 0): PMS 1 {0,0,1,1,1,1}, 2 {0,1,1,1,2,2}, 3 {1,1,2,2,3,3}, 4 {1,2,2,2,3,4}, 5, 6 and 7 {2,3,4,4,5,6}; shift `s` = 2 for PMS 1..5, 1 for PMS 6, 0 for PMS 7 | `m46` (offset per step with bit 10 of the fnum alone: in fnum units PMS 7 {0,0,16,24,32,32,40,48} = 8T, PMS 6 = 4T, 5 = 2T, 4 {0,0,2,4,4,4,6,8}, 3 {0,0,2,2,4,4,6,6}, 2 {0,0,0,2,2,2,4,4}, 1 {0,0,0,0,2,2,2,2}), `m47` (per bit of the fnum) | `pm_table`, `pm_t`, `pm_s` |
| The offset is computed in the `fnum * 2` domain BIT BY BIT: `(sum over the bits i of fnum[10:4] at 1 of ((T << i) >> 2)) >> s`; the truncation to 1/4 per bit is what makes all 77 cases agree; the global rules `floor(F7 * D / 32)` and a per-bit truncation to 1/32 left 28 cases out of 77 | `m49`/`m50` (phase estimate: PMS 3 with F7 = 6 gives 1, with 11 gives 1, with 12 gives 2), `m51` (77 cases, 0 differences), `m48` (18 cases including blocks 2 and 4, MUL 15, f 5 and 6, 0 differences) | `pm_sum`, `pm_mag` |
| The modulated `fnum * 2` stays at 12 BITS (0x7FF at PMS 7 wraps low and the note becomes almost continuous: the reference does not saturate); then block (`<< blk`, `>> 2`), detune and MUL as without LFO | `m48` (0x7FF, PMS 7, block 2, MUL 15: 438 different samples out of 800 with 13 bits, 0 with 12) | `fnum_x2` (12 bits), `shf`, `base_k` (17 bits, as before the PM) |
| The key code (detune and rate scaling) comes from the fnum NOT modulated | `m52` (fnum 0x3F0 and 0x7F0 at PMS 7, the offset crosses bit 10 or wraps low, with DT 3 and 7 and with RS 3 / DR 4: 0 differences) | `kc_k` from `fnum_k` |
| LFO switched off (`$22[3] = 0`) and on again with a note in progress: position and prescaler restart from zero | `m54` (on for 300 samples, off 100, on again 300, f 7 and f 5: 0 differences) | branch `!lfo_en` |
| PM in CH3 mode (fnum per operator): every operator is modulated by its own fnum | `m55` (channel 3 with ALG 7, four distinct fnums, PMS 7 f 7 and PMS 3 f 6: 0 differences; the 284 and 64 different samples of the first round were the prescaler step, not the CH3 mode) | `fnum_k` = per-operator copy |
| The PM chain in one clock (k -> PMS of the channel -> table -> per-bit sum -> fnum*2 -> block -> detune -> `inc1_q`) was worth 14.2 ns: setup of the 2612 from +0.724 to -4.356 ns (tag `7ecfc38e`, all 399 negative paths of the report end at `inc1_q`). Staged in the free clocks of the stream (sus 11 table, 12 sum, 13 modulated fnum; block and detune at 14 as before) and AM value registered at sus 17: identical behaviour (gate and 2203 suite unchanged) | `quartus/rmtest_2612/`, compile and `.sta.rpt` of the two tags | `pm_t_q`, `pm_s_q`, `pm_mag_q`, `fx2_q`, `lfo_am_q`; with three channels `fx2_k = {fnum_k, 0}` |

Not measured of the LFO, declared: the latency of the AMS/PMS writes (`$B4-$B6`) and of
the AM bit with a note in progress (the probes write them before the key-on) **[TO
MEASURE]**; LFO with CSM **[TO MEASURE]**.

## 3. Save state of the six-channel models

Same port and same rules as the 2203 (docs/06-save-state.md): words A 0..23, B 32..55,
groups G1..G3 and fnum in 60..63, plus THREE group words only with six channels in 56..58:
G4 (`acc_r`, `held_r`, `fm_r`, pan, AMS, PMS, LFO, DAC, snapshotted pan, snapshotted DAC),
G5 (`t1`, `t3`, `t2c`: 18 9-bit fields, three per piece), G6 (`t2p`, `t4`). With six
channels G2 ends at `sh_fb`. The field widths derive from `SW` (5) and `FW` (7, the count
of the pending-write table: with 24 slots it reaches 71). Gate `ss12`: a scene with six
channels, DAC, timers, writes in flight, stopped mid-stream, 308 words saved, new instance,
read-back 0 different, a tail of 774,240 clocks IDENTICAL; negative controls (`--ssskip`):
word A, G5 and G1 and top -> different tail (G2 piece 0 = `acc` insensitive at that point,
as in the 2203).

## 4. Open, declared

- **LFO**: done (§2-bis, 14 direct probes in the gate); the two `[TO MEASURE]` points
  listed there remain.
- **Power-up**: the reference emits ONE sample at 1136 (L and R) about 430 cen after
  power-up, whatever the length of the reset (it disappears only if the reset covers it:
  `m11`, `m15`, `m21`). Not reproduced: it is a power-up artefact of the reference.
- **Reset with a note in progress**: the reference emits one or two samples with a residual
  value (e.g. 368 on L and R with the pan back at its default) in the first cen of the reset
  (`m38`, reset zone of the bench). The bench counts separately the divergences with
  `rst = 1` and in the 300 cen after the release.
- **CSM** (`$27` bit 7) and **CH3 mode** with six channels: not measured with direct probes.
- **Random scene `m30`** (six channels, 2000 events, 9865 samples, used ONCE to find cases,
  not a gate): after the corrections divergences remain from sample 348 on in the variants
  (`m30y3`: 1268 different samples out of 4755; `m30`: 8722 out of 9865, almost all
  differences of one DAC step that are then not reabsorbed). First causes not yet isolated:
  SSG-EG changed with a note in progress (latency of `$90-$9E` not measured with 24 slots),
  timers with `$27` written often.
- **Output limiter**: 24 full carriers do not fit in 16 bits; not measured what the
  reference does beyond full scale.
- **YM3438**: differences from the 2612 [UNKNOWN]; **YM2608/YMF288**: no reference, rhythm
  ROM contents [UNKNOWN] and anyway not part of the project.

## 5. Five axes per variant (Quartus measurements in `quartus/`)

| Variant | Project | RTL | Gap | ALM (chip) | M10K | DSP | Setup slack 100 °C / -40 °C | Hold |
|---|---|---|---|---|---|---|---|---|
| YM2203 with SSG, with save state | `rmtest` | `a9693a5f` | 42,048 cycles / 25 samples (reset < 72 cen), 119 rows at zero | 2061.8 (was 2051.9) | 0 | 1 | +0.666 / +0.337 (was +0.996 / +0.807) | +0.252 |
| YM2203 FM only, with save state | `rmtest_fm` | `b3212ede` | as above | 1549.6 (was 1531.3) | 0 | 1 | +1.319 / +1.142 (was +1.533 / +1.194) | +0.259 |
| YM2612 without SSG, with save state, without LFO | `rmtest_2612` | `b3212ede` | 0 on the 19 probes of the gate outside the reset zone; `m30` open | 2269.9 | 0 | 1 | +0.724 / +0.774 | +0.250 |
| YM2612 with LFO, PM chain in one clock | `rmtest_2612` | `7ecfc38e` | 0 on the 32 probes | 2353.7 | 0 | 1 | **-4.034 / -4.356** | +0.246 |
| YM2612 with LFO, PM in stages (sus 11-13) and registered AM | `rmtest_2612` | `c0315d53` | 0 on the 38 probes of the gate outside the reset zone; `m30` open | 2341.1 | 0 | 1 | +0.688 / +0.656 | +0.255 |

The numbers of the current RTL, for every project, are in `STATUS.md`. Ceilings declared at
the start: M10K 0, DSP 1 (3 on the models with ADPCM), slack >= 0 at 96 MHz: met on every
variant. The area ceiling (704 ALM for the whole YM2203 with the SSG, 521 for the FM section)
is **not met** on any variant. The 2612 was at -7.275 ns with two divider macros (slot / 6
and slot % 6) and at -1.252 ns with the channel sum in one clock: a table of constants and a
sum in two stages (sus 24, 25) bring it to +0.724. The cost of the six-channel core against
the 2203 FM only: +720 ALM (bank 64 x 140: 218 ALM against 70; stereo-stage registers 300
bits; word B with three outputs).

## 6. Scope of YM2610/2610B and YM2608/YMF288 — set by the sources before writing (2026-10-03)

**Admissible sources.** YM2608 (OPNA): the manufacturer's manual, Japanese original and
transcription (docs/00-sources.md §1.3). YM2610 (OPNB): the **YM2610 Application Manual,
Yamaha LSI, version 1.12 of 1995-01-20**, HTML transcription saved outside the repository:
manufacturer content on a third-party medium; the Japanese characters are lost, the register
tables and the figures are there. Reference for the 2610: an existing YM2610 implementation
used as a black box, with the ADPCM memory pins observable (`adpcma_addr[19:0]`,
`adpcma_bank[3:0]`, `adpcma_roe_n`, `adpcma_data[7:0]`, `adpcmb_addr[23:0]`, `adpcmb_roe_n`,
`adpcmb_data[7:0]`, `fm_snd`, `psg_snd`, `snd_left/right`, `snd_sample`). **For the 2608 no
reference exists in the project**, and the contents of the internal rhythm ROM are in no
admissible source.

**What each model contains (from the manuals).**

| Block | YM2610 | YM2610B | YM2608 | YMF288 | In the core |
|---|---|---|---|---|---|
| 4-operator FM | 4 channels: the channel 2 and 3 registers of each part (our indices 1, 2, 4, 5) | 6 channels | 6 channels | 6 channels | yes (3/6 channels); the mask of channels 0 and 3 of the 2610 **yes** (`FM_CH_MASK`, docs/04-adpcm.md: the reference plays them, here the manual is followed); FM output of the 2610 at full resolution (14-bit sum >>> 1), `[TO MEASURE]` on the 2608 |
| LFO (AM/PM, `$22`, AMS/PMS, AM bit of the operators) | yes | yes | yes | yes | **yes** (§2-bis), in the six-channel models |
| L/R output with pan | yes | yes | yes | yes | yes |
| SSG | yes (own output) | yes | yes | yes | yes (separate chip, `rmYM2149`) |
| Timers A/B | yes | yes | yes | yes | yes |
| I/O ports, prescaler | no | no | yes | prescaler yes, ports no | yes |
| **ADPCM-A**: 6 voices of 4 bits, 18.5 kHz fixed, external ROM up to 16 MB with banks, start/end addresses in steps of 256 bytes, total level (6 bits, 0.75 dB) and per voice (5 bits + L/R), key-on/dump, per-voice end flag with mask (`$1C`) | yes, external ROM (pins `adpcma_*`) | yes | yes, **internal ROM** (6 rhythm instruments) | yes, internal ROM | **yes** (docs/04-adpcm.md) |
| **ADPCM-B**: 1 voice of 4 bits, variable rate 1.8-55.5 kHz with Delta-N (f = ΔN/256 × 55.5 kHz), linear interpolation at 55.5 kHz, start/end/limit at 256 bytes, repeat, L/R, 8-bit level, external memory up to 16 MB, flag/IRQ | yes (pins `adpcmb_*`) | yes | yes (DRAM or ROM, with the memory-type bit and CPU write access) | no | **yes** (docs/04, docs/05) |
| OPN mode (compatibility bit with the 2203) | no | no | yes | yes | docs/05 |

**Scope decisions (declared):**

1. **YM2610 and YM2610B enter whole**: FM with the channel mask, LFO, SSG, ADPCM-A and
   ADPCM-B with the external memory at the pins (what is a pin stays a pin), flags and IRQ.
   Gate: agreement with the reference on direct probes, save state with negative control,
   M10K 0, DSP <= 5, slack >= 0.
2. **YM2608 and YMF288 enter, complete, and the rhythm ROM does NOT enter the project**
   (author's decision of 2026-10-04). In this RTL **the rhythm ROM of the 2608 is an INPUT
   of the chip**, with the same pins as the ADPCM-A ROM (address and data towards the
   outside, `roe_n`): in the silicon that memory is internal, here it becomes external. The
   rhythm block is implemented whole (sequencer, six voices, levels, mix, flags: it is the
   same ADPCM-A block as the 2610, with the memory that in the 2608 sits inside); no data of
   Yamaha is distributed, because that content is recorded audio belonging to its author,
   unlike the behaviour of the chip, which is a fact and belongs to nobody. **How it is fed:**
   the data arrives from the ROM loading of the host system, like any other ROM the
   integrator loads at start-up: no special path, no format of ours, no file in the
   repository; whoever integrates connects that memory to what the system has already
   loaded, and the chip does not need to know where it comes from. For the rest of the 2608:
   six-channel FM, LFO, SSG, timers, ports and prescaler are the blocks already in the core
   (OPNA manual as the source); ADPCM-B from the OPNA manual (Delta-N, interpolation, flags,
   DRAM/ROM) with the YM2610 reference for the part in common with the 2610. YMF288 = 2608
   without ADPCM-B and without ports (from the OPNA manual and the catalogue). Priority: the
   2610 is the chip of the Neo Geo and is worth more for the arcade, the 2612 is the Mega
   Drive, the 2608 is the chip of the PC-88/PC-98: the 2610 first, then the 2608.
3. Order of the work, as done: 2203 suite in seconds, LFO (2026-10-03 on the 2612, valid
   for 2610 and 2608), then ADPCM-A on the YM2610 reference, then ADPCM-B, then the channel
   mask of the 2610, save state and gates of the 2610, then 2608/YMF288.
