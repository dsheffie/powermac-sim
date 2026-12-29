/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 David Sheffield.  GPL: links powermac-sim's GPL board models. */
/* explore: bounded exhaustive search for DBDMA model disagreements near the
 * states a real guest reaches.
 *
 * The concrete part: replay one channel of a trace (as replay.cc does) with
 * the reference and QEMU in step.  At each distinct state the guest reaches
 * (both models agreeing), the search part: fork, and from there try every
 * sequence of up to DEPTH events from a small alphabet --
 *   ctl+R ctl-R ctl+P ctl-P ctl+F ctl+W ctl-W ...  ChannelControl set/clear
 *        of RUN, PAUSE, FLUSH, WAKE, and the control words the guest used
 *   ptr      CommandPtr <- the last value the guest wrote
 *   s^N      the device toggles status bit N (each bit a select register uses)
 *   dev4 devall   the device moves 4 / all remaining bytes
 *   pull4 pullall a drain takes 4 / 4096 bytes (channels with no device)
 *   STOP NOPi     the guest rewrites the descriptor at CommandPtr to STOP /
 *                 to NOP with interrupt-always
 * -- forking at every step so each sequence starts from the same state, with
 * a shared visited table (state hash -> depth left) so a state reached two ways
 * is explored once.  After each event the models are compared as replay.cc
 * does: the status and CommandPtr registers, the interrupt, whether the
 * channel waits on its device, the descriptor memory.  A disagreement ends that
 * path and is written to FINDINGS with its sequence.
 *
 * Usage: explore TRACE --ch CH [--depth N] [--seeds N] [--out FINDINGS] */
#include "models.hh"
#ifdef WITH_RTL
#include "rtl_model.hh"
#endif
#include "mame_model.hh"
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>

static int g_out = -1;
static uint32_t g_ch = 0;
static std::set<uint32_t> g_lines;
static std::vector<uint32_t> g_ctl_seen;   /* the guest's control words (bus order) */
static uint32_t g_last_ptr = 0;            /* the guest's last CommandPtr (bus order) */
static size_t g_seed = 0, g_seed_line = 0;
static std::vector<std::string> g_seq;

/* shared visited table: state hash -> the most depth left it was explored with */
struct vis_t {
  uint64_t key;
  int32_t rem;
  int32_t used;
};
static const size_t VIS_N = 1u << 22;
static vis_t *g_vis = nullptr;

static bool visit(uint64_t key, int rem) {
  for(size_t i = key & (VIS_N - 1), n = 0; n < VIS_N; i = (i + 1) & (VIS_N - 1), n++) {
    vis_t &v = g_vis[i];
    if(not v.used) {
      v.used = 1;
      v.key = key;
      v.rem = rem;
      return true;
    }
    if(v.key == key) {
      if(v.rem >= rem) {
	return false;
      }
      v.rem = rem;
      return true;
    }
  }
  return false;   /* (table full: stop) */
}

struct act_t {
  char k;          /* W S D P M */
  uint32_t off, v;
  std::string label;
};

static uint32_t ctl(uint16_t mask, uint16_t data) {
  return __builtin_bswap32(static_cast<uint32_t>(mask) << 16 | data);
}

static void apply(std::vector<model_t *> &v, const act_t &a, uint32_t *ret) {
  ev_t ev;
  ev.k = a.k;
  ev.ch = g_ch;
  ev.off = a.off;
  ev.size = 4;
  ev.v = a.v;
  for(size_t i = 0; i < v.size(); i++) {
    ret[i] = 0;
    if(a.k == 'D') {
      v[i]->dev_data(a.v);
    }
    else if(a.k == 'M') {
      v[i]->mem_wr(a.off + 2, static_cast<uint8_t>(a.v));
      v[i]->mem_wr(a.off + 3, static_cast<uint8_t>(a.v >> 8));
    }
    else {
      v[i]->apply(ev, &ret[i]);
    }
  }
}

static uint32_t rd(model_t *m, uint32_t off) {
  ev_t ev;
  ev.k = 'R';
  ev.ch = g_ch;
  ev.off = off;
  ev.size = 4;
  uint32_t r = 0;
  m->apply(ev, &r);
  return __builtin_bswap32(r);
}

