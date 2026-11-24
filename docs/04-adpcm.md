# 04 — ADPCM-A and ADPCM-B of the YM2610 (OPNB): sources, measurements, model

> Started 2026-10-03. Scope: the whole family, complete; where there is no manufacturer source
> the reference is measured at the pins (the method of the OKI ADPCM sibling project). Tags:
> `[SOURCE]` from the YM2610 manual (docs/00-sources.md: Application Manual v1.12, transcription);
> `[MEASURED]` read at the pins of the YM2610 reference (a black box, port list from the
> instantiation in the host project); `[COMPUTED]` derived from the measurements; `[TO MEASURE]`
> declared. The bench provides the two sample memories as zero-latency ROMs and records every
> edge of the memory strobes with cycle, cen, sample, bank, address and data.

## 1. ADPCM-A: what the manual says `[SOURCE]`

- Six 4-bit voices, fixed sampling frequency (18.5 kHz), external ROM with a 24-bit address
  (`RAD0-7`, `RA8-9`, `RA20-23` bank, `RMPX` latch, `ROE` output enable): the registers give the
  16 high bits of the address, the 8 low ones are fixed at zero (units of 256 bytes), bits
  20-23 (bank) of start and end must coincide.
- Registers (part 1, A1 = 1): `$00` DUMP (bit 7) and AON (bits 5-0, one voice per bit: writing
  1 starts the synthesis, with DM = 1 it stops it); `$01` ATL total level, 6 bits, 0.75 dB per
  step, all ones = 0 dB; `$02` test; `$08-$0D` L (bit 7), R (bit 6), ACL voice level, 5 bits
  (0.75 dB per step, all ones = 0 dB); `$10-$15` start low, `$18-$1D` start high; `$20-$25`
  end low, `$28-$2D` end high. Part 0: `$1C` flag control (bits 5-0 mask / clear of A0-A5, bit 7
  for the ADPCM-B). Reads: status 0 (A1 = 0) busy and timers, status 1 (A1 = 1) the flags.
- Sequence of use: `$1C <- $3F` (clear the flags), `$1C <- $00` (enable), ATL, ACL, start, end,
  then `$00` with the AON bit; the synthesis ends when the flag A0-A5 goes to 1.
- The manual does NOT give: the nibble format, the step table, the increment law, the order
  of the nibbles in a byte, the timing of the accesses, the numeric output level, the
  interpolation. All of that is `[MEASURED]`.

## 2. ADPCM-A: measurements (2026-10-03 / 06)

