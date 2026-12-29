/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026 David Sheffield */
/* mac_dbdma.cc: one Apple DBDMA channel (descriptor-based DMA) of Grand
 * Central, as powermac-sim's Power Mac 8600 board uses it.
 *
 * A clean-room model (../PROVENANCE.md).  Its specification is Kansas's
 * clean-room dbdma_engine.sv and that file's PROVENANCE.md (cited "RTL"),
 * black-box runs of the model it replaces (cited "TEST", with the probe in
 * ../probes), and QEMU's hw/misc/macio/mac_dbdma.c (cited "QEMU"; MIT,
 * notice below: its dbdma_control_write and dbdma_write were read, for the
 * ChannelControl mask/value shape and the CommandPtr rule).  "MAME" marks a
 * behaviour the RTL's PROVENANCE.md takes from MAME's dbdma.cpp; MAME's
 * source was not read for this file and none of it is followed.
 *
 * The RTL is clocked; this model is event-driven: a register write, a
 * device's status change or retry, or a drain's pull runs the channel
 * program synchronously until it blocks (a transfer wants its device, a
 * wait condition holds, a STOP, or the channel is no longer ACTIVE).
 *
 * QEMU's notice (hw/misc/macio/mac_dbdma.c):
 *   Copyright (c) 2005-2007 Fabrice Bellard
 *   Copyright (c) 2007 Jocelyn Mayer
 *   Copyright (c) 2009 Laurent Vivier
 *   Permission is hereby granted, free of charge, to any person obtaining a
 *   copy of this software and associated documentation files (the
 *   "Software"), to deal in the Software without restriction, including
 *   without limitation the rights to use, copy, modify, merge, publish,
 *   distribute, sublicense, and/or sell copies of the Software, and to
 *   permit persons to whom the Software is furnished to do so, subject to
 *   the following conditions:
 *   The above copyright notice and this permission notice shall be included
 *   in all copies or substantial portions of the Software.
 *   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
 *   OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 *   MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
 *   IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
 *   CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
 *   TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
 *   SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 *
 * Descriptor (little-endian, 16 bytes): [1:0] reqCount, [3:2] command
 * (cmd [15:12], key [10:8], i [5:4], b [3:2], w [1:0]), [7:4] address,
 * [11:8] cmdDep, [13:12] resCount, [15:14] xferStatus. */
#include <cstdarg>
#include <cstdio>
#include <vector>
#include <string>
#include <algorithm>
#include "mac_board.hh"
#include "mac_scsi.hh"
#include "dbdma_trace.hh"

/* ChannelStatus (Linux asm/dbdma.h, via the RTL) */
static const uint16_t ST_RUN = 0x8000, ST_PAUSE = 0x4000, ST_FLUSH = 0x2000, ST_WAKE = 0x1000;
static const uint16_t ST_DEAD = 0x0800, ST_ACTIVE = 0x0400, ST_BT = 0x0100;
/* commands */
static const uint32_t C_STORE_QUAD = 4, C_LOAD_QUAD = 5, C_NOP = 6, C_STOP = 7;

mac_dbdma_t::mac_dbdma_t(mac_board_t *b, uint32_t irq_bit) : b(b), irq_bit(irq_bit) {
}

void mac_dbdma_t::rec(const char *fmt, ...) {
  char buf[256];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  trace->rec("%s", buf);
}

/* a descriptor read: the recording watches the page from now on (data the
 * channel moves is read with dma_rd8 directly: the old model's recordings
 * have no G records for the chime's ROM data) */
uint8_t mac_dbdma_t::rd8(uint32_t a) {
  if(trace) {
    trace->touch(a);
  }
  return b->dma_rd8(a);
}

/* the channel writes RAM only: a descriptor in the ROM is not written back
 * (RTL "stores go to RAM only") */
void mac_dbdma_t::wr8(uint32_t a, uint8_t v) {
  if(not b->dma_writable(a)) {
    return;
  }
  b->dma_wr8(a, v);
  if(trace) {
    trace->wrote(a, v);
  }
}

