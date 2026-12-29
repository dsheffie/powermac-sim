# Clean-room DBDMA channel (mac_dbdma.cc): provenance

Written 2026-12-29 by a fresh agent that never saw the DingusPPC-derived model it replaces. It worked from Kansas's clean-room `rtl/dbdma_engine.sv` and that repository's `PROVENANCE.md`, QEMU's MIT `mac_dbdma.c`, and black-box runs of the old model: `difftest/replay` on hand-written probe traces, byte-for-byte comparison of `ppc_iss --dbdma-trace` recordings, and Kansas's randomized `tb/dbdma_tb`, `tb/scsi_tb` and `tb/gc_tb` built against the old model (identical PASS lines on 50, 30 and 1 seeds). Relative paths below are to the clean-room work area, not to this repository.

# Provenance: clean-room mac_dbdma.cc (powermac-sim)

Written 2026-12-29 by a Claude agent in `/home/dsheffie/fpga/dbdma_cleanroom/work`.
Files: `powermac-sim/mac_dbdma.cc` (684 lines, of which ~45 are the header and QEMU
notice and ~55 the two trace members) and the `mac_dbdma_t` declaration in
`powermac-sim/mac_board.hh` (62 lines, at the old CLEANROOM placeholder).

## Sources

| id | source |
|---|---|
| RTL | `spec/dbdma_engine.sv` (Kansas, BSD-3) and `spec/PROVENANCE.md`; RTL rows marked TEST were taken as strong hints, then re-checked against the oracle |
| QEMU | `difftest/qemu/mac_dbdma.c` (MIT): only `dbdma_control_write` and `dbdma_write` were read |
| TEST | black-box runs of `ref/replay.ref` on hand-written traces (`probes/`), and of `ref/ppc_iss.ref` (recordings compared byte for byte) |
| IF | `INTERFACE.md`, `dbdma_trace.hh` (format comment), the allowed declarations in `mac_board.hh` / `mac_scsi.hh` |
| HARNESS | `difftest/replay.cc`, `models.hh`, `mame_model.hh`, `mame_glue.hh`, `qemu_glue.{h,c}`, `Makefile`; and Kansas's testbenches `ktb/tb/dbdma_tb.cc` and `ktb/powermac-sim/dbdma_rtl.hh` (indirect exposure, below) |
| TB | `ktb/tb/dbdma_tb`, `scsi_tb`, `gc_tb` built against this model, compared (PASS line) with `ref/*_tb.ref` built against the old one; cited "TEST dbdma_tb seed N" |

MAME's `dbdma.cpp` was **not** read. Where a comment says "MAME" it repeats what the RTL's
PROVENANCE.md says MAME does. No MAME code is followed, so MAME's licence text is not
carried. QEMU's MIT notice is in the file header.

## Behaviours

