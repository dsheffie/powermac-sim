// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 David Sheffield
/* mame_glue.cc: MAME's DBDMA channel (mame/dbdma.cpp, BSD-3-Clause, R. Belmont)
 * built against difftest/mame/emu.h, behind mame_glue.hh */
#include "emu.h"
#define private public
#define protected public
#include "dbdma.h"
#undef protected
#undef private
#include "dbdma.cpp"
#include "mame_glue.hh"

struct mame_impl_t {
  machine_config mc;
  address_space space;
};

mame_dbdma_t *mame_new(void) {
  mame_dbdma_t *m = new mame_dbdma_t;
  mame_impl_t *impl = new mame_impl_t;
  m->d = new dbdma_device(impl->mc, "dbdma", nullptr, 0, &impl->space);
  m->d->set_width(1);
  m->d->m_read_dma.f = [m](offs_t) -> u32 { return m->rd(); };
  m->d->m_write_dma.f = [m](offs_t, u32 d, u32) { m->wr(d); };
  m->d->write_irq.f = [m](int s) {
    if(s) {
      m->irq();
    }
  };
  m->d->device_start();
  m->d->device_reset();
  return m;
}

void mame_mem_wr(mame_dbdma_t *m, uint32_t a, uint8_t v) {
  m->d->m_pci_memory->write_byte(a, v);
}

uint8_t mame_mem_rd(mame_dbdma_t *m, uint32_t a) {
  return m->d->m_pci_memory->read_byte(a);
}

void mame_reg_wr(mame_dbdma_t *m, uint32_t off, uint32_t v) {
  switch(off)
    {
    case 0x00: m->d->control_w(v); break;
    case 0x0c: m->d->cmdpointer_w(v); break;
    case 0x10: m->d->intselect_w(v); break;
    case 0x14: m->d->branchselect_w(v); break;
    case 0x18: m->d->waitselect_w(v); break;
    default: break;
    }
}

uint32_t mame_reg_rd(mame_dbdma_t *m, uint32_t off) {
  switch(off)
    {
    case 0x04: return m->d->status_r();
    case 0x0c: return m->d->cmdpointer_r();
    case 0x10: return m->d->intselect_r();
    case 0x14: return m->d->branchselect_r();
    case 0x18: return m->d->waitselect_r();
    default: return 0;
    }
}

void mame_drq(mame_dbdma_t *m, int state) {
  m->d->drq_w(state);
}

void mame_status_bit(mame_dbdma_t *m, int bit, int state) {
  m->d->status_bit_w(bit, state);
}

int mame_fire_timer(mame_dbdma_t *m) {
  emu_timer *t = m->d->m_wake_timer;
  if(not t->armed) {
    return 0;
  }
  t->armed = false;
  t->cb(0);
  return 1;
}

int mame_wants(mame_dbdma_t *m) {
  dbdma_device *d = m->d;
  const u32 op = d->m_opcode >> 28;
  if(((d->m_status & (STATUS_ACTIVE | STATUS_PAUSE)) != STATUS_ACTIVE) or d->m_waiting or op > OP_INPUT_LAST) {
    return 0;
  }
  return (op <= OP_OUTPUT_LAST) ? 1 : 2;
}

uint64_t mame_hash(mame_dbdma_t *m) {
  dbdma_device *d = m->d;
  uint64_t h = 0xcbf29ce484222325ull;
  const uint64_t f[] = {d->m_status, d->m_command_pointer, d->m_intselect, d->m_branchselect, d->m_waitselect,
    d->m_xfer_word, d->m_opcode, d->m_address, d->m_cmdDep, d->m_statusCount, d->m_currentXfer, d->m_xferLimit,
    d->m_bytesLeft, static_cast<uint64_t>(d->m_drq_state), d->m_hw_status_mask, d->m_hw_status, d->m_waiting,
    d->m_stopped, d->m_wake_timer->armed};
  for(uint64_t v : f) {
    for(int i = 0; i < 8; i++) {
      h ^= (v >> (8 * i)) & 0xffu;
      h *= 0x100000001b3ull;
    }
  }
  return h;
}