uint32_t mac_dbdma_t::rd32(uint32_t a) {
  uint32_t v = 0;
  for(uint32_t i = 0; i < 4; i++) {
    v |= static_cast<uint32_t>(rd8(a + i)) << (8 * i);
  }
  return v;
}

void mac_dbdma_t::wr32(uint32_t a, uint32_t v) {
  for(uint32_t i = 0; i < 4; i++) {
    wr8(a + i, static_cast<uint8_t>(v >> (8 * i)));
  }
}

/* a select register's condition: (s7-s0 & mask) == (value & mask), 8-bit
 * fields (RTL sel_cond); f is the command's 2-bit
 * field: 0 never, 1 if the condition holds, 2 if it does not, 3 always */
bool mac_dbdma_t::cond(uint32_t sel, uint32_t f) const {
  const uint32_t m = (sel >> 16) & 0xffu;
  const bool c = (stat & m) == (sel & m);
  return (f == 3) or (f == 1 and c) or (f == 2 and not c);
}

void mac_dbdma_t::raise_irq() {
  /* the interrupt goes to Grand Central from a board timer due now, not
   * inline: two raises before it fires are one, and its I record stands
   * between events (TEST: the old model records one I for a sound program
   * whose two OUTPUT_LASTs both interrupt, after the drain's last pull, at
   * the same time).  Grand Central latches the rising level; its clear of a
   * DMA source drops the level again (RTL gc_intc: sources 0-10 are
   * pulses), so the channel only raises it */
  if(irq_timer.active) {
    return;
  }
  b->add_oneshot(irq_timer, 0, [this]() {
    if(trace) {
      trace->rec("I %u %llu\n", ch_id, static_cast<unsigned long long>(b->now()));
    }
    b->gc_irq(irq_bit, true);
  });
}

bool mac_dbdma_t::is_active() const {
  return (stat & ST_RUN) and not(stat & ST_DEAD);
}

mac_dbdma_t::regs_t mac_dbdma_t::regs() const {
  regs_t r;
  r.stat = stat;
  r.cmd_ptr = cmd_ptr;
  r.int_select = isel;
  r.branch_select = bsel;
  r.wait_select = wsel;
  return r;
}

/* ---------------------------------------------------------------- recording */

/* dbdma_trace.hh's two out-of-line members, written from its format comment:
 * a page is recorded whole (G, its address in decimal) the first time a
 * channel reads it, and from then on each 16-byte line of it that changed
 * between events, other than by the channels themselves (wrote()), is
 * recorded before the next event (M) */
void dbdma_trace_t::touch(uint32_t a) {
  const uint32_t pg = a >> 12;
  if(shadow.count(pg)) {
    return;
  }
  std::vector<uint8_t> &s = shadow[pg];
  s.resize(4096);
  std::string l = "G " + std::to_string(pg << 12) + " ";
  char h[3];
  for(uint32_t i = 0; i < 4096; i++) {
    s[i] = b->dma_rd8((pg << 12) + i);
    snprintf(h, sizeof(h), "%02x", s[i]);
    l += h;
  }
  l += "\n";
  if(depth == 0) {
    fputs(l.c_str(), f);
  }
  else {
    pre += l;
  }
}

void dbdma_trace_t::flush_deltas() {
  char h[3];
  for(auto &p : shadow) {
    const uint32_t base = p.first << 12;
    for(uint32_t ln = 0; ln < 4096; ln += 16) {
      bool d = false;
      uint8_t cur[16];
      for(uint32_t k = 0; k < 16; k++) {
	cur[k] = b->dma_rd8(base + ln + k);
	d = d or (cur[k] != p.second[ln + k]);
      }
      if(not d) {
	continue;
      }
      std::string l = "M " + std::to_string(base + ln) + " ";
      for(uint32_t k = 0; k < 16; k++) {
	p.second[ln + k] = cur[k];
	snprintf(h, sizeof(h), "%02x", cur[k]);
	l += h;
      }
      l += "\n";
      fputs(l.c_str(), f);
    }
  }
}

