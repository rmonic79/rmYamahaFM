# 00 — Sources: provenance, classification and coverage

This document records where every datum of rmYamahaFM comes from. In a clean-room
project this is not paperwork: it is the evidence that the RTL was written from admissible
sources. It was kept while the work was done, not reconstructed afterwards.

The source material itself lives in `reference/`, which is **not in the repository**
(`.gitignore`): those are documents under their owners' copyright. This register is ours
and is versioned.

On a sound chip this register needs one column more than usual, and it is not a detail:
**what each source covers and what it does not.** The datasheet of an FM chip says how to
talk to the chip, not how the chip synthesises.

---

## 1. Manufacturer documentation — admissible

Downloaded and checked on 2026-09-05 from bitsavers.org (an archive of scans of original
manufacturer documents) and from the Internet Archive; the YM2610 manual from a third-party
HTML transcription (see the table).

| Document (in `reference/datasheet/`) | What it is | Pages |
|---|---|---|
| YM2203 application manual, 1989.11 | **YM2203 — FM Operator Type-N (OPN)**, Yamaha LSI No. 84-131 | 15 |
| YM2149 datasheet, 1992.09 | **YM2149 (SSG)**, Software-Controlled Sound Generator | 13 |
| YM3014B datasheet, 1994.03 | **YM3014B**, serial floating-point DAC: the receiver of the OP-0 output | 8 |
| YM2608 (OPNA) application manual, original Japanese edition | the manual of the elder sibling, 67 pages; see §1.3 | **67** |
| YM2608 OPNA manual, English transcription and translation (2008, third party: OCR plus machine translation) | **manufacturer content on a third-party medium**, the same class as a reprinted datasheet. Every number is verifiable against the Japanese original, which we have | 56 |
| YM2610 (OPNB) application manual, version 1.12, 1995-01-20, HTML transcription hosted by a third-party site (saved 2026-10-03) | manufacturer content on a third-party medium; the Japanese characters are lost, the register tables and the figures are there. Covers the registers and formats of FM, SSG, ADPCM-A/B and the wait times (17 / 83 cycles), **not** the ADPCM decoding | — |
| Yamaha LSI condensed catalogue, 1989 | supporting data | — |
| YM2151 (OPM) datasheet, 1991.12 | catalogue sheet of the OPM: pins, bus timing, block diagram, names and positions of the register fields. **No behaviour**: everything else on the YM2151 was measured at the pins of a reference (docs/07-opm-2151.md) | 11 |

Copyright Yamaha. Internal use, not redistributed, outside the repository.

### 1.1 What the YM2203 manual covers

Checked by reading the whole text, not by hearsay.

- 40-pin **pinout** and **block diagram**.
- **Terminal description**: φM (master clock, 4.2 MHz maximum, internal /6 divider), φS and
  SH (clock and sync towards the external DAC), D0-D7, CS/RD/WR/A0 with the **bus decoding
  table**, IRQ, IC (reset), **OP-0 = 13-bit serial FM output**, ANALOG CHANNEL A/B/C (the
  SSG analogue outputs, source followers), IOA0-7 and IOB0-7 (two 8-bit ports with pull-ups),
  AGND, VDD, GND.
- **Complete register map**, with the role of every address:
  - `$00-$0F` — the SSG block (tone A/B/C fine + coarse, noise, enable / I/O, amplitudes,
    envelope period and shape, I/O ports). Read / write.
  - `$21` test, `$24-$26` Timer A (8 high bits + 2 low bits) and Timer B, `$27` timer
    control and **3-channel mode**, `$28` Key-ON/OFF, `$2D-$2F` **prescaler** (dividers 2/3/6
    for the FM, 1/2/4 for the SSG).
  - `$30-$3E` DT/MULTI, `$40-$4E` TL, `$50-$5E` KS/AR, `$60-$6E` DR, `$70-$7E` SR, `$80-$8E`
    SL/RR, `$90-$9E` **SSG-EG**, `$A0-$A6` F-Number/BLOCK, `$A8-$AE` F-Numbers of the
    3-channel mode, `$B0-$B2` FB/CONNECT.
  - **The addresses `x3`, `x7`, `xB` of every bank are empty** (3 channels, not 4).
  - Reads return the **status register**.
