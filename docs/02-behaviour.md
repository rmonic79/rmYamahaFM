# 02 — Behaviour measured at the pins: the source of the RTL

Everything here was **measured** with the differential bench of the private verification tree
(the core and a reference YM2203 implementation side by side, same clock, same reset, same
writes, outputs compared on every clock; `cen` = 1 clock in 24), not transcribed from any
source. Where the manual says otherwise, it is noted. The YM2203 is the chip described here;
what differs on the six-channel models is in docs/03-family.md, the ADPCM sections in
docs/04-adpcm.md.

Three kinds of fact appear below, and they are tagged where it matters:

- behaviour the **manual states** and the measurement confirmed (`[SOURCE]`);
- behaviour the manual does **not** give, taken from the reference (`[MEASURED]`). The
  envelope engine, the CH3 and CSM details, the detune table and the output limiter are of
  this kind: they are listed as **"no manufacturer source"** and kept as they are by the
  author's decision, to be closed with a measurement on the real chip (or the OPNA manual,
  where it has the table);
- what is **open** (`[OPEN]`, `[TO MEASURE]`).

## 1. Clock, sample, prescaler

- Sample period = **72 cen** (12 slots × 6 cen) with prescaler /6; **36** with /3; **24**
  with /2. `[SOURCE]` the manual gives fM/72 at /6.
- `snd_sample` is high for **one tick** of the internal clock (6 cen with /6, 2 with /2),
  once per sample.
- The prescaler acts on the **address write alone** (`$2D`, `$2E`, `$2F`, no data). A
  two-bit model: A set by `$2D`, cleared by `$2F`; B set by `$2E`, cleared by `$2F`. A = 0 ->
  /2 (even with B = 1); A = 1, B = 0 -> /6; A = 1, B = 1 -> /3. Reset: A = 1, B = 0 (/6).
  Consequence, measured: after `$2E`, a `$2D` does **not** bring back /6 (B stays 1): it
  takes `$2F` then `$2D`. `$2E` after `$2F` stays at /2.
- The new divider counts **from the cen of the address write** (216 changes measured, 6
  transitions, none outside). The cen counter inside the tick (`cit`, 4 bits) ends the tick
  at `cit == T-1` or at `cit == 15`: a change of T with `cit` already beyond `T-1` makes that
  tick last up to 16 cen.
- The sequence counters (tick, cit) and the SSG divider are **not cleared by reset**: the
  phase after a reset depends on when the reset happened; at power-up the counters are at 0
  (the cen of the pulse). `snd_sample` keeps running during the reset.

## 2. Reset and power-up

- `[SOURCE]` the manual requires IC low for at least 72 cycles. With a reset of 100 cen or
  more the output is 0 and stable. With a shorter reset (8..50 cen) the reference resets
  only the slots that pass under it and then plays with a mixed state: outside the
  specification, **not reproduced**, declared. It is the only residual difference of the
  whole YM2203 suite (25 samples).
- State after reset: all registers `$00`; `irq_n` = 1; the prescaler back to /6; the I/O
  ports (data and enable) go to zero at the first clock with `rst` = 1.
- At power-up the first cen gives no pulse: the first pulse is at cen 72. With the reset
  active at power-up the first sample emitted is **75** (3 × 25: the three S4 with phase 0
  and attenuation 0, the power-up state of the bank), then 0.
- **Flushing of the FM chain when the reset arrives with a note playing.** Let `s` be the
  cen in which the reset becomes visible at the internal cen, and `c = 6k + 1` the cen of the
  turn of slot `k` in the round being summed:

  | Condition | Effect on the contribution of the slot to that round |
  |---|---|
  | `s <= c - 1` | the channel switches to algorithm 0 for the choice of the carriers: S1, S2, S3 no longer sum, S4 remains |
  | `s <= c - 61` | phase at zero and **one extra envelope step** (measured at rate 62: 21 -> 19, 526 -> 482) |
  | `s <= c - 73` | modulation routing with algorithm 0 and feedback 0 (from the second turn under reset) |
  | `s <= c - 121` | the state of the slot goes to rest: what is summed afterwards is the state at rest |

  With the position of the reset inside the cen: visible at the internal cen of cen `p` if
  the reset rises 0 clocks after the raw cen; from 1 to 23 clocks after it counts as cen
  `p + 1`. The extra envelope step (22 cases × 12 consecutive samples: decay at rates 62..16
  and 0, attack at rates 56..24, release, three cases with KS 3 and block 7) is computed with
  the **envelope counter at zero**: there is a step only if the bit chosen by the last pass
  was 1, and below rate 48 the increment is zero (table index 0). The key code is that of the
  slot's fnum copy, which follows the reset of the registers one round late.