/* ---------------------------------------------------------------- registers */

uint32_t mac_dbdma_t::reg_read(uint32_t off, uint32_t size) {
  uint32_t r = 0;
  switch(off & 0xfcu)
    {
    case 0x00: r = 0; break;   /* ChannelControl reads 0 (TEST p01) */
    case 0x04: r = stat; break;
    case 0x0c: r = cmd_ptr; break;
    case 0x10: r = isel; break;
    case 0x14: r = bsel; break;
    case 0x18: r = wsel; break;
    default:
      fprintf(stderr, "MAC: DBDMA read of register %02x\n", off & 0xfcu);
      break;
    }
  const uint32_t v = dbdma_reg_lanes(r, off, size);
  if(trace) {
    if(trace->begin()) {
      rec("R %u %llu %x %u %x\n", ch_id, static_cast<unsigned long long>(b->now()), off, size, v);
    }
    trace->end();
  }
  return v;
}

void mac_dbdma_t::reg_write(uint32_t off, uint32_t size, uint32_t v) {
  if(trace) {
    if(trace->begin()) {
      rec("W %u %llu %x %u %x\n", ch_id, static_cast<unsigned long long>(b->now()), off, size, v);
    }
  }
  if(size != 4) {
    /* a byte or half-word store changes nothing (TEST p01, p03 ch13) */
    fprintf(stderr, "MAC: DBDMA %u byte register write\n", size);
  }
  else {
    const uint32_t r = __builtin_bswap32(v);
    /* (an unaligned offset is no register: TEST p05 ch18) */
    switch(off)
      {
      case 0x00:
	control_write(r);
	break;
      case 0x04: case 0x08:
	/* ChannelStatus is read-only, CommandPtrHi unused; both silently
	 * (TEST p01, and the boot traces write 0x08) */
	break;
      case 0x0c:
	/* ignored while ACTIVE (RTL, QEMU dbdma_write); kept as written, low
	 * bits too (TEST p02); the next activation fetches here unless a
	 * command is held, which ends at its own address and goes on from
	 * here + 16 (RTL TEST, p05 ch13) */
	if(not(stat & ST_ACTIVE)) {
	  cmd_ptr = r;
	  restart = not held;
	  /* the recording shows the old model reading the descriptor's page
	   * here (its G record comes with this write), though what runs is the
	   * descriptor as it is at activation (TEST p09) */
	  if(trace) {
	    trace->touch(cmd_ptr);
	  }
	}
	break;
      case 0x10: isel = r & 0x00ff00ffu; break;
      case 0x14: bsel = r & 0x00ff00ffu; break;
      case 0x18: wsel = r & 0x00ff00ffu; break;
      default:
	fprintf(stderr, "MAC: DBDMA write of register %02x\n", off);
	break;
      }
  }
  if(trace) {
    trace->end();
  }
}

/* ChannelControl: mask in [31:16], value in [15:0].  s7-s0 always follow
 * the mask (RTL, QEMU); FLUSH is looked at first; then of RUN, PAUSE and
 * WAKE only the first in the mask takes effect (TEST p03: RUN with PAUSE
 * ignores PAUSE, a stop with PAUSE leaves it as it was) */