- **Declared functional structure**: EG (envelope generator), PG (phase generator), OP (the
  operator, computing `E·sin θ`), ACC (accumulator / mix), square-wave source plus noise
  generator, I/O port control, timers.
- **The FM equations** in mathematical form (simple FM, multiple FM, feedback FM, Bessel
  expansion). They are the theory, **not** the table values.
- **Complete DC and AC characteristics**: levels, currents, capacitances; address and data
  set-up / hold, CS/RD/WR widths **distinct for the FM and the SSG sections** (the SSG is
  slower), read access times.
- **Reset**: IC low for at least **72 cycles**, formula `(divider) × 12`.
- **Timing diagrams** A-1..A-9: clock, FM write / read, SSG write / read, φM/φS relation for
  dividers 2, 3 and 6, SH/OP-0 relation, reset.

### 1.2 What the YM2203 manual does not cover — the gap, declared

**"Not in the source" is a valid result.** These data are needed to synthesise and are not
in the manual:

| Missing datum | Needed by |
|---|---|
| The **detune** table (DT): the offset for every DT / key-code pair | phase generator |
| How **AR/DR/SR/RR plus key scaling** become envelope increments (rate table, shift, counter) | envelope generator |
| **Log-sin** and **exp** tables, and the internal bit widths of the operator | operator |
| The **8 connection algorithms** in a form usable for RTL | operator routing |
| **Slot order and timing** of the internal pipeline: cycles per operator, sequence, when the accumulator closes the sample | sequencing, hence the timing of the core |
| The exact **13-bit format** leaving OP-0 and its relation to SH | output, sample-by-sample comparison |
| **3-channel mode** (`$27`, `$A8-$AE`): exact semantics of the four separate F-Numbers | the special channel 3 |
| **SSG-EG** (`$90-$9E`): behaviour of the repeating envelope modes | envelope generator |
| Resolution of the SSG envelope **inside** the 2203: 5 bits as the YM2149 or 4 as the AY-3-8910 | SSG |

The YM3014B datasheet clarifies, **from the receiving side**, the floating-point format of
the serial stream, and says what OP-0 has to emit.

### 1.3 The manual of the elder sibling

The YM2203 manual has **15 pages**. The **YM2608 (OPNA)** manual has **67**, and it is the
same maker: the OPNA is the extended version of the same FM engine, and the document itself
compares the two (`OPNA ... OPN(YM2203)` appears in the text). Classification:
**manufacturer**, admissible; that it is in Japanese does not change its provenance.

The OPNA manual **contains the numeric tables** the YM2203 manual lacks, checked by reading
its index on the transcription and then each number on the Japanese scan:

| Table | What it gives | Gap it closes |
|---|---|---|
| **Table 2-6: Detune** | the detune values | **detune** |
| **Table 2-8: Key-scaling value of rate** | the key scaling of the rates | **rate + key scaling** |
| Table 2-5: Magnification by Multiple | the MULTI multipliers | multiple |
| Tables 2-7 / 2-9 | bit weights of SL and TL | envelope, level |
| Table 2-3 + Figure 2-3 | feedback level and the **8 algorithms** | algorithms |
| Table 2-4: F-Number table | F-Numbers | pitch |
| Table 2-1C: CH3 mode | the **3-channel mode** | special mode |
| Table 2-1 | prescaler and internal clock | dividers |

Two cautions, stated before trusting it:

1. The English transcription is **automatic and from 2008**: its text is read with
   suspicion. Numbers pass through the OCR, not the translator, but an OCR on a scan does
   get digits wrong (seven misprints were found in the manufacturer's own Z80 manual by the
   sibling project). **Every number is confirmed on the Japanese original.**
