/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026 David Sheffield */
#ifndef __QEMU_GLUE_H__
#define __QEMU_GLUE_H__
#ifdef __cplusplus
extern "C" {
#endif
#include "hw/ppc/mac_dbdma.h"
DBDMAState *qd_new(void);
void qd_register(DBDMAState *s, int ch, int *irq, DBDMA_rw rw, DBDMA_flush flush, void *opaque);
void qd_write(DBDMAState *s, int ch, uint32_t off, uint32_t v);
uint32_t qd_read(DBDMAState *s, int ch, uint32_t off);
int qd_run(DBDMAState *s);
uint32_t *qd_regs(DBDMAState *s, int ch);
DBDMA_io *qd_io(DBDMAState *s, int ch);
#ifdef __cplusplus
}
#endif
#endif
