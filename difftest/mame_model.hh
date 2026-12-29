/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 David Sheffield.  GPL: part of difftest, which links powermac-sim. */
/* mame_model.hh: MAME's DBDMA channel (src/mame/apple/dbdma.cpp, BSD-3-Clause,
 * R. Belmont; built in mame_glue.cc against difftest/mame/emu.h) as a difftest
 * model.  The device side is MAME's DRQ pump, one byte a word (set_width(1)):
 * "the device moves n bytes" raises DRQ and answers n word callbacks, dropping
 * DRQ with the last.  The device's status bits [7:0] go through status_bit_w.
 * Only channels with a device (no drain). */
#ifndef __DIFFTEST_MAME_MODEL_HH__
#define __DIFFTEST_MAME_MODEL_HH__
#include "models.hh"

#include "mame_glue.hh"

class mame_model_t : public model_t {
public:
  mame_dbdma_t *m;
  uint32_t id;
  int irq = 0;
  uint32_t budget = 0;
  uint8_t stat_bits = 0;
  explicit mame_model_t(uint32_t id) : id(id) {
    m = mame_new();
    m->rd = [this]() -> uint32_t {
      take1();
      return 0;
    };
    m->wr = [this](uint32_t) {
      take1();
    };
    m->irq = [this]() {
      irq++;
    };
  }
  /* one byte moved: drop DRQ with the last of the budget */
  void take1() {
    if(budget > 0) {
      budget--;
    }
    if(budget == 0) {
      mame_drq(m, 0);
    }
  }
  const char *name() const override {
    return "mame";
  }
  void settle() {
    for(int i = 0; i < 64 and mame_fire_timer(m); i++) {
    }
  }
  void mem_wr(uint32_t a, uint8_t v) override {
    mame_mem_wr(m, a, v);
  }
  uint8_t mem_rd(uint32_t a) override {
    return mame_mem_rd(m, a);
  }
  void set_stat(uint8_t v) {
    for(int b = 0; b < 8; b++) {
      if(((v ^ stat_bits) >> b) & 1) {
	mame_status_bit(m, b, (v >> b) & 1);
      }
    }
    stat_bits = v;
    settle();
  }
  void move(uint32_t n) {
    if(n == 0) {
      return;
    }
    budget = n;
    mame_drq(m, 1);
    settle();
    mame_drq(m, 0);
  }
  void apply(const ev_t &ev, uint32_t *ret) override {
    errs.clear();
    switch(ev.k)
      {
      case 'W':
	if(ev.size == 4) {
	  mame_reg_wr(m, ev.off, __builtin_bswap32(ev.v));
	}
	break;
      case 'R':
	*ret = dbdma_reg_lanes(mame_reg_rd(m, ev.off & ~3u), ev.off, ev.size);
	break;
      case 'S':
	set_stat(static_cast<uint8_t>(ev.v));
	break;
      case 'P':
	*ret = 0;
	errs.push_back("no drain on the MAME channel");
	break;
      default:
	break;
      }
    settle();
    if(free_mode) {
      return;
    }
    /* the device's part, as it happened under the reference */
    for(const sub_t &d : ev.subs) {
      if(d.k == 'D') {
	const int w = mame_wants(m);
	if(w == 0) {
	  errs.push_back("no transfer under way where the device moved data (dir " + std::to_string(d.a) +
			 ", " + std::to_string(d.b) + " bytes)");
	}
	else if(static_cast<uint32_t>(w) != d.a) {
	  errs.push_back("transfer in the other direction");
	}
      }
      else if(d.k == 'E') {
	move(d.a);
	if(budget != 0) {
	  errs.push_back("took " + std::to_string(d.a - budget) + " of the " + std::to_string(d.a) + " bytes the device moved");
	  budget = 0;
	}
      }
      else if(d.k == 's') {
	set_stat(static_cast<uint8_t>(d.a));
      }
    }
  }
  int take_irqs() override {
    const int r = irq ? 1 : 0;
    irq = 0;
    return r;
  }
  uint16_t status() override {
    return static_cast<uint16_t>(mame_reg_rd(m, 4));
  }
  void dev_data(uint32_t n) override {
    settle();
    if(mame_wants(m)) {
      move(n);
      budget = 0;
    }
  }
  int wants() override {
    return mame_wants(m);
  }
  uint64_t hash(const std::set<uint32_t> &lines) override {
    uint64_t h = mame_hash(m);
    fnv(h, stat_bits);
    for(uint32_t l : lines) {
      for(uint32_t k = 0; k < 16; k++) {
	fnv(h, mem_rd(l + k), 1);
      }
    }
    return h;
  }
};
#endif