- **Registers written just before the reset.** A write already taken continues its journey:
  if the consumption tick of the register (turn of the slot + o, §9) passed before the reset
  entered the stream, the new value reaches the output during the flushing with its usual
  latency; otherwise the write is lost. Seen on TL, MUL, KS, DR and the SSG-EG mode; no
  visible effect for AR, SR, SL, RR, DT, fnum, block and key-off. Boundary measured at one cen:
  the data seen in the same cen as the turn does not enter. Under reset the modulation memory
  keeps filling with the real outputs.
- **SSG-EG extra contribution**: modes 8 and C, held note, reset begun less than 11 ticks
  ago: one extra contribution at the turn after the rest, worth 25 whatever the TL, and it
  looks at the mode of a write already taken even if not yet merged.
- **Power-up** (probes `puwr`, `puwr2`, `pul`): the first tick after power-up does not enter
  the reset history (slot 8, S2 of channel 3, with a 72-cen reset never goes to rest; with 100
  cen it does one round later); for the first six turns the output of the operator is zero
  (tried 3 to 9: only 6 brings every probe to zero); after the release the routing uses what
  was written, with its 12-tick latency. `[OPEN]` resets shorter than 20 cen from power-up:
  the third sample is 73 / 48 / 625 on the reference and 75 / 50 / 25 here (two of the three
  S4 are 24 instead of 25, and with two ticks of reset the S4 of channel 3 is modulated by a
  round-0 output that here is zero).
- **Power-up with an immediate write of ALG** (`puwr`): with a 150-cen reset or more no
  difference; with 100 and 72 cen, if `$B0-$B2` is written within 17 cen of the release, the
  operators still flushing become carriers and the reference sums them **without
  modulation** (its modulation memory is still at zero), this core with the modulation of the
  round before. Not reproduced, declared.

## 3. Bus, busy, status, ports

- **Busy** (bit 7 of the status): never after an **address** write; after a **data** write
  (any register, SSG `$00` included) it lasts **32 ticks** of the internal clock, from the
  data write to the last cen of tick j+31 (j = tick of the write, ticks counted from the
  turns): 192 cen with /6 for a write in the first cen of a tick, 64 with /2. Busy rises **at
  the clock of the cen of the write**; it is visible in a read from the clock after.
- **Writes during busy ARE accepted** (timer A loaded by the second of two consecutive writes
  without a wait). Busy is only a flag.
- `dout` with `addr` = 0 = status: `{busy, 0, 0, 0, 0, 0, flag B, flag A}`. With `addr` = 1
  = the SSG register `reg[3:0]` for ANY selected address (`$10` -> register 0, `$21` -> 1,
  `$A0` -> 0, `$FF` -> F). Register 1 reads back 4 bits (SSG coarse period). Registers `$E`
  and `$F`: in output mode (`$07` bit 6 / bit 7 = 1) they return the register, in input mode
  the pin. `dout` at rest (`cs_n` = 1) = `$00`; it is a registered copy (one clock) of the
  status or of the SSG register, read with `cs_n` low.
- I/O ports: `$07` bit 6 -> IOA output enable, bit 7 -> IOB; the port outputs are the
  registers `$0E/$0F` always (even with the enable low); the written value appears two clocks
  after the start of the bus cycle.
- All the internal state advances at the clock AFTER the cen (`cen_i`): `snd_sample`,
  `fm_snd`, `irq_n`, `psg_*` change at c1. The flag is readable from c2, `irq_n` from c1.

## 4. Timers

`[SOURCE]` the manual gives the registers and the formulas; the details below are measured.

- **Timer A** steps once per sample, at the falling edge of the pulse (c = T). `$27` bit 0
  from 0 to 1 -> load at the next step (no flag); then at every step `c := c + 1`, flag when
  the value before the increment is >= 1022 (that is 1023 − NA steps after the load, minimum
  1); after the flag the counter reloads at the step after (period 1024 − NA steps; NA =
  1023: 2 steps). Rewriting bit 0 = 1 does not reload; an NA written while running counts
  from the next load.
- **Timer B**: load at every step, count only at the steps of the samples that are multiples
  of 16; the /16 divider is held at zero during reset and counts the steps after the release
  (first step of B at the 16th step after the release, for resets of 30..244 cen, from
  power-up or while running); no write of `$27` and no overflow of timer A moves it. Flag on
  the true overflow: value before the increment >= 255 (NB = 250 -> 6 steps of /16 after the
  load, NB = 255 -> 1).
