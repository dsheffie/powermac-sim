/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026 David Sheffield */
/* gcdev_trace.hh: records what three of Grand Central's subdevices -- MACE
 * (Ethernet), the ESCC (serial) and SWIM3 (floppy) -- see from outside and
 * what they answer, so another model of each can be replayed against the same
 * inputs and compared (ppc_iss --mac --gcdev-trace).
 *
 * One text record per line, all numbers hex, t = the board's time in ns
 * (mac_board_t::now(), the instruction count << icnt_shift):
 *
 *   H shift S                 header: icnt_shift (t = icnt << S)
 *   R dev t off reg v         CPU register read: off = the offset in Grand
 *                             Central's space, reg = the register index the
 *                             model was given (for the ESCC, MacRISC order
 *                             after the compatible-addressing map), v = what
 *                             the model returned
 *   W dev t off reg v         CPU register write
 *   I dev t level             the device's interrupt line, as it drove it
 *                             (every call, repeats included; dev escca/esccb
 *                             for the ESCC's two channels)
 *   X ch t v                  a byte arrived on ESCC channel ch (0 = A)
 *   T ch t v                  the ESCC sent a byte on channel ch
 *   D dir t len got           a MACE DMA transfer: dir to = transmit (the
 *                             channel hands MACE len bytes), from = receive
 *                             (MACE fills up to len); got = its answer
 *   Q t                       MACE raised the transmit channel's DMA request
 *
 * What a device does inside a read or a transfer (an I, T or Q) is written
 * after that R or D record, so an output follows the input that caused it.
 *
 * dev is mace, escc or swim3.  SWIM3's own timers are not inputs: a replay
 * advances its clock to each record's t, and what a timer does shows up as
 * I records and register values. */
#ifndef __GCDEV_TRACE_HH__
#define __GCDEV_TRACE_HH__
#include <cstdint>
#include <cstdarg>
#include <cstdio>
#include <functional>
#include <string>
#include "mac_scsi.hh"   /* mac_dma_dev_t */

class gcdev_trace_t {
public:
  explicit gcdev_trace_t(FILE *f) : f(f) {}
  ~gcdev_trace_t() {
    fclose(f);
  }
  /* a record; while holding (inside a read or a transfer), kept until done() */
  void rec(const char *fmt, ...) {
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if(holding) {
      held += buf;
    }
    else {
      fputs(buf, f);
    }
  }
  void hold() {
    holding = true;
  }
  /* the read's or transfer's own record, then what it caused */
  void done(const char *fmt, ...) {
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    holding = false;
    fputs(buf, f);
    fputs(held.c_str(), f);
    held.clear();
  }
private:
  FILE *f;
  bool holding = false;
  std::string held;
};

/* stands between MACE and its two DBDMA channels while recording */
class gcdev_dma_rec_t : public mac_dma_dev_t {
public:
  gcdev_dma_rec_t(mac_dma_dev_t *d, gcdev_trace_t *t, std::function<uint64_t()> now) : d(d), t(t), now(now) {}
  int xfer_from(uint8_t *buf, int len) override {
    t->hold();
    const int got = d->xfer_from(buf, len);
    t->done("D from %llx %x %x\n", static_cast<unsigned long long>(now()), len, got);
    return got;
  }
  int xfer_to(uint8_t *buf, int len) override {
    t->hold();
    const int got = d->xfer_to(buf, len);
    t->done("D to %llx %x %x\n", static_cast<unsigned long long>(now()), len, got);
    return got;
  }
  int dma_max() const override {
    return d->dma_max();
  }
private:
  mac_dma_dev_t *d;
  gcdev_trace_t *t;
  std::function<uint64_t()> now;
};
#endif