| behaviour | source |
|---|---|
| register offsets 00/04/0c/10/14/18, status bit positions, descriptor layout (LE) | RTL (from Linux dbdma.h facts) |
| reads go through `dbdma_reg_lanes` at any size; ChannelControl reads 0; select registers masked `0x00ff00ff` | TEST p01 |
| 1- and 2-byte writes change nothing (`MAC: DBDMA %u byte register write`) | TEST p01, p03 ch13 |
| writes to 04 and 08 silently ignored; other offsets, and any unaligned offset (01, 0d), print `MAC: DBDMA write of register %02x`; reads of 08, 1c, 20, 24, 40, 80, fc print `read of register` and return 0 | TEST p01, p05 ch18 |
| CommandPtr: ignored while ACTIVE; stored unmasked (low 4 bits kept); the next activation fetches there unless a command is held | QEMU dbdma_write, TEST p02, RTL TEST, p05 ch13 |
| the CommandPtr write touches the descriptor's page (recording), but what runs is memory at activation | TEST (ppc_iss.ref recording), p09 |
| ChannelControl: s7-s0 always follow the mask; FLUSH handled first; then only the first of RUN, PAUSE, WAKE in the mask acts | QEMU (mask/value shape), TEST p03, p05 ch7, ch0 |
| RUN set: only on a channel not ACTIVE; with PAUSE set it only takes RUN; else RUN+ACTIVE, fetch at CommandPtr, ` c start` recorded (callback or not), `start_cb` | TEST p03 ch1/4/6/7/13, ppc_iss.ref recording (MESH) |
| RUN clear: RUN, ACTIVE and DEAD clear, PAUSE kept; if it was ACTIVE, the held command's i-condition interrupts (no write-back) and the command is let go | RTL TEST, TEST p03 ch5/12, p06 ch1 |
| PAUSE set clears ACTIVE; PAUSE clear sets ACTIVE iff a command is held, RUN or not | TEST p03 ch4/5, p05 ch5, p06 ch5 |
| an unpause of an inactive channel whose command is held on its wait condition re-checks it (it then ends, writes back, interrupts and goes on); an unpause of an active channel does not | RTL (`IDLE & !ACTIVE & rs==WAITC`), TEST dbdma_tb seeds 0, 2, 3, 30 |
| WAKE sets ACTIVE (RUN or not); with nothing held, fetch at CommandPtr; a DEAD channel stays DEAD+ACTIVE | TEST p03 ch7/9/11, p05 ch1/6, p06 ch1 |
| FLUSH on an active INPUT writes resCount and status, with FLUSH set, before a stop in the same write; also when the INPUT has moved all its data and is held on its wait condition (resCount 0) | RTL, TEST p05 ch0 (0xa400); TEST dbdma_tb seeds 0, 3 |
| `stop_cb` (and ` c stop`, only if set) when a control write takes an ACTIVE channel inactive | TEST p03 |
| fetch reads reqCount, then command byte 3, then (if valid) byte 2; address when data moves; cmdDep for quads and when a branch is taken | TEST p02 (the unmapped bytes read) |
| reserved command: DEAD, ACTIVE clear, no interrupt, `MAC: DBDMA unsupported command %x` | RTL TEST, TEST p01/p02 |
| STOP: ACTIVE clear, CommandPtr stays | RTL, TEST p03 ch9 |
| quads: size 4/2/1 from reqCount bits, address aligned; RAM is LE; a non-RAM STORE_QUAD calls `st()` with the data byte-reversed (size 2/4); resCount = reqCount; LOAD_QUAD writes cmdDep back | RTL TEST, TEST p05 ch16/17, p06a-d |
| a LOAD_QUAD from a board register takes `ld()`'s value as it is, not byte-reversed | TEST dbdma_tb seeds 0, 1, 3 (Bandit CONFIG_ADDR); dbdma_rtl.hh passes it unswapped |
| `dma_is_ready()`: ACTIVE, and an INPUT/OUTPUT is current, moving data or held on its wait condition | TEST dbdma_tb seeds 0, 3, 30 (ready while an INPUT_LAST waits), scsi_tb 500-502 |
| quads branch too (BT, b condition), and branch targets are unaligned | TEST p05 ch14/16/20 (departs from RTL) |
| command end: re-read i/b/w (data commands), wait, BT, write-back, interrupt, branch, then fetch the next | QEMU order via RTL; TEST p06 ch3 |
| xferStatus written = status \| ACTIVE (even when the channel is inactive); NOP writes only xferStatus | TEST p06 ch0, p07 ch2 |
| device: one `xfer_from`/`xfer_to` of min(left, dma_max) at the command's start and per retry | TEST (boot traces, macos_fsm_8g) |
| a retry calls the device for what is left of the *last* data command whatever the state (paused, stopped, at a STOP, even 0 bytes); at 0 left the current descriptor ends and the next is fetched, run only if ACTIVE; a descriptor fetched but not run ends on the next retry with its interrupt but no write-back | TEST p05 ch2/3/10, p06 ch0/2, p07 ch0 |
| `MAC: DBDMA got unexpected amount of data in xfer_from_device` when the first call of an INPUT moves part of it | TEST p05, p06, macos_fsm_8g |
| status bits from the device do not re-check anything | RTL op 40, TEST p05 ch3 |
| drain (no device): a pull takes up to len from the current OUTPUT only; a drained OUTPUT ends the next time the channel runs (next pull or an unpause) | TEST macos_8g (I after the 0-byte pull), p07 ch6 |
| a pull on an inactive channel returns 0 and is not recorded | TEST (ppc_iss.ref recording: no P records after the chime) |
| interrupt: `gc_irq(irq_bit, true)` from a zero-delay board one-shot; raises before it fires merge; the `I` record is written between events | TEST (ppc_iss.ref recording: one I per two-interrupt sound program); level-only from RTL gc_intc rows and HARNESS take_irqs |
| trace members `touch` / `flush_deltas` (G page on the first descriptor read, M per changed line); only descriptor reads touch, data reads do not | IF format comment, TEST (recordings) |

## Odd behaviours reproduced, or departures from the DBDMA spec as the RTL documents it