- Flag reset: `$27` bits 4 and 5 (self-clearing). Flag and IRQ fall at once (the flag reset
  acts one clock after the write). The window in which a flag reset written as data is still
  applied closes at the cen with `cit == 1`, the same in the three prescaler modes.
- **Disagreement with the OPNA manual**: with the enable at 0 (`$27` bits 2 and 3) the
  reference **sets the status flag anyway** and masks only `irq_n`. The manual says "the
  flag does not change". The reference is followed, and noted. `irq_n` falls only if the
  enable was 1 at the moment of the overflow, and rises at once if the enable is removed or
  with the flag reset; the enable is see-through on the registered bus (`$27 <- 05` with the
  flag high lowers `irq_n` at the start of the cycle, `$27 <- 01` raises it).
- Timer A with NA = 1023 and the flag already high: it stays high (no pulse).

## 5. Key-on (`$28`)

- Bits 4/5/6/7 -> the slots at register offset **+0 / +8 / +4 / +C** (S1, S2, S3, S4 in the
  manual's names). Bits 2..0 = channel (0, 1, 2); bit 2 ignored on the 2203 (`$03` is
  nothing).
- **Slot order** (12 per sample, measured from the write cut-offs): `ch0S1 ch1S1 ch2S1 ch0S3
  ch1S3 ch2S3 ch0S2 ch1S2 ch2S2 ch0S4 ch1S4 ch2S4` — that is the register order (`$x0 S1, $x4
  S3, $x8 S2, $xC S4`), position = operator × 3 + channel.
- One buffer only: `{channel, 4 bits}`, overwritten by every write of `$28`; every slot
  consumes it at its own turn (the four slots of the channel within one round). A second
  write before the last consumption replaces the first (`$80` at c61 then `$81` at +65 -> only
  channel 1 starts; at +66 -> both; `$80` then `$00` one cen later -> nothing). **Any data
  write replaces the buffer**: a key-on not yet consumed is lost.
- The key-on **clears the phase**: the first audible sample is index 0. The envelope effect
  is at `Rr + 3` rounds (Rr = the round of the registration), the phase cleared at the PG of
  round `Rr + 2`; a key-on written before its slot sounds **4 sample pulses later**, after the
  cut-off 5. The key-on is an edge: a 1 rewritten on a slot already on does nothing. Between
  Rr and Rr+2 no envelope step (`sel` follows the bit, §8).

## 6. The operator — confirmed exactly (0 mismatches on 2199 samples, then on the whole suite)

- **Phase**: 20-bit accumulator; table index = bits [19:10]; **increment per sample = (fnum
  << block) >> 1, × MUL** (MUL = 0 -> × 0.5). `[SOURCE, corrected]` the OPNA manual writes
  144 in the F-Number formula because the OPNA has 24 slots; for the OPN (12 slots) the same
  fnum sounds one octave higher: **f = fnum × 2^(B−1) × fM / (72 × 2^20)**.
- Quarter wave: `i = p[8] ? ~p[7:0] : p[7:0]`; sign = `p[9]`.
- `att = logsin[i] + TL × 32 + EG × 4`; `out = ((exp[~att[7:0]] | 0x400) << 2) >> att[12:8]`,
  negated if `p[9]`; zero when the shift is 13 or more. Maximum 8168. The tables are
  `scripts/gen_tables.py` (round half up): width and rounding **confirmed** by the
  comparison, not taken from any source.
- **TL**: **32 units per step** (0.75 dB). `[SOURCE]` the step; `[TO MEASURE]` the ceiling
  of `att`.
- **Detune** (`[MEASURED]`, probe `dt32` on all 32 key codes, 0 mismatches; `[SOURCE
  AVAILABLE, TO COMPARE]` the OPNA manual has Table 2-6): increment delta for DT 1/2/3 (DT
  5/6/7 the opposite, 0 and 4 none), key code `kc = block × 4 + note`, note `N4 = F11`, `N3 =
  F11 & (F10 | F9 | F8) | !F11 & F10 & F9 & F8`:

  ```
  kc  0- 3: 0 1 2     kc  4: 1 2 2     kc  5- 7: 1 2 3     kc  8: 1 2 4     kc  9-10: 1 3 4     kc 11: 1 3 5
  kc 12: 2 4 5        kc 13-14: 2 4 6  kc 15: 2 5 7        kc 16: 2 5 8     kc 17: 3 6 8        kc 18: 3 6 9
  kc 19: 3 7 10       kc 20: 4 8 11    kc 21: 4 8 12       kc 22: 4 9 13    kc 23: 5 10 14      kc 24: 5 11 16
  kc 25: 6 12 17      kc 26: 6 13 19   kc 27: 7 14 20      kc 28-31: 8 16 22
  ```

  The detune adds to the base increment `(fnum << block) >> 1` before the multiplication by
  MUL. Function `rm_dt` in `rtl/rmYM2203_fm.sv`.