/* "" if the models agree, else what differs, per model ("qemu: ...; rtl: ...") */
static std::string differ1(model_t *r, model_t *m, uint32_t ret0, uint32_t ret1, int i0, int i1, char k) {
  std::string d;
  char b[200];
  const char *n = m->name();
  const uint32_t s0 = rd(r, 4), s1 = rd(m, 4);
  if(s0 != s1) {
    snprintf(b, sizeof(b), "status %s %04x ref %04x; ", n, s1, s0);
    d += b;
  }
  const uint32_t p0 = rd(r, 0xc), p1 = rd(m, 0xc);
  if(p0 != p1) {
    snprintf(b, sizeof(b), "cmdptr %s %08x ref %08x; ", n, p1, p0);
    d += b;
  }
  if(i0 != i1) {
    snprintf(b, sizeof(b), "irq %s %d ref %d; ", n, i1, i0);
    d += b;
  }
  if(r->wants() != m->wants()) {
    snprintf(b, sizeof(b), "waits-on-device %s %d ref %d; ", n, m->wants(), r->wants());
    d += b;
  }
  if(k == 'P' and ret0 != ret1) {
    snprintf(b, sizeof(b), "pulled %s %u ref %u; ", n, ret1, ret0);
    d += b;
  }
  for(uint32_t l : g_lines) {
    uint8_t a[16], c[16];
    bool any = false;
    for(uint32_t i = 0; i < 16; i++) {
      a[i] = r->mem_rd(l + i);
      c[i] = m->mem_rd(l + i);
      any = any or a[i] != c[i];
    }
    if(not any) {
      continue;
    }
    /* name the descriptor fields that differ: resCount [12:13], xferStatus [14:15] */
    const uint16_t xs0 = static_cast<uint16_t>(a[14] | a[15] << 8), xs1 = static_cast<uint16_t>(c[14] | c[15] << 8);
    bool other = false;
    for(uint32_t i = 0; i < 12; i++) {
      other = other or a[i] != c[i];
    }
    const bool rc = a[12] != c[12] or a[13] != c[13];
    snprintf(b, sizeof(b), "mem %08x%s%s%s (xferStatus %s %04x ref %04x); ", l,
	     other ? " cmd/arg" : "", rc ? " resCount" : "",
	     (xs0 != xs1) ? ((xs0 ^ xs1) == 0x0100 ? " xferStatus.BT" : " xferStatus") : "", n, xs1, xs0);
    d += b;
  }
  return d;
}

static std::string differ(std::vector<model_t *> &v, const uint32_t *ret, char k) {
  std::vector<int> irq(v.size());
  for(size_t i = 0; i < v.size(); i++) {
    irq[i] = v[i]->take_irqs();
  }
  std::string d;
  for(size_t i = 1; i < v.size(); i++) {
    const std::string e = differ1(v[0], v[i], ret[0], ret[i], irq[0], irq[i], k);
    if(not e.empty()) {
      d += std::string(v[i]->name()) + ": " + e;
    }
  }
  return d;
}

static std::vector<act_t> alphabet(std::vector<model_t *> &v, bool has_dev) {
  std::vector<act_t> as;
  static const struct { uint16_t bit; const char *n; } bits[] = {
    {0x8000, "R"}, {0x4000, "P"}, {0x2000, "F"}, {0x1000, "W"}
  };
  for(auto &b : bits) {
    as.push_back({'W', 0, ctl(b.bit, b.bit), std::string("ctl+") + b.n});
    as.push_back({'W', 0, ctl(b.bit, 0), std::string("ctl-") + b.n});
  }
  for(uint32_t c : g_ctl_seen) {
    char l[32];
    snprintf(l, sizeof(l), "ctl=%08x", __builtin_bswap32(c));
    as.push_back({'W', 0, c, l});
  }
  if(g_last_ptr) {
    as.push_back({'W', 0xc, g_last_ptr, "ptr"});
  }
  ref_model_t *r = static_cast<ref_model_t *>(v[0]);
  const mac_dbdma_t::regs_t rg = r->chan->regs();
  const uint32_t sel = (rg.int_select | rg.branch_select | rg.wait_select) >> 16;
  const uint8_t st = static_cast<uint8_t>(rg.stat);
  for(int i = 0; i < 8; i++) {
    if(sel & (1u << i)) {
      as.push_back({'S', 0, static_cast<uint32_t>(st ^ (1u << i)), "s^" + std::to_string(i)});
    }
  }
  if(has_dev) {
    as.push_back({'D', 0, 4, "dev4"});
    as.push_back({'D', 0, 0x10000, "devall"});
  }
  else {
    as.push_back({'P', 4, 0, "pull4"});
    as.push_back({'P', 4096, 0, "pullall"});
  }
  const uint32_t at = r->chan->cmd_ptr;
  if(at < 0x10000000u) {
    as.push_back({'M', at, 0x7000, "STOP@ptr"});
    as.push_back({'M', at, 0x6030, "NOPi@ptr"});
  }
  return as;
}

