/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026 David Sheffield */
/* mac_mace.cc: the AMD Am79C940 MACE ("Media Access Controller for
 * Ethernet") as powermac-sim's Power Mac 8600 board uses it: Grand Central
 * subdevice 1, on the two Ethernet DBDMA channels.  There is no wire.
 *
 * A clean-room model (docs/mace-cleanroom-provenance.md).  Its sources: the AMD Am79C940
 * data sheet, publication 16235 Rev. C (cited "DATASHEET" with its printed
 * page); register numbers and bit names from NetBSD's
 * sys/arch/macppc/dev/am79c950reg.h and the register use in am79c950.c
 * (cited "NETBSD"; facts only, no code text copied); black-box runs of the
 * model it replaces, with the probe traces in difftest/probes/mace (cited "TEST
 * probe"); and two board decisions written down in ../INTERFACE.md (cited
 * "INTERFACE").  Where the old model departs from the data sheet this one
 * follows the old model, so the recorded OS traces replay exactly; each
 * such place is marked DEPARTS.
 *
 * Only what software can observe without a network is kept: registers that
 * read back what was written, the transmit status a sent frame leaves, and
 * the IAC pointer bits that clear themselves.  The address RAM's contents
 * are not kept, because nothing reads them back (TEST addr1: PADR and LADRF
 * reads return 0). */
#include <cstdio>
#include "mac_mace.hh"

/* register numbers (NETBSD am79c950reg.h; DATASHEET p.74 table) */
enum {
  R_RCVFIFO = 0, R_XMTFS = 3, R_XMTRC = 4, R_RCVFC = 5, R_RCVFS = 6,
  R_FIFOFC = 7, R_IR = 8, R_IMR = 9, R_PR = 10, R_BIUCC = 11, R_FIFOCC = 12,
  R_MACCC = 13, R_PLSCC = 14, R_PHYCC = 15, R_CHIPIDL = 16, R_CHIPIDH = 17, R_IAC = 18,
  R_LADRF = 20, R_PADR = 21, R_MPC = 24
};
static const uint8_t XMTSV = 0x80;     /* XMTFS: Transmit Status Valid */
static const uint8_t XMTINT = 0x01;    /* IR: Transmit Interrupt */
static const uint8_t SWRST = 0x01;     /* BIUCC: Software Reset */
static const uint8_t ASTRPRCV = 0x01;  /* RCVFC: Auto Strip Receive */
static const uint8_t PHYADDR = 0x04;   /* IAC: Physical Address Reset */
static const uint8_t LOGADDR = 0x02;   /* IAC: Logical Address Reset */

/* Reset state.  DATASHEET p.59: ASTRPRCV is set by reset (TEST reset_reads:
 * RCVFC reads 01).  Everything else reads 0 (TEST reset_reads).  DEPARTS:
 * the data sheet gives BIUCC XMTSP = 10 (p.64) and FIFOCC RCVFW = 10 (p.65),
 * i.e. both 0x20; the old model reads 0. */
mac_mace_t::mac_mace_t() : rcvfc(ASTRPRCV), imr(0), biucc(0), fifocc(0), maccc(0), iac(0),
			   xmtfs(0), ir(0), addr_n(0) {
}

uint8_t mac_mace_t::read(uint8_t reg) {
  switch(reg)
    {
    case R_XMTFS:
      /* DEPARTS: DATASHEET p.58 clears XMTFS when it is read with XMTSV
       * set; the old model keeps it (TEST tx1: two reads both 80) */
      return xmtfs;
    case R_IR: {
      /* DATASHEET p.61-63: every IR bit is cleared when read (TEST tx1).
       * The mask does not hide a bit from the register (TEST tx2) */
      const uint8_t v = ir;
      ir = 0;
      return v;
    }
    case R_RCVFC:
      /* DEPARTS: reserved bits read back as written (TEST rw); DATASHEET
       * p.59 reads them as 0.  Same for IMR, BIUCC, FIFOCC, MACCC */
      return rcvfc;
    case R_IMR:
      return imr;
    case R_BIUCC:
      return biucc;
    case R_FIFOCC:
      return fifocc;
    case R_MACCC:
      return maccc;
    case R_IAC:
      return iac;
    case R_CHIPIDL:
      /* DEPARTS: DATASHEET p.68 gives X940h; the old model answers 0941h
       * (TEST reset_reads, and the dr2/of traces) */
      return 0x41;
    case R_CHIPIDH:
      return 0x09;
    case R_RCVFIFO:
    case R_XMTRC:
    case R_RCVFS:
    case R_FIFOFC:
    case R_MPC:
      /* nothing is ever received, retried or missed: 0 (TEST reset_reads) */
      return 0;
    case R_PR:
      /* DEPARTS: DATASHEET p.63 copies XMTSV into PR; the old model reads
       * 0 even after a transmit (TEST tx1) */
      return 0;
    default:
      /* XMTFIFO, XMTFC, PLSCC, PHYCC, LADRF, PADR, the counters and the
       * reserved/test registers read 0 (TEST reset_reads, rw, addr1) */
      if(reg != R_PLSCC and reg != R_PHYCC) {
	fprintf(stderr, "MAC: MACE read of unmodelled register %u\n", reg);
      }
      return 0;
    }
}

