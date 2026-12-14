# 08 — YM3812 (OPL2) and YM3526 (OPL): specification from the manufacturer's documents, and the closed list of what they leave out

Written before any RTL, from the Yamaha documents only. Every item carries its page. Tags: `[READ p.N]` printed on the
page; `[READ fig. p.N]` read from a drawing; `[FAMILY]` documented for the OPN family and assumed shared, to confirm at
the pins; `[NO MANUFACTURER SOURCE]` not printed anywhere: to be measured at the pins of a reference used as a black box
and kept as a parameter; `[ASSUMED]` a declared choice. Where a printed table is inconsistent with the text of the same
manual, the discrepancy is noted in place.

## 1. Sources

| Document (not redistributed) | What it is | Pages |
|---|---|---|
| `YM3812_application_manual_199406.pdf` | YM3812 "FM Operator Type-L (OPL II)" Application Manual, catalogue LSI-2438124, 1994.6, English | 33 (printed page 24, "4-1 Generation of System Clock" and "4-2 Audio Output Interface", is missing from the scan) |
| `YM3812_datasheet_JP.pdf` | YM3812 datasheet, Japanese, catalogue pages 2-57 to 2-66 | 10 |
| `YM3526_OPL.pdf` | YM3526 "FM Operator Type-L (OPL)" datasheet, NO.85-05, English | 10 |
| `YM3014B_199403.pdf` | the serial floating-point DAC that receives MO | 8 |
| YM2203 application manual | the OPN family: operator, sine/exponential tables, envelope structure | `[FAMILY]` |

Obtained on 2026-12-09 from the Internet Archive (items `YamahaYM3812ApplicationManual`, `yamaha_ym3526_OPL`,
`yamaha-chip-jpn`); bitsavers has neither part. Page numbers below are PDF pages of the YM3812 manual unless another
document is named ("JP" = the Japanese YM3812 datasheet, "3526" = the YM3526 datasheet).

## 2. The chip as printed

- 24 pins (DIP, and SOP for the YM3812-F); pin 1 is Vcc on the YM3812, VSS on the YM3526 [READ p.6; 3526 p.2]. φM master
  clock, typical 3.58 MHz (2.0..4.0), duty 40..60 % [READ p.30]. φSY and SH drive the YM3014 directly; MO is the serial
  output [READ p.7].
- Sampling frequency **fsam = fM / 72** ("50 kHz" at 3.6 MHz) [READ p.19]. 9 channels x 2 operators = 18 slots through one
  operator cell, in the slot order of section 4 [READ p.9]: 72 / 18 = 4 φM per slot `[ASSUMED]` (the manual gives the
  order, not the timing).
- Bus [READ p.7, p.8]: /CS /RD /WR A0. 0 1 0 0 address write; 0 1 0 1 data write; 0 0 1 0 status read; 0 0 1 1 data not
  assured; /CS = 1 high impedance. After an address write **12 φM** must elapse before the data write; after a data
  write **84 φM** before the next access ("Data integrity cannot be assured if this wait period is ignored"). There is no
  busy flag. Table 2-1 prints "Status write mode" where the text says read (a discrepancy of the printed manual).
- Status [READ p.10, p.25]: D7 IRQ (= D6 | D5), D6 timer 1 flag, D5 timer 2 flag, D4-D0 not used. /IRQ is open drain
  [READ p.25].
- /IC clears all registers and initialises the chip; minimum width 80 φM cycles [READ p.7, p.30; 3526 p.6]. "The initial
  setting for all registers is 0" [READ p.11].
- Output [READ p.24]: the accumulator result is converted to offset binary, **10-bit mantissa (sign included) and 3-bit
  exponent**, sent LSB first on MO with SH framing (Fig. 3-3: D0..D8, SIGN, then S1 S2 S3). Fig. 3-4 gives the mapping from
  the 16-bit internal value (sign + 15 bits) to S3 S2 S1 and the 10 bits passed (table of p.24): the
  exponent is set by the position of the first bit different from the sign. The YM3014B datasheet gives the analogue law.
  As in the other models the core exposes the linear PCM; the serial pins are optional `[ASSUMED]`.

## 3. Registers

The registers are 777 bits, written with an address byte then data; the address can be kept for repeated data writes
[READ p.11]. Map [READ p.10; JP p.6; 3526 p.7]:

| Address | D7 | D6 | D5 | D4 | D3 | D2 | D1 | D0 |
|---|---|---|---|---|---|---|---|---|
| `$01` | — | — | WSE (3812 only) | TEST | TEST | TEST | TEST | TEST |
| `$02` | TIMER-1 (8 bits) | | | | | | | |
| `$03` | TIMER-2 (8 bits) | | | | | | | |
| `$04` | IRQ-RESET | MASK T1 | MASK T2 | — | — | — | ST2 | ST1 |
| `$08` | CSM | NOTE SEL | — | — | — | — | — | — |
| `$20`-`$35` | AM | VIB | EG-TYP | KSR | MULTI (4) | | | |
| `$40`-`$55` | KSL (2) | | TL (6) | | | | | |
| `$60`-`$75` | AR (4) | | | | DR (4) | | | |
| `$80`-`$95` | SL (4) | | | | RR (4) | | | |
| `$A0`-`$A8` | F-NUMBER low 8 bits | | | | | | | |
| `$B0`-`$B8` | — | — | KEY-ON | BLOCK (3) | | | F-NUMBER bits 9-8 | |
| `$BD` | AM-DEPTH | VIB-DEPTH | RHYTHM | BD | SD | TOM | TOP-CY | HH |
| `$C0`-`$C8` | — | — | — | — | FB (3) | | | CON |
| `$E0`-`$F5` | — | — | — | — | — | — | WS (2, 3812 only) | |

Resolved print conflicts: WS is two bits (p.22, p.23 and JP p.6, p.9; the map of p.10 draws one) [READ]; the low nibble
of `$80` is RR (p.10 and the section title; the figure of p.17 labels it DR).

**Bits** [READ p.11-p.23]:
- `$01` D5 (YM3812): 0 = "fully compatible with YM3526", sine output; 1 = the waveforms of `$E0`-`$F5` [READ p.22; JP p.9].
- Timers: timer 1 is an 8-bit presettable counter of 80 µs resolution, `Tov = (256 - N1) x 0.08 ms` at 3.6 MHz; timer 2
  320 µs, `(256 - N2) x 0.32 ms`; ranges 80 µs..20.4 ms and 320 µs..82 ms [READ p.11, p.12; JP p.5]. On overflow the flag
  is set and the preset reloaded. `$04`: ST1/ST2 = 1 loads the preset and starts, 0 stops; MASK T1/T2 = 1 holds the flag at
  0; IRQ-RESET = 1 resets both flags, ignores D6-D0 and clears itself [READ p.12].
- CSM (`$08` D7): composite sine speech mode; all channels must be keyed off; at each timer 1 overflow **all slots are
  keyed on and immediately off** [READ p.11, p.13].
- NOTE SEL (`$08` D6): which F-number bit makes the keyboard split for the rate key scaling: 0 = the second bit from the MSB,
  1 = the MSB; split number = BLOCK x 2 + that bit (tables p.13) [READ p.13].
- MULTI [READ p.14, Table 3-1]: 0 = 1/2, 1..9 = 1..9, A and B = 10, C and D = 12, E and F = 15.
- KSR [READ p.14]: `RATE = 4 x R + Rks`, RATE = 0 when R = 0. Table 3-2: Rks = N / 4 in one group, Rks = N in the other (N =
  key scaling number 0..15); both groups are printed under "D4 = 0" (a misprint): KSR = 0 -> N / 4, KSR = 1 -> N `[ASSUMED]`, to
  confirm at the pins.
- EG-TYP [READ p.15; JP p.5]: 0 = decaying tone (after the decay to SL the release rate continues while keyed on), 1 =
  sustained tone (holds at SL until key-off, then RR).
- VIB: vibrato 6.4 Hz at 3.6 MHz, depth 7 cents (VIB-DEPTH 0) or 14 cents (1) [READ p.15, p.22; 3526 p.4, p.5].
- AM: depth 1 dB (AM-DEPTH 0) or 4.8 dB (1) [READ p.22; 3526 p.5]; frequency **3.7 Hz** [READ p.15] but **7 Hz** in the
  YM3526 datasheet [READ 3526 p.4]: conflict, to measure.
- TL: 0.75 dB steps, 0..47.25 dB [READ p.15, p.16]. KSL: 00 = 0, 01 = 3 dB/oct, 10 = 1.5 dB/oct, 11 = 6 dB/oct [READ p.16,
  Table 3-4]; Table 3-5 gives the attenuation in dB for 3 dB/oct per octave and per the 4 MSBs of the F-number (1.5 dB/oct
  = half, 6 = double) [READ p.16].
- AR/DR/RR: Table 3-6 gives attack (10-90 % and 0-96 dB) and decay (10-90 % and 0-96 dB) times in ms for every rate after
  key scaling, RM 15..1, RL 3..0; rates 60..63 attack in 0 ms; rate 0 does not change the envelope [READ p.18]. The release
  times equal the decay times [READ p.17].