## 7. Algorithms, modulation, feedback — closed (2026-09-08)

Exact model, fitted on recordings and then verified blind on new recordings without free
parameters:

- **Modulation**: `idx = phase[19:10] + ((sum of the modulator outputs) >> 1)`, 14-bit signed
  outputs, signed sum, arithmetic shift, index modulo 1024. Connections = Figure 2-3 of the
  OPNA manual `[SOURCE]` (alg 0: S1→S2→S3→S4; 1: S1+S2→S3→S4; 2: S1 + (S2→S3) → S4; 3:
  (S1→S2) + S3 → S4; 4: S1→S2, S3→S4; 5: S1→S2, S3, S4; 6: S1→S2, S3, S4; 7: all carriers).
- **Feedback (S1 only)**: `idx += (o1[n−1] + o1[n−2]) >> (10 − FB)` for FB = 1..7, 0 for FB =
  0. No extra `>> 1`.
- **Link delays** (in rounds of 12 slots; slot order S1 = tick 0, S3 = 3, S2 = 6, S4 = 9):
  **S1→S2, S1→S3, S1→S4, S2→S4, S3→S4 = 1 round; S2→S3 = 2 rounds.** One latency L from the
  tick of the slot to the availability of its output, with 9 < L ≤ 15 ticks: every carrier
  sees the modulator of the round before, except S3 which at tick 3 does not yet have S2 of
  the round before (tick 6 + L > 15) and uses the one of two rounds before. Consistent with
  the feedback (`o1[n−1]`, `o1[n−2]`).
- **Start**: every slot samples the key-on at its own tick; with the write at phase 60
  (after the S4 cut-off) the four slots start in the same round, at phase 0.
- **Output**: all the carriers of the same round enter the same sample (no relative delay
  between S1..S4), then the limiter.
- **Two latencies of `$B0`** (probes `algw`, `algx`, 72 phases, four audible operators): the
  **choice of the carriers changes at once** (latency 0); **the routing (who modulates whom)
  changes 12 ticks later**, the same latency as the feedback. From ALG 7 to 0 the transition
  sample is "S4 alone, not modulated"; from 0 to 7 "S4 still modulated by S3, plus S3 as a
  carrier". A probe that changes a register must have audible what that register touches:
  the earlier probes changed the algorithm with one audible operator and the routing was
  invisible.

Blind verification: alg 0..7 with ALL TLs at 0 (modulators at full scale, sums up to ±16336,
index wrap, limiter active in alg 7) and FB 1..7 with fnum 1500 block 3: **0 mismatches on
16,500 samples**. Coverage: 8 algorithms, 8 feedback levels, two phase increments, two
modulator TLs, MUL = 1, DT = 0, one channel, AR = 31; the rest is covered by the full suite.

## 8. Output and limiter

- `fm_snd` = sum of the channels (16 bits): 2 carriers -> 16336, 3 -> 24504 (2×, 3× 8168).
- **Limiter** (`[MEASURED]`, no manufacturer source; probe `limit2`): `y = 28000 + (|x| −
  28000) >> 4` (sign kept, rounding towards zero) for ALL the points measured up to |x| =
  62888 (8 carriers of 2 channels, 0 points outside). Knee exactly 28000. One-adder form
  chosen for the timing: `y = (x >>> 4) + 26250` (+1 for negative x with a remainder). 12
  carriers (3 channels): |x| up to 98016 -> y up to 32376, inside 16 bits.
- `snd` = `fm_snd` + (SSG << 5 on 10 bits; here << 3 on the 12-bit SSG sum, same full scale)
  in 16 bits WITH wrap-around (measured: fm 13492 + 24480 -> −27564).

## 9. Latencies per register (`[MEASURED]`, probes `cutoff` at one-cen steps, `clk2`, `clk3`)

For every register: `o` = tick of the consumption relative to the turn of the slot (a write
seen before the cen (tick k+o, cit 1) enters), `L` = samples between the consumption and the
first sample that feels it.

