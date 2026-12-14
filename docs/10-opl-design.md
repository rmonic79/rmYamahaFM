# 10 — OPL models (YM3812, YM3526): design

This document describes how the OPL models are built inside the `rmYM2203` core. The behaviour comes from
`docs/08-opl-sources.md` (Yamaha manuals) and `docs/09-opl-behaviour.md` (measurements on the reference, used as a closed box);
every instant quoted here is defined there. The RTL is `rtl/rmYM2203_opl.sv`.

## 1. Place in the core

- `rmYM2203 #(.MODEL("YM3812"))` is the OPL2, `rmYM2203 #(.MODEL("YM3526"))` is the OPL. The only difference between
  the two is the waveform select: registers `$E0`-`$F5` and bit 5 of `$01` have an effect on the YM3812 only (parameter
  `OPL2` of `rm_opl`).
- The whole OPL section is one module, `rm_opl`, instantiated in the top inside one `generate if (IS_OPL)` block, which
  also drives `dout`, `irq_n`, `fm_snd`, `snd_sample`, `snd_left`, `snd_right` and `ss_rdata`. For the other models
  (`YM2203`, `YM2612`, `YM2610`, `YM2608`, `YM2151`) the statements that drive those outputs are the ones the top had
  before, each inside a `generate if (!IS_OPL)` at its place: no multiplexer with a constant select is added, because
  even one that disappears changes the names of the synthesized nodes and, with them, the fit. The only new object for
  those models is the wire that carries `fm_snd` out of `rm_fm`. For the OPL models the OPN/OPM section drives no
  output and receives no savestate write, so synthesis removes all of it, the registers of the I/O ports included (the
  OPL has no I/O ports). Both statements are part of the gates (section 10) and are measured in section 11.
- The OPL has no SSG and no I/O ports: the OPL models are used with `HAS_SSG = 0`. `snd`, `snd_left` and `snd_right`
  carry the same mono signal; `addr[0]` is A0 (`addr[1]` is not used); `ct1`, `ct2`, the I/O ports and the ADPCM ports
  are inactive.
- The tables of the operator (`rm_logsin`, `rm_exp` in `rmYM2203_tables.svh`) are the ones of the OPN section: the OPL
  uses the same quarter sine and the same exponential.

## 2. Time base and pipeline

One sample per frame of 72 `cen`. `fc` is the number of the incoming `cen` inside the frame (0 = `cen` of the sample
strobe). The 18 slots are in the order of the register offsets (`00 01 02 03 04 05 08 09 0A 0B 0C 0D 10 11 12 13 14
15`); channel `c` has operator 1 in slot `6*(c/3) + c%3` and operator 2 three slots later.

The datapath is a single time-multiplexed chain: a slot enters every 4 `cen` and moves one stage every 4 `cen` (stage
edges at `fc mod 4 = 1`). Inside a stage the three remaining `cen` are used as sub-steps, so that each arithmetic
element (one adder chain, one multiplier, one table) exists once. "Value at `cen` X" in `docs/09` is the value of a
register before the clock edge X + 1; the stage edges are placed so that every input is read at its measured instant.

| stage | edge (`fc`) | what is taken or produced |
|-------|-------------|---------------------------|
| K0 | `4s - 3` | channel registers of the slot: F-number, block, key, feedback, connection (instant `A`) |
| K1 | `4s + 1` | operator registers of the slot (the values transferred by the bus up to `A - 64`, section 4) |
| K2 | `4s + 5` | key resolved (rhythm keys, latched once per frame), vibrato depth, waveform enable, sample counter; then phase increment, envelope rate, attack / decay step, level (KSL + TL); phase and envelope state written back |
| R3 | `4s + 9` | phase used by the operator (rhythm phases of HH, SD, CY with the live rhythm enable), envelope + level; phase taps of slots 13 and 17 stored for the rhythm |
| R4 | `4s + 13` | tremolo value |
| R5 | `4s + 17` | total attenuation (with the live tremolo depth) |
| operator | following window | modulation or feedback added to the phase, log-sine, attenuation, exponential, waveform |
| R6 | `4s + 21` | operator output; for operator 1: feedback history written, output held as modulation for operator 2 |
| R7 | `4s + 25` | wait stage |
| mix | `4s + 29` | routing (connection, rhythm direct outputs), rhythm gain x2 (live rhythm enable), per-voice volume, accumulation |

