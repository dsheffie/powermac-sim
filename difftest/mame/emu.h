// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 David Sheffield
/* difftest: just enough of MAME's device framework to build src/mame/apple/dbdma.cpp
 * alone -- a device with no machine, callbacks as std::function, a one-shot
 * timer the harness fires (mame_model.hh), and a little-endian byte space. */
#ifndef __MAME_EMU_SHIM_H__
#define __MAME_EMU_SHIM_H__
#include <cstdint>
#include <cstdio>
#include <functional>
#include <unordered_map>
#include <array>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int32_t s32;
typedef uint32_t offs_t;
enum { CLEAR_LINE = 0, ASSERT_LINE = 1 };
#define ATTR_COLD
#define NAME(x) x
#define FUNC(x) &x, #x
#define TIMER_CALLBACK_MEMBER(name) void name(s32 param)
#define DECLARE_DEVICE_TYPE(type, cls) extern int type;
#define DEFINE_DEVICE_TYPE(type, cls, sname, fname) int type = 0;
#define LOG(...) do { } while(0)
#define osd_printf_info(...) do { } while(0)
static inline u32 swapendian_int32(u32 v) {
  return __builtin_bswap32(v);
}

struct machine_config {
};
typedef int device_type;

class address_space {
public:
  std::unordered_map<u32, std::array<u8, 4096>> pages;
  u8 &at(u32 a) {
    auto it = pages.find(a >> 12);
    if(it == pages.end()) {
      it = pages.emplace(a >> 12, std::array<u8, 4096>{}).first;
    }
    return it->second[a & 0xfffu];
  }
  u8 read_byte(u32 a) {
    return at(a);
  }
  u16 read_word(u32 a) {
    return static_cast<u16>(at(a) | at(a + 1) << 8);
  }
  u16 read_word_unaligned(u32 a) {
    return read_word(a);
  }
  u32 read_dword(u32 a) {
    return read_word(a) | static_cast<u32>(read_word(a + 2)) << 16;
  }
  u32 read_dword_unaligned(u32 a) {
    return read_dword(a);
  }
  void write_byte(u32 a, u8 v) {
    at(a) = v;
  }
  void write_word(u32 a, u16 v) {
    at(a) = static_cast<u8>(v);
    at(a + 1) = static_cast<u8>(v >> 8);
  }
  void write_word_unaligned(u32 a, u16 v) {
    write_word(a, v);
  }
  void write_dword(u32 a, u32 v) {
    write_word(a, static_cast<u16>(v));
    write_word(a + 2, static_cast<u16>(v >> 16));
  }
  void write_dword_unaligned(u32 a, u32 v) {
    write_dword(a, v);
  }
};

/* a one-shot timer: adjust() arms it, the harness fires it (mame_model.hh) */
class emu_timer {
public:
  std::function<void(s32)> cb;
  bool armed = false;
  void adjust(int, s32 = 0) {
    armed = true;
  }
  void reset() {
    armed = false;
  }
};
struct attotime {
  static const int zero = 0;
  static int from_usec(int) {
    return 0;
  }
};

class device_t;
class devcb_write_line {
public:
  std::function<void(int)> f;
  explicit devcb_write_line(device_t &) {}
  devcb_write_line &bind() {
    return *this;
  }
  void operator()(int s) {
    if(f) {
      f(s);
    }
  }
};
class devcb_read32 {
public:
  std::function<u32(offs_t)> f;
  devcb_read32(device_t &, u32) {}
  devcb_read32 &bind() {
    return *this;
  }
  u32 operator()(offs_t o) {
    return f ? f(o) : 0;
  }
};
class devcb_write32 {
public:
  std::function<void(offs_t, u32, u32)> f;
  explicit devcb_write32(device_t &) {}
  devcb_write32 &bind() {
    return *this;
  }
  void operator()(offs_t o, u32 d, u32 m = 0xffffffffu) {
    if(f) {
      f(o, d, m);
    }
  }
};

class address_map {
public:
  struct entry {
    template<typename... A> entry &r(A...) { return *this; }
    template<typename... A> entry &w(A...) { return *this; }
    template<typename... A> entry &rw(A...) { return *this; }
  };
  entry e;
  entry &operator()(u32, u32) {
    return e;
  }
};

class device_t {
public:
  device_t(const machine_config &, device_type, const char *, device_t *, u32) {}
  virtual ~device_t() {}
  const char *tag() const {
    return "dbdma";
  }
  template<typename... A> void logerror(A...) {}
  template<typename T> void save_item(T &) {}
  template<typename T> emu_timer *timer_alloc(void (T::*f)(s32), const char *, T *obj) {
    emu_timer *t = new emu_timer;
    t->cb = [obj, f](s32 p) { (obj->*f)(p); };
    return t;
  }
protected:
  virtual void device_start() {}
  virtual void device_reset() {}
};
#endif