| Register | o | L | Notes |
|---|---|---|---|
| `$28` key-on/off | 0 | 4 | envelope effect at Rr+3, phase cleared |
| TL `$4x` | 4 | 4 | |
| MUL `$3x` | 2 | 4 | |
| DT `$3x` | 1 | ~4 | sharp cut-off at k+1, latency blurred by the drift |
| fnum `$A0-2` (with the latch `$A4-6`), special `$A8-A`/`$AC-E` | 0 | 3 | **per slot**: consumed at the turn of the slot, new increment from the round after (W+1 before the turn, W+2 after); `$A4` alone has no effect (the latch is applied with `$A0`). The first round with the new increment shows the truncated fraction (1024 -> 2047: +3 indices then +4) |
| AR `$5x` | 1 | 4 | |
| KS `$5x` | 2 | 4 | |
| RR `$8x` | 1 | 4 | measured after a key-off |
| DR, SR, SL, SSG-EG | (1) | (4) | the step at rate >= 48 falls only at a change of the counter (every 3 rounds): cut-off not resolvable; assumed as AR/RR |
| FB `$Bx` | 0 | 3 | |
| ALG `$Bx` | 0 | 2 | |
| CH3 mode `$27` | 1 | 3 | |

In the RTL these latencies are obtained (fnum/block apart: flip-flop registers copied per slot
at the turn) by delaying the **merge** of the write into the word of the slot (docs/01 §4),
and with the phase cleared by the key-on at the PG of the round after the registration.

## 10. The envelope — closed 2026-09-24: one "selected bit" engine, 0 mismatches on 1139 fitted recordings and 25 blind ones

> `[MEASURED, no manufacturer source — 2026-11-10]` the rate -> increment engine (selected
> bit, counter, patterns) is behaviour taken from the reference: the OPNA manual gives only
> the key scaling of the rates (Table 2-8). Kept as it is by the author's decision; it closes
> with a measurement on the real chip (or on the silicon).

Probes, all from reset with an identical prologue (reset 100 cen, all slots silenced, patch,
frequency, 20 samples, key-on at phase 60; key-on and key-off logged): `env5` (432 cases),
`env6` (45 non-SSG + 17 SSG fitted, 6 + 4 blind), `env7` (60: key-off from states a0 / s128 /
d43 / d21 / d19 × RR 2/4/12/15 × Ro mod 3), `env8` (32 DEC→SUS transitions in SSG; 10 blind
SSG with key-off and slow attack), `env9` (550 planned key-off cases: phase ATT/DEC/SUS × old
rate 0/19/21/43/53 × RR 13/21/53/63 × E tick / not tick × old slot enabled × pattern bit, SSG
too; 12 blind with parameters fixed beforehand).

### The engine (per slot, every round r = sample of the slot; cnt = r / 3, cleared at reset)

- **Rate**: `0` if R = 0, otherwise `min(63, 2R + (kc >> (3 − KS)))`; for RR: R = 2·RR + 1.
  Shift `sh = 12 − (rate >> 2)` in decay, `11 − (rate >> 2)` in attack, saturated at 0 (rate
  >= 48 -> 0).
- **Selected bit**: `bit = (cnt >> sh) & 1` with the rate of the CURRENT phase (rate 0 ->
  the bit at shift 12). A per-slot register `sel`. Every round: **if `bit != sel` -> one step
  (no other mask) and `sel := bit`**. The step: attack `att += (~att) >> 4` if `PAT[rate &
  3][(cnt >> sh) & 7]` (rate >= 48: `m·(((~att)·b) >> 4)`, b = 1 << ((rate − 48) >> 2) ≤ 8;
  the right shift does not go below 2 and the group 60..63 doubles afterwards: `(~att >> 2)
  << 1`, not `~att >> 1`, probe `atkfn`); decay `att += 2·PAT[rate & 3][(cnt >> sh) & 7]`
  (rate >= 48: `PAT48[rate − 48][cnt & 7]`), × 4 with SSG on, saturated at 1023. Rows
  `PAT[0..3]` = (0,1,0,1,0,1,0,1) (0,1,0,1,0,1,1,1) (0,1,1,1,0,1,1,1) (0,1,1,1,1,1,1,1);
  `PAT48`: 1 << lb, doubled by row (1: idx 3, 7; 2: odd idx; 3: idx & 3 != 0; never for lb =
  3).