static void report(const std::string &d) {
  std::string s = "seed " + std::to_string(g_seed) + " line " + std::to_string(g_seed_line) + " |";
  for(const std::string &a : g_seq) {
    s += " " + a;
  }
  s += " | " + d + "\n";
  if(write(g_out, s.data(), s.size()) < 0) {
    _exit(2);
  }
}

static uint64_t key(std::vector<model_t *> &v) {
  uint64_t k = 0;
  for(model_t *m : v) {
    k = k * 31 + m->hash(g_lines);
  }
  return k;
}

static void explore(std::vector<model_t *> &v, int rem, bool has_dev) {
  const std::vector<act_t> as = alphabet(v, has_dev);
  for(const act_t &a : as) {
    const pid_t pid = fork();
    if(pid == 0) {
      g_seq.push_back(a.label);
      uint32_t ret[4] = {0, 0, 0, 0};
      apply(v, a, ret);
      const std::string d = differ(v, ret, a.k);
      if(not d.empty()) {
	report(d);
	_exit(0);
      }
      if(rem > 1 and visit(key(v), rem - 1)) {
	explore(v, rem - 1, has_dev);
      }
      _exit(0);
    }
    int st;
    waitpid(pid, &st, 0);
  }
}

static int hexv(char c) {
  return (c <= '9') ? (c - '0') : (c - 'a' + 10);
}

