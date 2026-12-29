/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026 David Sheffield */
/* dbdma_trace.hh: records what each DBDMA channel sees from outside -- the
 * CPU's register accesses, its device's status changes, retries and
 * transfers, and the guest's writes to the memory holding its channel
 * programs -- so another DBDMA model can be replayed against the same inputs
 * (difftest/replay).
 *
 * One text record per line.  A top-level event (W, R, S, X, P) is preceded by
 * the descriptor memory the CPU changed since the last event (M lines; the
 * channel's own writes are not inputs and are left out) and the first sight
 * of a page (G).  Records made while the event runs (the device's answers,
 * nested status changes, start/stop callbacks) follow it, indented:
 *
 *   G page hex*4096            a page the channels first read now
 *   M line hex*16              a 16-byte line the CPU (or another agent) wrote
 *   W ch t off size v          CPU register write (v as on the bus)
 *   R ch t off size v          CPU register read, v what the model returned
 *   S ch t v                   device status bits [7:0]
 *   X ch t                     device retry (data appeared)
 *   P ch t len n               a drain took n of len bytes
 *   I ch t                     the channel's interrupt went to Grand Central
 *    d< dir n max              the channel asks its device to move n bytes
 *    d> got                    ... and the device moved got
 *    s v / x                   a status change / retry from inside the device
 *    c start|stop              the channel's start / stop callback
 */
#ifndef __DBDMA_TRACE_HH__
#define __DBDMA_TRACE_HH__
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <map>
#include <string>
#include <vector>

class mac_board_t;

class dbdma_trace_t {
public:
  dbdma_trace_t(FILE *f, mac_board_t *b) : f(f), b(b) {}
  ~dbdma_trace_t() {
    fclose(f);
  }
  /* a top-level event starts; false: nested inside another (record it with
   * sub() as a lower-case record instead) */
  bool begin() {
    if(depth++ != 0) {
      return false;
    }
    flush_deltas();
    pre.clear();
    ev.clear();
    return true;
  }
  void end() {
    if(--depth != 0) {
      return;
    }
    fputs(pre.c_str(), f);
    fputs(ev.c_str(), f);
  }
  bool nested() const {
    return depth > 1;
  }
  void rec(const char *fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if(depth == 0) {
      flush_deltas();
      fputs(buf, f);
    }
    else {
      ev += buf;
    }
  }
  /* a channel read memory at a: watch its page from now on */
  void touch(uint32_t a);
  /* the channel itself wrote memory: not an input */
  void wrote(uint32_t a, uint8_t v) {
    auto it = shadow.find(a >> 12);
    if(it != shadow.end()) {
      it->second[a & 0xfffu] = v;
    }
  }
private:
  FILE *f;
  mac_board_t *b;
  int depth = 0;
  std::string pre, ev;
  std::map<uint32_t, std::vector<uint8_t>> shadow;
  void flush_deltas();
};

#endif