Global events inside the frame: sample counter, tremolo counter, noise and timer prescaler advance at `fc = 4`; the
rhythm instrument bits are copied at `fc = 1` and the rhythm enable used for the keys at `fc = 49`. The sample strobe
rises at `fc = 0` and falls at `fc = 4`, where the output register takes the next sample; `snd`, the strobe and the
timer flags leave through one more register at clock rate (one clock after their `cen`), which is where the reference
has them at every clock. These clock-rate registers are plain delays of saved state and are not in the savestate.

Mix: channels 0-5 are accumulated into one 17-bit register (closed at slot 11), channels 6-8 into a second one (closed
at slot 17) that is delayed by one more frame, as measured (pass `q` goes to sample `q + 2` for channels 0-5 and to
`q + 3` for channels 6-8). The two are added modulo 2^17 and clipped to 16 bits.

## 3. Storage

All the state that does not belong to a slot is in one packed structure (`st_t`): frame counter, sample counter,
tremolo counter, noise register, bus state, timers, pipeline registers, accumulators. It has one reset function and
one savestate image, so a register cannot be forgotten in either.

The per-slot and per-channel state is in small memories of 32 words built from MLAB cells (asynchronous read,
synchronous write, `rm_oplram`); the core uses no M10K block.

| memory | width | index | contents |
|--------|-------|-------|----------|
| `u_rop` | 34 | slot | operator registers: VIB, EG-TYP, KSR, MULTI, AM, KSL, TL, AR, DR, SL, RR, WS |
| `u_rca`, `u_rcb`, `u_rcc` | 8 + 6 + 4 | channel | `$A0` (F low), `$B0` (key, block, F high), `$C0` (feedback, connection) |
| `u_rpg` | 20 | slot | key of the previous pass, 19-bit phase accumulator |
| `u_reg` | 13 | slot | stored counter bit, envelope state (2 bits), envelope level (10 bits, stored inverted so that the reset value 0 is "silent") |
| `u_rfb` | 26 | channel | the last output of operator 1 and half the sum of the last two (feedback) |

Reset: `rst` is synchronous and must last at least 32 clocks; while it is active a 5-bit counter sweeps the memories and
writes zero in every word, and the structure takes its reset value. Every register has a defined value after reset.

## 4. Bus

- The write strobe is the edge of the `cs_n | wr_n` level, detected on `clk`; the write is applied at the next `cen`.
  Address writes (A0 = 0) load the address register; data writes are decoded with the current address.
- Registers `$01`-`$08`, `$A0`-`$C8` and `$BD` are written immediately. The operators read them at their own instants
  (section 2), which is what makes a write land in one sample or in the next.
- Operator registers (`$20`-`$35`, `$40`-`$55`, `$60`-`$75`, `$80`-`$95`, `$E0`-`$F5`) go through the measured
  mechanism: a single pending write, transferred to the slot at `U = C + 4s + 4` of the first frame in which the bus has
  been quiet, each field with its own window (0, 4 or 12 `cen`); a later bus write inside the window postpones that
  field to the next frame, a data write to another register cancels the fields not yet transferred. The transfer is a
  read-modify-write of the 34-bit word of the slot. On the YM3526 a write to `$E0`-`$F5` has no register behind it, but
  it still cancels a pending write, as measured.
- `dout` is the status at every clock, also when the chip is not selected, as in the reference (the other models of
  this core drive zero when not selected): `{IRQ, T1 flag & ~mask1, T2 flag & ~mask2, 0, 0, 1, 1, 0}`.