| Fact `[MEASURED]` | Probe | Numbers |
|---|---|---|
| One ROM access every 432 cen = every 3 output samples (18.5 kHz); every byte is read TWICE, once per nibble (same address on two consecutive accesses) | `a1` | 512 accesses for 256 bytes, all distances 432 cen |
| First access 179 cen after the write of the key-on (at sample +2 from the write) | `a1` | |
| The region goes from the start to the END INCLUDED: start = end = 0 -> bytes 0x000..0x0FF; after the last nibble the accesses stop | `a1` | last access 0x0FF at sample +1535 |
| The flag A0 (status 1, bit 0) is 1 within 3 samples of the last access | `a1`, `a5` | +1535 -> +1537, at the update of the round |
| The output changes 12 samples (4 nibbles) after the access to the nibble | `a2` | access at sample 2, first ramp at 14 |
| HIGH nibble of the byte first | `a2` (the alternative does not reproduce) | |
| Decoder: 49 steps, a table IDENTICAL to the one measured on the OKI ADPCM chip of the sibling project (16, 17, 19 ... 1552); increment `floor(S * (2n + 1) / 8)` with n = bits 2-0 of the nibble (NOT the per-term form of the OKI), sign = bit 3; index jump for n = 0..7: **-1 -1 -1 -1 +2 +5 +7 +9**, held at 0 and 48; 12-bit signed accumulator that WRAPS (modulo 4096, no saturation) | `a2` + `scripts/adpcma_tab.py` | 1023 targets out of 1023 with the single combination (formula A, high nibble, wrap, K = 29, jumps 2/5/7/9); with the per-term form or with the +8 jumps the comparison breaks at nibble 2 and 16 |
| Interpolation between one nibble and the next: the two intermediate samples are `prev + k * ((new - prev) * 43 >> 7)` with k = 1, 2 (arithmetic shift, towards -inf), the third is the new value | `a2` (all the 3069 samples of the trace reproduced) | 43/128 = 0.336 ~ 1/3 |
| Output L at ATL = 0x3F, ACL = 0x1F, L and R on: `floor(acc * 29 / 4)` (acc after the interpolation) | `a2` | 30 -> 217, 1385 -> 10041, -1525 -> -11057 |
| At the end of the region the output of the voice goes to 0 in the nibble following the last | `a2` (target 1024 = 0) | |
| Levels: ATL (6 bits) and ACL (5 bits) ADD in 0.75 dB steps, `k = (63 - ATL) + (31 - ACL)`; the attenuation is applied to the accumulator BEFORE the output scale: `acc' = (acc * m[k & 7]) >>> (9 + (k >> 3))` with `m = {512, 470, 431, 395, 362, 332, 305, 280}` (arithmetic shift), then `out = (acc' * 29) >>> 2`; with `k > 63` the voice is MUTE | `a3` (64 ATL × ACL 1F, 32 ACL × ATL 3F, four mixed cases, 31 cases beyond 63): every step reproduced on the four acc 30, -39, 1385, -1525 | ATL 3E = ACL DE = ATL 3F + 1 step; ATL 3E + ACL DE = ATL 3D; 00 + C0 (94 steps) = 0 |
| L and R bits of `$08-$0D`: L = 1 puts the voice on snd_left, R = 1 on snd_right, same values; with both at 0 the voice is not heard | `a3` | |
| Six voices: one access per voice every 432 cen, slots of 60 cen in the order **v1, v0, (72 empty cen), v5, v4, v3, v2** | `a4` | distances 60 × 5 and 132 |
| The MIX: the sum of the attenuated accumulators of the six voices is updated once per round, AFTER the slot of v2 (the voices decoded up to v2 included enter the round, v1 the round after); the interpolator works on the MIX, not on the voice; `out = (mix_interp * 29) >>> 2`, and the 16 output bits WRAP (no saturation: 6 voices at 0 dB give 60,000 and the output turns over) | `a4` (b): 29 samples out of 29 reproduced at ATL 3F (with the 16-bit wrap) and at ATL 2F | the ×29/4 scale acts on the sum |
| Address = unit × 256: start 0x1234 -> bank 1 (bits 23-20), `adpcma_addr` 0x23400..0x234FF (end included, 512 accesses) | `a5` (1) | |
| Flag A0: `$1C <- 01` clears it; with the mask `$1C = 01` written before, the flag never appears | `a5` (2) | status 0 stays 00 |
| DUMP (`$00 <- 80 | voice`): the access of the slot in progress still happens, then nothing; the output continues the trajectory already read for 12 samples (the tail of the 4 nibbles in flight) and then falls to 0 with the ramp of the mix (three samples); the flag does not rise | `a5` (3) | |
| Key-on on a voice in progress: from the next slot the accesses restart from the start address; the tail of the 4 nibbles in flight still sounds (12 samples), then the voice is 0 in the mix for one round and restarts with acc = 0 and index 0 | `a5` (4), `a6` (1) | |
| Slot grid: period 432 cen, CLEARED BY THE RESET and independent of the writes; the 12-cen steps are hooked to the pairs of FM ticks; the sample strobe instead runs free | `a9`, `a13`, `a14` | |
| Shape of the access: `roe_n` low for exactly 12 cen (288 clocks), edge 2 clocks after the cen; address stable during the low and 0 when `roe_n` is high | `a10` | |
| The output changes 6 cen after the strobe (tick 1, cit 0), like the emission of the FM on this model | `a11`, `f4` | |
| Key-on deadline: the write of the data must fall at least 74 cen before the slot (72: slot skipped, 74: taken); THREE service points per voice at turns of 72 cen in the order v0 (step 30), v1 (24), v2 (18), v3 (12), v4 (6), v5 (0). Q = taking: data seen at least 73 + 12 v cen before the slot (v0 74 accepted, 73 refused; v5 134/133). P = Q − 77 cen: if the key-on is already pending the decoder restarts at Q and the slot reads the first byte normally; otherwise the slot reads the first byte "empty" (read three times in all), the key-on stays pending and completes at the next Q: output identical to a start delayed by one round, in all 12 phases (v0 151 normal / 150 empty; +12 per voice) | `a14`, `a25`, `a26` | all six voices, 1 cen |
| M = Q − 72 cen: the nibble IN FLIGHT (read at the previous slot) is discarded (the voice is 0 in that group) only if the key-on was pending at M: v0 146 discarded / 145 sounds, v3 182/181, v5 206/205 | `a27`, `a28` | |
| The last nibble (low of the last byte) does NOT sound: the voice is 0 in the mix from that round | gate `a2` | |
| Sum of the group: every voice adds its contribution (L/R bits read at that moment) with the pan write seen up to F + 372 cen from the access F of the FOLLOWING nibble (= 67 steps from the access of the nibble), the same for the six voices; the total is fixed at step 31 | `a29` | 12 runs |
| ATL and ACL changed with a voice in progress: the level of a nibble is read between 404 and 408 cen AFTER the access of that nibble, that is 24-28 cen before the next access of the same voice; between that point and the output about 7 samples | `a6` (2), (3), `a7` | |
| L/R bits changed with a voice in progress: effect at the FIRST update of the round after the write (no tail): the bits apply to the output of the mix per side, not in the chain of the nibble | `a6` (3b) | |
| Interpolator: one value per sample in the last cen before the strobe (tick 23, cen 5); the production at step in [18, 30) loads the total; the value leaves the output register at tick 1 of the SECOND strobe (a chain of two) | `a33`, `a24`/`a25` on 12 phases | |
| Reset with a voice in progress: the section sees the reset with a 10-cen (bus) delay; until then voices and interpolator go on. Then: voices and total cleared, production blocked while rst is high (a strobe without production repeats the last value), the two values already produced still come out, then 0. The slot that falls in the reset requests the access and completes it at the first step boundary after the release, at the cleared address (0000), data unused; after the reset the registers are cleared (levels 0: a restarted voice is mute) | `a30`, `a31`, `a32`, `a6` (5), (6) | reset of 10..600 cen at 2/70/138 cen from the strobe |
| Consecutive DIRECT writes (address and data 1 cen apart, without waiting for busy): the reference LOSES some (in the sequence of 8 registers the start 0x10 did not arrive). The registers are written waiting for busy; `[TO MEASURE]` the exact law of the loss (it concerns the bus of the chip, not the ADPCM-A) | `a14` series D/E | gate `a14`: 576 clocks, the negative control of the gate |

