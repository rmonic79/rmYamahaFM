# 06 — Save state: internal, complete, through the bank port and the register groups

All the state of the chip is saved and restored through the ports `ss_addr[9:0]`,
`ss_wdata[31:0]`, `ss_we`, `ss_rdata[31:0]`. The chip must be **stopped** (`cen` at 0, the
phase of the cen frozen) before saving or restoring; with the chip stopped a read is valid
within 8 clocks of `ss_addr` (bank words) or 2 clocks (SSG and top words; 3 on the models
with ADPCM), and a write must be at least 12 clocks from the next one. Nothing is "bolted on"
from outside: a save taken mid-stream and restored into a fresh instance reproduces the
following samples bit for bit, and the gate proves it with a negative control.

## 1. Regions (`ss_addr`)

| `ss_addr` | Region |
|---|---|
| `[9] = 0, [8] = 0` (2203: `[8] = 0`) | FM section: `[7:3]` word, `[2:0]` 32-bit piece of the 160-bit word (0..4; 0..7 for the groups of the six-channel models) |
| `[9:4] = 1 0000` (2203: `[8:4] = 1 0000`) | SSG: word `[3:0]` (0..14) |
| `[9:4] = 1 0010`, `[3] = 0` | top: word `[2:0]` (0..3; 0..4 on the 2608) |
| `[9:4] = 1 0011` | ADPCM-B (2610, 2608): words `$230..$23B` (`$23C` on the 2608) |
| `[9:6] = 1 01` | ADPCM-A (2610, 2608): words `$240..$26A` |

The rest reads zero and does not write. On the 2203 bit 9 is ignored and the map is the one
with bit 8.

One rule for the instance being restored: release its reset and let it run for at least 10
bus cen before stopping it and writing the words. The ADPCM-A section sees the reset with a
delay of 10 cen (`rst_d`, word `$259`), and while that delayed reset is active it clears its
per-voice state on every clock, so the words `$241..$257` written before `$259` would be lost.

## 2. FM section

### 2.1 Bank words

Words `0..NSLOT-1` = word A of each slot, `BB..BB+NSLOT-1` = word B (`BB` = 16 with 12 slots,
32 with 24). The bits of word A are the `F_*` constants of `rmYM2203_pkg.sv`; word B holds
`MOD0 [13:0]`, `MOD1 [27:14]` and, with six channels, `MOD2 [41:28]`.

Writing: pieces 0..3 fill a staging word, piece 4 (bits 128..139) completes it and carries it
into the bank at the first free window of the bank port. The window (`ssq`: read, capture,
write) starts at `sus` 26 of a stream (the bank is free at 27..29) or with the stream idle
(`sus` 63); if a stream starts during the window, the window is abandoned and repeated. With
the chip stopped there is one window every 4 clocks: `ss_rdata` is updated within 8 clocks,
a bank write is carried out within 8.

### 2.2 Register groups

Words `GW..GW+3` (`GW` = 28 with 12 slots, 60 with 24) are the register groups, written at
once piece by piece. **The map is not written by hand**: every group is an ordered list of
fields with their width, and `rmYM2203_pkg::ss_at(end of the previous field, width)` gives the
position of the next field, moving it to the following piece if it would straddle two 32-bit
pieces. The number of pieces follows from the last position. A new field is added at the end
of its list: the positions of the fields before it do not change. Positions for the 2203
(printed by the same calculation):

