/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026 David Sheffield */
/* mame_glue.hh: MAME's DBDMA channel (mame/dbdma.cpp) behind plain functions, so
 * difftest's models need none of MAME's types (mame_glue.cc, mame_model.hh) */
#ifndef __MAME_GLUE_HH__
#define __MAME_GLUE_HH__
#include <cstdint>
#include <functional>

class dbdma_device;
struct mame_dbdma_t {
  dbdma_device *d;
  std::function<uint32_t(void)> rd;   /* the device's next input word */
  std::function<void(uint32_t)> wr;   /* the device takes an output word */
  std::function<void(void)> irq;
};
mame_dbdma_t *mame_new(void);
void mame_mem_wr(mame_dbdma_t *m, uint32_t a, uint8_t v);
uint8_t mame_mem_rd(mame_dbdma_t *m, uint32_t a);
void mame_reg_wr(mame_dbdma_t *m, uint32_t off, uint32_t v);   /* v as the channel sees it */
uint32_t mame_reg_rd(mame_dbdma_t *m, uint32_t off);
void mame_drq(mame_dbdma_t *m, int state);
void mame_status_bit(mame_dbdma_t *m, int bit, int state);
int mame_fire_timer(mame_dbdma_t *m);   /* 1 if the wake timer was armed and fired */
int mame_wants(mame_dbdma_t *m);        /* 0, 1 output, 2 input */
uint64_t mame_hash(mame_dbdma_t *m);
#endif
