/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026 David Sheffield */
/* difftest: QEMU's DBDMA (mac_dbdma.c, MIT) behind a plain C interface */
#include "mac_dbdma.c"
#include <stdlib.h>
#include "qemu_glue.h"

AddressSpace address_space_memory;

DBDMAState *qd_new(void) {
  DBDMAState *s = (DBDMAState *)calloc(1, sizeof(DBDMAState));
  s->bh = (QEMUBH *)calloc(1, sizeof(QEMUBH));
  for(int i = 0; i < DBDMA_CHANNELS; i++) {
    s->channels[i].channel = i;
    s->channels[i].io.channel = &s->channels[i];
  }
  return s;
}

void qd_register(DBDMAState *s, int ch, int *irq, DBDMA_rw rw, DBDMA_flush flush, void *opaque) {
  DBDMA_register_channel(s, ch, irq, rw, flush, opaque);
}

void qd_write(DBDMAState *s, int ch, uint32_t off, uint32_t v) {
  dbdma_write(s, ((hwaddr)ch << DBDMA_CHANNEL_SHIFT) | off, v, 4);
}

uint32_t qd_read(DBDMAState *s, int ch, uint32_t off) {
  return (uint32_t)dbdma_read(s, ((hwaddr)ch << DBDMA_CHANNEL_SHIFT) | off, 4);
}

/* run the bottom half if it is scheduled; 1 if it ran */
int qd_run(DBDMAState *s) {
  if(!s->bh->scheduled) {
    return 0;
  }
  s->bh->scheduled = 0;
  DBDMA_run(s);
  return 1;
}

uint32_t *qd_regs(DBDMAState *s, int ch) {
  return s->channels[ch].regs;
}

DBDMA_io *qd_io(DBDMAState *s, int ch) {
  return &s->channels[ch].io;
}