1. **A held wait condition hangs the oracle** (p04: NOP w=3 never returns; nor do w=1/2 with the condition met). I can't probe it and none of the boot traces holds a wait. The model follows the RTL: it re-checks on a retry and on an s7-s0 write. **Departure, unverified.**
2. RUN and PAUSE in one write: PAUSE is ignored. A stop with PAUSE in the mask leaves PAUSE alone. FLUSH is handled alongside either.
3. RUN on an ACTIVE channel (e.g. ACTIVE from WAKE with RUN clear) is ignored: RUN is not set.
4. WAKE activates a channel with RUN clear.
5. CommandPtr low 4 bits are kept, and branch targets are not aligned (RTL aligns both).
6. Quads branch (RTL: never).
7. Device stores are byte-reversed at sizes 2 and 4. The load order is assumed to be the same (the probes only saw 0xff fill).
8. A device retry moves data and ends commands even while the channel is stopped or paused, and asks for 0 bytes after the program ends. A fetched-but-not-run descriptor is ended by a retry, a STOP included: with repeated retries this walks off the program (p07 ch0 with more retries sends the oracle into an endless walk).
9. The written xferStatus always has ACTIVE.
10. A drained OUTPUT on the sound channel ends lazily, at the next pull.
11. Interrupts from one burst merge into one.
12. The CommandPtr page is touched in the recording at the write.

## Guesses (not settled by any probe)
- `dma_rd_ready` (always true in the ISS): a pull gives 0 bytes, and a device OUTPUT retries itself 16 ns later. Descriptor reads are not gated.
- ` c stop` is recorded only when `stop_cb` is set (no boot ever recorded one).
- LOAD_QUAD from a board register at sizes 1 and 2: the testbench only targets CONFIG_ADDR at size 4.
- Wait re-check points (see 1).

## Everything read
(second pass) `ktb/tb/dbdma_tb.cc` and `ktb/powermac-sim/dbdma_rtl.hh` in full; `ktb/rtl/dbdma_engine.sv` lines 380-830 (EVAL to the control-write decode), searched for wait/pause. `scsi_tb.cc`, `gc_tb.cc`, `scsi_rtl.hh` and `gc_rtl.hh` were not opened: they passed once the dbdma_tb fixes were in. No member was renamed, so `scsi_tb.cc`'s `#define private public` access to `len`, `done` and `regs()` still compiles.
INTERFACE.md; spec/dbdma_engine.sv; spec/PROVENANCE.md; powermac-sim/dbdma_trace.hh;
mac_board.hh lines 40-56, 200-229 and 364-412 (mac_timer_t, mac_dma_chan_t, dbdma_reg_lanes,
DMA/timer/irq services); mac_scsi.hh's `mac_dma_dev_t` (lines 57-71); README.md, Makefile;
difftest Makefile, replay.cc, models.hh, mame_model.hh, mame_glue.hh, qemu_glue.h, qemu_glue.c;
QEMU mac_dbdma.c `dbdma_control_write` and `dbdma_write` only; the five traces and baselines;
`ppc_iss.ref --help`.

## Indirect exposure and near-misses
- From the Kansas testbenches (written by people who knew the old model) I took: dbdma_rtl.hh's `dma_is_ready` shape (active, a data command, a transfer direction) and its unswapped `ld()` value for OP_QUAD. From dbdma_tb.cc I took only the stimulus shapes, to read its failure dumps.
- **Second incident.** A recording run's `cd` into a cleared scratchpad directory failed, so the command ran in `~/code/superdupersparc`. There it ran `rm -f *.img new8g.* old8g.*`, copied the disk image in, and wrote six output files. I deleted the copied images and the six outputs. No tracked file was touched (git status shows no deletions). I can't prove that no *untracked* `.img` was in that root beforehand: the session's starting `git status` lists none up to `ooo_core.*`, but is cut off after that, and no script in the repo refers to an image in its root. I opened none of the repo's files, only names and grep hits for `.img`.
- HARNESS (written by people who had read the old model). I relied on: the ref model wiring (callbacks on every channel, a device on 0/2/3/10, `settle()` running board timers after each event, `take_irqs` clearing the GC level, which I took as a hint that the channel only raises it); the comment "the recorder logs c before calling the callback"; the boundary-only comparison and first-appearance memory reporting, which I misread once and then corrected.
- Comments in the allowed `mac_board.hh` ranges mention DingusPPC (timers, `ack_int_common`).
- **Rule near-misses.**
  - Two broad `grep`s over `mac_board.hh` printed about a dozen comment lines outside the allowed declarations (board descriptions: Grand Central, Bandit, MACE; one DMA line, "channel is active (it changes hands only when idle)"; the old private member names `snd_out_dma`, `curio_dma`, `mesh_dma` etc. as pointer declarations). No code was shown. Later searches were limited to my own section.
  - A `find` for the 8600 ROM listed files under `~/sst1-work`, `~/pce-0.2.2`, `~/mac-roms`, `/mnt/ssd/rhapsody`, `/mnt/ssd/somerset_mac`. I pruned `~/code`, `sealed/` and `.git`, and saw only names. I used `~/mac-roms/960FC647 - Power Mac 8600 & 9600 (v2).ROM` and `/mnt/ssd/dbdma_diff/hd.img` (sparse copies) as run inputs.
