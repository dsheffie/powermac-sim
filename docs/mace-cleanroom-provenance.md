# PROVENANCE: clean-room MACE model (powermac-sim `mac_mace.hh`, `mac_mace.cc`)

Written by an agent that never saw the GPL model it replaces, DingusPPC, or
any GPL Ethernet driver.  The files are BSD-3-Clause.

Paths below are the agent's workspace (`/home/dsheffie/fpga/mace_cleanroom`):
its `probes/` are `difftest/probes/mace/` in this repo, and the `ref/` oracle
binaries were built from commit ebef48e, which still had the old model.

## Sources

| Tag | Source | Licence | Used for |
|---|---|---|---|
| DATASHEET | AMD Am79C940 MACE data sheet, publication 16235 Rev. C (June 1994), 122 pp., from bitsavers (`ref_docs/dl1/1994_AM79C940.pdf`). Page numbers below are the printed page numbers in the register-description section. | public data sheet | register meanings, bit names, reset values, self-clearing and read-to-clear rules |
| NETBSD | `/mnt/ssd/netbsd/src/sys/arch/macppc/dev/am79c950reg.h` (read in full); `am79c950.c` (grep of its register accesses only) | BSD (David Huang 1997; NetBSD) | register numbers and bit names (facts only, no code text copied), the init order a driver uses |
| TEST | black-box runs of `ref/gcdev_replay.ref` on the probe traces in `probes/` | n/a | reset values, read-back, read-to-clear, SWRST, IAC pointer, transmit status |
| INTERFACE | `INTERFACE.md` | n/a | public interface; the idle-network receive and the at-once transmit |

## Behaviour table

| Behaviour | Source |
|---|---|
| Register numbers 0..31 | NETBSD am79c950reg.h; DATASHEET p.74 table |
| Reset: RCVFC = 01 (ASTRPRCV set) | DATASHEET p.59-60; TEST reset_reads |
| Reset: every other register reads 0 | TEST reset_reads (departs for BIUCC/FIFOCC, see below) |
| CHIPID low/high = 41 / 09 | TEST reset_reads; dr2/of traces (departs, see below) |
| RCVFC, IMR, BIUCC, FIFOCC, MACCC, IAC read back what was written, all 8 bits | TEST rw, misc1 |
| BIUCC SWRST reads back 0 (self-clearing) | DATASHEET p.64; TEST swrst; dr2 trace |
| PLSCC, PHYCC, XMTFC accept writes, read 0 | TEST rw, misc1 |
| XMTFIFO, XMTFS, XMTRC, RCVFS, FIFOFC, IR, PR, CHIPID, MPC, reserved: writes ignored | TEST rw, tx2 |
| RCVFIFO, XMTRC, RCVFS, FIFOFC, PR, MPC, RNTPC, RCVCC, LADRF, PADR, reserved, test regs read 0 | TEST reset_reads, rw, addr1, tx1 |
| IAC write with PHYADDR and LOGADDR both set keeps only LOGADDR | DATASHEET p.68; TEST addr2 (06 -> 02, ff -> fb) |
| PHYADDR clears after 6 PADR writes, LOGADDR after 8 LADRF writes | DATASHEET p.68; TEST addr1, addr2 |
| Every IAC write restarts the address-RAM byte count | TEST addr3 |
| A PADR write does not count toward LOGADDR, nor LADRF toward PHYADDR | TEST addr2 |
| Transmit (`xfer_to`): returns len, XMTFS = 80 (XMTSV), IR \|= 01 (XMTINT), calls `tx_drq` once per transfer | INTERFACE 2; DATASHEET p.58, p.62-63; TEST tx1, tx2 |
| Transmit completes whether or not MACCC ENXMT is set | TEST tx1 (MACCC = 0) |
| IR is cleared by reading it; IMR does not hide bits from the register | DATASHEET p.61-63; TEST tx1, tx2 |
| Receive (`xfer_from`): returns 0, no other effect | INTERFACE 1; TEST tx1 |
| Fuzz: 4000 random register reads/writes/transfers agree with the oracle | TEST fuzz |

## Where the oracle departs from the data sheet (oracle followed in every case)