2. The OPNA is a **relative**: 6 FM channels against 3, an LFO the OPN lacks, ADPCM. Where
   the two chips share the FM engine the datum holds; where the OPNA adds, it does not.
   Every datum taken from it is marked `[from YM2608, to confirm on the 2203]`.

What this does **not** close: the **order and timing of the slots** in the internal pipeline
and the **exact bit widths** of the operator. Application manuals never give the internal
structure. Those are left to the silicon and to measurement.

### 1.4 The two big tables are not tables: they are formulas

A technical fact that narrows the problem a great deal. In the FM engine of the OPN family
the two largest tables are **mathematical functions**, not arbitrary lists:

- **log-sin**: `-log2(sin(x))` in fixed point;
- **exp**: `2^(-N/4096)`, scaled.

Practical consequence: **there is nothing to copy from anybody.** They are generated by our
own script (`scripts/gen_tables.py`), and measurement serves only to **confirm** bit width
and rounding. A formula is nobody's property, and generating it is not derivation: it is
arithmetic. The bit width and the rounding rule actually used by the 2203 were confirmed by
measurement at the pins (docs/02-behaviour.md).

What is genuinely arbitrary, and therefore to be read or measured: **detune**, the
**envelope rates with key scaling**, and the **slot order and timing**. Small tables and
structure, not mountains of numbers.

### 1.5 The SSG section — a different chip, with a complete source