void mac_dbdma_t::control_write(uint32_t r) {
  const uint16_t m = static_cast<uint16_t>(r >> 16), v = static_cast<uint16_t>(r);
  const bool was_active = (stat & ST_ACTIVE) != 0;
  stat = static_cast<uint16_t>((stat & ~(m & 0xffu)) | (v & m & 0xffu));
  /* FLUSH: an active INPUT writes resCount and xferStatus (with FLUSH) back,
   * before a stop in the same write (TEST p05 ch0: 0xa400); FLUSH is never
   * visible afterwards (RTL; MAME per the RTL's PROVENANCE); an INPUT held
   * on its wait condition too (TEST dbdma_tb seeds 0, 3) */
  if((m & ST_FLUSH) and (v & ST_FLUSH) and was_active and cur and (ph == ph_t::XFER or ph == ph_t::WAIT) and
     (dcmd >> 12) < C_STORE_QUAD and (dcmd & 0x2000u)) {
    wr8(dptr + 12, static_cast<uint8_t>(len));
    wr8(dptr + 13, static_cast<uint8_t>(len >> 8));
    wr8(dptr + 14, static_cast<uint8_t>(stat | ST_FLUSH));
    wr8(dptr + 15, static_cast<uint8_t>((stat | ST_FLUSH) >> 8));
  }
  if(m & ST_RUN) {
    if(v & ST_RUN) {
      /* a start fetches at CommandPtr; a channel already ACTIVE is left as
       * it is, a paused one only takes RUN (TEST p03 ch4, ch6, ch7) */
      if(not was_active) {
	stat |= ST_RUN;
	if(not(stat & ST_PAUSE)) {
	  stat |= ST_ACTIVE;
	  restart = true;
	  /* (recorded whether or not a callback is set: TEST, the old model's
	   * recording of MESH, which has none) */
	  if(trace) {
	    rec(" c start\n");
	  }
	  if(start_cb) {
	    start_cb();
	  }
	}
      }
    }
    else {
      /* a stop: the command under way raises its interrupt condition, with
       * no write-back (RTL TEST; MAME, per the RTL, writes back).  An
       * active channel lets go of the command (WAKE fetches it again: p06
       * ch1), a paused one keeps it (p05 ch5); a device's retry still
       * finishes it (p06 ch0) */
      if(was_active) {
	if(held and cond(isel, (dcmd >> 4) & 3u)) {
	  raise_irq();
	}
	held = false;
      }
      stat &= static_cast<uint16_t>(~(ST_RUN | ST_ACTIVE | ST_DEAD));
    }
  }
  else if(m & ST_PAUSE) {
    if(v & ST_PAUSE) {
      stat |= ST_PAUSE;
      stat &= static_cast<uint16_t>(~ST_ACTIVE);
    }
    else {
      /* an unpause goes on with a held command, RUN or not (RTL TEST, p05
       * ch5); with none the channel stays inactive (p03 ch4, ch5) */
      stat &= static_cast<uint16_t>(~ST_PAUSE);
      if(held) {
	stat |= ST_ACTIVE;
	/* a command held on its wait condition while inactive looks at it
	 * again (RTL; TEST dbdma_tb seeds 0, 2, 3, 30) */
	if(not was_active and cur and ph == ph_t::WAIT) {
	  ph = ph_t::DONE;
	}
      }
    }
  }
  else if(m & ST_WAKE) {
    /* WAKE sets ACTIVE, RUN or not; with no command held the channel
     * fetches at CommandPtr: a STOP there drops ACTIVE again (p03 ch9), an
     * OUTPUT waits for its drain (p03 ch7); a DEAD channel stays DEAD and
     * ACTIVE (p03 ch11) (TEST) */
    if(v & ST_WAKE) {
      stat |= ST_ACTIVE;
      if(not held) {
	restart = true;
      }
    }
  }
  /* an active channel that goes inactive calls stop_cb (TEST p03) */
  if(was_active and not(stat & ST_ACTIVE) and stop_cb) {
    if(trace) {
      rec(" c stop\n");
    }
    stop_cb();
  }
  /* a write of s7-s0 has a waiting command look at its condition again
   * (RTL; a wait that holds hangs the oracle, p04: untested) */
  if(cur and ph == ph_t::WAIT and (m & 0xffu)) {
    ph = ph_t::DONE;
  }
  run();
}

/* ---------------------------------------------------------------- the device side */