Hypotheses tried and rejected by the measurement: jumps +2 +4 +6 +8 (OKI) and per-term
increment; saturation at ±2047; low nibble first; interpolation in exact thirds (on the
output or on acc, with any rounding).

`[TO MEASURE]`: RMPX (the bank leaves as a separate port on the reference: the latch is a fact
of the pin); the exact point of the mix sum in the round (between offset 416 and 476) and the
mix -> output delay (fixed by the exact gate); end moved with a voice in progress; status 1
read with several voices; flag with DUMP of one voice among six. `a33` residue: with the
release of the reset at 71 + 8k cen from the strobe (6 runs out of 81) the reference emits an
access of 24 cen at the first boundary after the release and this core none; at 118-119 the
zero of the reference comes out one sample before. No effect on the audio of the normal runs.
Resets shorter than 10 cen and several voices with a slot in the reset: `[ASSUMED]` no effect
/ one request per voice.

## 3. The 2608: the same block with the rhythm ROM as an input

Author's decision of 2026-10-04 (docs/03-family.md §6): in the 2608 the ADPCM-A block is the
rhythm section, with the ROM internal to the silicon; in this RTL that ROM is an INPUT with the
same pins (`adpcma_addr`, `adpcma_bank`, `adpcma_roe_n`, `adpcma_data`), fed by the ROM loading
of the host system like any boot ROM; the repository contains and distributes none of that
content. The bench verification gives the same content to the reference and to this core and
compares the behaviour. Differences 2608/2610 of the block (registers, number of voices,
levels): `[TO MEASURE]` on a reference of the 2608, if one ever appears (docs/05-opna-2608.md).

## 4. ADPCM-B: the laws measured (2026-10-06/07, probes `b1`-`b22`, `bt`, `bt2`) and the RTL `rm_adpcmb`

> `[MEASURED, no manufacturer source — 2026-11-10]` the adaptation law of the ADPCM-B, the
> output (ramp × level) >>> 9 and the positions of the ticks are measured on the YM2610
> reference; from the manual come only Delta-N and the register formats. To check in the OPNA
> manual (ADPCM chapter of the 2608) and on the real chip; kept as it is.

