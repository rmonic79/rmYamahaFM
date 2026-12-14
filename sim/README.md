# sim — the self-contained bench

One C++ bench, `tb_rmYM2203.cpp`, built once per model (`-DMODEL` for the bench, `-GMODEL` for the
RTL) and run in seconds. It needs **Verilator 5.x**, a C++17 compiler and the SSG repository,
[rmYamahaSSG_PSG](https://github.com/rmonic79/rmYamahaSSG_PSG), cloned beside this one (the
Makefile reads `../../rmYamahaSSG_PSG/rtl/rmYM2149.sv`). No ROM, no external core, no
configuration.

```
make test          # the four models: YM2203, YM2612, YM2610, YM2608
make test_2610     # one model
make lint          # verilator --lint-only -Wall on every model (the YM2151 too), with the waivers of lint.vlt
```

The YM2151 has a bench for its reset (added in 1.1): `make test_2151` builds `tb_rm2151.cpp` with the top `rm_top_2151.sv`
(the `rmYM2151` wrapper alone, no reference model) and runs six checks, described at the top of the file and in
`docs/07-opm-2151.md`, section 15: R1 power-on with no reset, R2 a reset with the clock enable stopped, R3 fifteen kinds of
reset at sixteen phases with a voice playing, R4 the same voice after every kind of start, R5 the documented behaviour of
the clock / clock-enable ratio, R6 the periods of timer A and timer B against the data sheet. The other behaviour of the YM2151 has no checks in this bench yet.

The OPL models (YM3526 and YM3812) have a bench of their own, `tb_rmopl.cpp` with the top `rm_top_opl.sv`
(both chips in one build, per-voice volume and save state enabled):

```
make test_opl      # numbers of the manuals and save state on the RTL as it is, recorded vectors on the RTL with -DRM_OPL_REF
```

| Part | Check | Source |
|---|---|---|
| numbers | sample period 72 chip clocks; timer 1 and timer 2 periods ((256 − N) × 288 and × 1152 chip clocks), status after an overflow and with no flag; tone of 128 samples per period with F-Number 512, block 4, MULTI 1; full-scale peaks +4084 / −4085; silence after key-off; waveform 1 is a half sine on the YM3812 and is ignored by the YM3526 | YM3812 application manual (timers p. 11-12, F-Number p. 19-20, waveform select p. 22-23; PDF pages), docs/09 §§2, 5, 6, 10 |
| numbers | decay and release at rates 48-63: 1, 2, 4, 8 envelope steps per sample at rates 48, 52, 56, 60 and × 5/4, 6/4, 7/4 in between (16 rates) | manual Table 3-6 (p. 18), docs/09 §11.2 |
| numbers | rate key scaling: Rks = N with KSR 1, N / 4 with KSR 0, N = 2 × block + the F-Number bit chosen by NOTE SEL | manual Table 3-2 (p. 14) and p. 13, docs/09 §11.1 |
| numbers | the decay has the times of the release; RR 0 does not release | manual p. 17, docs/09 §11.3 |
| numbers | CSM: with no key-on written, each overflow of timer 1 keys every slot on; nothing with CSM 0 | manual p. 13, docs/09 §11.4 |
| numbers | KSL codes: at block 7, F-Number 3C0 (42 dB at 6 dB/octave) the codes 1, 2, 3 give, sample by sample, the output of TL 28, 14, 56 with KSL 0 | manual Table 3-4 (p. 16), docs/09 §11.8 |
| numbers | feedback: operator 1 alone at full level, one phase step per sample; the sine is read from the chip with FB 0, then with FB 1-7 every sample must be the sine at phase + (sum of the two samples before it >> (9 − FB)), for exactly one position of the two operators; no position fits with the scale of the reference (>> (10 − FB)) | manual Table 3-8 (p. 21), docs/09 §11.9 |
| savestate | every word of the state read with the chip stopped in the middle of a frame (operator write pending, write pulse waiting for its clock enable) and loaded into an instance that has run another program: read-back identical, then sample, strobe, dout and irq identical at every clock; eight scenarios per chip; then every word left out in turn must be detected | docs/10 §9 |
| vectors | ten recorded scripts (five random register sequences with out-of-specification bus timing, rhythm mode and timers; four with random per-voice volumes; one with a single voice at thirteen volumes): the stream of samples, interrupt edges and status reads, each with its clock-enable number, must have the recorded CRC-32 on both chips | `opl_vectors/expected.txt`, recorded from the reference |

The vectors come from a reference implementation run on the same scripts, so they are replayed on the RTL
built with `-DRM_OPL_REF`: that macro switches the six points where the core follows the Yamaha manual
(rate key scaling, decay at rates 48-63, release, CSM, KSL codes, scale of the feedback) to the behaviour of the reference, and nothing else.
The numbers and the save state run on the RTL as it is delivered.

The exit code is non-zero on any FAIL. Every check prints its id, PASS or FAIL, the measured
values, the expected ones and where the expectation comes from.

## What is checked

Every expected value comes from the manufacturer's manuals or from the behaviour documented
in `docs/`, never from another implementation. The chip runs with a clock enable every 24
clocks (96 MHz / 4 MHz, the ratio of the arcade cores it is used in); a bus cycle holds the bus
for one enable period, and after every data write the bench waits for busy to clear, as a CPU
would.