void mac_dbdma_t::set_stat(uint8_t v) {
  if(trace) {
    if(trace->begin()) {
      rec("S %u %llu %x\n", ch_id, static_cast<unsigned long long>(b->now()), v);
    }
    else {
      rec(" s %x\n", v);
    }
  }
  /* the device's bits only; nothing runs (RTL op 40, TEST p05 ch3) */
  stat = static_cast<uint16_t>((stat & 0xff00u) | v);
  if(trace) {
    trace->end();
  }
}

/* an INPUT or OUTPUT is current, moving data or held on its wait condition
 * (TEST dbdma_tb seed 0: ready while an INPUT_LAST waits) */
bool mac_dbdma_t::dma_is_ready() const {
  return (stat & ST_ACTIVE) and cur and (dcmd >> 12) < C_STORE_QUAD and (ph == ph_t::XFER or ph == ph_t::WAIT);
}

/* the device moved data, or can: it is asked again for what is left of the
 * last INPUT or OUTPUT, whatever the channel's state -- paused, stopped,
 * even with nothing left (TEST p05 ch2, ch3, ch10; p06 ch0, ch2).  Once
 * nothing is left the current descriptor ends, and the next is fetched
 * (run only if the channel is ACTIVE); a descriptor fetched but not yet run
 * ends on the next retry without a write-back (p07 ch0) */
void mac_dbdma_t::xfer_retry() {
  if(trace) {
    if(trace->begin()) {
      rec("X %u %llu\n", ch_id, static_cast<unsigned long long>(b->now()));
    }
    else {
      rec(" x\n");
    }
  }
  if(cur and ph == ph_t::WAIT) {
    /* a waiting command looks at its condition again (RTL op 44) */
    ph = ph_t::DONE;
  }
  else if(dev and xdir != 0) {
    xfer(false);
    if(len == 0 and cur and (ph == ph_t::XFER or ph == ph_t::EXEC)) {
      finish(ph == ph_t::XFER);
    }
  }
  run();
  if(trace) {
    trace->end();
  }
}

bool mac_dbdma_t::pull(uint32_t len) {
  return pull_to(nullptr, len) != 0;
}

/* a drain: up to want bytes of the OUTPUT under way, never past its end.
 * An OUTPUT whose data is all taken ends the next time the channel runs (a
 * pull, an unpause): TEST, the interrupt of a program's last OUTPUT comes
 * with the pull that returns 0 (macos_8g, p07 ch6) */
uint32_t mac_dbdma_t::pull_to(uint8_t *buf, uint32_t want) {
  /* an inactive channel gives nothing, and the pull is not an input worth
   * recording (TEST: the old model's recording has no P records once the
   * chime's program has stopped, though the board polls every 10ms) */
  if(not(stat & ST_ACTIVE)) {
    return 0;
  }
  const bool top = trace and trace->begin();
  run();
  uint32_t n = 0;
  if((stat & ST_ACTIVE) and cur and ph == ph_t::XFER and not(dcmd & 0x2000u) and
     b->dma_rd_ready(daddr + done, std::min(want, len))) {
    /* (RTL co-sim: data not yet snooped clean gives nothing this time; the
     * drain asks again.  A guess: always ready in the ISS, so untested) */
    n = std::min(want, len);
    for(uint32_t i = 0; i < n; i++) {
      const uint8_t c = b->dma_rd8(daddr + done + i);
      if(buf) {
	buf[i] = c;
      }
    }
    len -= n;
    done += n;
  }
  if(top) {
    rec("P %u %llu %u %u\n", ch_id, static_cast<unsigned long long>(b->now()), want, n);
  }
  if(trace) {
    trace->end();
  }
  return n;
}

/* one call to the device: as much as is left, up to its limit; the rest
 * waits for its retry (TEST: one d< per X even when it moved all it was
 * offered, macos_fsm_8g) */
