# rmYamahaFM — the Yamaha FM sound chips (OPN, OPM and OPL) in SystemVerilog

![version](https://img.shields.io/badge/version-1.1-blue) [![license](https://img.shields.io/badge/license-GPL--3.0--or--later-green)](LICENSE)

A from-scratch FPGA implementation of Yamaha's OPN family of FM sound chips — YM2203, YM2612,
YM2610 and YM2608 — of the YM2151 (OPM) and of the YM3812 (OPL2) and YM3526 (OPL), written from the manufacturer's documentation and
from behaviour measured at the pins, and verified sample by sample: in simulation, against a black-box reference, and
on real hardware (Cyclone V, DE10-Nano).

One parametric core covers them all. It is not a cycle-approximate synthesiser and it
is not a translation of an existing core: the output was compared against a reference **sample
by sample, on every clock**, and where the two differ the difference is explained rather than
averaged away.

The SSG section (YM2149) is a chip of its own, [rmYamahaSSG_PSG](https://github.com/rmonic79/rmYamahaSSG_PSG),
which this core instantiates.

---

## Table of contents

- [Status](#status) · [Size and speed](#size-and-speed) · [How it is built](#how-it-is-built)
- [How this was written](#how-this-was-written) · [Verification](#verification) · [Reproducing the tests](#reproducing-the-tests)
- [Using the core](#using-the-core) · [Repository layout](#repository-layout)
- [What is not here](#what-is-not-here) · [Documentation](#documentation) · [License](#license)

---

## Status

| model | what it is | state |
|---|---|---|
| **YM2203 (OPN)** | 3 FM channels of 4 operators, plus the 3-channel SSG, timers, I/O ports, prescaler | **done.** Runs a commercial arcade program on hardware |
| **YM2612 (OPN2)** | 6 FM channels, stereo output stage, LFO, DAC on channel 6 | **done.** Gate passes, save state verified |
| **YM2610 (OPNB)** | 4 FM channels (channel mask), SSG, ADPCM-A (6 voices), ADPCM-B | **done.** 65 probes identical to the reference, 6 corner cases declared |
| **YM2608 (OPNA)** | 6 FM channels, SSG, I/O ports, prescaler, ADPCM-B, rhythm section | **done.** No reference exists for this part; verified against this project's own YM2610 and the manual |
| **YM2151 (OPM)** | 8 FM channels, stereo, LFO, noise, timers | **done.** Compared with the reference sample by sample, open points declared; almost nothing of its behaviour has a manufacturer source (`docs/07-opm-2151.md`) |
| **YM3812 (OPL2)**, **YM3526 (OPL)** | 9 FM channels of 2 operators, rhythm mode, tremolo and vibrato, timers; waveform select on the YM3812; optional per-voice volume | **done.** Identical to the reference at every clock (sample, sample strobe, interrupt, status), except on six points where the reference departs from the Yamaha manual and the core follows the manual (`docs/09-opl-behaviour.md`, section 11) |

Every model is one configuration of the same core, and adding one has never moved another: the
YM2203 stayed identical row by row in simulation and to the digit in the fit report while the
YM2612, the LFO, the ADPCM sections and the rhythm section were written. After the YM2151 was
added the YM2203 suite and the YM2612, YM2610 and YM2608 gates were run again, with the results
they had before; since that run the model Verilator generates for each of the four is the same,
file for file. Their fit reports have not been measured again with the YM2151 in the tree.

The OPL models are a section of their own (`rtl/rmYM2203_opl.sv`), selected by the same `MODEL`
parameter. When they were added, the five earlier models were compiled before and after with the same
project files: the code Verilator generates is the same statement by statement, and the fit reports are
**identical to the last decimal** (ALMs, registers, memory bits, DSP, setup and hold slack at both
corners). A project that does not use an OPL model does not even need the new file.

Save states are inside the chip, not bolted on from outside: the whole machine state is
reachable through the chip's own ports, and a save taken mid-stream and restored into a fresh
instance reproduces the following samples bit for bit.

## Size and speed

Measured with Quartus 17.0 for a Cyclone V `5CSEBA6U23I7` at **96 MHz**, per entity, with every
port registered at the pins so that the fitter reports the chip alone (`quartus/`), at the slow
corners 100 °C / −40 °C.

| project | configuration | ALMs | M10K | DSP | setup slack 100 °C / −40 °C |
|---|---|---|---|---|---|
| `rmtest` | YM2203, whole chip with SSG, save state inside | 2,087 | **0** | 1 | +0.957 / +0.676 ns |
| `rmtest_noss` | YM2203, whole chip, save state removed | 1,232 | 0 | 1 | +1.503 / +1.286 ns |
| `rmtest_fm` | YM2203, FM section alone, save state inside | 1,550 | 0 | 1 | +1.319 / +1.142 ns |
| `rmtest_2612` | YM2612, save state inside | 2,341 | 0 | 1 | +0.688 / +0.656 ns |
| `rmtest_2610` | YM2610, save state inside | 5,559 | **0** | **3** | +0.795 / +0.375 ns |
| `rmtest_2610noss` | YM2610, save state removed | 3,019 | 0 | 3 | +1.063 / +0.626 ns |
| `rmtest_2608` | YM2608, save state inside | 5,924 | 0 | 3 | +0.678 / +0.495 ns |
| `rmtest_2151` | YM2151 through the `rmYM2151` wrapper, save state inside | 3,835 | 0 | 1 | +0.538 / +0.751 ns |
| `rmtest_3812` | YM3812, save state inside | 1,409 | **0** | 1 | +1.394 / +1.303 ns |
| `rmtest_3526` | YM3526, save state inside | 1,398 | 0 | 1 | +1.189 / +1.468 ns |
| `rmtest_3812noss` | YM3812, save state removed | 716 | 0 | 1 | +1.863 / +1.619 ns |
| `rmtest_3812vol` | YM3812, save state inside, per-voice volume (`HAS_VOL = 1`) | 1,479 | 0 | 2 | +0.990 / +0.773 ns |

Hold slack is positive on every project (+0.10 ns or better). The exact numbers behind each
row, with the RTL tag of each build, are in `STATUS.md`.

Three things these numbers say, and one they do not.

**No block memories, by construction.** The per-slot state lives in an MLAB (distributed
memory, `ramstyle` attribute in the source), the sine and exponential tables are functions
synthesised in logic, the ADPCM step tables likewise. This is deliberate: block memories are
the scarce resource in the designs these cores go into. The two Quartus settings that make it
hold, `AUTO_ROM_RECOGNITION OFF` (without it Quartus infers block ROMs for the two operator
tables) and `AUTO_SHIFT_REGISTER_RECOGNITION OFF` (without it a pipeline chain once went into a
block RAM), are **module attributes in the RTL** (`altera_attribute` on every module), so an
integrator carries nothing into the host project: the measurement projects in `quartus/` have
no such setting, and `rmtest` and `rmtest_2610` were rebuilt that way on 2026-11-25 with zero
M10K. The `romstyle` attribute alone is not enough: Quartus 17 ignores it on the ROMs it infers
from `case` statements (measured: two M10K).

The rows of `rmtest` and `rmtest_2610` are the builds of 2026-11-25, with the recognition settings in the
source and no project setting; `rmtest_2151` is the build of 2026-12-14 on the RTL of release 1.1, with the wrapper (3,826 ALMs and
+0.866 / +0.814 ns without it, build of 2026-11-29) and the `rmtest_3812*` / `rmtest_3526` rows
are the builds of 2026-12-15 (after the correction of the KSL codes and of the feedback), done the same way; the other rows were measured earlier with the same settings in the
`.qsf`, which is the same function. In the OPL builds the OPN/OPM section is not in the netlist at all, and with
`HAS_VOL = 0` (the default) the volume control costs nothing.

**Timing closes at both temperature corners on every model**, and the margin is read at both corners on
every change. The slack moves by about ±0.5 ns between compilations of almost equal netlists, so the
figure stated is the one measured, not the best one. One structural fix came out of that reading: the
build of 2026-11-25 before it gave −0.086 ns at −40 °C on the YM2610, on a ten-level path that selected,
among the pending register writes, the SSG-EG mode of the slot in turn with a serial search for the
largest remaining count. The search is now a parallel tournament (pairwise compares, then one AND per
entry), five or six levels for the same result by construction; the suites and the public bench are
unchanged to the sample, and the YM2610 is at +0.795 / +0.375 ns. The other open axis is the one below.

**Save states cost what they cost.** On the YM2203 they are about 854 ALMs of the 2,087; on the
YM2610 about 2,540 of the 5,559 (the builds without save state were measured earlier). The cost is a load selector per register bit plus the read selectors
(docs/06-save-state.md). It is the one open axis of the design: the area target set at the start
of the project is not met on any variant, and `docs/01-architecture.md` says why and what shape
would meet it.

**The LFO costs 71 ALMs and 0.068 ns — once it is in the right place.** Written naively, as one
combinational chain in front of the phase generator, it cost **5.1 ns** and took the YM2612 from
+0.724 to −4.356 ns. Splitting it across clock slots that were already idle brought it back to
+0.656 ns with the behaviour unchanged. That sequence — measure the path, stage it, prove the
behaviour did not move — is the shape of most timing work on this core.

## How it is built

One core, one parameter. `MODEL` on the top level selects the member of the family; everything
else follows from it, and in any one configuration the logic of the other models **is not
synthesised** — checked on the cell count, not on the fact that the code sits inside a
`generate`.

What varies with the model: the number of FM channels, the output stage, the presence of the
SSG, the LFO, the ADPCM sections, the channel mask. What does not vary: the operator pipeline,
the envelope generator, the register file.

Anything that is a **pin** on the real chip stays a pin here — the prescaler select, the
ADPCM memories, the rhythm ROM of the YM2608 — and is never promoted to a compile-time
parameter. Confusing the two makes the measurement meaningless.

The chip is one datapath: at every tick of the internal clock one slot's state is read from
the bank, passed through a chain of short registered stages at the system clock, and written
back. Every stage is one function, no sum follows a table in the same clock, and the stages do
not touch the behaviour: the results are written back within the tick and consumed on the
chip's own clock boundaries, so a system clock more or less inside the tick is invisible at the
pins. `docs/01-architecture.md` has the whole structure, clock by clock.

## How this was written

This matters more than the numbers, because it is what the numbers rest on.

### Which sources were allowed

Two classes, and nothing else:

1. **Manufacturer documentation** — the YM2203 application manual, the OPNA manual (the
   original Japanese edition and a transcription of it), the YM2610 application manual, the
   YM2149 datasheet, the Yamaha LSI catalogue. A datasheet describes a part its maker
   published; it is the intended way to learn what the part does.
2. **Behaviour measured at the pins** of a reference used strictly as a black box: what goes
   in, what comes out, on which clock. The behaviour of a chip is a physical fact and belongs
   to nobody.

Deliberately **not** used: no source of any existing core or emulator, under any licence; no
wiki or forum post documenting undocumented behaviour, because the problem is not that
someone reverse-engineered it — it is that the claim arrives without provenance and cannot
be checked; no vendor binary read as a behavioural reference. `docs/00-sources.md` is the
register of every source, what it covers and what it does not.

The reference implementations live **outside this repository**, are not named in it, and are
never read. The toolchain is kept from describing them either: they are compiled in a separate,
silent step whose output is discarded, and their port lists are taken from the instantiation in
the host project that already uses them — never from a synthesis run, because a netlist is not
a pin.

### Measured, not assumed

Where the manuals stop, measurement starts, and the rule is the same every time: **state the
family of hypotheses before the run, let the data pick the winner, and write down which ones
were rejected.**

That produced things no manual contains. The ADPCM-A start is *staged*: with a key-on in a
particular window before its slot the first byte is fetched three times and the output arrives
three samples later; at the exact boundary the pointer is not reloaded; the last nibble of a
region never sounds. The level register is sampled about 405 cycles after the voice's fetch.
The LFO prescaler advances on a specific tick, and three of the twenty-four slots see the new
position one step early — which is why two channels used to run a sample ahead.

It also produced one result worth stating on its own. The ADPCM-A decoder uses the **same
49-entry step table** measured independently on an OKI ADPCM part — a different family, a
different manufacturer, a measurement taken days apart on an unrelated reference — identical,
entry for entry. The rest of the decoder does **not** match, and the measurement said so:
different increment, different index steps, a 12-bit accumulator that wraps. The convenient
assumption was rejected by the data, which is the whole point of declaring it beforehand.

### Every datum carries its provenance

Each claim in `docs/` is marked with where it comes from: read from a manual (with the page),
measured at the pins (with the probe), computed (with the formula), or assumed — and then it
says so. The facts taken from a reference without a manufacturer source (the envelope engine,
the detune table, the limiter, the LFO algorithm, the ADPCM-B adaptation and, on the YM2151, nearly
everything but the pins and the register names: the pitch table, the LFO, the noise) are listed as such,
kept by the author's decision, and are the first things to measure on a real chip. A number
without a source is not a number; it is a guess with good posture.

## Verification

Three gates, and all three stay green at every step.

**The behaviour gate** (private verification tree). The core and the reference run side by
side in one testbench — same clock, same reset, same writes, same data — and the harness
compares the output **every sample**, not at the end. For the ADPCM-A the comparison also
covers the **ROM address and strobe pins**, so the fetch order is checked and not just the
sound. The YM2203 suite covers 393 million clocks in 87 seconds; the YM2612 gate has 38 direct
probes, the YM2610 gate 65 probes with 6 declared corner cases and 3 negative controls. The YM2151
probes and what was run on which version of the RTL are in `docs/07-opm-2151.md`, section 13. For the
OPL models the comparison is made **at every clock** on the sample, the sample strobe, the interrupt and
the data bus: 226 scripts (8,341 blocks) on both models with zero differences, including the write pulse
placed on each clock of the chip's clock period and the reset released at each of the 72 positions of the
sample frame (`docs/10-opl-design.md`, sections 10 and 11).

**The save-state gate.** Save mid-stream, restore into a *fresh* instance, and the following
samples must be identical — 225,089 clocks of them on the YM2203, 774,240 on the YM2612, 1,337,897 on
the YM2151. Then
the negative control: deliberately drop one word from the restore and check the test notices. A
gate that passes anyway proves nothing.

**Nothing regresses.** Every change is followed by re-running the models already closed.
Adding the entire YM2612, the LFO and the ADPCM sections left the YM2203 identical row by row in
simulation and identical to the digit in the fit report. That is the claim this project makes
about parametric cores, and it is checked rather than asserted.

**Where no reference exists.** There is no YM2608 implementation to compare against, so that
model is verified a different way: it runs beside **this project's own YM2610** in one bench,
exploiting the fact that the blocks they share must behave identically — the rhythm section
against the ADPCM-A over 3,460 samples, plus ADPCM-B, the status registers, the SSG and the save
state, with two negative controls. That does not prove the YM2608 matches the real part where
its manual is silent, and this README says so plainly; it proves the model **reuses verified
blocks correctly**, which is everything that can be proved without a reference. Each remaining
unknown is listed in `docs/05-opna-2608.md`.

**The public bench** (`sim/`) is self-contained: it needs no external core and checks every
model against the manuals and the documented behaviour — sample rate and prescaler, busy, status
and ports, the timer formulas, the F-Number formula and the detune table, the TL steps, the
algorithms and the limiter, the envelope, the CH3 mode, the SSG inside the chip, pan, LFO and
DAC, the ADPCM-A/rhythm and ADPCM-B laws, the save state with a negative control, and
determinism. `sim/README.md` lists every check with its source. It covers the four OPN models and, with a
bench of their own (`make test_opl`), the two OPL models: the numbers of the Yamaha manuals, the save state
with every word left out in turn, and vectors recorded from the reference. The YM2151 has, since 1.1, a reset bench
(`make test_2151`: power-on with no reset, every kind of reset, clock / clock-enable ratios and the timer
periods); it is linted and has no
checks in the public bench yet.

### Where this core and the reference differ

**25 samples** on the YM2203, all of them after a reset shorter than the minimum pulse width
the manufacturer specifies. Below that threshold the manual says nothing about what the chip
does, so there is no correct behaviour to converge on, and the reference is no more validated
there than this core is. Inside the specified margins the two agree.

**Six corner cases on the YM2610**, each declared in `docs/04-adpcm.md` with the exact
condition and with its residue recorded in the gate: a START written in the last cycle of a
sample (a window of one to two cycles out of 144), a chip reset landing in the same clock as a
memory access (one clock in 3,456), and four others of the same kind. They are not tolerated
failures: the gate carries the expected residue for each, so if one grows, it fails.

Both are recorded because they are facts, not because they are defects. A case a real program
never produces is declared, not chased.

One further difference is open and sits in specified territory: the first step of a
re-entered decay differs by one sample in one case out of four. There the two available
references **disagree with each other**, so neither is the target and the manual decides.

On the YM2151 the open points are in `docs/07-opm-2151.md`, section 14: among them, the CSM bit is stored
without effect, because the reference ignores it and no source describes it.

On the **YM3812 and YM3526** the core differs from the reference on purpose in six points, where the
reference departs from the Yamaha manual and the manual is followed: the key scaling of the envelope rates
(with NOTE SEL), the decay and release speed at rates 48-63, the release rate, CSM, the KSL codes and the
scale of the feedback. Each one is
described in `docs/09-opl-behaviour.md`, section 11, with the page of the manual, and checked against the
numbers of the manual in the public bench. Everything else is identical to the reference: the macro
`RM_OPL_REF`, used only by the benches, switches those six points to the behaviour of the reference so
that the rest can be compared at zero differences.

Another open point is the pitch of the SSG inside the chip. The tone toggles every 16 TP cycles
at the /6 prescaler, as measured on the reference, which is one octave above the formula of the
OPNA manual (f = φM / (64 TP)). It is kept as measured, to be settled on a real chip; `STATUS.md`
section 4 has the details, and the SSG repository defers to this one for the decision.

## Reproducing the tests

```
cd sim
make test          # the four OPN models and the OPL models: a Verilator build of some minutes each, then the runs
make test_opl      # the OPL models alone (numbers of the manuals, save state, recorded vectors)
make test_2151     # the YM2151 reset bench (the rmYM2151 wrapper), about a minute
make lint          # verilator --lint-only -Wall on every model, the YM2151, its wrapper and the OPL models included
```

The SSG repository must be cloned beside this one (`../rmYamahaSSG_PSG`). The measurement
projects in `quartus/` are opened with Quartus 17.0 and compiled with the normal flow; the
numbers are read from the fit report ("Fitter Resource Utilization by Entity") and the timing
summary.

## Using the core

**The YM2151 is instantiated through its wrapper since release 1.1**: `rmYM2151 #(.MODEL("YM2151"), .HAS_SSG(1'b0)) u_chip (...)`,
same ports and parameters as below (`rtl/rmYM2151.sv` beside the other files). The wrapper holds the chip in reset until it
has seen 127 clock enables from the start of the reset and from power-on: without it the YM2151 model needs a reset at
least 80 clock enables long, given while the clock enable runs, and plays at full scale after power-on until it gets one.
With such a reset the outputs are identical at every clock, and the save-state map is the same (`docs/07-opm-2151.md`,
section 15). The other models are instantiated as before.

Release 1.1 also corrects the period of timer A of the YM2151, which was one step (64 chip clocks) longer than the data
sheet says: a program that uses it as its time base ran 0.45 % slow at the usual setting. One expression in
`rmYM2203.sv`, constant for the other models (`docs/07-opm-2151.md`, section 16).

Release 1.1 also corrects two points of the YM3812 and YM3526 (2026-12-15), where the core followed the reference
against the Yamaha manual: the KSL codes 01 and 10 were exchanged (the manual: 01 = 3 dB/octave, 10 = 1.5 dB/octave)
and the feedback of operator 1 had half the depth of the manual (FB 7 = 4 pi for a full-scale output), with a sum
that changed sign at high levels. Instruments with feedback or with KSL 1 or 2 sound different from before
(`docs/09-opl-behaviour.md`, section 11, points 8 and 9). Only `rtl/rmYM2203_opl.sv` changes; the save-state map is the same.

```systemverilog
rmYM2203 #(.MODEL("YM2203")) u_chip (        // "YM2203", "YM2612", "YM2610", "YM2610B", "YM2608", "YM2151", "YM3812", "YM3526" (the last three with HAS_SSG = 0)
    .clk, .cen, .rst,                        // one clock, one clock enable at the chip's clock
    .cs_n, .wr_n, .addr, .din, .dout, .irq_n,   // CPU bus; addr[1:0] = A0 and, on the six-channel models, A1
    .ct1, .ct2,                              // YM2151 control outputs, 0 on the other models
    .ioa_in, .iob_in, .ioa_out, .iob_out, .ioa_oe, .iob_oe,   // the SSG I/O ports
    .fm_snd, .psg_snd, .snd,                 // FM (16-bit signed), SSG (12-bit), mixed
    .snd_left, .snd_right, .snd_sample,      // stereo outputs (equal to snd on the mono models), one strobe per sample
    .psg_a, .psg_b, .psg_c,                  // SSG per-channel voltage, 10 bits (provisional datasheet table)
    .psg_lvl_a, .psg_lvl_b, .psg_lvl_c,      // SSG per-channel D/A step, exact (0..31; 0 when the mixer is low)
    .adpcma_addr, .adpcma_bank, .adpcma_roe_n, .adpcma_data,   // ADPCM-A / rhythm sample memory (tie off on the YM2203)
    .adpcmb_addr, .adpcmb_roe_n, .adpcmb_data, .rhy_start, .rhy_end,
    .ss_addr, .ss_wdata, .ss_we, .ss_rdata,  // save state
    .ch_vol                                  // OPL models with HAS_VOL = 1: 14 per-voice volumes, 8 bits each, 8'h10 = 1
);
```

On the OPL models (`"YM3812"`, `"YM3526"`): `addr[0]` is A0; the sound is on `snd` (and on `fm_snd`,
`snd_left`, `snd_right`, all equal); `snd_sample` stays high for four periods of the chip's clock and
`snd` changes when it falls, so the value is read on the rising edge; `dout` is the status register at
every clock, also when the chip is not selected; the SSG, the I/O ports, `ct1` / `ct2` and the ADPCM pins
are inactive. With the parameter `HAS_VOL = 1` the port `ch_vol` gives a volume to each of the nine channels
and, in rhythm mode, to each of the five rhythm voices (`docs/10-opl-design.md`, section 8); with the
default `HAS_VOL = 0` the port is not read and may be left unconnected.

The core takes a clock and a clock enable and does **not** generate its own sample clock, so
that it costs the same as the part it replaces when measured at the same boundary.

For the models with external sample memory — ADPCM-A, ADPCM-B, and the YM2608 rhythm section
— that memory is an **input**: the core drives an address and reads data, and whoever
integrates it supplies the contents, the way an arcade core is given its ROMs. On the real
YM2608 the rhythm samples sit in an internal ROM; here they come from outside, with the start
and end address of each instrument on the `rhy_start` / `rhy_end` ports. That is both the clean
choice and the practical one: the behaviour of a chip is a fact that can be implemented, while
the contents of that memory are recorded audio belonging to its author. No such data is
distributed here.

## Repository layout

```
rtl/        the core. One file per block; the top selects the model
docs/       one document per subject, every claim with its source
sim/        the self-contained benches: one build per OPN model, one bench for the two OPL models
scripts/    the generator of the operator tables (the YM2151 pitch table is measured, not generated from a formula)
quartus/    measurement projects, one per model and configuration
STATUS.md   current state, measured numbers, what is open
```

## What is not here

- **No system.** This is a sound chip, not a machine.
- **The reference implementations.** They live outside the repository, are used as black
  boxes, are not named, and are never read.
- **The manufacturer documents.** Copyright of their owners; `docs/00-sources.md` says which
  ones and what each covers.
- **No sample data.** The ADPCM and rhythm memories are inputs.
- **The differential benches.** The comparison against the reference needs that reference;
  the public bench checks the core against the manuals and the documented behaviour instead
  (for the OPL models also against vectors recorded from the reference).

## Documentation

| file | what it covers |
|---|---|
| `docs/00-sources.md` | the sources: what each one covers, what it does not, and what was not used |
| `docs/01-architecture.md` | one datapath, the state bank, the stream clock by clock, the reset history, area and timing |
| `docs/02-behaviour.md` | the behaviour of the YM2203 measured at the pins: clock, bus, timers, operator, envelope, latencies |
| `docs/03-family.md` | what differs between the models: 24 slots, stereo, LFO, scope of each chip |
| `docs/04-adpcm.md` | the ADPCM-A and ADPCM-B sections of the YM2610, the FM at full resolution, the declared corner cases |
| `docs/05-opna-2608.md` | the YM2608: register map, status, rhythm section, every assumption listed |
| `docs/06-save-state.md` | the save-state port, the regions, the group lists, the gates |
| `docs/07-opm-2151.md` | the YM2151: registers, pitch, LFO, noise, what was measured, what is open |
| `docs/08-opl-sources.md` | the YM3812 and YM3526 from the Yamaha manuals, page by page, and the closed list of what the manuals leave out |
| `docs/09-opl-behaviour.md` | the OPL models: everything measured on the reference (timing of every register, envelope, rhythm, noise, timers, volume inputs) and the four points where the core follows the manual instead |
| `docs/10-opl-design.md` | the OPL section: pipeline, memories, bus, per-voice volume, save-state map, verification, measured cost |
| `sim/README.md` | every check of the public bench with its source |
| `STATUS.md` | the current state and every measured number behind it |

## License

rmYamahaFM is Copyright (c) 2026 Umberto Parisi (rmonic79). It is released under the **GNU
General Public License, version 3 or (at your option) any later version**: the full text is in
`LICENSE`, and every source file carries the notice.

A **commercial license**, for use without the obligations of the GPL (for example in
closed-source products), is available from the author, who can also be contacted for other
licensing needs.

The point of writing this from scratch was to keep that choice open: nothing here is derived
from a licensed work, so the licence is the author's to pick.