| Word | Pieces | List (width) and positions |
|---|---|---|
| 28 (G1) | 3 | `egcnt` 15 [14:0], `egph` 2 [16:15], `eg_missed` 1 [17], `rst_q1` 1 [18], `rh` 21 [52:32], `rst_turn` 1 [53], `pu_tick` 1 [54], `pu_cnt` 4 [58:55], `k` 4 [62:59], `kon` 12 [75:64], `kp_ch` 2 [77:76], `kp_op` 4 [81:78], `kv_op` 4 [85:82], `mode_snap` 3 [88:86], `kp_wait` 2 [90:89] |
| 29 (G2) | 4 | `acc` 18 [17:0], `held` 18 [49:32], `fm_snd` 16 [79:64], `sh_alg` 9 [88:80], `sh_algr` 9 [104:96], `sh_fb` 9 [113:105] (3 bits per channel, channel 0 lowest) |
| 30 (G3) | 4 | `fv` 4 [3:0], `fold` 4 [7:4], `fkind` 16 [23:8], `fslot` 16 [47:32], `frem` 24 [87:64], `fdt` 32 [127:96] (per entry of the pending-write table, entry 0 lowest) |
| 31 | 4 | `fn_ch[0]` 11 [10:0], `blk_ch[0]` 3 [13:11], `lat_ch[0]` 6 [19:14], `fn_ch[1]` 11 [30:20], `blk_ch[1]` 3 [34:32], `lat_ch[1]` 6 [40:35], `fn_ch[2]` 11 [51:41], `blk_ch[2]` 3 [54:52], `lat_ch[2]` 6 [60:55], then `fn_sp`, `blk_sp`, `lat_sp` of the three CH3 indices in the same way from [74:64] |

The bank reads and writes all the pieces of every group: those beyond the end are zero and
the synthesis prunes them.

The registers of the stream that live inside one turn (the stages of the envelope, the phase
and the operator, the modulator sum, the fnum copies of the turn, the key-on snapshot, the
entry being merged) are not saved: with the chip stopped the stream is finished, and at the
first turn after the restore they are recomputed from the saved state.

### 2.3 Six channels (YM2612 and above)

With 24 slots the port is `ss_addr[9:0]`: words A `0..23`, B `32..55`, groups `60..63` with 8
pieces each. The fields derive from the widths: `SW` = 5 (slot), `CW` = 3 (channel), `RHW` =
33 (reset history), `FW` = 7 (count of a pending write: `clog2(3·NSLOT)`); G1 takes `kp_wait`
at the end; G3 has `fslot` at 4 × `SW` and `frem` at 4 × `FW`. **G2 ends at `sh_fb`**: the
fields of the stereo stage sit in three group words that exist only with six channels, in the
free words `56..58`:

| Word | Group | Fields (order, width; positions with `ss_at`, no field straddling two pieces) |
|---|---|---|
| 56 | G4 | `acc_r` 18, `held_r` 18, `fm_r` 16, `pan_l` 6, `pan_r` 6, `ams` 12, `pms` 18, `lfo` 4 (`en`, `f`), `dac` 10 (`en`, 9-bit value), `pan_lq` 6, `pan_rq` 6, `dac_q` 9, `dac_on_q` 1, `lfo_pos` 7, `lfo_cnt` 8 |
| 57 | G5 | the terms `t1`, `t3`, `t2c`, `t2p`, `t4` of the stereo stage, flat index f = 0..29 (channel 0 lowest), `TWS` bits each (9 on the 2612, 13 with the full-resolution output of the 2610/2608), `32 / TWS` fields per piece: the first `SGT_SPLIT` fields here |
| 58 | G6 | the remaining fields (at 9 bits: `t2p`, `t4`; at 13 bits: `t2c[4..5]`, `t2p`, `t4` in 7 pieces) |

### 2.4 Eight channels (YM2151)

The 64 bank words (A 0-31, B 32-63) fill `ss_addr[9] = 0`; the groups are in `ss_addr[9] = 1`, word `[6:3]`:
0-3 = G1, G2, G3, fnum (here KC/KF) and latches, 4-6 = G4, G5, G6, 7 = G7, 8 = G8, 9 = G9, with the widths that follow from eight
channels and the six entries of the table of pending writes.

- G5, G6, G7: the 40 carrier terms of 14 bits (`t1`, `t3`, `t2c`, `t2p`, `t4`), two per piece.
- G8: LFO (phase 8, LFRQ 8, AMD 7, PMD 7, W 2), `nfrq_r` 5, `ne_r` 1; noise: register 17, counter 5, terminal counts 5 + 5, NFRQ of
  the tick before 5, 15 one-bit states; products 15 + 16 and their accumulators 15 + 16, waves 8 + 9, noise byte 8, grid 3, prescaler
  16, LFRQ in use 8, double step 1, clock 1, old bit of the square 1, clock count 4, LFRQ write counters 2 + 2, NE 1, one window of the
  noise byte 16.