- SL: 3 dB steps, 0..45 dB, **93 dB when SL = 15** [READ p.17].
- BLOCK/F-NUMBER [READ p.19, p.20]: `ΔP = fmus x 2^19 / fsam`, `ΔP = 2^B x F' x MUL`, `F = (fmus x 2^19 / fsam) / 2^(b-1)`;
  the phase increment is the 10-bit F-number shifted by the block (Tables 3-7: A4 = 577 at block 4). KEY-ON per channel.
- FB/CON [READ p.21]: CON 0 = operator 1 modulates operator 2; CON 1 = the two outputs added. Operator 1 has
  self-feedback in both modes; FB 0..7 = modulation factor 0, π/16, π/8, π/4, π/2, π, 2π, 4π (Table 3-8).
- Waveforms (YM3812, WSE = 1) [READ fig. p.23; JP p.9]: 0 sine; 1 positive half, then zero; 2 positive half repeated (abs
  sine); 3 rising quarter of the positive half, then zero, twice per period.
- RHYTHM (`$BD` D5) [READ p.22]: channels 7-9 become the rhythm section, melody limited to 6, `$B6`-`$B8` KEY-ON must be 0;
  D4-D0 key BD, SD, TOM, TOP-CY, HH. Slots (Table 3-9): BD 13 and 16, HH 14, TOM 15, SD 17, TOP-CY 18. The bass drum is
  FM on two slots; tom by sine; the other three "simulated by composite frequencies" [READ p.6]; a noise generator
  combines the frequency information of channels 8 and 9 (the text; the ratio is written f7ch = 3 x f8ch) with
  white noise [READ p.29].
- EG [READ p.23]: dynamic range 96 dB, resolution 0.1875 dB; attack exponential, the other phases linear (in dB); attack
  to decay at 0 dB; TL, KSL and AM are added to the envelope.

## 4. Slots

Slot order and register offsets [READ p.9, Table 2-3]: slots 1-18 = channels 1 2 3 1 2 3 4 5 6 4 5 6 7 8 9 7 8 9, operator
1 1 1 2 2 2 1 1 1 2 2 2 1 1 1 2 2 2, operator registers at offsets 00 01 02 03 04 05 08 09 0A 0B 0C 0D 10 11 12 13 14 15
(`$20`-`$35` etc.; offsets 06, 07, 0E, 0F do not exist). Operator 1 is always the modulator [READ p.9].

## 5. YM3526 against YM3812 (printed differences)

The YM3526 has no WSE bit (`$01` is TEST over D7-D0) and no `$E0`-`$F5`: always the sine. Every other register, the status
register and the bus are identical in both maps. Not printed for the YM3526: timer ranges (the same formulas apply by the
identical registers `[ASSUMED]`). The YM3526 states the LFO rates (6.4 Hz vibrato, 7 Hz AM); the YM3812 manual says 3.7 Hz
for AM.

## 6. Closed list of what the documents do not say `[NO MANUFACTURER SOURCE]`, to measure at the pins

1. Sine and exponential tables, operator arithmetic, output scale of an operator `[FAMILY]` (the OPN tables of this core,
   to confirm), feedback arithmetic (which samples are summed; Table 3-8 gives the modulation factor only).
2. Phase: width of the accumulator, how MUL 1/2 and the block shift round, exact vibrato (which F-number bits, step
   pattern, period in samples).
3. Envelope: the counter and the step pattern per rate (Table 3-6 gives times only), attack curve, key scaling number N,
   the KSR group/label question (section 3), the internal unit of TL/KSL/SL/AM in envelope steps, the exact KSL table,
   AM waveform, period (3.7 or 7 Hz) and steps, behaviour at key-on during release, the decaying tone after SL.
4. Rhythm: the noise generator (register length, taps, clock), how HH, SD, TOP-CY and TOM build their phase, which slots
   and envelopes the BD uses, the output weight of the rhythm voices.
5. Timing: slot timing inside the sample, latency of each register write, timer step instant, CSM key-on/off timing, the
   effect of ignoring the 12/84 φM waits, reset state of every counter.
6. Output: accumulator width, clipping or wrap, the exact float conversion of Fig. 3-4 and the YM3014 levels, the order in
   which channels and rhythm voices are summed.
7. YM3526: whether anything else differs from the YM3812 with WSE = 0 (the YM3812 manual says no difference).

Each item closed by a probe moves to `docs/09-opl-behaviour.md` with the probe that closed it; whatever the reference does
not show stays a parameter with a declared default.