The **YM2149** datasheet covers the SSG section almost completely: register array, tone
generation, noise, the **5-bit** envelope with the shape table controlled by CONT/ATT/ALT/HOLD,
the 5-bit D/A per channel, the formulas of the tone and envelope periods (the envelope clock
is 1/32 of the programmed period). The SSG is implemented as a separate core,
[rmYamahaSSG_PSG](https://github.com/rmonic79/rmYamahaSSG_PSG), which this chip instantiates;
its sources and coverage are documented there.

The YM2203 declares **software** compatibility with the YM2149 and the AY-3-8910/8912;
software compatibility does not imply identical analogue behaviour.

---

## 2. The silicon

A photograph of the **YM2203C** die (1986) exists in a public archive of silicon photography:
one image of 16910 × 14100 pixels, metal layer, 20× objective. Attribution and licence were
read from the viewer page, not assumed: **© 2014 Digshadow, CC BY**. Free use, commercial use
and redistribution included, with attribution.

Classification: **admissible, first class.** A photograph of the silicon has traceable
provenance and a known author, and the behaviour of a chip is a physical fact that belongs
to nobody. It is the same class of source as the microcode read from the die of the 68000 in
the sibling project. The image is kept in `reference/die/` (outside the repository) for
hygiene, not by licence obligation.

**No datum of this core was read from the silicon.** The tables come from their formulas
(§1.4) and everything else from the manuals and from measurement (§3); the photograph is
listed because it is an admissible source of last resort, and one metal layer alone may not
be enough to read a ROM.

Third-party Verilog cores built from these same photographs exist. They are **code: a
forbidden source** (§4). Their existence proves only that the data can be recovered from
the die.

---

## 3. Behaviour measured at the pins

Where the manuals stop, measurement starts. The rule is the same every time: **state the
family of hypotheses before the run, let the data pick the winner, and record which ones
were rejected.**

The measurements were taken on existing implementations of the YM2203, the YM2612 and the
YM2610 used strictly as **black boxes**: the same stimulus goes to the reference and to this
core, and the outputs are compared on every clock. The reference implementations:

- live **outside this repository**, referenced through an environment variable, and are
  not named here;
- are never read: whoever writes the RTL does not open their source. The toolchain is kept
  from describing them too: they are compiled in a separate, silent step whose output is
  discarded, and their port lists are taken from the instantiation in the host project that
  already uses them, never from a synthesis run, because a netlist is not a pin;
- are a **second opinion, not the truth**. The truth is the real chip. Where two
  references disagree with each other (it happened, docs/02-behaviour.md), neither is the
  target and the manual decides.

Every fact taken from a reference without a manufacturer source is tagged `[MEASURED]` with
the name of the probe that measured it, and is listed in `STATUS.md` among the points to
measure on the real chip. For the YM2608 no reference exists: that model is verified against
this project's own YM2610 (docs/05-opna-2608.md).

**No conformance test exists for the OPN family** — checked. For the Z80 there are
self-checking programs that run on the CPU and compute a CRC; nothing equivalent exists for
FM chips: in that world verification has always been done against real hardware. The
closest thing, usable as a **final gate on hardware** rather than as a development gate, is
a tone generator run on the real system plus a spectral comparison; no YM2203 profile exists
for it, and the generator would have to be written as a program for the host's audio CPU.

The development gate is the cycle-by-cycle comparison at gap zero: it is the only one that
says *where* and *when* the behaviour diverges, not just that the sound is different.

---

## 4. Sources not used

- **Source code of any core or emulator**, under any licence, and the Verilog cores built
  from the die photographs. Not copied, not paraphrased, not "remembered". Not opened even
  out of curiosity.
- **Wikis and register references** of third parties derived from reverse engineering
  **without traceable provenance**. The problem is not the quality of the datum: it is not
  knowing where it comes from.
- **Binaries or recordings of emulators** used as a behavioural reference in place of the
  documentation or the hardware.
- **Memory-initialisation files generated by a toolchain** from the source of a GPL core.
  In the build directory of a host project that uses such a core, the compilation leaves the
  log-sin table, the exp table and the PM table as `.mif` files: exactly the data the
  datasheet lacks, one `cat` away. They derive from the GPL source: reading them is reading
  that code through another door. The format is different, the provenance is not.
- **Third-party descriptive documents with a declared method** (for example measurements
  published on a relative of the OPN). Not code, and with a method stated, but on a
  relative, and not admissible by default: until the author decides otherwise their contents
  are not read, because reading a source not yet classified is the way to get contaminated
  without noticing.

---

## 5. Vocabulary: green, grey, red

It decides what may be used, and it is **not a judgement on the quality of the datum**.

| | Meaning | Examples here |
|---|---|---|
| **Green** | You know where it comes from and it is a usable source: the manufacturer, a photograph of the silicon, a measurement you made yourself | the Yamaha manuals, the CC BY die photograph, a measurement at the pins of a black box |
| **Grey** | The datum may be **perfectly right**, but you do not know **how** it was obtained. Whoever wrote it may have copied it from a GPL emulator; by using it you bring that code home without knowing, and you **cannot prove otherwise** | register-reference wikis, tables in forum posts without a stated method |
| **Red** | You know exactly where it comes from, and it is somebody else's code under a licence you do not want | the source of any existing core or emulator, the `.mif` files of §4 |

The problem with grey **is not quality: it is demonstrability.**

---

## 6. Tags used in the documents and in the RTL

| Tag | Meaning |
|---|---|
| `[SOURCE]` | read from a manufacturer document, with the page |
| `[MEASURED]` | measured at the pins of a reference, with the name of the probe |
| `[COMPUTED]` | derived from a formula, with the formula |
| `[ASSUMED]` | chosen without a source; stated as such |
| `[UNKNOWN]` | no source and no measurement: the behaviour is not known |
| `[TO MEASURE]` | known to be measurable, not yet measured |
| `[OPEN]` | a difference or a question not yet closed |

A number without a source is not a number; it is a guess with good posture.

---

## 7. Licence

rmYamahaFM is released under the GNU General Public License, version 3 or later, with a
commercial licence available from the author (see `README.md` and `LICENSE`). In the
versioned tree (`rtl/`, `docs/`, `sim/`, `scripts/`, `quartus/`) **there is not one line of
third-party code or data**.