From the manual `[SOURCE]`: one 4-bit voice, 16-bit Delta-N (`$19/$1A`: f = ΔN / 65536 × 55.5
kHz), start/end at 256 bytes (`$12-$15`), 8-bit level (`$1B`), L/R and repeat in `$11`/`$10`,
control in `$10` (START bit 7, REC 6, MEMDATA 5, REPEAT 4, RESET 0), flag in bit 7 of `$1C` /
status 1. Everything else is measurement: every row is a probe of seconds that enumerates
its space and prints a table; the cen are bus cen (144 per sample), "tick k cit j" is the cen
of the FM strobe generator, "clock" the system clock (24 per cen in the bench).

**Chronology of a sample** `[MEASURED]` (`b17`: chip reset at N clocks from cen 0 of the
sample, 40 cases; `b12`; `b7`):

| When | What |
|---|---|
| tick 0 cit 0 (`t_pul`) | decision of the access (first nibble or carry of the accumulator), accumulator += ΔN, `first`, period count, application of the deferred STOP/RESET, step of the ramp, capture of value × level and of the L/R bits for the output chain. A chip reset visible in that clock cancels the whole tick |
| the clock after | `roe_n` low for one clock with the current address (fetch or empty read); decoding of the nibble, `run`, high/low nibble, end detection |
| 2 clocks after the cen of tick 0 cit 2 (`t_ld`) | load of the ramp: start = previous target (x(k-3)), target = q2 (x(k-2)), slope = the precomputed one; value = start. It happens under reset too (it reads the queue already cleared by the reset) |
| tick 1 cit 0 (`t_out`) | deferred bookkeeping: shift of the queue (q1 = x(k), q2 = x(k-1)), consumption of per_last, precomputation of the slope of the next ramp. SKIPPED if a STOP (or the RESET bit) arrived in the meantime |
| tick 4 cit 0 | d1 <= y; d2 <= d1 muted by the L/R bits captured at tick 0 |
| tick 1 cit 0 | output register <= d2 (the output changes 6 cen after the strobe) |