- Timer registers (`$02`, `$03`, `$04`) have their own path, at clock resolution (`docs/09` section 10): the data is
  captured at the clock of the pulse, acts on `irq_n` and on the status at once (masks) or one clock later (flag clear),
  and is applied to the timer state at the first `cen` after the pulse, before the tick.

## 5. Phase, envelope, operator, rhythm

These follow `docs/09` sections 5-9 literally; only the points where the hardware form is not obvious are listed.

- Phase increment: `(((F + vibrato) << block) >> 1)` truncated to 16 bits, times the multiplier (x0.5, 1, 2 ... 15),
  computed by one 16 x 4 multiplier shared by all slots. The accumulator is cleared on the rising edge of the key and
  runs while the key is off.
- Rate key scaling, decay at rates 48-63, release and CSM follow the Yamaha manual (`docs/09` section 11); the
  behaviour of the reference on those points is selected by the macro `RM_OPL_REF`, which only the benches define
  (`localparam REF`): it changes four expressions and adds no state.
- Envelope: the rate of the pass is chosen from the state and the level at the start of the pass; the step is enabled
  by the change of one bit of the sample counter, selected by the rate and stored per operator. The attack is
  `e += ~e >> n`, the decay `e += 1, 2, 4, 8 or 15`; the level is stored inverted, so that a memory word at zero is a
  silent operator.
- Operator: `x = logsin + 4*EG + 32*TL + KSL + AM`; one log-sine table and one exponential table for all slots. The
  feedback is the 14-bit sum of the last two outputs of operator 1, shifted by `9 - FB` (Yamaha manual, Table 3-8); the
  memory holds the sum without its bit 0, which no shift uses.
- Rhythm: BD is channel 6 as a normal pair; HH, SD, TOM and CY are operators 13, 16, 14 and 17 sent directly to the
  output. HH, SD and CY replace their phase with the combinations of the phase bits of slots 13 and 17 and of the noise
  measured in `docs/09` section 9; the noise is a 23-bit shift register that steps once per slot. The rhythm enable is
  read at different instants by the keys, the phases, the routing and the gain: each use takes the enable at its own
  measured instant, so that writing `$BD` in the middle of a frame gives the same samples as the reference.

## 6. Timers and interrupt

A 4-bit prescaler counts the frames; timer 1 is clocked every 4 frames, timer 2 every 16. Both are 8-bit up counters
loaded when the start bit goes from 0 to 1 and reloaded at overflow, where they set their flag. `$04` with bit 7 set
clears the flags and does nothing else; with bit 7 clear it stores start bits and masks, and a mask bit written to 1
clears its flag. `irq_n` is low while a flag is set and not masked. CSM (manual p. 13): at each overflow of timer 1
with CSM set, a flag raised at the tick and lowered at the next one gives every slot its key on for one pass.

## 7. Reset and alignment

The frame counter is free-running, as in the reference and as the sample sequence of the other models of this core: it
has a defined power-up value, reset does not touch it, and it is part of the savestate. Everything else is cleared by
reset. With this the core is identical to the reference for a reset released at any `cen` (`docs/09` section 10): the
envelope counter and the timer prescaler advance at the first `fc = 4` outside reset, the LFO counter (a second
counter, equal to the first one except after a reset that ends at offsets 0-3 of the frame) only in frames that started
outside reset, and the noise register is held during reset. During reset `snd` is zero and the sample strobe keeps its
rhythm.

## 8. Per-voice volume control