- This reproduces the regular ticks (the bit at `sh` changes exactly when the counter
  increments with a carry up to that bit) **and all the "unmasked" steps at the changes of
  rate**, which were the three open points:
  - **key-off** (REL effective at `E = Ro + 3`, Ro = R + (p > 53)): a step at E if
    `bit_REL(cnt) != sel`, where `sel` is the old bit; the regular tick of the old phase at E
    does not happen.
  - **key-on** (effect at `Rr + 3`, ATT phase for the compare; with AR >= 62 `att = 0` and
    ATT→DEC AFTER the compare): an attack step if `bit_ATT(cnt) != bit_RR(cnt)`.
  - **DEC→SUS**: at the round after the transition step, a SUS step if `bit_SR(cnt) !=
    bit_DR(cnt)`. Visible with SSG (× 4): 32/32 transitions of `env8`. ATT→DEC: the same
    mechanism at the round after.
- Transitions: ATT→DEC when `att == 0` (after the step, or after `att = 0` forced); **DEC→SUS
  at every round in which `att >= SL << 5`** (SL 15 -> 1023), step or no step (probe `dr31`,
  9 cells × 3 alignments: with SL 0 and DR 31 the reference takes the DEC step only if the EG
  clock falls in the round of entry into DEC; the previous rule "only after a step made in
  DEC, or at a tick" was over-fitted to one alignment); ATT→DEC also in EVERY round in which
  att == 0 (probe `rekey4`).
- **SUS -> DEC when SL is raised above the current level in steady state** (probe
  `slraise` on the YM2203 reference, `m20` on the YM2612 one): the DEC/SUS choice is the
  compare `att >= SL` at every round, not a persisting state. `[OPEN]` the first step of the
  re-entered decay: on the YM2612 reference in the very round; on the YM2203 one (`slraise2`,
  `slraise3`) one sample later in 1 case out of 4, following the parity of the EG counter.
  The two references disagree, so neither is the target: the manual decides, and it is
  silent. Kept at "in the very round".
- **Slowest decay class** (rates 2 and 3, shift 12): the reference steps at every change of
  bit 12 of the counter except when bits 14:12 are zero: row 3 of the pattern table for both
  rates (probes `egslow`, `eg1`, 210,000 samples; the first difference fell at sample 49,152
  from reset, beyond the reach of the earlier probes). In attack (shift 11) rates 2 and 3
  follow rows 2 and 3; rates 4..7 in decay rows 0..3.
- **Instantaneous attack** (rate >= 62): at the effect of the key-on, at the SSG restart,
  and in EVERY round of ATT (probe `cut2`, AR 4 -> 31 written during a slow attack: att = 0
  at once).
- **The EG counter is linear, 15 bits** (0x7FFF at reset: the first clock gives 0), changing
  at the rounds P = 1 mod 3 (P = pulses since the first after reset); at rate 0 a phase
  follows **bit 12** in `sel` (probes `egdrift`, `egwrap`: the entry step into REL changes
  outcome in [4096, 8192) and [12288, 16384) clocks). The models "12-bit counter skipping
  zero" and "bit 0 inverted per round" were tried and rejected (AR 4 at s39930 / s45561: bits
  3..9 stay linear). Reset: the pulse fallen under reset is remembered and recovered at the
  falling edge of the pulse if the reset has already been released (probe `rstphase`).
- The sample `s` shows `att` after round `r(s) − 1` and the PG phase of round `r(s) − 4`.

### SSG-EG (bit 3 on, 2 attack / initial inversion, 1 alternate, 0 hold)

- Decay × 4; output `inv ? (512 − att) & 1023 : att`; `inv := bit 2` at the key-on, cleared
  at the key-off; **the inversion stays until a key-on or a key-off changes it, with SSG off
  too** (probe `ssgoff`; `m36`/`m37` on the YM2612 reference: SSG switched off on an inverted
  note -> the note stays mute until the key-off).
- **Threshold with one tick of look-ahead**: at a tick (keyed, not hold, not ATT, att < 512)
  if the step of the next tick would bring att >= 512 -> internal key-on registered at K = r +
  1: hold modes -> hold at T + 1 (`inv ^= alt`), otherwise PG cleared at K (only if not
  alternate), EG effect at K + 3 (ATT phase, `inv ^= alt`; AR >= 62: att = 0 -> DEC).