None of these touches the two INTERFACE behaviours, so the oracle was followed throughout.

1. **BIUCC and FIFOCC reset values.** DATASHEET p.64-65: XMTSP = 10 and RCVFW = 10, so both reset to 20.  Oracle: 00.
2. **CHIPID.** DATASHEET p.68: X940h.  Oracle (and the recorded OS traces): 0941h.
3. **SWRST resets nothing.** DATASHEET p.64: SWRST returns every register to its default.  Oracle: only the SWRST bit clears; RCVFC, IMR, FIFOCC, MACCC, XMTFS, IR, IAC and the IAC byte count all survive (TEST swrst, tx2).
4. **XMTFS is not cleared on read.** DATASHEET p.58: cleared by a read with XMTSV set.  Oracle: stays 80 (TEST tx1).
5. **PR stays 0.** DATASHEET p.63: PR carries copies of XMTSV, TDTREQ, RDTREQ.  Oracle: 0, even after a transmit (TEST tx1).
6. **ADDRCHG never self-clears.** DATASHEET p.69: the chip clears it once address RAM may be changed (at once with no frame in progress).  Oracle: reads back set (TEST addr1).  A driver polling for it to clear (NETBSD am79c950.c does) would spin; none of the four recorded OS boots sets it.
7. **Reserved bits read back as written** in RCVFC, IMR, BIUCC, FIFOCC, MACCC, IAC.  DATASHEET: reserved bits read as 0.
8. **PADR / LADRF reads return 0 and do not advance the pointer.** DATASHEET p.68: reads return the address RAM and advance the pointer like writes.  The contents are therefore not stored at all (nothing can observe them).
9. **PLSCC, PHYCC and XMTFC are not stored** (read 0).  DATASHEET: read/write registers; XMTFC resets with APADXMT = 1 (p.57), PHYCC LNKFL reflects the link.
10. **IR write ignored**: agrees with DATASHEET; listed only because the oracle logs it.

## Not settled

- Whether PADR/LADRF writes made while the matching IAC bit is clear advance the byte count: no probe can observe it, because any IAC write restarts the count.  The model ignores them.
- Diagnostics text on stderr differs from the old model's (it prints a line for unmodelled register accesses and for PLSCC values other than 07).  Nothing in the four OS boots triggers either model's messages.  This model prints its own line for unmodelled reads and writes; it does not warn about PLSCC values.
- The meaning of 0941h (which MACE revision) is not documented in the sources read.

## Files and URLs read

- `/home/dsheffie/fpga/mace_cleanroom/INTERFACE.md`
- `powermac-sim/gcdev_trace.hh`, `powermac-sim/difftest/gcdev_replay.cc`, `powermac-sim/Makefile` (grep of its source list), `powermac-sim/difftest/Makefile` (built only)
- `powermac-sim/mac_scsi.hh`: lines 1-12 (licence header and includes) and the `mac_dma_dev_t` declaration (lines 57-70)
- `powermac-sim/mac_dbdma.cc`: lines 1-70 (header notice; the lines past 40 were its includes and DBDMA constants, which do not concern MACE)
- `powermac-sim/mac_board.cc`: `grep -n mace` output only
- a directory listing (`ls`) of `/home/dsheffie/code/powermac-sim/sst1ref` (file names only, while diagnosing the missing submodule)
- `powermac-sim/.gitmodules` (to fetch the sst1ref submodule, which the build needs; `git submodule update --init sst1ref` from github.com/dsheffie/sst1ref)
- `/mnt/ssd/netbsd/src/sys/arch/macppc/dev/am79c950reg.h` (full); `am79c950.c` (grep of register-access lines)
- `/mnt/ssd/gcdev_rec/{mac,dr2,of,nb}.gct.zst`: the MACE records (R/W/D/Q) of each
- Web search "Am79C940 MACE datasheet pdf" (result titles only)
- https://bitsavers.mirrorservice.org/components/amd/_dataSheets/1994_AM79C940.pdf (downloaded to `ref_docs/dl1/`, converted with pdftotext; register sections pp.57-74 read)
- Black-box only: `ref/gcdev_replay.ref`, `ref/ppc_iss.ref` (run, never inspected)