| Fact `[MEASURED]` | Probe |
|---|---|
| 16-bit phase accumulator: at every tick it adds ΔN, the carry requests a nibble; the first nibble is read at the first tick after START with the accumulator at 0 (ΔN FFFF: accesses at samples 1, 3, 4, 5...; 8000: every 2; C000: 3 out of 4; 5555: every 3). High nibble first; the byte address advances at the FETCH that reads the next byte, not after the low nibble (the empty reads after a STOP still show the old byte); start/end in units of 256 bytes, end included; when stopped one empty read at every tick at the current address | `b1`, `bt`, `b12` |
| Decoder (standard Yamaha ADPCM-B, checked on 4 ramps of 7, 40 of F, 60 of 0 and the 16 nibbles): increment (step × (2n+1)) >> 3 with the sign from bit 3, step' = (step × {57,57,57,57,77,102,128,153}[n & 7]) >> 6 between 127 and 24576, start 0/127; x on 16 bits: sum modulo 2^16 and SATURATION only if the sign of the result differs from that of concordant addends (31693 + 44308 = 76001 -> 10465; 10465 + 46080 -> 32767; 32767 + 46080 -> 13311) | `b2`, `b4`, `b15` |
| Output = (ramp value × level) >>> 9 (complete table 0..255 on three x), with the level read at tick 0 (a write of `$1B` changes the output 438 cen after the strobe of the sample in which it is written, for every cen of the write); the L/R bits read at tick 0 and applied at d2 (294 cen); the chip reset switches L/R off (output 0 through the same chain) and brings the level to the MAXIMUM (`$FF`, even without rewriting it) | `b3` (1), `b2` (3), `b7`, `b8`, `b13` |
| Queue and ramp: q1 = x(k), q2 = x(k-1) at access k; the ramp loaded at access k goes from x(k-3) (= previous target) to x(k-2) with slope floor(|x(k-2) − x(k-3)| / n) PRECOMPUTED at access k-1 from (q1 − target) and the period counter of that moment; with n = 0 the computation is skipped and the previous slope stays. Every tick in a note takes a step until the value has reached the target with a single compare "value < target": rising, step while below; falling, step while NOT below (even from the exact target): no saturation (a ramp resumed after STOP/reset takes one step beyond: 2947 2979 2979). In a note the next load arrives after n steps. Exact at ΔN 1000, 2000, 3000, 4000, 5555, 6000, 8000, C000, FFFF including the first ramp | `b4`, `b5`, `b9`, `b10`, `b12`, `b14`, `b15` |
| Period counter (4 bits, saturating at 15): 1 at the tick with a fetch, +1 at every tick in a note without a fetch, unchanged at the first fetch of a note, still when stopped and when the note is finished, NOT cleared by START/STOP/reset; n of the first ramp of a note = (samples from the last fetch of the previous note, the one of the STOP included) + period − 1 (`b12`: 24 cases, `b18`: through two resets). per_last (completed period) is taken at the tick of the fetch, read from the queue at the access and CONSUMED at tick 1 of the same sample (not at the first access of a note); it survives the chip reset | `b5`, `b12`, `b14`, `b18` |
| START when stopped (after STOP, end or reset): x and step restart from 0/127, the 0 enters the queue; the FIRST access of the note does not load the ramp (the frozen ramp resumes its steps from the tick after the first access) and does not consume per_last; the second loads it from the old target towards 0 with the precomputed slope it finds (after a reset mid-note: the one computed at the last access of the previous note; after a normal STOP: n = 0 -> held for the whole period) and the third towards x(0) | `b6`, `b9`, `b10`, `b14`, `b15` |
| START with a note in progress: ONLY the address restarts (start byte, high nibble); accumulator, x, step, queue and ramp continue (no 0, no first access: the cadence of the fetches does not change) | `b22` |
| STOP (START <- 0): deferred to the following tick 0; that tick does not step the ramp, does not count in the period and does no bookkeeping of the decided fetch (the fetch reads without decoding); from there empty reads at every tick (the first two ticks after the STOP if the tick of the STOP was a fetch). SPECIAL CASE: a STOP arrived between the access (the clock after tick 0) and tick 1 of the same sample: the ramp of that access is already loaded but the deferred bookkeeping is skipped (queue not shifted, per_last not consumed): the START after gives a ramp towards 0 with the old period (midpoint) instead of the hold | `b10`, `b12` (42 cases), `b14`, `b20` |
| End of the region (REPEAT 0): at the first tick in which the nibble after the last would be needed (ΔN FFFF: the tick after; 8000: two ticks after) the flag rises (status 1 bit 7, cleared by `$1C` bit 7), queue and target go to 0 with a load (start = target: the output value does not change), the ramp and the counter stop; the note stays "finished": the accumulator continues and at every carry there is an access to the last byte without decoding. The START after reaches 0 at the second access | `b19`, `b2` (1), (2), `b3` (2) |
| REPEAT: like the end (same tick, same clearing of queue and target, no flag) and in the clock of the empty access the decoder restarts (x 0, step 127, high nibble, start address); the following fetch, at the normal carry, reads from the start: the output passes through 0 and restarts | `b2` (4), `b3` (3) |
| RESET bit of `$10`: it is a STOP (same deferral, same special case) that in addition switches the empty reads off while it is 1; it does not clear the address. The release costs one dead tick (the first empty read is two ticks after); a START written in the same write that releases the RESET is executed two ticks after (first access at START + 3); a START written after the release is normal | `b21`, `b3` (4) |
| Chip reset: clears decoder and queue (x, q1, q2), registers (L/R, ΔN, start, end, command; level to `$FF`), not the ramp (start, target, value, slopes) nor the period counter nor per_last; the release costs one dead tick (first empty read at +265 cen, not +121). Reset mid-note: the frozen ramp resumes at the following START from the second tick | `b4`, `b8` (15 phases), `b9`, `b13`, `b16`, `b17`, `b18` |

**`[OPEN]` cases** (declared, not modelled; in the gate with the expected residue):

- `b15` / `b11`, START written in the last cen of the sample (data at cen 143): on the
  reference the first fetch arrives one PERIOD later (the 0 of the START enters the queue one
  access later); at cen <= 103 everything is normal. A window of 1-2 cen out of 144.
- `b17`, chip reset in the very clock of the access (N = 25 of the 24-clock window of cen 1):
  one row out of 40 (1 sample). No program produces it.
- `a16`, `a20` 1 clock (`dout` of a status read on the edge of the flag); `a33` 14401 clocks /
  3 samples (above); `a14` 576 clocks is the bench (consecutive direct writes lost by the
  reference) and serves as the negative control.
