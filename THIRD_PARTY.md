# Licenses and third-party code

powermac-sim as a whole is distributed under the **GNU General Public License,
version 3 or later** (`LICENSE`), because much of it is derived from DingusPPC.
Any binary built from it (`ppc_iss` here, and Kansas's `kansas_core` and
`kansas_arm`, which link these models) is a GPL-3.0-or-later combined work.
somerset itself (the core RTL, its ISS and checker) does not contain this code
and stays BSD-3-Clause.

Every source file begins with an `SPDX-License-Identifier` line.

## Derived from DingusPPC (GPL-3.0-or-later)

DingusPPC, The Experimental PowerPC Macintosh emulator,
Copyright (C) 2018-26 The DingusPPC Development Team,
<https://github.com/dingusdev/dingusppc>, GPL-3.0-or-later.

These files are ports of DingusPPC's code (restyled and extended, not
rewritten), by a license-provenance scan on 2026-12-27:

| file | DingusPPC original |
|---|---|
| `mac_scsi.cc`, `mac_scsi.hh` | `devices/common/scsi/*` (SCSI bus, hard disk and CD-ROM commands, Sc53C94, MESH) |
| `mac_board.cc`, `mac_board.hh` | in part: `core/timermanager`, `devices/common/pci/*` (PCI host, `pci_conv_*`), `devices/memctrl/hammerhead.cpp`, `devices/ioctrl/grandcentral.cpp` (interrupts), `devices/sound/awacs.cpp`, `devices/video/sixty6.cpp`, and the decrementer's behaviour |
| `mac_cuda.cc` | `devices/common/viacuda.cpp`, `devices/common/adb/*` |
| `mac_control.cc` | `devices/video/control.cpp`, `devices/video/appleramdac.cpp` |
| `mac_escc.cc`, `mac_escc.hh` | `devices/serial/escc.cpp` |
| `mac_swim3.cc`, `mac_swim3.hh` | `devices/floppy/swim3.cpp`, `devices/floppy/superdrive.cpp` |

## BSD-3-Clause

- `mac_53c94.cc`, `mac_53c94.hh`: Copyright (c) 2026 David Sheffield.  Its
  structure and command/status names follow MAME's
  `src/devices/machine/ncr53c90.cpp`, license BSD-3-Clause,
  copyright-holders: Olivier Galibert.  It contains no code from DingusPPC's
  Sc53C94, but it is not a clean-room rewrite: it plugs into the
  DingusPPC-derived SCSI bus and target classes in `mac_scsi.hh`
  (`scsi_chip_t`, `scsi_bus_t`, `scsi_phys_dev_t`), and it is checked against
  `sc53c94_t`, the DingusPPC-derived model in `mac_scsi.cc`.
- `mac_dbdma.cc` and the `mac_dbdma_t` class in `mac_board.hh`: Copyright (c)
  2026 David Sheffield.  A clean-room rewrite (2026-12-29) of the earlier
  DingusPPC-derived DBDMA channel, by a fresh agent that never saw the old
  code. It was written from Kansas's clean-room `dbdma_engine.sv` and its
  `PROVENANCE.md`, QEMU's `hw/misc/macio/mac_dbdma.c` (MIT; Fabrice Bellard,
  Jocelyn Mayer, Laurent Vivier; the notice is in the file), and black-box runs of
  the old model.  It matches the old model byte for byte on the recorded DMA
  traces of Mac OS 8, NetBSD and Rhapsody DR2 boots.  The provenance, behaviour
  by behaviour, is in `docs/dbdma-cleanroom-provenance.md`.  The old version
  remains in git history.
- `mac_mace.cc`, `mac_mace.hh`: Copyright (c) 2026 David Sheffield.  A
  clean-room rewrite (2026-12-29) of the earlier model ported from DingusPPC's
  `devices/ethernet/mace.cpp`, by a fresh agent that never saw the old code.
  It was written from AMD's Am79C940 data sheet (publication 16235 Rev. C,
  from bitsavers), register facts in NetBSD's
  `sys/arch/macppc/dev/am79c950reg.h` and `am79c950.c` (BSD; David Huang; no
  code text copied), and black-box runs of the old model (the probe traces
  are in `difftest/probes/mace/`).  It matches the old model exactly on the
  recorded Mac OS 8, DR2, Open Firmware and NetBSD traces.  The provenance is
  in `docs/mace-cleanroom-provenance.md`; the old version remains in git
  history.
- `mac_sst1.cc`, `mac_sst1.hh`, `mac_platform.cc`, `dbdma_rtl.hh`,
  `gc_rtl.hh`, `scsi_rtl.hh`, `dbdma_trace.hh`, `gcdev_trace.hh`, `mac/*.py` and the
  Makefiles: Copyright (c) 2026 David Sheffield, BSD-3-Clause (the text is in `LICENSES/BSD-3-Clause.txt`).
- `sst1ref` (git submodule, <https://github.com/dsheffie/sst1ref>):
  Copyright (c) 2023-2026 David Sheffield, BSD-3-Clause.

## difftest (DBDMA model comparison)

`difftest/` replays recorded DBDMA traces (`ppc_iss --dbdma-trace`) against
several independent models of the channel and reports where they disagree.

- `difftest/qemu/mac_dbdma.c` and `difftest/qemu/hw/ppc/mac_dbdma.h`: from QEMU
  commit 6c163811500834f8fa810e240d105468d464cd07
  (`hw/misc/macio/mac_dbdma.c` lines 1-797, unmodified;
  `include/hw/ppc/mac_dbdma.h`, with its system includes replaced by a stub).
  MIT license, Copyright (c) 2005-2007 Fabrice Bellard, (c) 2007 Jocelyn
  Mayer, (c) 2009 Laurent Vivier; the notice is in the file.
- `difftest/mame/dbdma.cpp` and `difftest/mame/dbdma.h`: unmodified from MAME
  commit 6512b9adc62a2458c412342268f500f8489edb95 (`src/mame/apple/`),
  BSD-3-Clause, copyright-holders: R. Belmont; the license is in
  `difftest/mame/LICENSE.BSD-3-Clause`.
- `difftest/qemu_glue.*`, `difftest/mame_glue.*`, `difftest/mame/emu.h`,
  `difftest/qemu/qemu/osdep.h` (stand-ins for each emulator's framework),
  the one-line include stubs beside them, and `summarize.py`: Copyright (c)
  2026 David Sheffield, BSD-3-Clause.
- `replay.cc`, `explore.cc`, `models.hh`, `rtl_model.hh`, `mame_model.hh`:
  Copyright (c) 2026 David Sheffield, GPL-3.0-or-later, because they link
  this repository's GPL board models. They contain no DingusPPC code.

## Kansas RTL

Kansas's RTL must not be derived from the GPL files above.  It may use them
as black-box test oracles (its testbenches compare against them), but new
device RTL is written from Apple's documents, datasheets, and MIT or BSD
sources only.
