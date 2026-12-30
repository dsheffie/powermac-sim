# powermac-sim

The Power Macintosh platform for [somerset](https://github.com/dsheffie/somerset)'s
PowerPC ISS: the 8600's board (Bandit/Grand Central, Cuda/ADB, ESCC, 53C94 and
MESH SCSI, SWIM3, MACE, AWACS sound, the Control video and its RAMDAC, the
timebase and decrementer) and an optional 3dfx SST-1 card.  `ppc_iss --mac`
boots an Old World ROM on it; the Kansas SoC's testbench and ARM host program
link the same models behind the RTL.

**License: GPL-3.0-or-later**, because most of the board is derived from
DingusPPC.  See `THIRD_PARTY.md` for which files are derived and which are
BSD-3-Clause.  somerset (the core RTL, its ISS and checker) is separate and
BSD-3-Clause.

## Build

```sh
git clone https://github.com/dsheffie/somerset      # sibling checkout (SOM=)
git clone --recursive https://github.com/dsheffie/powermac-sim
make -C powermac-sim                               # -> powermac-sim/ppc_iss
```

The Makefile builds somerset's ISS sources from `$(SOM)` (default
`../somerset`) with somerset's `iss_flags.mk`, and its softfloat submodule.
It needs clang++-16, Boost program_options/serialization and capstone.

## Run

```sh
./ppc_iss --mac pm8600.rom --hd disk.img          # Mac OS 7.5.3 - 8.x
./ppc_iss --mac pm8600.rom --cdr cd.iso            # boot a CD
./ppc_iss --help                                   # the --mac options
```

Apple's ROMs and system software are not included.  `--hd` writes the image
in place: use a copy.

## Acknowledgments

- **DingusPPC** (The DingusPPC Development Team,
  <https://github.com/dingusdev/dingusppc>): most of this board is a port of
  their models. Their reverse engineering of the Power Macintosh hardware is
  what makes it boot.
- **MAME** (<https://github.com/mamedev/mame>): `mac_53c94` follows
  Olivier Galibert's `ncr53c90.cpp`. R. Belmont's Apple device models were
  a cross-reference.
- **QEMU** (<https://www.qemu.org>): Fabrice Bellard, Jocelyn Mayer and
  Laurent Vivier's `mac_dbdma.c` (MIT) is one of the models in `difftest`
  and was a source for the clean-room `mac_dbdma.cc`.
- **NetBSD** (<https://www.netbsd.org>): its `ncr53c9x` driver showed how a
  real OS drives the 53C94 (DMA select order, SDTR replies), which several
  `mac_53c94` and `mac_scsi` fixes follow.  David Huang's `am79c950`
  driver gave the register facts for the clean-room `mac_mace`.
- **Linux**: the DBDMA status-bit names come from its `asm/dbdma.h` header,
  by way of Kansas's RTL.
- **DOSBox-X** (<https://dosbox-x.com>): its Voodoo core, which descends from
  MAME's, was the reference that `sst1ref` (and so `mac_sst1`) was fitted to
  where 3dfx's documents are silent. It was run as a black box; none of its
  code is used.
- **bitsavers.org** (Al Kossow): the 3dfx SST-1 documents behind `mac_sst1`
  and `sst1ref`, and AMD's Am79C940 MACE data sheet behind `mac_mace`, among
  many other scanned manuals.

`THIRD_PARTY.md` lists exactly which files derive from what.