- `[ASSUMED]` START on a finished note without STOP or reset treated as START when stopped;
  with REPEAT the falling direction after the clearing was not observed (the ramp is held until
  the next load).
- Not implemented: REC / MEMDATA (the 2610 does not record).

## 5. FM of the 2610: output, tick and channel mask (probes `f1`-`f7`)

The FM core is the one of the 2612, but on the 2610 the output is different and at full
resolution, and this brought out defects of the core invisible behind the 9-bit DAC of the
2612.

| Fact `[MEASURED]` | Probe |
|---|---|
| FM output of the 2610 = sum per side of the channels, channel = sum of the carriers with the 14-bit value >>> 1 (13 bits): no 9-bit DAC, no 16 × floor(5 v / 4) (2612); full resolution (steps of 1), amplitude ~0.80 of that of the 2612; steady-state waveform identical on 3 blocks (`f3`), attack and release identical (`f2`); `[TO MEASURE]` the sum beyond 16 bits (here modulo 2^16) | `f2`, `f3` |
| The FM sample leaves at tick 1 cit 0 of the strobe (cen 6), together with the ADPCM; in the 2612 at tick 2 | `f4` |
| Channels: the reference plays channels 0 and 3 too (the first of each part), with three operators out of four (amplitude 0.75); the 2610 manual has four channels (2 and 3 of each part, our 1, 2, 4, 5). **Here the manual is followed**: channels 0 and 3 are masked at the output (`FM_CH_MASK`), their registers do not touch the others. `f1` is the INTENDED divergence from the reference, in the gate with the expected residue (428,353 clocks / 118 samples) | `f1` |
| Random timbres on the four channels with LFO, SSG-EG, pan, KS, DT, feedback (20 seeds tried, 3 in the gate): gap 0 after the three SSG-EG corrections below | `f5`, `f5b`, `f5c` |
| No DAC (`$2A/$2B` ignored, `HAS_DAC` = 0) | - |

**SSG-EG, three rules corrected on 2026-10-07 (common core, valid for every model; on the 2612
they were hidden by the 9 bits):**

1. The **mute in attack above 512** and the **hold of the PG phase** apply ONLY in modes 8 and
   12 (without alternate and without hold). In mode 9 above 512 the reference sounds (att,
   softly); in 13 at the crossing of 512 the sine is already halfway (330 at the first audible
   sample, not a ramp from 0); in modes 10/11 above 512 it sounds. Probe `f7`: one operator with
   KS 3, AR 21, block 0, DR 20, SR 11, SL 13, all eight modes, 601 samples: gap 0 in all.
2. The **hold of the phase** uses the attenuation BEFORE the step of the round, but not in
   the round of the instantaneous attack.
3. The **silence after the key-off** (att >= 512 with the slot off) does not apply in the round
   of the key-on with 24 slots (mode 8 with AR 31: the first sample sounds, 12 and not 0: `f6`).

## 6. The SSG inside the 2610 (probes `x1`-`x8`)

The save-state probe with the comparison on showed that with **all the blocks together** the
2610 diverged on the samples; `x1` (every combination of FM, SSG, ADPCM-A, ADPCM-B) isolated
the SSG: the a*/b*/f* probes never switched it on. Laws measured, all at gap 0 and all in the
gate:

| Fact `[MEASURED]` | Probe |
|---|---|
| The SSG enters L/R as `psg << 5` (10 bits; here `<< 3` on the 12-bit sum, same scale) in the same clock in which it changes | `x2` |
| SSG enable every 4 bus cen as in the 2203, but **unit U = 8**: a tone of period 1 = one edge every 32 cen (4.5 per sample), `sound` updated every 16 cen | `x3`, `x4` |
| Level and mixer acquired one enable earlier than in the SSG alone: a write of volume or mixer enters the slot only if it precedes the update of `sound` by >= 20 cen: the rule of the 2203, which holds "inside the chip", not "with U = 4" | `x4` (16 phases), `x6` |
| Tone period: in time if the write precedes the tick of the channel by >= 16 cen; equal on A, B, C | `x5`, `x5b`, `x5c` |
| Envelope: steps and jumps come out one end tick (16 cen) later than in the SSG alone, same values and same cadence: the level acquires the index of the previous tick | `x7` |
| Envelope restart (R13): request acquired at the enable **before** the end tick (cen 9 mod 16) and applied at the tick: the jump comes out 48 cen after the limit cen of the write | `x8` (32 phases) |
| All the blocks together: gap 0 during the writes and in the 60 samples after, in all 9 combinations | `x1` |

