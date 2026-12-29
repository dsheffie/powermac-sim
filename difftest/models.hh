/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 David Sheffield.  GPL: links powermac-sim's GPL board models. */
/* models.hh: the DBDMA models difftest compares (replay.cc, explore.cc) behind one
 * interface: powermac-sim's own channel (the reference) and QEMU's mac_dbdma.c. */
#ifndef __DIFFTEST_MODELS_HH__
#define __DIFFTEST_MODELS_HH__
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cinttypes>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <unordered_map>
#include <array>
#include <functional>
#include <algorithm>
#include "interpret.hh"
#define private public
#include "mac_board.hh"
#undef private
#include "mac_scsi.hh"
#include "qemu_glue.h"

struct sub_t {
  char k;   /* D: d< (a dir, b n, c max), E: d> (a got), s (a v), x, c (a 0 start / 1 stop) */
  uint32_t a = 0, b = 0, c = 0;
};

struct ev_t {
  char k = 0;
  uint32_t ch = 0;
  uint64_t t = 0;
  uint32_t off = 0, size = 0, v = 0;
  std::vector<sub_t> subs;
  size_t line = 0;
  std::string text;
};

static bool in_ram(uint32_t a) {
  return a < 0x10000000u;
}

/* ---------------------------------------------------------------- models */

/* FNV-1a, for state hashes */
static inline void fnv(uint64_t &h, uint64_t v, int bytes = 8) {
  for(int i = 0; i < bytes; i++) {
    h ^= (v >> (8 * i)) & 0xffu;
    h *= 0x100000001b3ull;
  }
}

class model_t {
public:
  /* explore.cc: the device answers from a budget (dev_data), not a recording */
  bool free_mode = false;
  /* explore: the device has n bytes ready (or room for them) */
  virtual void dev_data(uint32_t n) = 0;
  /* explore: the channel waits on its device: 0 no, 1 output, 2 input */
  virtual int wants() = 0;
  /* explore: the channel's whole state and the given memory lines */
  virtual uint64_t hash(const std::set<uint32_t> &lines) = 0;
  virtual ~model_t() {}
  virtual const char *name() const = 0;
  virtual void mem_wr(uint32_t a, uint8_t v) = 0;
  virtual uint8_t mem_rd(uint32_t a) = 0;
  /* one event; the device's part comes from ev.subs */
  virtual void apply(const ev_t &ev, uint32_t *ret) = 0;
  /* interrupts raised since the last call */
  virtual int take_irqs() = 0;
  virtual uint16_t status() = 0;
  std::vector<std::string> errs;   /* device disagreements in the last event */
};

