/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 David Sheffield.  GPL: links powermac-sim's board models. */
/* rtl_model.hh: Kansas's dbdma_engine.sv (Verilated, with dbdma_rtl.hh's ARM
 * side) as a difftest model, wired as kansas tb/dbdma_tb.cc wires it: the
 * engine's 16-byte memory port straight into this model's memory, the
 * staging window at 0x1e000000.  Only channels with a device (no drain). */
#ifndef __DIFFTEST_RTL_MODEL_HH__
#define __DIFFTEST_RTL_MODEL_HH__
#include "models.hh"
#include "Vdbdma_engine.h"
#include "verilated.h"
#define private public
#include "dbdma_rtl.hh"
#undef private

class rtl_model_t : public model_t {
public:
  struct stub_t : public mac_dma_dev_t {
    rtl_model_t *m;
    int xfer_from(uint8_t *buf, int len) override {
      return m->dev(2, buf, len);
    }
    int xfer_to(uint8_t *buf, int len) override {
      return m->dev(1, buf, len);
    }
  };
  sparse_mem *mem;
  state_t *s;
  mac_board_t *b;
  uint8_t *stg;
  Vdbdma_engine *tb;
  dbdma_rtl_t *rtl;
  stub_t stub;
  uint32_t id;
  int mem_wait = -1;
  const ev_t *cur = nullptr;
  size_t si = 0;
  uint32_t budget = 0;
  int pend = 0;   /* bytes of the recorded transfer the RTL has yet to take */