- Form: parameter `HAS_VOL` (default 0) and input `ch_vol[111:0]`, 14 unsigned 8-bit gains with `8'h10` = 1:
  `[8*c +: 8]` for channel `c` (0-8) and, for the rhythm voices when the rhythm mode is on, `[72 +: 8]` bass drum,
  `[80 +: 8]` snare drum, `[88 +: 8]` tom, `[96 +: 8]` cymbal, `[104 +: 8]` hi-hat. A voice is multiplied by its gain,
  divided by 16 and limited to 14 bits (-8192..8191) before the accumulation; the sum then wraps and clips exactly as
  without the control. This is the law measured on the volume inputs of the reference (`docs/09` section 13). Range: 0
  (mute) to x15.94; one voice at unity reaches about half of the 14-bit range (the whole of it for a rhythm voice).
- Reason of the form: the first nine gains are the per-channel volume inputs of the reference, with the same law, so
  a core that already drives those inputs connects the same values and gets the same samples (verified against the
  reference with random volumes). The five rhythm gains are an addition: the reference gives a rhythm voice the volume
  of its channel (hi-hat and snare drum share channel 7, tom and cymbal channel 8); to obtain exactly that, drive bass
  drum = channel 6, snare drum = hi-hat = channel 7, tom = cymbal = channel 8. A gain applied before the sum is the
  only form that can separate the voices (after the sum they are one number), and one multiplier serves all the voices
  because the chain is time-multiplexed: in the two free sub-steps of the wait stage it forms the product of the slot
  output by the volume of its channel and by the volume of its rhythm voice, into two registers (the volume itself is
  selected into a register one `cen` earlier, so the choice among the 14 inputs is not in the path of the
  multiplier); the mix takes one of the two products according to the rhythm mode at its own measured instant.
- Neutral value: with every gain at `8'h10` the output is bit-identical to `HAS_VOL = 0` (the product divided by 16 is
  the input, and a voice at unity never reaches the limit). With `HAS_VOL = 0` the port is not read and no logic is generated: the cost is zero (measured, section
  10).
- In the other models the parameter and the port have no effect.

## 9. Savestate

Same port as the other models (`ss_addr`, `ss_wdata`, `ss_we`, `ss_rdata`; accesses while `cen` is low).

| address | contents |
|---------|----------|
| `$000` ... | the state structure, 32 bits per word |
| `$100 + 2*slot + part` | operator registers (part 0: bits 31-0, part 1: bits 33-32) |
| `$140 + channel` | channel registers (`$A0`, `$B0`, `$C0` packed in 18 bits) |
| `$160 + slot` | key of the previous pass and phase accumulator |
| `$180 + slot` | envelope state |
| `$1A0 + channel` | feedback history: the last output of operator 1 (bits 12-0) and half the sum of the last two (bits 25-13). Until 2026-12-14 the upper field was the sum truncated to 13 bits: an image saved by that RTL loads, and the feedback of the first sample after the load is computed from the old field |
| `$1C1`, `$1C2`, `$1C3` | with `HAS_VOL` only: the two volume products of the slot in the wait stage and the selected volume |
| `$1C0` | bus front end: level of the previous clock, the write waiting for its `cen`, the timer write waiting for its `cen` |

Every bit of state is in the image: a core restored from it continues bit-identically. With `HAS_SS = 0` the port is
inactive and its logic is not generated.

## 10. Verification

1. Differential gate (private bench, it needs the reference): the core and the reference run side by side, driven by
   the same scripts.
   `snd`, the sample strobe, `irq_n` and `dout` are compared at every clock after the end of the reset of every block,
   with 2 clocks per `cen` and, for the bus and timer cases, with 8 clocks per `cen` and the write pulse on each of them:
   all the probes of `docs/09` section 12 and the random scripts (random register writes with out-of-spec bus timing,
   rhythm mode, timers). Required: zero differences on both models.
2. Public bench (`sim/tb_rmopl.cpp`, `make test_opl`): stand-alone, without the reference: the numbers of the manuals
   and vectors recorded from the gate above.
3. Savestate gate: save at an arbitrary point, restore into a core in a different state, compare the rest of the run;
   negative cases (one word left out) must fail.