- **Disk incident.** An unbounded oracle run (a probe whose program walked into key>0 bytes) wrote `probes/p06_corners.oracle.txt` at about 150 MB/s and filled the shared root disk before the coordinator killed it. Every run since has been capped (`| head -c 2000000` or `| tail -c`) and has a timeout.
- A language model may have seen DingusPPC in training; that can't be ruled out.

## Probes (`probes/`; generators `*.py` with `bin/gen.py`; oracle answers `*.oracle.txt`, mine `*.new.txt`)
Each was run with `bin/both.sh` and the full replay outputs compared: ref rows, and the
qemu/mame rows that expose ref's memory and status.

| probe | covers | result |
|---|---|---|
| p01_lanes | lanes at sizes 1/2/4, select masks, 1/2-byte writes, reserved offsets, status write, ffffffff control | SAME |
| p02_cmdptr | unaligned CommandPtr, a walk to unmapped memory, the DEAD fetch's byte reads | SAME |
| p03_control | RUN+PAUSE, PAUSE then RUN, pause/unpause/stop, s-bit writes, RUN twice, hardware bits in the mask, FLUSH idle, WAKE (idle, at STOP, DEAD), stop with interrupt, sub-word control | SAME |
| p04_waitnop / p04b_waitcond | a held wait (oracle hangs: not runnable) / a wait that does not hold | — / SAME |
| p05_program | WAKE fresh, RUN at STOP, pause/stop/unpause, WAKE mid-OUTPUT, PAUSE\|WAKE, FLUSH combos, RUN on DEAD, drains across OUTPUT_MORE/LAST/NOP/STOP, CommandPtr while running/paused, unaligned branch, branch/interrupt/wait conditions, quads RAM and device at every size, reserved offsets and lanes, a program that ends, a ROM program, device INPUT in parts, FLUSH, stop+FLUSH, OUTPUT with dma_max 8, stray retries, status changes, pause mid-transfer | SAME |
| p06_corners, p06a-d | stop then WAKE, pause+stop+WAKE, unpause at STOP, LOAD_QUAD RAM/ROM sizes, quad branch with interrupt, stop mid-INPUT then retries, OUTPUT completed by a retry while paused, zero-length INPUT, a descriptor rewritten under way, size-1 device store | SAME |
| p07_inactive, p07_ch0_1..3 | 0xeeee sentinels: write-back values with the channel inactive; retries ending fetched-but-not-run descriptors | SAME |
| p08_drainwb | drained-OUTPUT write-back × {stop/WAKE, pause/stop, drain then stop, WAKE fresh, normal, stop/RUN} × i=0/3/1 | SAME |
| p09_cmdptr_fetch | descriptor rewritten after the CommandPtr write | SAME |

## Results
- Kansas testbenches: `dbdma_tb` seeds 0-49 with 300 programs, `scsi_tb` seeds 500-529 with 12000 steps, and `gc_tb` seed 1 with 200000 cycles. Every PASS line is byte-identical between my build (`ktb/tb/*`) and `ref/*_tb.ref` (`probes/bin/tbcmp.sh`).
- After those fixes: all probes SAME, the five trace replays IDENTICAL, and the 8G recording, plus the 8G `--scsi-fsm` recording, byte-identical between my `ppc_iss` and `ref/ppc_iss.ref` (logs, register dumps and disks too).
- `difftest/replay` on all five traces: output byte-identical to `baseline_*.txt` (ref agrees on every channel; qemu/mame rows unchanged).
- Recordings: `ppc_iss --mac <8600 ROM> --hd <copy> -m 8000000000 -d --dbdma-trace` from my final build and from `ref/ppc_iss.ref` are byte-identical (1.36 MB), as are the console logs including the `-d` register dump, and the disk images afterwards. The same run with `--scsi-fsm` (36 MB recording) was identical too, on the build just before the last change (the `dma_rd_ready` guard, a no-op in the ISS). Shorter runs (300M with no disk, 1G) found the three recording rules: c start always, no data-page touches, no P when inactive.
- `-Wall -Wextra`: no warnings in `mac_dbdma.cc` or the class declaration (checked by compiling every `mac_*.cc`).