int main(int argc, char **argv) {
  if(argc < 2) {
    fprintf(stderr, "usage: %s TRACE --ch CH [--depth N] [--seeds N] [--out FINDINGS]\n", argv[0]);
    return 1;
  }
  int depth = 3;
  size_t max_seeds = 64;
  std::string out = "findings.txt";
  int ch = -1;
  for(int i = 2; i + 1 < argc; i += 2) {
    if(strcmp(argv[i], "--ch") == 0) {
      ch = atoi(argv[i + 1]);
    }
    else if(strcmp(argv[i], "--depth") == 0) {
      depth = atoi(argv[i + 1]);
    }
    else if(strcmp(argv[i], "--seeds") == 0) {
      max_seeds = static_cast<size_t>(atoi(argv[i + 1]));
    }
    else if(strcmp(argv[i], "--out") == 0) {
      out = argv[i + 1];
    }
  }
  if(ch < 0) {
    fprintf(stderr, "--ch is required\n");
    return 1;
  }
  g_ch = static_cast<uint32_t>(ch);
  const bool has_dev = (ch == 0 or ch == 2 or ch == 3 or ch == 10);
  g_out = open(out.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0644);
  void *vm = mmap(nullptr, VIS_N * sizeof(vis_t), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
  if(g_out < 0 or vm == MAP_FAILED) {
    perror("explore");
    return 1;
  }
  g_vis = static_cast<vis_t *>(vm);
  FILE *f = fopen(argv[1], "r");
  if(f == nullptr) {
    perror(argv[1]);
    return 1;
  }
  std::vector<model_t *> v = {new ref_model_t(g_ch), new qemu_model_t(g_ch)};
#ifdef WITH_RTL
  if(has_dev) {
    v.push_back(new rtl_model_t(g_ch));
  }
#endif
  if(has_dev) {
    v.push_back(new mame_model_t(g_ch));
  }
  std::set<uint64_t> seeds;
  /* read the trace: records of the channel, each with its indented sub-records */
  std::vector<std::string> recs;
  std::vector<size_t> nos;
  std::string l;
  char buf[1 << 14];
  size_t lineno = 0;
  auto flush_event = [&](void) {
    if(recs.empty()) {
      return;
    }
    const std::string &h = recs[0];
    ev_t ev;
    ev.k = h[0];
    ev.line = nos[0];
    unsigned c = 0, a = 0, b2 = 0, d = 0;
    unsigned long long t = 0;
    if(ev.k == 'W' or ev.k == 'R') {
      sscanf(h.c_str() + 2, "%u %llu %x %u %x", &c, &t, &a, &b2, &d);
      ev.off = a;
      ev.size = b2;
      ev.v = d;
    }
    else if(ev.k == 'S') {
      sscanf(h.c_str() + 2, "%u %llu %x", &c, &t, &a);
      ev.v = a;
    }
    else if(ev.k == 'X') {
      sscanf(h.c_str() + 2, "%u %llu", &c, &t);
    }
    else if(ev.k == 'P') {
      sscanf(h.c_str() + 2, "%u %llu %u %u", &c, &t, &a, &b2);
      ev.off = a;
      ev.v = b2;
    }
    ev.t = t;
    for(size_t i = 1; i < recs.size(); i++) {
      const std::string &s = recs[i];
      sub_t sb;
      if(s.compare(0, 3, " d<") == 0) {
	sb.k = 'D';
	sscanf(s.c_str() + 3, "%u %u %u", &sb.a, &sb.b, &sb.c);
      }
      else if(s.compare(0, 3, " d>") == 0) {
	sb.k = 'E';
	sscanf(s.c_str() + 3, "%u", &sb.a);
      }
      else if(s.compare(0, 2, " s") == 0) {
	sb.k = 's';
	sscanf(s.c_str() + 2, "%x", &sb.a);
      }
      else if(s.compare(0, 2, " x") == 0) {
	sb.k = 'x';
      }
      else if(s.compare(0, 2, " c") == 0) {
	sb.k = 'c';
	sb.a = (s.find("stop") != std::string::npos) ? 1 : 0;
      }
      else {
	continue;
      }
      ev.subs.push_back(sb);
    }
    recs.clear();
    nos.clear();
    if(c != g_ch) {
      return;
    }
    /* a seed: the state before this event, if the guest's time moved, the
     * models agree there, and it is new */
    static uint64_t last_t = ~0ull;
    /* (not before the guest has set CommandPtr: the channel would run over
     * memory the trace never showed, all zeros here) */
    if(t != last_t and g_last_ptr != 0 and seeds.size() < max_seeds) {
      uint32_t z[4] = {0, 0, 0, 0};
      const bool agree = differ(v, z, 0).empty();
      const uint64_t k = key(v);
      if(agree and seeds.insert(k).second) {
	g_seed = seeds.size();
	g_seed_line = ev.line;
	fflush(nullptr);
	const pid_t pid = fork();
	if(pid == 0) {
	  for(model_t *m : v) {
	    m->free_mode = true;
	  }
	  visit(k, depth);
	  explore(v, depth, has_dev);
	  _exit(0);
	}
	int st;
	waitpid(pid, &st, 0);
	fprintf(stderr, "seed %zu at line %zu explored\n", g_seed, ev.line);
      }
    }
    last_t = t;
    if(ev.k == 'W' and ev.off == 0 and ev.size == 4 and g_ctl_seen.size() < 8 and
       std::find(g_ctl_seen.begin(), g_ctl_seen.end(), ev.v) == g_ctl_seen.end()) {
      g_ctl_seen.push_back(ev.v);
    }
    if(ev.k == 'W' and ev.off == 0xc) {
      g_last_ptr = ev.v;
    }
    uint32_t ret[4];
    for(size_t i = 0; i < v.size(); i++) {
      v[i]->apply(ev, &ret[i]);
    }
  };
  while(fgets(buf, sizeof(buf), f)) {
    l += buf;
    if(l.empty() or l.back() != '\n') {
      continue;
    }
    l.pop_back();
    lineno++;
    if(l.empty()) {
      l.clear();
      continue;
    }
    if(l[0] == 'G' or l[0] == 'M') {
      flush_event();
      char *e = nullptr;
      const uint32_t a = static_cast<uint32_t>(strtoul(l.c_str() + 2, &e, 10));
      const char *h = e + 1;
      uint32_t i = 0;
      for(; h[0] and h[1]; h += 2, i++) {
	for(model_t *m : v) {
	  m->mem_wr(a + i, static_cast<uint8_t>(hexv(h[0]) << 4 | hexv(h[1])));
	}
      }
      if(a < 0x10000000u) {
	for(uint32_t x = 0; x < i; x += 16) {
	  g_lines.insert((a + x) & ~15u);
	}
      }
    }
    else if(l[0] == ' ') {
      recs.push_back(l);
      nos.push_back(lineno);
    }
    else if(l[0] == 'I') {
      flush_event();
    }
    else {
      flush_event();
      recs.push_back(l);
      nos.push_back(lineno);
    }
    l.clear();
  }
  flush_event();
  fprintf(stderr, "%zu seeds\n", seeds.size());
  return 0;
}