/* the reference: powermac-sim's channel on its own board */
class ref_model_t : public model_t {
public:
  struct stub_t : public mac_dma_dev_t {
    ref_model_t *m;
    int xfer_from(uint8_t *buf, int len) override {
      return m->dev(2, buf, len);
    }
    int xfer_to(uint8_t *buf, int len) override {
      return m->dev(1, buf, len);
    }
    int dma_max() const override {
      return m->peek_max();
    }
  };
  sparse_mem *mem;
  state_t *s;
  mac_board_t *b;
  mac_dbdma_t *chan;
  stub_t stub;
  uint32_t id;
  const ev_t *cur = nullptr;
  size_t si = 0;
  uint32_t budget = 0;
public:
  explicit ref_model_t(uint32_t id) : id(id) {
    mem = new sparse_mem();
    s = new state_t(*mem);
    b = new mac_board_t(s);
    b->ram_size = 0x10000000u;
    chan = new mac_dbdma_t(b, 1u << id);
    stub.m = this;
    /* as mac_board_t wires them: MESH, Curio, and MACE's two have a device;
     * sound output (drained by P) and the floppy do not */
    if(id == 0 or id == 2 or id == 3 or id == 10) {
      chan->dev = &stub;
    }
    chan->start_cb = [this]() { cb(0); };
    chan->stop_cb = [this]() { cb(1); };
  }
  const char *name() const override {
    return "ref";
  }
  static uint32_t map(uint32_t a) {
    return (a >= 0xff000000u) ? (0xffc00000u | (a & 0x3fffffu)) : a;
  }
  void mem_wr(uint32_t a, uint8_t v) override {
    mem->set<uint8_t>(map(a), v);
  }
  uint8_t mem_rd(uint32_t a) override {
    return mem->get<uint8_t>(map(a));
  }
  /* the device's transfer limit, as recorded with its next request (or its
   * last, once that is consumed) */
  int last_max = 0x7fffffff;
  int peek_max() {
    if(free_mode) {
      return 0x7fffffff;   /* (explore: the device takes or gives all it is offered) */
    }
    for(size_t i = si; cur and i < cur->subs.size(); i++) {
      if(cur->subs[i].k == 'D') {
	last_max = static_cast<int>(cur->subs[i].c);
	break;
      }
    }
    return last_max;
  }
  void cb(uint32_t which) {
    if(free_mode) {
      return;
    }
    /* the recorder logs c before calling the callback; with no callback set
     * on a channel nothing distinguishes it, so match only what is there */
    if(cur and si < cur->subs.size() and cur->subs[si].k == 'c' and cur->subs[si].a == which) {
      si++;
    }
    else {
      errs.push_back(which ? "stop callback the recording lacks" : "start callback the recording lacks");
    }
  }
  int dev(uint32_t dir, uint8_t *buf, int len) {
    if(free_mode) {
      const int n = std::min<int>(len, static_cast<int>(budget));
      budget -= static_cast<uint32_t>(n);
      if(dir == 2) {
	memset(buf, 0, static_cast<size_t>(n));
      }
      return n;
    }
    while(cur and si < cur->subs.size() and cur->subs[si].k == 'c') {
      si++;   /* (callbacks the recording made with no callback here) */
    }
    if(cur == nullptr or si >= cur->subs.size() or cur->subs[si].k != 'D') {
      errs.push_back("asked its device for " + std::to_string(len) + " bytes; the recording did not");
      return 0;
    }
    const sub_t d = cur->subs[si++];
    if(d.a != dir or static_cast<int>(d.b) != len) {
      errs.push_back("device request dir " + std::to_string(dir) + " len " + std::to_string(len) +
		     ", recorded dir " + std::to_string(d.a) + " len " + std::to_string(d.b));
    }
    while(si < cur->subs.size() and cur->subs[si].k != 'E') {
      const sub_t n = cur->subs[si++];
      if(n.k == 's') {
	chan->set_stat(static_cast<uint8_t>(n.a));
      }
      else if(n.k == 'x') {
	chan->xfer_retry();
      }
    }
    if(si >= cur->subs.size()) {
      errs.push_back("device answer missing");
      return 0;
    }
    const int got = static_cast<int>(cur->subs[si++].a);
    if(dir == 2) {
      memset(buf, 0, static_cast<size_t>(got));
    }
    return got;
  }
  void settle() {
    for(int i = 0; i < 2; i++) {
      s->icnt += 2;
      b->after_insn(true, false);
    }
  }
  void apply(const ev_t &ev, uint32_t *ret) override {
    cur = &ev;
    si = 0;
    errs.clear();
    switch(ev.k)
      {
      case 'W': chan->reg_write(ev.off, ev.size, ev.v); break;
      case 'R': *ret = chan->reg_read(ev.off, ev.size); break;
      case 'S': chan->set_stat(static_cast<uint8_t>(ev.v)); break;
      case 'X': chan->xfer_retry(); break;
      case 'P': *ret = chan->pull_to(nullptr, ev.off); break;
      default: break;
      }
    while(si < ev.subs.size() and ev.subs[si].k == 'c') {
      si++;
    }
    if(si != ev.subs.size()) {
      errs.push_back("did not ask its device for the recorded transfer (" +
		     std::to_string(ev.subs.size() - si) + " device records left)");
    }
    cur = nullptr;
    settle();
  }
  int take_irqs() override {
    const int r = (b->gc_int_events & (1u << id)) ? 1 : 0;
    b->gc_int_events &= ~(1u << id);
    b->gc_int_levels &= ~(1u << id);   /* (Grand Central latches a rising level only) */
    return r;
  }
  uint16_t status() override {
    return chan->regs().stat;
  }
  void dev_data(uint32_t n) override {
    budget = n;
    if(chan->dma_is_ready()) {
      chan->xfer_retry();
    }
    budget = 0;
    settle();
  }
  int wants() override {
    return chan->dma_is_ready() ? static_cast<int>(chan->xdir) : 0;
  }
  uint64_t hash(const std::set<uint32_t> &lines) override {
    uint64_t h = 0xcbf29ce484222325ull;
    const mac_dbdma_t::regs_t r = chan->regs();
    fnv(h, r.stat);
    fnv(h, r.cmd_ptr);
    fnv(h, r.int_select);
    fnv(h, r.branch_select);
    fnv(h, r.wait_select);
    fnv(h, chan->cur);
    fnv(h, chan->held);
    fnv(h, chan->restart);
    fnv(h, static_cast<uint64_t>(chan->ph));
    fnv(h, chan->dptr);
    fnv(h, chan->dreq);
    fnv(h, chan->dcmd);
    fnv(h, chan->daddr);
    fnv(h, chan->ddep);
    fnv(h, chan->xdir);
    fnv(h, chan->len);
    fnv(h, chan->done);
    fnv(h, chan->irq_timer.active);
    for(uint32_t l : lines) {
      for(uint32_t k = 0; k < 16; k++) {
	fnv(h, mem_rd(l + k), 1);
      }
    }
    return h;
  }
};