  explicit rtl_model_t(uint32_t id) : id(id) {
    mem = new sparse_mem();
    s = new state_t(*mem);
    b = new mac_board_t(s);
    b->ram_size = 0x10000000u;
    stg = new uint8_t[16u << 20]();
    tb = new Vdbdma_engine;
    stub.m = this;
    dbdma_hw_t hw;
    hw.in = stg + 0x800000;
    hw.out = stg + 0xc00000;
    hw.cmd = [this](uint32_t d, uint32_t c) {
      tb->cmd_data = d;
      tb->cmd = c;
    };
    hw.stat = [this](int i) -> uint32_t {
      return (i == 0) ? tb->stat0 : (i == 1) ? tb->stat1 : (i == 2) ? tb->stat2 : (i == 3) ? tb->stat3 :
	(i == 4) ? tb->stat4 : tb->stat5;
    };
    rtl = new dbdma_rtl_t(b, &stub, 1u << id, hw);
    tb->reset = 1;
    for(int i = 0; i < 4; i++) {
      clock();
    }
    tb->reset = 0;
  }
  const char *name() const override {
    return "rtl";
  }
  uint8_t *pa_byte(uint32_t a) {
    if((a - 0x1e000000u) < (16u << 20)) {
      return stg + (a - 0x1e000000u);
    }
    return mem->mem + a;
  }
  /* one clock, the memory answering at once (dbdma_tb waits 0-3 cycles) */
  void clock() {
    tb->clk = 0;
    tb->mem_rsp_valid = 0;
    tb->eval();
    if(tb->mem_req_valid) {
      const uint32_t la = static_cast<uint32_t>(tb->mem_req_addr);
      uint8_t *ld = reinterpret_cast<uint8_t *>(tb->mem_rsp_load_data);
      const uint8_t *st = reinterpret_cast<const uint8_t *>(tb->mem_req_store_data);
      for(uint32_t i = 0; i < 16; i++) {
	if(tb->mem_req_opcode == 7) {
	  if((tb->mem_req_mask >> i) & 1) {
	    *pa_byte((la & ~15u) + i) = st[i];
	  }
	}
	else {
	  ld[i] = *pa_byte((la & ~15u) + i);
	}
      }
      tb->mem_rsp_valid = 1;
    }
    tb->eval();
    tb->clk = 1;
    tb->eval();
  }
  void settle() {
    for(uint32_t guard = 0; rtl->busy() and guard < 2000000; guard++) {
      rtl->step();
      clock();
    }
    for(int i = 0; i < 2; i++) {
      s->icnt += 2;
      b->after_insn(true, false);
    }
  }
  void mem_wr(uint32_t a, uint8_t v) override {
    mem->mem[a] = v;
    if(a >= 0xff000000u) {
      mem->mem[0xffc00000u | (a & 0x3fffffu)] = v;
    }
  }
  uint8_t mem_rd(uint32_t a) override {
    return mem->mem[a];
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
    if(pend == 0) {
      while(cur and si < cur->subs.size() and cur->subs[si].k == 'c') {
	si++;
      }
      if(cur == nullptr or si >= cur->subs.size() or cur->subs[si].k != 'D') {
	errs.push_back("asked its device for " + std::to_string(len) + " bytes; the recording did not");
	return 0;
      }
      const sub_t d = cur->subs[si++];
      if(d.a != dir) {
	errs.push_back("device request dir " + std::to_string(dir) + ", recorded " + std::to_string(d.a));
      }
      while(si < cur->subs.size() and cur->subs[si].k != 'E') {
	const sub_t n = cur->subs[si++];
	if(n.k == 's') {
	  rtl->set_stat(static_cast<uint8_t>(n.a));
	}
	else if(n.k == 'x') {
	  rtl->xfer_retry();
	}
      }
      if(si >= cur->subs.size()) {
	errs.push_back("device answer missing");
	return 0;
      }
      pend = static_cast<int>(cur->subs[si++].a);
    }
    /* the RTL may ask for less at a time than the reference did (its
     * staging chunks): what the recording gave, over as many asks */
    const int got = std::min<int>(len, pend);
    pend -= got;
    if(dir == 2) {
      memset(buf, 0, static_cast<size_t>(got));
    }
    return got;
  }
  void apply(const ev_t &ev, uint32_t *ret) override {
    cur = &ev;
    si = 0;
    errs.clear();
    switch(ev.k)
      {
      case 'W': rtl->reg_write(ev.off, ev.size, ev.v); break;
      case 'R': settle(); *ret = rtl->reg_read(ev.off, ev.size); break;
      case 'S': rtl->set_stat(static_cast<uint8_t>(ev.v)); break;
      case 'X': settle(); rtl->xfer_retry(); break;
      case 'P': *ret = 0; errs.push_back("no drain on the RTL channel"); break;
      default: break;
      }
    settle();
    while(si < ev.subs.size() and ev.subs[si].k == 'c') {
      si++;
    }
    if(not free_mode and pend != 0) {
      errs.push_back("took " + std::to_string(pend) + " bytes less than the device gave");
      pend = 0;
    }
    if(not free_mode and si != ev.subs.size()) {
      errs.push_back("did not ask its device for the recorded transfer (" +
		     std::to_string(ev.subs.size() - si) + " device records left)");
    }
    cur = nullptr;
  }
  int take_irqs() override {
    const int r = (b->gc_int_events & (1u << id)) ? 1 : 0;
    b->gc_int_events &= ~(1u << id);
    b->gc_int_levels &= ~(1u << id);
    return r;
  }
  uint16_t status() override {
    return static_cast<uint16_t>(__builtin_bswap32(rtl->reg_read(4, 4)));
  }
  void dev_data(uint32_t n) override {
    budget = n;
    settle();
    if(rtl->dma_is_ready()) {
      rtl->xfer_retry();
    }
    settle();
    budget = 0;
  }
  int wants() override {
    return rtl->dma_is_ready() ? rtl->dir : 0;
  }
  /* (the wrapper's view only: engine-internal state is not hashed, so two
   * states that differ only inside the engine may be explored as one) */
  uint64_t hash(const std::set<uint32_t> &lines) override {
    uint64_t h = 0xcbf29ce484222325ull;
    fnv(h, status());
    fnv(h, __builtin_bswap32(rtl->reg_read(0xc, 4)));
    fnv(h, static_cast<uint64_t>(rtl->dir));
    fnv(h, rtl->len);
    fnv(h, rtl->data_cmd);
    for(uint32_t l : lines) {
      for(uint32_t k = 0; k < 16; k++) {
	fnv(h, mem_rd(l + k), 1);
      }
    }
    return h;
  }
};
#endif