RTL: `rmYM2203.sv` (`F_SSG8`: `.unit(1)` for 2610/2610B), `rmYM2149.sv` (the "inside the OPN
chip" section of the SSG repository). `[ASSUMED]` the 2608 follows the rules of the 2203
(programmable prescaler).

## 7. The RTL `rm_adpcma` and `rm_adpcmb`, and the gate

`rm_adpcma` (`rtl/rmYM2203_adpcma.sv`): a step counter of 12 cen (36 per round) hooked to the
pairs of ticks and cleared at the release of the reset, slots at steps v5 1, v4 6, v3 11, v2
16, v1 21, v0 26 + `ST_OFS` (10), access of 12 cen; points Q/M/P per voice (`kon_st`, `kill_q`,
`early_q`); withdrawal of the nibble (decoding with the levels of that moment) at the first
strobe with at least `PICK_D` = 23 steps from the access, voice v at cen v of tick 0; two
contribution cells per voice indexed by the parity of the access; addition to the group at 67
steps + 1 cen from the access with the L/R bits; total fixed at step 31; interpolator at tick
23 cen 5 with window [18, 30), a register hooked to tick 4 and output at tick 1; reset delayed
by 10 bus cen (`rst_d`), access request surviving the reset (`acc_req`). Tables in logic (M10K
0), multipliers 12 × 10, 17 × 6 and 17 × 5 (constants in logic, `multstyle = "logic"`). With
`RHYTHM = 1` (2608) the registers are in part 0 and the start/end of the six instruments come
from the `rhy_start`/`rhy_end` ports.

`rm_adpcmb` (`rtl/rmYM2203_adpcmb.sv`): the chronology of §4, decoder in three stages, the
products of the step by the five constants registered; with `OPNA = 1` (2608) the registers
are in part 1 at `$00-$0D`, the units are 32 bytes (ROM, DRAM × 8) or 4 bytes (DRAM × 1), the
limit address `$0C/$0D` wraps to 0, EOS is masked / cleared by `$110`.

**Gate** (private tree, `run_gate10`, every clock, ROM pins included): 65 PASS, 6 declared
corner cases at their expected residue, 3 negative controls, 120 s. The 2203 and the 2612 do
not move when the 2610 changes (suite and gate rerun at every step).

## 8. Quartus (`quartus/rmtest_2610`, 96 MHz, ports registered at the pins)

| Compilation | RTL | ALM | M10K | DSP | setup 100 °C / −40 °C | notes |
|---|---|---|---|---|---|---|
| 1 | `fbe03efd` | 4008 | 0 | 10 | −9.143 / −9.593 | ADPCM-A decoder in one clock (cit -> accp 19.3 ns); 4 DSP for constants, a divider macro from the `% 36` |
| 2 | `f1516b5d` | 4364 | 0 | 3 | −0.968 / −1.746 | decoder in 3 stages, constants in logic; 100 paths tgt/tot -> y of the interpolator remained (11.2 ns) |
| 3 | `513d8fad` | 5733 | 0 | 3 | +0.646 / +0.036 (hold +0.263) | step of the interpolator registered, save state of ADPCM-A/B, SSG U = 8; the variable multiplier step × constant of the ADPCM-B remained (10.2 ns) |
| **4** | **`6370a28c`** | **5791** | **0** | **3** | **+0.750 / +0.490 (hold +0.257)** | products of the step by the 5 constants registered; per entity FM ~2450, ADPCM-A 1743, ADPCM-B 674, SSG 452 |
| 4 without save state (`rmtest_2610noss`) | `6370a28c` | 3019 | 0 | 3 | +1.063 / +0.626 (hold +0.241) | u_chip 2838: ADPCM-A 800, SSG 209; **the save state of the 2610 costs 2772 ALM** (ADPCM-A 943, SSG 243, FM and ADPCM-B the rest) |

Ceilings of the 2610 (M10K 0, DSP <= 5, slack >= 0 at both corners): **all met**. The cost is
in registers with a load selector per bit (docs/06-save-state.md §8); the way to bring it down
is the one already written for the 2203 (state in chains or in the bank). The numbers of the
current RTL are in `STATUS.md`.