void mac_dbdma_t::xfer(bool first) {
  const bool in = (xdir == 2);
  const int max = dev->dma_max();
  const uint32_t n = std::min(len, static_cast<uint32_t>(max));
  if(not in and not b->dma_rd_ready(daddr + done, n)) {
    /* (RTL co-sim: the data is not yet snooped clean; ask the device again
     * one instruction later.  A guess: always ready in the ISS, untested) */
    if(not rd_timer.active) {
      b->add_oneshot(rd_timer, 16, [this]() { xfer_retry(); });
    }
    return;
  }
  std::vector<uint8_t> buf(n);
  if(trace) {
    rec(" d< %u %u %d\n", xdir, n, max);
  }
  int got;
  if(in) {
    got = dev->xfer_from(buf.data(), static_cast<int>(n));
  }
  else {
    for(uint32_t i = 0; i < n; i++) {
      buf[i] = b->dma_rd8(daddr + done + i);
    }
    got = dev->xfer_to(buf.data(), static_cast<int>(n));
  }
  if(trace) {
    rec(" d> %d\n", got);
  }
  const uint32_t g = std::min(n, static_cast<uint32_t>(std::max(got, 0)));
  if(in) {
    /* (TEST p05, p06, macos_fsm_8g: printed when the first call of an INPUT
     * moves part of it, not none or all, and not on a retry) */
    if(first and g > 0 and g < n) {
      fprintf(stderr, "MAC: DBDMA got unexpected amount of data in xfer_from_device\n");
    }
    for(uint32_t i = 0; i < g; i++) {
      wr8(daddr + done + i, buf[i]);
    }
  }
  len -= g;
  done += g;
}

/* ---------------------------------------------------------------- the channel program */

/* make the descriptor at CommandPtr current; it runs when the channel is
 * ACTIVE (run) */
void mac_dbdma_t::fetch() {
  /* reqCount, then the command's high byte: a reserved command kills the
   * channel before the rest is read; the address is read when data moves
   * and cmdDep when it is used (TEST p02: the bytes a walk into unmapped
   * memory reads) */
  dptr = cmd_ptr;
  dreq = static_cast<uint16_t>(rd8(dptr) | (rd8(dptr + 1) << 8));
  dcmd = static_cast<uint16_t>(rd8(dptr + 3) << 8);
  cur = true;
  held = true;
  ph = ph_t::EXEC;
  stat &= static_cast<uint16_t>(~(ST_WAKE | ST_BT));
  if((dcmd >> 12) > C_STOP) {
    return;
  }
  dcmd |= rd8(dptr + 2);
}

/* start the current command */
void mac_dbdma_t::exec() {
  const uint32_t c = dcmd >> 12;
  ph = ph_t::DONE;
  if(c < C_STORE_QUAD) {
    /* INPUT / OUTPUT: a device is asked at once (TEST, the boot traces) */
    xdir = (dcmd & 0x2000u) ? 2 : 1;
    len = dreq;
    done = 0;
    if(len != 0) {
      daddr = rd32(dptr + 4);
      ph = ph_t::XFER;
      if(dev) {
	xfer(true);
      }
    }
  }
  else if(c == C_STORE_QUAD or c == C_LOAD_QUAD) {
    /* size from reqCount[2:0], the address aligned to it (RTL; QEMU
     * channel_run per the RTL); RAM directly (little-endian), anything else is a
     * board register, its data byte-reversed (TEST p05 ch17: st of
     * 0x55667788 at size 2 is 0x8877); resCount is written as reqCount (RTL
     * TEST) */
    daddr = rd32(dptr + 4);
    ddep = rd32(dptr + 8);
    const uint32_t sz = (dreq & 4) ? 4 : (dreq & 2) ? 2 : 1;
    const uint32_t a = daddr & ~(sz - 1);
    len = dreq;
    if(b->dma_writable(a)) {
      if(c == C_STORE_QUAD) {
	for(uint32_t i = 0; i < sz; i++) {
	  wr8(a + i, static_cast<uint8_t>(ddep >> (8 * i)));
	}
      }
      else {
	uint32_t q = 0;
	for(uint32_t i = 0; i < sz; i++) {
	  q |= static_cast<uint32_t>(b->dma_rd8(a + i)) << (8 * i);
	}
	ddep = q;
      }
    }
    else if(c == C_STORE_QUAD) {
      b->st(a, sz, (sz == 4) ? __builtin_bswap32(ddep) : (sz == 2) ? __builtin_bswap16(static_cast<uint16_t>(ddep)) : (ddep & 0xffu));
    }
    else {
      /* a load is not byte-reversed: cmdDep is ld()'s value as it is (TEST
       * dbdma_tb seeds 0, 1, 3: Bandit's CONFIG_ADDR) */
      ddep = static_cast<uint32_t>(b->ld(a, sz));
    }
  }
  else if(c == C_STOP) {
    /* ACTIVE drops, CommandPtr stays on the STOP (RTL) */
    stat &= static_cast<uint16_t>(~ST_ACTIVE);
    cur = held = false;
  }
  else if(c != C_NOP) {
    /* reserved: DEAD, no interrupt (RTL TEST, QEMU kill_channel per the RTL) */
    fprintf(stderr, "MAC: DBDMA unsupported command %x\n", c);
    stat |= ST_DEAD;
    stat &= static_cast<uint16_t>(~ST_ACTIVE);
    cur = held = false;
  }
}

