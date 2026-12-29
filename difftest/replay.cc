/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 David Sheffield.  GPL because it links powermac-sim's
 * GPL board models. */
/* replay: feed a DBDMA input trace (ppc_iss --mac --dbdma-trace, see
 * dbdma_trace.hh) to several DBDMA models and report where they part ways.
 *
 * The reference is powermac-sim's own channel (mac_dbdma_t), replayed on
 * its own board; it must agree with the recording
 * exactly, which checks the trace and this harness.  Each other model gets
 * the same CPU accesses, device status changes and device transfers, and
 * after every event is compared with the reference on
 *   read    a CPU register read's value (what the guest would have seen)
 *   pull    a drain's byte count
 *   device  the model did not ask its device for the transfer the reference
 *           did (or asked for another)
 *   irq     whether the channel interrupted before its next event
 *   mem     the descriptor memory the channels write (status, resCount, quads)
 *   status  the channel's status register, read or not (the quietest)
 * Usage: replay TRACE [--max-show N] [--only CH] */
#include "models.hh"
#ifdef WITH_RTL
#include "rtl_model.hh"
#endif
#include "mame_model.hh"

/* ---------------------------------------------------------------- driver */

struct tally_t {
  std::map<std::string, uint64_t> n;
  std::vector<std::string> shown;
  size_t first_line = 0;
};

static unsigned max_show = 8;

static void note(tally_t &t, const char *cat, const ev_t &ev, const std::string &what) {
  if(t.n.empty()) {
    t.first_line = ev.line;
  }
  t.n[cat]++;
  if(t.shown.size() < max_show) {
    t.shown.push_back(std::string(cat) + " @line " + std::to_string(ev.line) + " [" + ev.text + "]: " + what);
  }
}

static int hexv(char c) {
  return (c <= '9') ? (c - '0') : (c - 'a' + 10);
}

