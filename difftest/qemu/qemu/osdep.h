/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026 David Sheffield */
/* difftest: just enough of QEMU's environment to compile hw/misc/macio/mac_dbdma.c
 * outside QEMU.  Guest memory, the IRQ line and the bottom half are the
 * harness's (qemu_glue.c, replay.cc). */
#ifndef __QEMU_OSDEP_SHIM_H__
#define __QEMU_OSDEP_SHIM_H__
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <inttypes.h>

typedef uint64_t hwaddr;
#define HWADDR_FMT_plx "%016" PRIx64
typedef struct { int unspecified; } MemTxAttrs;
#define MEMTXATTRS_UNSPECIFIED ((MemTxAttrs){0})
typedef struct AddressSpace { int dummy; } AddressSpace;
extern AddressSpace address_space_memory;
/* the harness's guest memory for the instance being run */
#ifdef __cplusplus
extern "C" {
#endif
int dma_memory_read(AddressSpace *as, hwaddr addr, void *buf, hwaddr len, MemTxAttrs attrs);
int dma_memory_write(AddressSpace *as, hwaddr addr, const void *buf, hwaddr len, MemTxAttrs attrs);
#ifdef __cplusplus
}
#endif

/* an IRQ line: a counter of raises */
typedef int *qemu_irq;
static inline void qemu_irq_raise(qemu_irq irq) {
  (*irq)++;
}

typedef struct QEMUBH { int scheduled; } QEMUBH;
static inline void qemu_bh_schedule(QEMUBH *bh) {
  bh->scheduled = 1;
}

/* x86 hosts: guest little-endian fields are native */
#define le16_to_cpu(x) ((uint16_t)(x))
#define le32_to_cpu(x) ((uint32_t)(x))
#define cpu_to_le16(x) ((uint16_t)(x))
#define cpu_to_le32(x) ((uint32_t)(x))

#define container_of(ptr, type, member) ((type *)((char *)(ptr) - offsetof(type, member)))

typedef struct SysBusDevice { int dummy; } SysBusDevice;
typedef struct MemoryRegion { int dummy; } MemoryRegion;
typedef struct DBDMAState DBDMAState;
#define OBJECT_DECLARE_SIMPLE_TYPE(a, b)
#endif