| Id | Models | Check | Source |
|---|---|---|---|
| A1-A6 | all | sample period 12 (24) slots × 6 cen; prescaler /3 and /2 from the addresses `$2E`, `$2F`, `$2D` and the measured quirk that `$2D` after `$2E` stays at /3; the strobe lasts one tick; on the models without prescaler pins the addresses are not documented and are honoured like the YM2203 (A2, `[NO MANUFACTURER SOURCE]`) | manual table 2-1, docs/02 §1, docs/03 |
| A7-A9 | all | busy never after an address write, 32 ticks after a data write; writes during busy are accepted | docs/02 §3 |
| A10-A13 | all / SSG models / 2203, 2608 | status and dout after reset; SSG register read-back through the chip (4-bit coarse period, any page selects the low nibble); I/O ports: direction bits, output registers, reading the pins in input mode | manual register map, docs/02 §3 |
| B1-B5 | all | timer A period 1024 − NA samples, timer B period 16 × (256 − NB); flag reset; IRQ with the enable, flag set with the enable off (the measured behaviour, which differs from the OPNA manual) | manual `$24-$27` formulas, docs/02 §4 |
| C1-C7 | all (DT not on the 2612) | pitch: period 2^20 / increment with increment = (fnum << block) >> 1 × MUL; MUL 0 = × 0.5; detune ± the table value | manual F-Number formula (72 instead of 144 for 12 slots), docs/02 §6 |
| C8 | all | TL 0/8/16/24: 8 steps of 0.75 dB halve the amplitude; operator maximum 8168 and the output law of the model | manual TL weights, docs/02 §6, docs/03 §2, docs/04 §5 |
| C9-C12 | all | algorithm 0 with S4 silent is silent; algorithm 7 sums the carriers in phase; algorithm 4; four carriers through the limiter of the 2203 (28000 + (x − 28000) >> 4) | manual figure 2-3, docs/02 §§7-8 |
| D1-D5 | all | key-on latency; decay to SL 8 = 24 dB with non-increasing peaks; release RR 15; DR 0 holds; SSG-EG mode 8 repeats the envelope, off it does not | manual SL weights, docs/02 §§5, 10 |
| E1 | all | CH3 mode: S1 of channel 3 takes its own F-Number from `$A9/$AD` | manual table 2-1C, docs/02 §11 |
| F1-F3 | SSG models | the SSG tone inside the chip: one edge every 16 TP cen at /6 (32 TP on the 2610), 4 TP at /2; the SSG in the mix (2203: snd, 2610: L/R, 2608: its own pin) | docs/02 §12, docs/04 §6, OPNA manual |
| G1-G4 | six-channel models | pan L/R; LFO PM wanders the period at PMS 7, AM wanders the amplitude at AMS 3, off: constant | docs/03 §§2, 2-bis |
| G2 | 2612 | DAC on channel 6: 16 × floor(5 v9 / 4) with v9 = {~d7, d6..0, 1} | docs/03 §2 |
| G5 | 2610 | channel mask: the first channel of each part is silent | YM2610 manual (four channels), docs/04 §5 |
| G5-G6 | 2608 | SCH gates the key-on of channels 4-6; `$110` IRQ RESET and masks, `$29` IRQ enables | OPNA manual `$29`, `$110`, docs/05 |
| H1-H5 | 2610 / 2608 | ADPCM-A voice 0 / rhythm BD: 512 accesses two per byte 432 cen apart at addresses 0..255, output extremes 10041 / −11057 with byte 7F, silence after the end, end flag (2610) or no flag (2608), total level 2F → 2508 / −2770 | docs/04 §2, docs/05 §§5, 10 |
| H6-H9 | 2610 / 2608 | ADPCM-B: two fetches per byte, output non-decreasing to 16319 with nibble 4 (predictor saturation, value × level >> 9), level 7F → 8127, end flag / EOS and PCM BUSY, REPEAT wraps the address | YM2610 and OPNA manuals (algorithm, Delta-N), docs/04 §4, docs/05 §10 |
| I1 | all | reset with everything playing: output 0, status 0, irq high, ports off, prescaler back to /6 | manual reset, docs/02 §2 |
| I2-I3 | all | save state: every word read mid-stream and loaded into a fresh instance, read-back identical, then the two instances compared on every clock over 1540 samples with new writes: 0 differences; negative control with one word left out: differences | docs/06 |
| I4 | all | determinism: two identical runs give the same fingerprint | — |

## The lint waivers

`lint.vlt` waives style warnings only, each with its reason in the file: several modules per
file, the wholesale import of the package of field positions, one deliberately unconnected
pin, one name shared between a feature flag and a bit position, one width-expanded compare,
and the signals, parameters and bits that have no reader in the model being linted (the RTL is
one source for the whole family). No functional warning is waived.

## Trap

A probe that resets the chip without starting from power-up inherits the free-running
counters (tick, cit, SSG divider) of the previous case: the bench starts every check from a
fresh power-up where the phase matters, and stops the chip with the enable frozen before any
save-state operation.