- G9: DT2 32 x 2, KC/KF snapshots 8 x 11 + 8 x 3, the other two windows of the noise byte 16 + 16.
- top word 4: φM/2 divider, sixth bit of the busy count, CT1/CT2.

The window of the bank port starts at `sus` 20, for ticks of 26 clocks (48 MHz).

## 3. SSG

Immediate write, read registered by one clock. Fifteen words: 0..9 registers, tones, noise
and envelope; 10..14 the levels, the mixer, the pending-data window of the host, the
snapshotted periods and the exact per-channel D/A steps. The field map is that of
[rmYamahaSSG_PSG](https://github.com/rmonic79/rmYamahaSSG_PSG), docs/02-save-state.md.

## 4. Top

Immediate write. Word 0: timer A counter 10, timer B counter 8, timer A load 10, the two
prescaler bits. Word 1: timer B load 8, the address latch 8, the busy counter 5 and flag, the
loads and enables, the two flags, the pending timer writes, the CH3 mode 2. Word 2: the timer
B prescaler 4, `cit` 4, `tick` 4, the SSG divider 3, the sample strobe, the power-up marker,
the pending `$27` write (3), the flag clears, the registered bus (`rst`, `cs_n`, `wr_n`,
`addr`, `cen_i`), the port directions. Word 3: the registered data, `dout`, the two port
outputs. The 2608 adds word 4: `sch`, `irq_en` 5, `fmask` 5 (registers `$29` and `$110`).
The combinational signals of the top (SSG limits, phase, enables, pending writes) derive
from the saved registers.

## 5. ADPCM-B (2610, 2608)

Words `$230..$23B`, immediate write, read registered in `rm_adpcmb` plus two in the top:

| Word | Fields |
|---|---|
| `$230` | `start_u` [15:0], `end_u` [31:16] |
| `$231` | `dn` [15:0], `lvl` [23:16], `start_b` [24], `repeat_b` [25], `reset_b` [26], `pan_l` [27], `pan_r` [28], `flag_mask` [29], `start_dly` [30], `flag` [31] |
| `$232` | `addr` [23:0], `hi` [24], `playing` [25], `first` [26], `stop_pend` [27], `end_pend` [28], `ended` [29], `rep_hold` [30], `adv` [31] |
| `$233` | `acc` [15:0], `step` [30:16], `run` [31] |
| `$234` | `x` [15:0], `q1_x` [31:16] |
| `$235` | `q2_x` [15:0], `r_prev` [31:16] |
| `$236` | `r_tgt` [15:0], `r_val` [31:16] |
| `$237` | `slope_pre` [15:0], `slope` [31:16] |
| `$238` | `y` [15:0], `d1` [31:16] |
| `$239` | `d2_l` [15:0], `d2_r` [31:16] |
| `$23A` | `cur_l` [15:0], `cur_r` [31:16] |
| `$23B` | `per_cnt` [3:0], `per_last` [7:4], `rb_q` [8], `dead` [9], `acc_pend` [10], `first_acc` [11], `ld_pend` [12], `slope_pre_neg` [13], `slope_neg` [14], `pan_l_s` [15], `pan_r_s` [16] |
| `$23C` (2608) | `lim_u` [15:0], `ram_x8` [16], `rom_b` [17] (limit address and memory type, registers `$10C/$10D` and `$101`) |

The pulses (`start_w`, `stop_w`, `start_dly_clr`, `t_ld`, `acc_on`, `end_clr`, `r_load`) and
the divider (ready within 18 clocks of tick 1: with the chip stopped it finishes by itself)
are not saved.

## 6. ADPCM-A (2610, 2608)

Words `$240..$26A`; two-stage read in `rm_adpcma` (8 × 8 words) plus one in the top:

| Word | Fields |
|---|---|
| `$240 + 4v` | `start_u[v]` [15:0], `end_u[v]` [31:16] (v = 0..5) |
| `$241 + 4v` | `addr[v]` [23:0], `acl[v]` [28:24], `pan_l[v]` [29], `pan_r[v]` [30], `active[v]` [31] |
| `$242 + 4v` | `acc[v]` [11:0], `idx[v]` [17:12], `age[v]` [23:18], `nib[v]` [27:24], `nib_v` [28], `last` [29], `hi` [30], `sp` [31] |
| `$243 + 4v` | `accp[v][0]` [13:0], `val[v][0]` [14], `accp[v][1]` [29:16], `val[v][1]` [30] |
| `$258` | `atl` [5:0], `flag_mask` [11:6], `kon_req` [17:12], `dump_req` [23:18], `kill_q` [29:24] |
| `$259` | `early_q` [5:0], `flags` [11:6], `st` [17:12], `rst_cnt` [21:18], `rst_d` [22], `acc_on` [23], `acc_frc` [24], `acc_req` [25], `acc_req_v` [28:26], `ip` [30:29] |
| `$25A` | `acc_addr` [23:0] |
| `$25B..$25E` | `grp_l`, `grp_r`, `tot_l`, `tot_r` (17 bits, [16:0]) |
| `$25F..$262` | `prev_l`, `prev_r`, `tgt_l`, `tgt_r` |
| `$263..$266` | `stp_l`, `stp_r`, `y_l`, `y_r` |
| `$267..$26A` | `d1_l`, `d1_r`, `cur_l`, `cur_r` |

The registers that run at every clock from the saved fields (`rst_q`, the step of the
interpolator, the three stages of the decoder) are not saved: with the chip stopped they
rebuild themselves within 3 clocks.

## 7. The gates

Every model has a save-state gate in the private verification tree, all with the same shape:
a scene with everything on, writes without waiting for busy, the chip stopped mid-stream,
all the words read (12 clocks each), a **fresh instance** of the model powered up, held in
reset, left stopped and written with the words (12 clocks each), a control read-back, then
the two instances restart with the same inputs and are compared **on every clock** on all
outputs, with register writes in the tail (key-off, new note, SSG amplitude and shape, timer
flags, algorithm and TL in flight). Every different clock and every different read-back word
counts in the gap of the probe. The negative control (`--ssskip <address>`) leaves one word
out of the restore and must make the gate fail: a gate that passes anyway proves nothing.

| Model | Gate | Words | Result |
|---|---|---|---|
| YM2203 | `probe_ss` | 154 | read-back identical, tail of 225,089 clocks identical; 21 of 24 words tried in the negative control give a different tail (the other three are registers that recompute themselves) |
| YM2612 | `ss12` | 308 | tail of 774,240 clocks identical; negative on word A, G5, G1 and top |
| YM2610 | `ss10` | 377 | tail of 100 samples in lockstep with new events on FM, SSG, ADPCM-A and ADPCM-B; negative `ss10n`/`ss10na` (`$232`, `$249` skipped) |
| YM2608 | `ss08` | 379 | negative `ss08n` (`$224` skipped), `ss08na` (`$23C` skipped) |

The public bench (`sim/`) repeats the same test on its own, without any external core: a
save mid-stream, a restore into a fresh instance, a tail compared on every clock, and a
negative control per model.

## 8. Cost

Measured on the 2203 (Quartus 17.0, same projects): chip 1204.7 -> 2051.9 ALM, FM section
953.2 -> 1531.3, SSG alone 194.7 -> 194.7; chip with `HAS_SS = 0` (same RTL, save state
pruned): 1200.2. The cost is a selector for every loadable register bit plus the read
selectors. The read of `ss_rdata` is registered per region and then by chosen region: no
single 32-bit many-way network (the FM mux is in two stages, the top's has 4 ways, the SSG's
15). The numbers of the current RTL, with and without save state, are in `STATUS.md`.
