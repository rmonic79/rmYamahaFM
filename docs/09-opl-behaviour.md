# 09 — OPL models (YM3812, YM3526): behaviour measured on a reference

This document records everything the Yamaha documents (`docs/08-opl-sources.md`) do not say and that the RTL needs in order to
be bit-exact with the reference used by the differential gate. The reference (an existing implementation of the two
chips, one core for the YM3812 and one for the YM3526) is used **only as a black box**: its source has never been read;
every statement below comes from driving its pins and observing its outputs with a script bench, which is not part of
this repository because it needs the reference.

Every item is marked `[MEASURED]` (observed on the reference), and where it contradicts or goes beyond the Yamaha manual
it is listed again in section 11. The two references behave identically except for the wave select logic; "the
reference" means both unless stated.

## 1. Method

- Probes are text scripts (reset, register writes placed at a chosen `cen`, waits counted in `cen` or in samples). The
  bench records the 16-bit output at every sample strobe, the `irq_n` edges and the status reads, each with its `cen`.
- The result does not depend on the number of clocks per `cen` (2, 3 and 8 give identical files): all timing below is
  expressed in `cen` (one `cen` = one master clock period of the chip).
- The findings were assembled into a sample-level model with `cen`-accurate register timing. The model reproduces the
  reference with **zero differences** on about 20,000 targeted probe blocks (both references) and on randomized runs
  (random register writes, including out-of-spec bus timing, rhythm mode and timers): output samples, `irq_n` edges at
  the exact `cen`, and status reads. Section 12 lists the probe families.

## 2. Time base, slots and output

- `[MEASURED]` One sample every 72 `cen`. The sample strobe (and the 72-`cen` frame it defines) is free-running: it is
  **not** affected by reset.
- `[MEASURED]` (outputs compared at every clock, 2 and 8 clocks per `cen`) The sample strobe is high for four `cen`: it
  rises one clock after the `cen` of frame offset 0 and falls one clock after the `cen` of offset 4. The `snd` output
  changes exactly when the strobe falls: a sample is on the output 68 `cen` before the rising edge that announces it and
  stays until four `cen` after it. In this document "sample `n`" is the value read at the rising edge.
- Notation: `C_n` is the `cen` of the strobe of sample `n`. The 18 operators are numbered `s = 0..17` in register
  offset order (`00 01 02 03 04 05 08 09 0A 0B 0C 0D 10 11 12 13 14 15`); channel `c` owns slots `s1 = 6*(c/3) + c%3`
  (operator 1) and `s1 + 3` (operator 2).
- `[MEASURED]` Each operator is evaluated once per frame ("pass"). Pass `q` of slot `s` samples the per-channel
  registers at `cen` `A = C_q + 4s - 4`. Every other input is sampled at `A + d` with the offsets of section 4.
- `[MEASURED]` The output of pass `q` appears in sample `q + 2` for channels 0-5 and in sample `q + 3` for channels 6-8.
- `[MEASURED]` Output = sum of the nine channel outputs, taken modulo 2^17 (signed, it wraps beyond +-65536), then
  clipped to 16 bits (-32768..32767). With the per-channel volume inputs of the reference at unity.

## 3. Bus

- `[MEASURED]` A write is taken at the first `cen` not earlier than the clock of the write pulse (the pulse may fall on
  any clock: sound identical to the reference on random runs with the pulse on each of the 8 clocks of the `cen`; the
  timer registers have their own timing, section 10). The measurement bench derives the
  write pulse from the rising edge of the `cs_n | wr_n` level, so two writes on consecutive `cen` (no inactive level in
  between) are a single write, the first one: this is a property of the bench stimulus, not of the reference, and the
  bus front end of our core detects the same edge.
- `[MEASURED]` Registers `$01`-`$08`, `$A0`-`$C8`, `$BD` take the data immediately (the operators then sample them at
  the instants of section 4).