- Four rules measured on 2026-09-27 (probes `ssg08`, `ssg08b`: AR 29/24/20/16/12 × 6
  alignments × modes 8/C + block 2 MUL 1; `ssgtrace`; `ssghold`: modes 9/B/D/F × RR 15/12/8 ×
  6 alignments; `ssgkoff`), 72/72 at gap 0:
  1. **Slow attack (AR < 62) with att >= 512: NO entry restart.** The first step falls at
     the first useful tick after the effect of the key-on, without stops.
  2. **The PG phase is held at zero** while SSG on, keyed, ATT phase, att >= 512 (modes
     without alternate): the sound starts with phase 0 in the round of the step that goes
     below 512. Not in the round of the instantaneous attack (probe `f6` on the YM2610
     reference, mode 8 with AR 31: at the first round the phase already runs).
  3. **Hold: `sel` is NOT frozen**: it follows the bit at every round (hold blocks only the
     step); in hold the rate is 0 (probe `ssghold2`, 24 alignments × bit 12 at 0 and 1). At
     the key-off from hold no resynchronisation: an immediate release step in the round of
     the effect if `bit_RR != sel`.
  4. **Silence after the key-off (modes without alternate and hold)**: from the first round
     with the slot off in which att >= 512 (before the step), att = 1023 AND mute output in the
     same round, with the inversion active too (mode C: 512 − 1023 -> 31 for one sample). It
     covers the tick that crosses 512, the immediate key-off step (499 -> 531) and att already
     >= 512 at the key-off. Not in the round of the key-on with 24 slots (probe `f6`).
- **Mute in attack above 512** (output 1023 when on, keyed, ATT, att >= 512): only in modes 8
  and 12 (probe `f7` on the YM2610 reference, slow attack KS 3 / AR 21 / block 0: in mode 9
  above 512 the reference sounds, in modes 10/11 too; in 13 the inversion is silent by
  itself), and not in the round of the instantaneous attack.

### Coverage and results

AR ∈ {1, 2, 4, 6, 8, 10, 12, 14, 16, 20, 24, 26, 28, 30, 31}, KS 0..3, kc 2/10/24/26/27/30 ->
rates 5..63; DR ∈ {4, 6, 8, 9, 12, 14, 16, 18, 20, 22, 24, 25, 26, 27, 28, 31}; SR ∈ {0, 4, 7,
8, 9, 10, 11, 12, 13, 14, 17, 20, 24, 25}; SL ∈ {0..9, 11, 15}; RR ∈ {1..9, 12..15}; key-off
from ATT/DEC/SUS with old rate 0..53, E tick / not tick, old slot enabled or not, pattern bit
in the 4 cases, cnt & 7 all values; SSG modes 8..F (key-off, transitions SL 64..256, slow
attack 27/35/43 in modes 8/C). Results: 432 + 45 + 17 + 60 + 3 + 32 + 550 recordings fitted,
**0 mismatches**; blind: `e9b_01..12` (mixed key-offs, KS 2 / kc 27, SSG A/8), `e6b_ar26 /
ar10 / ar06` (attack), `e8b_ssg08..0F`, `ssg08_ar16` (SSG with key-off, slow attack): **0 at
the first pass**. Three blind SSG recordings (`e8b_ssg08`, `e8b_ssg0C`, `e8b_ssg0C_ar12`)
failed at the first pass (14 + 14 + 3583 samples) and were used to find rules 1 and 4: no
longer blind, 0 after the corrections. Not covered: RR with rate 9/25/37 at a key-off in
phases other than SUS; key-off during a slow attack with rate < 19; SSG alternate modes with
a slow attack.

## 11. CH3 mode and CSM (`[MEASURED]`, no manufacturer source for the details)

- With `$27` bit 6 or bit 7 at 1 (modes 40, 80, C0: **all three**) the slots of channel 3
  use their own fnum/block: S1 <- `$A9/$AD`, S3 <- `$A8/$AC`, S2 <- `$AA/$AE`, S4 <- `$A2/$A6`
  (the channel). With 00 all use `$A2/$A6`. The key code of every slot comes from ITS
  block/fnum (measured with the detune, KS 3 / DT 3: deltas 22/13/4/2 for blocks 7/5/2/0).
- **CSM (bit 7) does nothing** (probes `csm`, `csm2`): with timer A expiring every 8 samples
  and `$28` off the output stays 0 (1200 samples, modes 80 and C0); with `$28` on it plays
  normally; the key-off in mode 80/C0 is identical to mode 00/40. Bit 7 counts only as "CH3
  mode". This core does not implement the CSM: correct with respect to the reference.
- The mode change changes the phase INCREMENT, not the accumulator (the phase stays
  continuous). Consumption at tick k+1 of the slot, latency 3 samples.

## 12. The SSG inside the 2203

