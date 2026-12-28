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
| `mac_dbdma.cc` | `devices/common/dbdma.cpp` (DMAChannel) |
| `mac_board.cc`, `mac_board.hh` | in part: `core/timermanager`, `devices/common/pci/*` (PCI host, `pci_conv_*`), `devices/memctrl/hammerhead.cpp`, `devices/ioctrl/grandcentral.cpp` (interrupts), `devices/sound/awacs.cpp`, `devices/video/sixty6.cpp`, and the decrementer's behaviour |
| `mac_cuda.cc` | `devices/common/viacuda.cpp`, `devices/common/adb/*` |
| `mac_control.cc` | `devices/video/control.cpp`, `devices/video/appleramdac.cpp` |
| `mac_escc.cc`, `mac_escc.hh` | `devices/serial/escc.cpp` |
| `mac_swim3.cc`, `mac_swim3.hh` | `devices/floppy/swim3.cpp`, `devices/floppy/superdrive.cpp` |
| `mac_mace.cc`, `mac_mace.hh` | `devices/ethernet/mace.cpp` |

## BSD-3-Clause

- `mac_53c94.cc`, `mac_53c94.hh`: Copyright (c) 2026 David Sheffield.  Its
  structure and command/status names follow MAME's
  `src/devices/machine/ncr53c90.cpp`, license BSD-3-Clause,
  copyright-holders: Olivier Galibert.  It shares no code with DingusPPC.
- `mac_sst1.cc`, `mac_sst1.hh`, `mac_platform.cc`, `dbdma_rtl.hh`,
  `gc_rtl.hh`, `scsi_rtl.hh`, `mac/*.py`: Copyright (c) 2026 David Sheffield,
  BSD-3-Clause (the text is in somerset's `LICENSE`).
- `sst1ref` (git submodule, <https://github.com/dsheffie/sst1ref>):
  Copyright (c) 2023-2026 David Sheffield, BSD-3-Clause.

## Kansas RTL

Kansas's RTL must not be derived from the GPL files above.  It may use them
as black-box test oracles (its testbenches compare against them), but new
device RTL is written from Apple's documents, datasheets, and MIT or BSD
sources only.