/* QEMU's mac_dbdma.c */
static std::unordered_map<uint32_t, std::array<uint8_t, 4096>> *g_qmem;

static uint8_t &qbyte(uint32_t a) {
  auto it = g_qmem->find(a >> 12);
  if(it == g_qmem->end()) {
    it = g_qmem->emplace(a >> 12, std::array<uint8_t, 4096>{}).first;
  }
  return it->second[a & 0xfffu];
}

extern "C" int dma_memory_read(AddressSpace *, hwaddr addr, void *buf, hwaddr len, MemTxAttrs) {
  for(hwaddr i = 0; i < len; i++) {
    static_cast<uint8_t *>(buf)[i] = qbyte(static_cast<uint32_t>(addr + i));
  }
  return 0;
}

extern "C" int dma_memory_write(AddressSpace *, hwaddr addr, const void *buf, hwaddr len, MemTxAttrs) {
  for(hwaddr i = 0; i < len; i++) {
    qbyte(static_cast<uint32_t>(addr + i)) = static_cast<const uint8_t *>(buf)[i];
  }
  return 0;
}

class qemu_model_t : public model_t {
  std::unordered_map<uint32_t, std::array<uint8_t, 4096>> qmem;
  DBDMAState *q;
  uint32_t id;
  int irq = 0;
  DBDMA_io *pending = nullptr;
  static void rw(DBDMA_io *io) {
    static_cast<qemu_model_t *>(io->opaque)->pending = io;
  }
  static void flush(DBDMA_io *) {
  }
  void settle() {
    for(int i = 0; i < 64 and qd_run(q); i++) {
    }
  }
public:
  explicit qemu_model_t(uint32_t id) : id(id) {
    q = qd_new();
    qd_register(q, static_cast<int>(id), &irq, rw, flush, this);
  }
  const char *name() const override {
    return "qemu";
  }
  void mem_wr(uint32_t a, uint8_t v) override {
    g_qmem = &qmem;
    qbyte(a) = v;
  }
  uint8_t mem_rd(uint32_t a) override {
    g_qmem = &qmem;
    return qbyte(a);
  }
  void apply(const ev_t &ev, uint32_t *ret) override {
    g_qmem = &qmem;
    errs.clear();
    switch(ev.k)
      {
      case 'W':
	if(ev.size == 4) {
	  qd_write(q, static_cast<int>(id), ev.off, __builtin_bswap32(ev.v));
	}
	break;
      case 'R':
	*ret = dbdma_reg_lanes(qd_read(q, static_cast<int>(id), ev.off & ~3u), ev.off, ev.size);
	break;
      case 'S':
	qd_regs(q, static_cast<int>(id))[DBDMA_STATUS] = (qd_regs(q, static_cast<int>(id))[DBDMA_STATUS] & ~0xffu) | ev.v;
	DBDMA_kick(q);
	break;
      case 'P':
	settle();
	*ret = 0;
	if(pending and pending->is_dma_out) {
	  const uint32_t n = std::min<uint32_t>(ev.off, static_cast<uint32_t>(pending->len));
	  consume(n);
	  *ret = n;
	}
	break;
      default:
	break;
      }
    settle();
    /* the device's part, as it happened under the reference */
    for(size_t i = 0; i < ev.subs.size(); i++) {
      const sub_t &d = ev.subs[i];
      if(d.k == 'D') {
	if(pending == nullptr) {
	  errs.push_back("no transfer under way where the device moved data (dir " + std::to_string(d.a) +
			 ", " + std::to_string(d.b) + " bytes)");
	}
	else if((pending->is_dma_out ? 1u : 2u) != d.a) {
	  errs.push_back("transfer in the other direction");
	}
      }
      else if(d.k == 'E' and pending) {
	consume(std::min<uint32_t>(d.a, static_cast<uint32_t>(pending->len)));
	settle();
      }
      else if(d.k == 's') {
	qd_regs(q, static_cast<int>(id))[DBDMA_STATUS] = (qd_regs(q, static_cast<int>(id))[DBDMA_STATUS] & ~0xffu) | d.a;
	DBDMA_kick(q);
	settle();
      }
    }
  }
  void consume(uint32_t n) {
    if(not pending->is_dma_out) {
      for(uint32_t i = 0; i < n; i++) {
	qbyte(static_cast<uint32_t>(pending->addr + i)) = 0;
      }
    }
    pending->addr += n;
    pending->len -= static_cast<int>(n);
    if(pending->len == 0) {
      DBDMA_io *io = pending;
      pending = nullptr;
      io->dma_end(io);
      settle();
    }
  }
  int take_irqs() override {
    const int r = irq ? 1 : 0;
    irq = 0;
    return r;
  }
  uint16_t status() override {
    return static_cast<uint16_t>(qd_regs(q, static_cast<int>(id))[DBDMA_STATUS]);
  }
  void dev_data(uint32_t n) override {
    g_qmem = &qmem;
    settle();
    if(wants()) {
      consume(std::min<uint32_t>(n, static_cast<uint32_t>(pending->len)));
    }
    settle();
  }
  int wants() override {
    /* an I/O handed to the device, on a channel still running (QEMU keeps the
     * io across a pause or stop) */
    const uint32_t st = qd_regs(q, static_cast<int>(id))[DBDMA_STATUS];
    if(pending == nullptr or (st & (ACTIVE | PAUSE)) != ACTIVE) {
      return 0;
    }
    return pending->is_dma_out ? 1 : 2;
  }
  uint64_t hash(const std::set<uint32_t> &lines) override {
    uint64_t h = 0xcbf29ce484222325ull;
    const uint32_t *r = qd_regs(q, static_cast<int>(id));
    for(int i = 0; i < DBDMA_REGS; i++) {
      fnv(h, r[i]);
    }
    const DBDMA_io *io = qd_io(q, static_cast<int>(id));
    fnv(h, io->addr);
    fnv(h, static_cast<uint64_t>(io->len));
    fnv(h, static_cast<uint64_t>(io->is_last));
    fnv(h, static_cast<uint64_t>(io->is_dma_out));
    fnv(h, io->processing);
    fnv(h, pending != nullptr);
    fnv(h, q->bh->scheduled);
    const dbdma_cmd &c = q->channels[id].current;
    fnv(h, c.req_count);
    fnv(h, c.command);
    fnv(h, c.phy_addr);
    fnv(h, c.cmd_dep);
    for(uint32_t l : lines) {
      for(uint32_t k = 0; k < 16; k++) {
	fnv(h, mem_rd(l + k), 1);
      }
    }
    return h;
  }
};

#endif