void mac_mace_t::write(uint8_t reg, uint8_t v) {
  switch(reg)
    {
    case R_RCVFC:
      rcvfc = v;
      break;
    case R_IMR:
      imr = v;
      break;
    case R_BIUCC:
      /* DATASHEET p.64: the chip clears SWRST during its reset sequence
       * (TEST swrst: 41 reads 40; dr2 trace: 01 reads 00).  DEPARTS: the
       * data sheet returns every register to its default; the old model
       * resets nothing (TEST swrst, tx2: RCVFC, IMR, FIFOCC, MACCC, XMTFS,
       * IR, IAC and the IAC pointer all survive) */
      biucc = v & static_cast<uint8_t>(~SWRST);
      break;
    case R_FIFOCC:
      fifocc = v;
      break;
    case R_MACCC:
      maccc = v;
      break;
    case R_PLSCC:
      /* accepted, not kept: reads 0 (TEST rw).  Mac OS, OF and NetBSD
       * write 07 (GPSI, ENPLSIO) */
      break;
    case R_IAC:
      /* DATASHEET p.68: with PHYADDR and LOGADDR both set only LOGADDR is
       * taken (TEST addr2: 06 reads 02, ff reads fb).  Other bits read back
       * as written.  Each IAC write restarts the byte pointer (TEST addr3).
       * DEPARTS: DATASHEET p.69 has the chip clear ADDRCHG once the address
       * RAM may be changed (at once, with no frame in progress); the old
       * model keeps it set (TEST addr1: 80 reads 80 twice) */
      iac = ((v & PHYADDR) and (v & LOGADDR)) ? static_cast<uint8_t>(v & ~PHYADDR) : v;
      addr_n = 0;
      break;
    case R_PADR:
      /* DATASHEET p.68: PHYADDR clears itself after 6 accesses, LOGADDR
       * after 8.  DEPARTS: the data sheet counts reads as well as writes;
       * the old model counts only writes, and only to the register the set
       * bit selects (TEST addr1, addr2) */
      if(iac & PHYADDR) {
	if(++addr_n == 6) {
	  iac &= static_cast<uint8_t>(~PHYADDR);
	}
      }
      break;
    case R_LADRF:
      if(iac & LOGADDR) {
	if(++addr_n == 8) {
	  iac &= static_cast<uint8_t>(~LOGADDR);
	}
      }
      break;
    default:
      /* FIFOs, read-only registers, PHYCC and reserved registers: ignored
       * (TEST rw, tx2) */
      fprintf(stderr, "MAC: MACE write of 0x%x to unmodelled register %u\n", v, reg);
      break;
    }
}

/* INTERFACE 1: the network is idle, so a receive never completes */
int mac_mace_t::xfer_from(uint8_t *buf, int len) {
  (void)buf;
  (void)len;
  return 0;
}

/* INTERFACE 2: a frame is sent at once and dropped.  DATASHEET p.58, p.62:
 * a completed transmit sets XMTSV in XMTFS and XMTINT in IR.  The channel
 * is asked for the next frame through its DMA request (TEST tx1: one Q per
 * transfer, whatever its length, and whether or not MACCC ENXMT is set) */
int mac_mace_t::xfer_to(uint8_t *buf, int len) {
  (void)buf;
  xmtfs = XMTSV;
  ir |= XMTINT;
  if(tx_drq) {
    tx_drq();
  }
  return len;
}