- `[MEASURED]` A write to an operator register (`$20`-`$35`, `$40`-`$55`, `$60`-`$75`, `$80`-`$95`, and `$E0`-`$F5` on the
  YM3812 only) is **pending**; there is a single pending write. With `U = C + 4s + 4` (any frame), at the first `U` not
  earlier than the last bus write each field of the register is transferred to the operator after its own window `w`,
  provided no bus write occurs in `(U, U + w]`:

  | field | window `w` (cen) |
  |---|---|
  | VIB, EG-TYP, AR, DR, SL, RR, WS | 0 |
  | KSR, MULTI | 4 |
  | AM, KSL, TL | 12 |

  An address write inside the window makes that field retry one frame later. A data write to any other register
  cancels the fields not yet transferred (if it is itself an operator register it becomes the new pending write). A
  data write to the same register replaces the data. The transferred value is effective "as of `U`" for the sampling
  rule of section 4.
- `[MEASURED]` On the YM3526 reference a write to `$E0`-`$F5` behaves as a write to a non-existent register (it still
  cancels a pending write).
- `[MEASURED]` Status read (any `cen`): `{IRQ, T1, T2, 0, 0, 1, 1, 0}`; the masked flags read 0.
- These rules matter only for writes closer than the manual allows (12 cycles after the address, 84 after the data):
  with in-spec timing every write lands.

## 4. Sampling instants of the registers

Relative to `A = C_q + 4s - 4` of the pass that uses the value:

| input | instant |
|---|---|
| key, F-number, block (phase, KSL and rate scaling), FB | `A` |
| CON for the modulation of operator 2 | `A` of operator 2 |
| CON for sending operator 1 to the output | `A` of operator 1 |
| operator registers (all fields) | value transferred up to `A - 64` (section 3) |
| vibrato depth (`$BD` bit 6), wave select enable (`$01` bit 5) | `A + 8` |
| tremolo depth (`$BD` bit 7) | `A + 20` |
| rhythm instrument bits (`$BD` bits 4-0) | `C_q` (once per frame, all slots) |
| rhythm enable (`$BD` bit 5), see section 9 | several instants |

## 5. Phase generator `[MEASURED]`

- 19-bit accumulator per operator; phase = accumulator `>> 9` (10 bits). Per pass: on a rising edge of the key the
  accumulator is cleared, otherwise it is incremented; the output uses the accumulator after this step.