int main(int argc, char **argv) {
  if(argc < 2) {
    fprintf(stderr, "usage: %s TRACE [--max-show N] [--only CH]\n", argv[0]);
    return 1;
  }
  int only = -1;
  for(int i = 2; i + 1 < argc; i += 2) {
    if(strcmp(argv[i], "--max-show") == 0) {
      max_show = static_cast<unsigned>(atoi(argv[i + 1]));
    }
    else if(strcmp(argv[i], "--only") == 0) {
      only = atoi(argv[i + 1]);
    }
  }
  FILE *f = fopen(argv[1], "r");
  if(f == nullptr) {
    perror(argv[1]);
    return 1;
  }
  /* per channel: the models (0 = reference), their tallies, the lines watched */
  std::map<uint32_t, std::vector<model_t *>> models;
  std::map<uint32_t, std::vector<tally_t>> tallies;
  std::map<uint32_t, bool> irq_expected;
  std::map<uint32_t, uint64_t> events;
  std::set<uint32_t> lines;   /* 16-byte lines of watched pages, RAM only */
  std::vector<std::pair<uint32_t, std::vector<uint8_t>>> mem_log;   /* writes for channels not yet seen */
  auto get = [&](uint32_t ch) -> std::vector<model_t *> & {
    auto it = models.find(ch);
    if(it == models.end()) {
      std::vector<model_t *> v = {new ref_model_t(ch), new qemu_model_t(ch)};
#ifdef WITH_RTL
      if(ch == 0 or ch == 2 or ch == 3 or ch == 10) {
	v.push_back(new rtl_model_t(ch));
      }
#endif
      if(ch == 0 or ch == 2 or ch == 3 or ch == 10) {
	v.push_back(new mame_model_t(ch));
      }
      for(auto &w : mem_log) {
	for(model_t *m : v) {
	  for(size_t i = 0; i < w.second.size(); i++) {
	    m->mem_wr(w.first + static_cast<uint32_t>(i), w.second[i]);
	  }
	}
      }
      tallies[ch].resize(v.size());
      it = models.emplace(ch, v).first;
    }
    return it->second;
  };
  auto memwrite = [&](uint32_t a, const std::vector<uint8_t> &bytes) {
    mem_log.emplace_back(a, bytes);
    for(auto &p : models) {
      for(model_t *m : p.second) {
	for(size_t i = 0; i < bytes.size(); i++) {
	  m->mem_wr(a + static_cast<uint32_t>(i), bytes[i]);
	}
      }
    }
  };
  /* check the interrupt expectation of a channel's last event */
  auto irq_check = [&](uint32_t ch, const ev_t &ev) {
    std::vector<model_t *> &v = models[ch];
    const bool exp = irq_expected[ch];
    for(size_t i = 0; i < v.size(); i++) {
      const bool got = v[i]->take_irqs() != 0;
      if(got != exp) {
	note(tallies[ch][i], "irq", ev, std::string(got ? "interrupted" : "no interrupt") +
	     ", recorded " + (exp ? "an interrupt" : "none") + " (after the channel's previous event)");
      }
    }
    irq_expected[ch] = false;
  };
  /* a difference in a line or the status is noted when it appears, not
   * again while it lasts */
  std::map<std::pair<uint32_t, size_t>, std::set<uint32_t>> differing;
  std::map<std::pair<uint32_t, size_t>, bool> stat_differing;
  auto compare_state = [&](uint32_t ch, const ev_t &ev) {
    std::vector<model_t *> &v = models[ch];
    for(size_t i = 1; i < v.size(); i++) {
      tally_t &ty = tallies[ch][i];
      const bool sd = v[i]->status() != v[0]->status();
      bool &was = stat_differing[{ch, i}];
      if(sd and not was) {
	char m[96];
	snprintf(m, sizeof(m), "status %04x, reference %04x", v[i]->status(), v[0]->status());
	note(ty, "status", ev, m);
      }
      was = sd;
      std::set<uint32_t> &dl = differing[{ch, i}];
      for(uint32_t ln : lines) {
	bool d = false;
	for(uint32_t k = 0; k < 16; k++) {
	  d = d or (v[i]->mem_rd(ln + k) != v[0]->mem_rd(ln + k));
	}
	if(not d) {
	  dl.erase(ln);
	  continue;
	}
	if(dl.count(ln)) {
	  continue;
	}
	dl.insert(ln);
	char m[160];
	int n = snprintf(m, sizeof(m), "line %08x:", ln);
	for(uint32_t k = 0; k < 16; k++) {
	  n += snprintf(m + n, sizeof(m) - n, "%s%02x", (k % 4) ? "" : " ", v[i]->mem_rd(ln + k));
	}
	n += snprintf(m + n, sizeof(m) - n, " vs");
	for(uint32_t k = 0; k < 16; k++) {
	  n += snprintf(m + n, sizeof(m) - n, "%s%02x", (k % 4) ? "" : " ", v[0]->mem_rd(ln + k));
	}
	note(ty, "mem", ev, m);
      }
    }
  };
  std::vector<char> lbuf(1 << 16);
  std::string pending_line;
  size_t lineno = 0, pending_no = 0;
  auto next_line = [&](std::string &out, size_t &no) -> bool {
    if(not pending_line.empty()) {
      out.swap(pending_line);
      pending_line.clear();
      no = pending_no;
      return true;
    }
    std::string l;
    while(fgets(lbuf.data(), static_cast<int>(lbuf.size()), f)) {
      l += lbuf.data();
      if(not l.empty() and l.back() == '\n') {
	break;
      }
    }
    if(l.empty()) {
      return false;
    }
    if(l.back() == '\n') {
      l.pop_back();
    }
    out.swap(l);
    no = ++lineno;
    return true;
  };
  std::string l;
  size_t no;
  std::map<uint32_t, ev_t> last_ev;
  while(next_line(l, no)) {
    if(l.empty()) {
      continue;
    }
    if(l[0] == 'G' or l[0] == 'M') {
      char *e = nullptr;
      const uint32_t a = static_cast<uint32_t>(strtoul(l.c_str() + 2, &e, 10));
      const char *h = e + 1;
      std::vector<uint8_t> bytes;
      for(; h[0] and h[1]; h += 2) {
	bytes.push_back(static_cast<uint8_t>(hexv(h[0]) << 4 | hexv(h[1])));
      }
      if(in_ram(a)) {
	for(uint32_t x = 0; x < bytes.size(); x += 16) {
	  lines.insert((a + x) & ~15u);
	}
      }
      memwrite(a, bytes);
      continue;
    }
    if(l[0] == 'I') {
      unsigned ch;
      if(sscanf(l.c_str(), "I %u", &ch) == 1) {
	irq_expected[ch] = true;
      }
      continue;
    }
    if(l[0] == ' ') {
      continue;   /* (a sub-record with no event: none expected) */
    }
    ev_t ev;
    ev.k = l[0];
    ev.line = no;
    ev.text = l;
    unsigned long long t = 0;
    unsigned ch = 0, a = 0, b2 = 0, c = 0;
    switch(ev.k)
      {
      case 'W': case 'R':
	sscanf(l.c_str() + 2, "%u %llu %x %u %x", &ch, &t, &a, &b2, &c);
	ev.off = a;
	ev.size = b2;
	ev.v = c;
	break;
      case 'S':
	sscanf(l.c_str() + 2, "%u %llu %x", &ch, &t, &a);
	ev.v = a;
	break;
      case 'X':
	sscanf(l.c_str() + 2, "%u %llu", &ch, &t);
	break;
      case 'P':
	sscanf(l.c_str() + 2, "%u %llu %u %u", &ch, &t, &a, &b2);
	ev.off = a;
	ev.v = b2;
	break;
      default:
	fprintf(stderr, "line %zu: unknown record %s\n", no, l.c_str());
	continue;
      }
    ev.ch = ch;
    ev.t = t;
    std::string s;
    size_t sno;
    while(next_line(s, sno)) {
      if(s.empty() or s[0] != ' ') {
	pending_line = s;
	pending_no = sno;
	break;
      }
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
    if(only >= 0 and static_cast<int>(ch) != only) {
      continue;
    }
    std::vector<model_t *> &v = get(ch);
    /* compare at time boundaries only: events at one instant (a drain's
     * pulls, a device's bursts) may order their side effects differently
     * without the guest seeing it */
    const bool boundary = last_ev.count(ch) == 0 or last_ev[ch].t != ev.t;
    if(last_ev.count(ch) and boundary) {
      irq_check(ch, last_ev[ch]);
      compare_state(ch, last_ev[ch]);
    }
    last_ev[ch] = ev;
    events[ch]++;
    std::vector<uint32_t> ret(v.size(), 0);
    for(size_t i = 0; i < v.size(); i++) {
      v[i]->apply(ev, &ret[i]);
    }
    for(size_t i = 0; i < v.size(); i++) {
      tally_t &ty = tallies[ch][i];
      for(const std::string &e : v[i]->errs) {
	note(ty, "device", ev, e);
      }
      if(ev.k == 'R' and ret[i] != ev.v) {
	char m[96];
	snprintf(m, sizeof(m), "read %x, recorded %x", ret[i], ev.v);
	note(ty, "read", ev, m);
      }
      if(ev.k == 'P' and ret[i] != ev.v) {
	note(ty, "pull", ev, "took " + std::to_string(ret[i]) + ", recorded " + std::to_string(ev.v));
      }
    }
  }
  for(auto &p : last_ev) {
    irq_check(p.first, p.second);
    compare_state(p.first, p.second);
  }
  for(auto &p : models) {
    printf("channel %u: %" PRIu64 " events\n", p.first, events[p.first]);
    for(size_t i = 0; i < p.second.size(); i++) {
      tally_t &ty = tallies[p.first][i];
      printf("  %-5s", p.second[i]->name());
      if(ty.n.empty()) {
	printf(" agrees\n");
	continue;
      }
      printf(" first difference at line %zu;", ty.first_line);
      for(auto &c : ty.n) {
	printf(" %s %" PRIu64, c.first.c_str(), c.second);
      }
      printf("\n");
      for(const std::string &s : ty.shown) {
	printf("      %s\n", s.c_str());
      }
    }
  }
  return 0;
}