4. Lint.
   The gate runs on the RTL built with `RM_OPL_REF` (zero differences required, also with the reset released at each
   of the 72 offsets of the frame); on the RTL as delivered the randomized runs that avoid the six points of `docs/09`
   section 11 must be at zero, and the six points are checked against the numbers of the manual in the public bench.
5. Regression of the other models: their gates unchanged; generated simulation code and synthesis results (cells,
   memory bits, timing) identical before and after the OPL was added.
6. Synthesis of the OPL models: cost, no M10K, the OPN section removed, `HAS_VOL = 0` equal to the core without the
   control.

## 11. Measured cost and results (2026-12-10; OPL builds and gates repeated on 2026-12-15)

Quartus 17.0 Lite, Cyclone V 5CSEBA6U23I7, 96 MHz, all the ports registered at the pins (`quartus/rmtest_3812`,
`rmtest_3526`, `rmtest_3812noss`, `rmtest_3812vol`, `rmtest_3812volk`); numbers of the chip instance, builds of 2026-12-15
(after the KSL codes and the scale of the feedback were made to follow the manual; on 2026-12-10 the five builds gave
1401.7, 1390.4, 713.1, 1489.4 and 1454.2 ALM).

| build | ALM | registers | MLAB bits | M10K | DSP | setup slack 100 C / -40 C | hold slack (worst) |
|-------|-----|-----------|-----------|------|-----|---------------------------|--------------------|
| YM3812, savestate | 1409.0 | 977 | 3552 | 0 | 1 | +1.394 / +1.303 ns | +0.330 ns |
| YM3526, savestate | 1397.9 | 962 | 3552 | 0 | 1 | +1.189 / +1.468 ns | +0.315 ns |
| YM3812, `HAS_SS = 0` | 715.5 | 815 | 3552 | 0 | 1 | +1.863 / +1.619 ns | +0.233 ns |
| YM3812, `HAS_VOL = 1`, volumes from pins | 1479.4 | 1061 | 3552 | 0 | 2 | +0.990 / +0.773 ns | +0.315 ns |
| YM3812, `HAS_VOL = 1`, volumes tied to `8'h10` | 1452.3 | 1035 | 3552 | 0 | 2 | +1.498 / +1.174 ns | +0.312 ns |

- The OPN/OPM section is not in the netlist of the OPL models: beside `rm_opl` the chip instance has only the savestate
  output register (32 registers, 8 ALM; nothing with `HAS_SS = 0`). The registers of the I/O ports are removed.
- The volume control costs one multiplier and about 50-90 ALM when `HAS_VOL = 1`, also with constant volumes; with
  `HAS_VOL = 0` (the default) it costs nothing: the build is the same with or without the port connected.
- The other models (2203, 2612, 2610, 2608, 2151), same project files, RTL before and after the OPL was added: the
  code generated by Verilator is the same statement by statement (the only differences are the new input `ch_vol` and
  the wire of `fm_snd`), and the Quartus results are **identical to the last decimal after the fitter** for the five:
  ALM, registers, memory bits, DSP, setup and hold slack at both temperatures, Fmax (chip instance: 2080.9, 2328.6,
  5589.7, 5533.8, 3826.4 ALM). Their project files do not list `rmYM2203_opl.sv`: the file is needed only by a
  project that instantiates an OPL model.

Gates on this RTL: differential at every clock in reference mode, 226 scripts / 8341 blocks on both models, zero
differences (the same with `HAS_VOL = 1` at unity); volume against the volume inputs of the reference, 160 blocks,
zero; write pulse on each of the 8 clocks of the `cen`, 859 blocks, zero; RTL as delivered: 24 randomized runs that
avoid the six manual points, zero; savestate, 8 scenarios identical and every word detected when skipped (114 / 96
words, 117 / 99 with `HAS_VOL = 1` and all the volumes different); stand-alone bench, 91 numbers of the manuals and 10 vectors, pass; lint, unused
bits only.