- Increment `= ((((F + v) << block) >> 1) & 0xFFFF) * M[MULTI] >> 1`, `M = 1,2,4,6,8,10,12,14,16,18,20,20,24,24,30,30`
  (twice the manual's multipliers). `v` is the vibrato offset (0 without VIB).
- Vibrato: position `p = (cnt >> 10) & 7` (section 8); `b = (F >> 7) & 7`, halved (`b >> 1`) when the depth bit is 0;
  `v = 0, b>>1, b, b>>1, 0, -(b>>1), -b, -(b>>1)` for `p = 0..7`. Period 8192 samples (6.07 Hz at 49716 Hz).
- The accumulator keeps running while the key is off.

## 6. Operator `[MEASURED]`

- Tables: `logsin[i] = round(-log2(sin((i + 0.5) * pi / 512)) * 256)`, `exp[i] = round((2^(i/256) - 1) * 1024)`,
  `i = 0..255` (the tables of the OPN core). Quarter-wave index: `p[7:0]`, complemented when `p[8]` is set.
- Total attenuation `x = logsin + 4*EG + 32*TL + KSL + AM` (no wrap: beyond the table range the output is silent).
  Magnitude `m = ((exp[255 - x[7:0]] + 1024) << 1) >> x[15:8]` (0 when the shift is 13 or more); peak 4084.
- Waveforms (YM3812 with `$01` bit 5 set; WS uses 2 bits): 0 = `m`, one's-complemented in the negative half; 1 = `m`
  in the positive half, 0 in the negative; 2 = `m` in both halves; 3 = `m` in the first quarter of each half, 0
  elsewhere. A silent operator therefore outputs 0 or -1.
- Feedback (operator 1), in the reference: `f = (o1[n-1] + o1[n-2])` truncated to 13 bits signed, `>> (10 - FB)` (0 when
  FB = 0), added to the phase. The core follows the manual instead: the 14-bit sum `>> (9 - FB)` (section 11, point 9).
  Modulation (CON = 0): operator 2 phase += operator 1 output of the same pass (no shift).
- Channel output: operator 2, plus operator 1 when CON = 1.

## 7. Level terms `[MEASURED]`

- TL: 32 table units per step. KSL: `max(0, ROM[F >> 6] - 8 * (7 - block)) * 32`, shifted right by `3 - KSL`
  (in the reference KSL = 1 -> /4, 2 -> /2, 3 -> /1; 0 = none; the core follows the manual: 1 -> /2, 2 -> /4, section 11, point 8), `ROM = 0,24,32,37,40,43,45,47,48,50,51,52,53,54,55,56`.
- Tremolo: counter `n = (cnt >> 6) mod 210`; `t = n` for `n <= 104`, `210 - n` above; value `t >> 3` (0..13), times 16
  table units with depth 1, times 4 with depth 0. Period 13440 samples (3.70 Hz).
- SL: `32 * SL` envelope steps, SL = 15 -> 992.

## 8. Envelope generator `[MEASURED]`

(As measured on the reference. On rate key scaling, decay at rates 48-63 and release the core follows the manual:
section 11.)

- 10 bits (0 = loud, 1023 = silent), one step = 4 table units. A global counter `cnt` advances once per sample.
- Rates: `rate = 0` when the 4-bit value is 0, else `min(63, 4*R + Rks)`; **release** `min(63, 4*RR + 2 + Rks)`.
  `Rks = block` with KSR = 1, `block >> 2` with KSR = 0 (F-number and NOTE SEL do not enter).
- With `g = rate >> 2`, `r = rate & 3`: shift `sh = max(0, 11 - g)` (attack: `max(0, 10 - g)`). Each operator stores
  the counter bit `cnt[sh]` of its previous pass; a step is possible when the bit of this pass differs from the stored
  one (the stored bit is updated on every pass, also when the rate changes: the comparison is then between different
  bits). Pattern index `i = (cnt >> sh) & 7`, pattern row `r` of
  `01010101 / 01010111 / 01110111 / 01111111` (index 0 first). For `g = 0`: rate 0 never steps, rates 2 and 3 use the
  last row.
- Decay, sustain-less decay and release: `g <= 11`: +1 when the pattern bit is 1; `g = 12, 13, 14, 15`: +2, +4, +8,
  +15 on every pass (no pattern). Saturates at 1023.
- Attack (`e` = current level, `p` = pattern bit; for `g >= 12` the index is `(cnt << 1) & 7`):
  `g <= 10`: `e += ~e >> 4` when `p`; `g = 11`: `e += ~e >> 3` when `p`; `g = 12`: `e += (~e >> 3) << p`;
  `g = 13`: `e += (~e >> 2) << p`; `g = 14`: `e += (~e >> 2) << 1`; `g = 15`: `e = 0` at once (no tick needed).
  Arithmetic shifts; the result is clamped at 0.
- State machine, evaluated per pass on the level **at the start of the pass**:
  - key rising edge -> attack (from the current level); key falling edge -> release;
  - attack with level 0 (and no key edge) -> this pass runs with the **decay** rate and the state becomes decay;
  - decay with level >= SL -> this pass runs with rate 0 (EG-TYP = 1) or with `4*RR + Rks` (EG-TYP = 0; note: without
    the +2) and the state becomes sustain (hold, rate 0) or release;
  - sustain holds whatever EG-TYP or SL become later; AR/DR/RR/KSR/block changes act on the following passes.

## 9. Rhythm mode `[MEASURED]`

- Voices: bass drum = channel 6 as a normal two-operator channel; hi-hat = slot 13, snare = slot 16, tom = slot 14,
  top cymbal = slot 17, each sent to the output directly (no modulation between them). All rhythm outputs are doubled.
- Keys: when the enable is set, the key of slots 12-17 comes from the instrument bits (BD -> 12 and 15, HH -> 13,
  SD -> 16, TOM -> 14, CY -> 17) and the channel key bits of channels 6-8 are ignored. The instrument bits are latched
  once per frame at `C_q`.
- Envelope: as section 8, except that a rhythm operator never holds: after the decay reaches SL it goes to release
  (as with EG-TYP = 0) whatever EG-TYP says.
- Phases, with `h` = phase of slot 13 in the previous pass and `t` = phase of slot 17 two passes before (for the
  hi-hat) or one pass before (for the cymbal):
  `b = (h[2] ^ h[7]) | (h[3] ^ t[5]) | (t[3] ^ t[5])`;
  hi-hat: `{b, 9'h0D0}` when `b ^ noise` else `{b, 9'h034}`; cymbal: `{b, 9'h080}`;
  snare: `{h[8], h[8] ^ noise', 8'h00}`. Tom and bass drum use their own phase. Feedback still applies to operator 1.
- Noise: a 23-bit shift register that steps once per slot (18 steps per sample), `z[t+23] = z[t+22] ^ z[t+14] ^
  z[t+13] ^ z[t]`. Hi-hat and snare read the same bit, each at its own slot (three steps apart). It is held during
  reset and starts from the same state at every release: with the window `w[i] = z[t+i]`, `w = 23'h7C01FF` at the
  release, the first step at the first slot boundary after it. (Seen once per sample it is the recurrence `x[n] =
  x[n-2]^x[n-3]^x[n-8]^x[n-10]^x[n-11]^x[n-13]^x[n-17]^x[n-18]^x[n-20]^x[n-23]`, which is how it was first measured;
  the register was identified from that recurrence and confirmed with the reset released at each of the 72 offsets.)

## 10. Timers, status, reset `[MEASURED]`

- A 4-bit frame prescaler advances at offset 4 of every frame (`C_n + 4`). Timer 1 ticks when its two low bits return to
  0 (every 288 `cen`), timer 2 when all four do (every 1152 `cen`).
- Each timer is an 8-bit up counter: loaded with its register when the start bit goes from 0 to 1; at a tick, if
  started (as written before the tick `cen`): at 255 it reloads and sets its flag, else it increments. Rewriting the
  start bit at 1 does not reload; stopping freezes.
- `$04` with bit 7 set: only clears both flags (immediately; a flag that would be set in the same `cen` or in the three
  following ones is suppressed); the other bits are ignored. With bit 7 clear: start bits and masks are stored, and
  writing a mask bit at 1 clears that timer's flag. `irq_n` is low when an unmasked flag is set; flags are set also
  while masked and show up when unmasked.
- CSM (`$08` bit 7) and NOTE SEL (`$08` bit 6) have no effect in the reference (the core follows the manual on both:
  section 11).
- At clock resolution (write pulses placed on every clock of the `cen`, outputs compared at every clock): a data write
  to `$02`, `$03` or `$04` is taken at the clock of the write pulse and enters the timer logic at the first `cen` after
  that clock, before the tick of that `cen` (a start bit written one clock before a tick is seen by it). On `irq_n` and
  on the status the masks act from the clock of the pulse, the flag clear of `$04` bit 7 from the following clock, and a
  flag set by a timer appears one clock after the `cen` of the tick. The other registers are taken at the first `cen`
  not earlier than the pulse (section 3).
- `dout` is the status at every clock, whatever `cs_n`, `wr_n` and the address are.
- Reset clears every register, the timers (registers, counters, flags, prescaler), the envelope (1023, release), the
  phase accumulators, the LFO and envelope counters and the noise. During reset the counters do not advance: the
  envelope counter advances at offset 4 of each frame, the LFO counter at offset 0 (the operators of slots 16 and 17
  read the tremolo after that advance), the prescaler at offset 4.
- Most probes release the reset so that its last active `cen` is offset 56 of a frame; then, numbering the samples from
  the frame in which reset was asserted, pass `q` has `cnt = q - 1`.
- Reset released at each of the 72 offsets of the frame (probes `rsta`, `rsb_*`: envelope with tremolo and vibrato,
  timers, each rhythm voice): the frame keeps its phase; the envelope counter and the timer prescaler advance at the
  first offset 4 outside reset; the LFO counter (tremolo, vibrato) advances only from the first frame that starts
  (offset 0) outside reset, so it is one sample behind the envelope counter when the reset ends at offsets 0-3; the
  noise register (section 9) is held during reset and steps once per slot from the release.

## 11. Where the reference departs from the Yamaha manual

Decided on 2026-12-09: on points 1-4 the core follows the **manual**; on 2026-12-15 also on points 8 and 9. The
reference stays the term of comparison for everything else. The behaviour of the reference on those six points is kept in the RTL under the macro `RM_OPL_REF`
(bench only): with it the differential gate is at zero everywhere; without it the differences are the ones listed here
and nothing else (the randomized runs `neu_*`, which never touch the six points, are at zero without the macro).

1. Rate key scaling. Manual (YM3812 application manual p. 13-14, Table 3-2; pages are PDF pages, as in `docs/08-opl-sources.md`): `RATE = 4 x R + Rks`, `Rks = N` with
   KSR = 1 and `N / 4` with KSR = 0, `N = 2 x block + F-number bit`, the second bit from the MSB with NOTE SEL = 0 and
   the MSB with NOTE SEL = 1. Reference: `block` and `block / 4`, NOTE SEL without effect. **Core: manual.**
   `[CHOICE]` NOTE SEL is read when the envelope rate of the slot is computed (no measurement possible).
2. Decay and release at rates 48-63. Manual (p. 18, Table 3-6, 0-96 dB): 19.20, 15.36, 12.80, 10.96 ms at rates 48-51,
   half of that every four rates, 2.40 ms at 60-63: 1, 2, 4, 8 steps per sample at rates 48, 52, 56, 60 and x 5/4, 6/4,
   7/4 on the rows in between. Reference: 2, 4, 8, 15 steps per sample, no rows. **Core: manual.** `[CHOICE]` the manual
   gives times only: inside a group of four samples the doubled steps are placed by the same pattern of the lower rates
   advanced two positions per sample (1 1 1 1 / 1 1 1 2 / 1 2 1 2 / 1 2 2 2 times the base step), which is what the
   attack does at these rates. (The table counts 96 dB as 960 steps of 0.1 dB; the envelope has 1024 steps of
   0.09375 dB, at every rate, so the times of the table are 15/16 of the real ones at every rate.)
3. Release. Manual (p. 17): the release has the times of the decay, `RATE = 4 x RR + Rks`, zero when RR = 0 (no
   release). Reference: `4 x RR + 2 + Rks`, also with RR = 0. **Core: manual.**
4. CSM. Manual (p. 13, p. 11): with CSM = 1 and every channel keyed off, at each overflow of timer 1 all the slots are
   keyed on and immediately off. Reference: no effect. **Core: manual.** `[CHOICE]` at the overflow every slot sees its
   key on for exactly one pass (the 18 passes that follow the tick), also when the timer flag is masked; in rhythm mode
   the rhythm slots keep their rhythm keys.
5. Reset. The reference does not reset its frame counter, emits samples during reset, and two spurious samples (1872,
   1248) follow power-up. **Core:** the frame counter is free-running as in the reference (power-up value defined, not
   touched by reset, saved in the savestate), so the core is identical to the reference for a reset released at any
   `cen`; during reset the output is zero and no spurious sample follows power-up.
6. Out-of-spec bus timing loses or delays writes with the rules of section 3. **Core: as the reference.**
7. Tremolo 3.70 Hz and vibrato 6.07 Hz (the manual: 3.7 Hz and 6.4 Hz). **Core: as the reference.**
8. KSL codes. Manual (p. 16, Table 3-4): KSL 01 = 3 dB/octave, 10 = 1.5 dB/octave, 11 = 6 dB/octave. Reference: 01 =
   1.5 dB/octave, 10 = 3 dB/octave (section 7). **Core: manual.**
9. Scale of the feedback. Manual (p. 21, Table 3-8): FB 1..7 = modulation factor pi/16, pi/8, pi/4, pi/2, pi, 2 pi, 4 pi.
   For a full-scale output of operator 1 (4084; 1024 phase steps are one period) that is the sum of its last two outputs
   `>> (9 - FB)`. Reference: the sum truncated to 13 bits (it changes sign when two consecutive outputs together exceed
   the full scale of one) and `>> (10 - FB)`, half the modulation of the manual (section 6). **Core: manual**, with the
   sum on 14 bits. `[CHOICE]` the manual gives the factor only: the outputs summed are the last two, as in the reference.

Points 8 and 9 were added on 2026-12-15. They were found on the music of a game: the same register writes, voice by
voice, on the core and on an independent software implementation of the chip, which follows the manual on both. With
the two points as the manual the voices that differed agree (for example, a voice with FB 6 went from a correlation of
0.66 to 0.98, and its third-octave bands from 8.2 dB rms of difference to 0.6 dB).

## 12. Probe families of the differential bench

Operator and phase (`q_*`), envelope attack / decay / release / sustain (`ea*`, `ed*`, `er*`, `esl`, `ekey`, `f1`, `sb*`),
rate scaling (`erks`), KSL (`eksl*`), LFO (`lam`, `lvib*`, `f2`), mix (`xmix`), reset and counters (`zrst`, `f3`, `f3b`,
`gc`, `h2`), register sampling instants, one write per `cen` of the frame (`wtl`, `wkon*`, `wb0`, `wr_*`, `wfc`), bus
(`gap*`, `dd`, `intr_*`, `lw`, `pw_*`, `px`, `pg*`, `tw`), rhythm (`rhy*`, `rh_*`, `rph`, `rk`, `rcf`, `wrk_*`, `wren*`),
timers (`tim`, `tm_*`), randomized runs (`rnd_*`), per-channel volume (`volp`, `vol_*`), write pulse on each clock of
the `cen` with the outputs compared at every clock (`wo_*`, `wt_*`), reset released at each offset of the frame (`rsta`,
`rsb_*`), randomized runs that never touch the six points of section 11 (`neu_*`).

## 13. Per-channel volume inputs of the reference `[MEASURED]`

The reference has nine 8-bit volume inputs, one per channel, with `8'h10` = 1. Measured with one voice sounding at full
amplitude over a whole period, for 13 volume values, and with random volumes on the randomized runs:

- Every term that enters the mix (the output of an operator routed to the output, already doubled for the rhythm
  voices) is multiplied by the volume of its channel, divided by 16 (arithmetic shift, rounding towards minus infinity)
  and limited to 14 bits (-8192..8191). The terms are then added as in section 2. With two operators of a channel
  routed to the output (CON = 1) each one is limited by itself (maximum of the channel 16382).
- At volume `8'h10` a term never reaches the limit (at most 2 x 4085), so the limit is invisible at unity.
- In rhythm mode a rhythm voice takes the volume of the channel its operator belongs to: bass drum channel 6, hi-hat
  and snare drum channel 7, tom and cymbal channel 8.
- A silent operator in its negative half period outputs -1 (section 6), -2 for the rhythm voices: with a volume above
  1 these become visible in the sum (for example -3 per silent rhythm voice at `8'h11`).