/* the command's work is done: wait, write-back, interrupt, branch (the
 * RTL's order, from QEMU's dbdma_end), then the next descriptor is fetched */
void mac_dbdma_t::finish(bool wb) {
  const uint32_t c = dcmd >> 12;
  if(c < C_STORE_QUAD) {
    /* a data command takes i, b and w from memory as it is now (RTL S_DRD,
     * TEST p06 ch3) */
    dcmd = static_cast<uint16_t>((dcmd & 0xffc0u) | (rd8(dptr + 2) & 0x3fu));
  }
  if(cond(wsel, dcmd & 3u)) {
    ph = ph_t::WAIT;
    return;
  }
  /* the branch, quads too (TEST p05 ch16, ch20); xferStatus shows its BT;
   * the target is cmdDep as it is, unaligned (TEST p05 ch14) */
  if(cond(bsel, (dcmd >> 2) & 3u)) {
    stat |= ST_BT;
  }
  else {
    stat &= static_cast<uint16_t>(~ST_BT);
  }
  /* write-back: xferStatus is the status with ACTIVE, even when the
   * command ends with the channel inactive (TEST p06 ch0: 0x0400, p07 ch2:
   * 0xc400); a NOP writes xferStatus only, LOAD_QUAD cmdDep too (RTL TEST) */
  if(wb) {
    const uint16_t xs = stat | ST_ACTIVE;
    if(c == C_LOAD_QUAD) {
      wr32(dptr + 8, ddep);
    }
    if(c != C_NOP) {
      wr8(dptr + 12, static_cast<uint8_t>(len));
      wr8(dptr + 13, static_cast<uint8_t>(len >> 8));
    }
    wr8(dptr + 14, static_cast<uint8_t>(xs));
    wr8(dptr + 15, static_cast<uint8_t>(xs >> 8));
  }
  if(cond(isel, (dcmd >> 4) & 3u)) {
    raise_irq();
  }
  /* (cmdDep read now: a branch target rewritten under way is followed,
   * RTL TEST p06 ch3; after a LOAD_QUAD it is the loaded value) */
  cmd_ptr = (stat & ST_BT) ? rd32(dptr + 8) : (cmd_ptr + 16);
  fetch();
}

void mac_dbdma_t::run() {
  while((stat & ST_ACTIVE) and not(stat & ST_DEAD)) {
    if(restart) {
      restart = false;
      fetch();
    }
    if(not cur) {
      return;
    }
    switch(ph)
      {
      case ph_t::EXEC:
	exec();
	break;
      case ph_t::XFER:
	if(len != 0) {
	  return;
	}
	finish(true);
	break;
      case ph_t::DONE:
	finish(true);
	break;
      case ph_t::WAIT:
	return;
      }
  }
}