The SSG is [rmYamahaSSG_PSG](https://github.com/rmonic79/rmYamahaSSG_PSG) with `STANDALONE =
0`; what is measured here is the host side.

- **Divider**: the SSG clock enable is one cen in 4 with /6, 1 in 2 with /3, every cen with
  /2, from a free-running divider (absolute phase: cen ≡ 1 mod 4 from power-up). A tone of
  period 1 toggles every 16 cen at /6, 8 at /3, 4 at /2. **The prescaler transitions** have a
  phase that the model "free counter cleared on the compare" does NOT reproduce towards the
  faster mode (56/96 fitted on `ssgsw2`; towards /6 32/32): `[OPEN]`, declared. The
  consequence for the tone pitch (the SSG inside the 2203 runs an octave above what the OPNA
  manual's formula gives) is documented as open in `STATUS.md` and in the SSG repository.
- **Envelope after reset** (`ssgenv0`, 3 prescalers × 4 periods × 24 waits): the first
  envelope tick after the reset does not step; the reference behaves as if the reset left a
  restart request.
- **Pending data** (probes `io2/io3/io4`, `pendw2`, `r13w`): a data write to an SSG register
  is captured at the cen of the bus and applied at the first SSG clock; the data is then
  **re-applied at every cen to the register addressed at that moment** (an address written in
  the same cen counts; only the low nibble of the address matters, even outside the SSG page:
  `$28` -> register 8) **up to and including the cen with `cit == 1`** (the cen after the
  start of the FM tick), the same in the three prescaler modes (window length in cen for `cit`
  after the data: /6 = 1, 6, 5, 4, 3, 2; /3 = 1, 3, 2; /2 = 1, 2). During the bus cycle the
  ports show the data (from the clock after the start of the cycle, following the live
  address on the bus) and at the end of the cycle they go back to the register until it is
  written.
- **Close writes** (less than 7 cen apart; probes `r13t/x/e/y` with traces, a desk model of
  the SSG validated first on the core's own traces, 0 cases different out of 89,984, then
  one rule at a time until 0 different from the reference; removing any one rule brings the
  differences back). All inside the 2203; the SSG alone does not change:

  | | Rule | Measurement that decides it |
  |---|---|---|
  | 1 | The pending data is seen by the consumers at the SSG clock for amplitudes (R8-R10), envelope period (R11, R12), shape (R13) and mixer (R7) too, not only tones, noise and ports | address `$28`, `$0B`, `$0A`, `$0C`, `$07` after the data |
  | 2 | The real write of R13 posts the restart request only if the pending-data window is closed at its cen | data R10, address `$0D`, data R13: restart lost if the window of the first data is still open |
  | 3 | The window does not close (`cit == 1`) in a cen with a write on the bus: any address, or data of an FM register. It stays open until the next `cit == 1` | restart lost also when the address falls in the closing cen |
  | 4 | With the window open a data written to an FM register becomes the pending data (common data register) and keeps being applied to the addressed SSG register. With the window closed an FM data does nothing to the SSG | data `$0F` on `$30`, then address `$08`: channel A rises to 255 |
  | 5 | At the end tick of the application the request is consumed, even with a write in progress, and is not re-acquired | second write of R13 between acquisition and application: the new shape is never applied |
  | 6 | The restart repeats at the next end tick only if the window opened by the write of R13 that posted the request is still open after that tick (the closing cen does not count); the repetition takes the shape of the register at that moment | address in the closing cen, then data: one more application |
  | 7 | The end-of-cycle bits (continue, attack, alternate, hold) are those of the register as it was at the previous end tick | shape changed with and without restart one tick from the end of the cycle |

  Trap found in the measurement probes: a probe that resets at every case without restarting
  from power-up leaves the free counters (tick, cit, SSG divider) where the previous case left
  them, and 48 phases do NOT cover all the alignments (96 with /6). The suite probes start from
  the power-up state, with resets of 100 and 101 cen and consecutive phases: with the complete
  coverage 8 cases came out that the measurement probes did not have (rule 7).

## 13. What is open, in one place

- Resets shorter than 72 cen (out of specification): mixed state on the reference, not
  reproduced (the 25 samples of the suite).
- Power-up: resets shorter than 20 cen from power-up; an immediate write of ALG after a 72
  or 100 cen reset (the reference sums the flushing operators without modulation).
- The first step of a re-entered decay (SL raised): the two references disagree.
- SSG prescaler transitions towards the faster mode: the phase of the divider.
- `[TO MEASURE]`: busy with /2 and /3 at one-cen steps; the ceiling of the operator
  attenuation; the limiter above 98016; the latency of DR, SR, SL and SSG-EG writes (assumed as
  AR/RR).
- `[MEASURED, no manufacturer source]`, kept by the author's decision, to measure on the real
  chip: the envelope engine (§10), the CH3 and CSM details (§11), the detune table (§6; the
  OPNA manual has it, to compare), the limiter (§8), the LFO algorithm of the six-channel
  models (docs/03-family.md).
