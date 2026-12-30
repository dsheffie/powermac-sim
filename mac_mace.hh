/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026 David Sheffield */
/* mac_mace.hh: the AMD Am79C940 MACE Ethernet controller, Grand Central
 * subdevice 1 of powermac-sim's Power Mac 8600 board.  A clean-room model;
 * sources and departures in mac_mace.cc and docs/mace-cleanroom-provenance.md. */
#ifndef __MAC_MACE_HH__
#define __MAC_MACE_HH__

#include <cstdint>
#include <functional>
#include "mac_scsi.hh"   /* mac_dma_dev_t */

class mac_mace_t : public mac_dma_dev_t {
public:
  mac_mace_t();
  /* reg = register number 0..0x1f, 8-bit data */
  uint8_t read(uint8_t reg);
  void write(uint8_t reg, uint8_t v);
  /* raises the transmit DBDMA channel's device status bit 5 */
  std::function<void()> tx_drq;
  /* receive channel: the network is idle, nothing arrives */
  int xfer_from(uint8_t *buf, int len) override;
  /* transmit channel: the frame is sent (dropped) at once */
  int xfer_to(uint8_t *buf, int len) override;
private:
  uint8_t rcvfc;    /* 5: Receive Frame Control */
  uint8_t imr;      /* 9: Interrupt Mask */
  uint8_t biucc;    /* 11: BIU Configuration Control */
  uint8_t fifocc;   /* 12: FIFO Configuration Control */
  uint8_t maccc;    /* 13: MAC Configuration Control */
  uint8_t iac;      /* 18: Internal Address Configuration */
  uint8_t xmtfs;    /* 3: Transmit Frame Status */
  uint8_t ir;       /* 8: Interrupt Register */
  int addr_n;       /* PADR / LADRF writes since the last IAC write */
};
#endif
