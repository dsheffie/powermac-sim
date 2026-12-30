/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 David Sheffield.  GPL because it links powermac-sim's
 * GPL board models. */
/* gcdev_replay: feed a MACE / ESCC / SWIM3 trace (ppc_iss --mac
 * --gcdev-trace, see ../gcdev_trace.hh) to a set of device models and report
 * where what they do differs from the recording.
 *
 * The inputs are the R, W, X and D records: each is applied at its time
 * (the board's clock is moved to it first, running every timer that falls
 * due on the way, as after_insn would).  The models' answers are checked
 * against the recording:
 *   read    a register read's value
 *   dma     a MACE transfer's byte count
 *   out     the interrupt edges (I), transmitted bytes (T) and MACE's DMA
 *           requests (Q) since the last input, in order
 * The models are reached through gcdev_models_t, so another implementation
 * of the three devices can be dropped in beside ref_models_t (the
 * powermac-sim models themselves, which must reproduce their own recording
 * exactly: that checks the trace and this harness).
 *
 * Usage: gcdev_replay TRACE|- [--max-show N] [--only mace|escc|swim3] */
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <string>
#include <vector>
#include "mac_board.hh"
#include "mac_escc.hh"
#include "mac_mace.hh"
#include "mac_swim3.hh"
#include "sparse_mem.hh"
#include "interpret.hh"

/* what a model reports back: one line in the trace's own output format,
 * without the time (I dev level / T ch v / Q) */
typedef std::function<void(const std::string &)> out_fn_t;

/* the three devices, as the board's gc_ld / gc_st and its wiring see them.
 * reg is the register index the board computed (for the ESCC, MacRISC order) */
class gcdev_models_t {
public:
  virtual ~gcdev_models_t() {}
  virtual const char *name() const = 0;
  virtual uint8_t read(const std::string &dev, uint32_t reg) = 0;
  virtual void write(const std::string &dev, uint32_t reg, uint8_t v) = 0;
  virtual void rx(int ch, uint8_t v) = 0;
  /* MACE on its DMA channels: to = transmit, else receive */
  virtual int dma(bool to, int len) = 0;
  /* the board whose clock and timers the models run on */
  virtual mac_board_t *board() = 0;
  virtual state_t *state() = 0;
  out_fn_t out;
};

/* powermac-sim's own models, on a board of their own */
class ref_models_t : public gcdev_models_t {
public:
  ref_models_t() {
    mem = new sparse_mem();
    s = new state_t(*mem);
    b = new mac_board_t(s);
    mace = new mac_mace_t();
    escc = new mac_escc_t();
    swim3 = new mac_swim3_t(b, SWIM3_IRQ);
    mace->tx_drq = [this]() {
      out("Q");
    };
    escc->tx = [this](int ch, uint8_t v) {
      char buf[32];
      snprintf(buf, sizeof(buf), "T %x %x", ch, v);
      out(buf);
    };
    escc->irq = [this](int ch, bool level) {
      out(std::string("I ") + (ch == 0 ? "escca" : "esccb") + (level ? " 1" : " 0"));
    };
    b->gc_irq_tap = [this](uint32_t bit, bool level) {
      if(bit == SWIM3_IRQ) {
	out(std::string("I swim3") + (level ? " 1" : " 0"));
      }
    };
  }
  const char *name() const override {
    return "ref";
  }
  uint8_t read(const std::string &dev, uint32_t reg) override {
    if(dev == "mace") {
      return mace->read(static_cast<uint8_t>(reg));
    }
    if(dev == "escc") {
      return escc->read(static_cast<uint8_t>(reg));
    }
    return swim3->read(static_cast<uint8_t>(reg));
  }
  void write(const std::string &dev, uint32_t reg, uint8_t v) override {
    if(dev == "mace") {
      mace->write(static_cast<uint8_t>(reg), v);
    }
    else if(dev == "escc") {
      escc->write(static_cast<uint8_t>(reg), v);
    }
    else {
      swim3->write(static_cast<uint8_t>(reg), v);
    }
  }
  void rx(int ch, uint8_t v) override {
    escc->rx_push(ch, v);
  }
  int dma(bool to, int len) override {
    std::vector<uint8_t> buf(static_cast<size_t>(len));
    return to ? mace->xfer_to(buf.data(), len) : mace->xfer_from(buf.data(), len);
  }
  mac_board_t *board() override {
    return b;
  }
  state_t *state() override {
    return s;
  }
private:
  static const uint32_t SWIM3_IRQ = 1u << 0x13;   /* as mac_board_t wires it */
  sparse_mem *mem;
  state_t *s;
  mac_board_t *b;
  mac_mace_t *mace;
  mac_escc_t *escc;
  mac_swim3_t *swim3;
};

/* move a board's clock to instruction count target, running each timer at
 * the count after_insn would: (due >> shift) + 2, the first instruction end
 * whose count before it reaches process_events's max_cycles */
static void advance(gcdev_models_t *md, uint64_t target) {
  mac_board_t *b = md->board();
  state_t *s = md->state();
  for(int guard = 0; guard < 1000000; guard++) {
    const uint64_t due = b->next_due();
    if(due == 0) {
      break;
    }
    const uint64_t at = (due >> b->icnt_shift) + 2;
    if(at > target) {
      break;
    }
    if(at > s->icnt) {
      s->icnt = at;
    }
    b->after_insn(true, false);
    if(b->next_due() == due) {
      /* not run (max_cycles still ahead): one more instruction */
      s->icnt++;
      if(s->icnt > target) {
	break;
      }
      b->after_insn(true, false);
    }
  }
  if(target > s->icnt) {
    s->icnt = target;
  }
  b->after_insn(true, false);
}

struct tally_t {
  std::map<std::string, uint64_t> n;
  std::vector<std::string> shown;
};

int main(int argc, char **argv) {
  if(argc < 2) {
    fprintf(stderr, "usage: %s TRACE [--max-show N] [--only mace|escc|swim3]\n", argv[0]);
    return 1;
  }
  unsigned max_show = 8;
  std::string only;
  for(int i = 2; i + 1 < argc; i += 2) {
    if(strcmp(argv[i], "--max-show") == 0) {
      max_show = static_cast<unsigned>(atoi(argv[i + 1]));
    }
    else if(strcmp(argv[i], "--only") == 0) {
      only = argv[i + 1];
    }
  }
  /* "-": the trace on stdin (zstdcat t.gct.zst | gcdev_replay -) */
  FILE *f = (strcmp(argv[1], "-") == 0) ? stdin : fopen(argv[1], "r");
  if(f == nullptr) {
    fprintf(stderr, "cannot open %s\n", argv[1]);
    return 1;
  }
  std::vector<gcdev_models_t *> models = {new ref_models_t()};
  std::vector<std::deque<std::string>> got(models.size());
  std::vector<tally_t> tally(models.size());
  for(size_t m = 0; m < models.size(); m++) {
    models[m]->out = [&got, m](const std::string &o) {
      got[m].push_back(o);
    };
  }
  std::deque<std::string> want;
  uint64_t n_in = 0, lineno = 0;
  uint32_t shift = 4;
  char line[512];
  auto note = [&](size_t m, const char *cat, const std::string &what) {
    tally[m].n[cat]++;
    if(tally[m].shown.size() < max_show) {
      tally[m].shown.push_back(std::string(cat) + " @line " + std::to_string(lineno) + ": " + what);
    }
  };
  /* the outputs since the last input must match the recording's, in order */
  auto check_out = [&]() {
    for(size_t m = 0; m < models.size(); m++) {
      if(got[m] != want) {
	std::string w, g;
	for(const std::string &x : want) {
	  w += "[" + x + "]";
	}
	for(const std::string &x : got[m]) {
	  g += "[" + x + "]";
	}
	note(m, "out", "want " + w + " got " + g);
      }
      got[m].clear();
    }
    want.clear();
  };
  while(fgets(line, sizeof(line), f)) {
    lineno++;
    char k = line[0];
    char a[32] = {0}, b2[32] = {0};
    unsigned long long t = 0;
    unsigned x = 0, y = 0, z = 0;
    if(k == 'H') {
      sscanf(line, "H shift %x", &shift);
      for(gcdev_models_t *md : models) {
	md->board()->icnt_shift = shift;
      }
      continue;
    }
    /* outputs: queue the recording's, in the models' format */
    if(k == 'I') {
      sscanf(line, "I %31s %llx %x", a, &t, &x);
      if(only.empty() or strncmp(a, only.c_str(), only.size()) == 0) {
	for(gcdev_models_t *md : models) {
	  advance(md, t >> shift);
	}
	want.push_back(std::string("I ") + a + (x ? " 1" : " 0"));
      }
      continue;
    }
    if(k == 'T') {
      sscanf(line, "T %x %llx %x", &x, &t, &y);
      if(only.empty() or only == "escc") {
	for(gcdev_models_t *md : models) {
	  advance(md, t >> shift);
	}
	char buf[32];
	snprintf(buf, sizeof(buf), "T %x %x", x, y);
	want.push_back(buf);
      }
      continue;
    }
    if(k == 'Q') {
      if(only.empty() or only == "mace") {
	want.push_back("Q");
      }
      continue;
    }
    /* inputs */
    if(k == 'R' or k == 'W') {
      sscanf(line, "%c %31s %llx %x %x %x", &k, a, &t, &x, &y, &z);
      if(not only.empty() and only != a) {
	continue;
      }
    }
    else if(k == 'X') {
      sscanf(line, "X %x %llx %x", &x, &t, &y);
      if(not only.empty() and only != "escc") {
	continue;
      }
    }
    else if(k == 'D') {
      sscanf(line, "D %31s %llx %x %x", b2, &t, &x, &y);
      if(not only.empty() and only != "mace") {
	continue;
      }
    }
    else {
      continue;
    }
    n_in++;
    for(gcdev_models_t *md : models) {
      advance(md, t >> shift);
    }
    check_out();
    for(size_t m = 0; m < models.size(); m++) {
      gcdev_models_t *md = models[m];
      char buf[96];
      if(k == 'R') {
	const uint8_t v = md->read(a, y);
	if(v != z) {
	  snprintf(buf, sizeof(buf), "%s reg %x: want %02x got %02x", a, y, z, v);
	  note(m, "read", buf);
	}
      }
      else if(k == 'W') {
	md->write(a, y, static_cast<uint8_t>(z));
      }
      else if(k == 'X') {
	md->rx(static_cast<int>(x), static_cast<uint8_t>(y));
      }
      else {
	const int g = md->dma(strcmp(b2, "to") == 0, static_cast<int>(x));
	if(g != static_cast<int>(y)) {
	  snprintf(buf, sizeof(buf), "%s len %x: want %x got %x", b2, x, y, g);
	  note(m, "dma", buf);
	}
      }
    }
  }
  check_out();
  if(f != stdin) {
    fclose(f);
  }
  printf("%s: %" PRIu64 " inputs\n", argv[1], n_in);
  int rc = 0;
  for(size_t m = 0; m < models.size(); m++) {
    uint64_t total = 0;
    for(auto &kv : tally[m].n) {
      total += kv.second;
    }
    printf("  %-6s %s", models[m]->name(), total ? "DIFFERS:" : "matches");
    for(auto &kv : tally[m].n) {
      printf(" %s=%" PRIu64, kv.first.c_str(), kv.second);
    }
    printf("\n");
    for(const std::string &sh : tally[m].shown) {
      printf("    %s\n", sh.c_str());
    }
    if(total) {
      rc = 1;
    }
  }
  return rc;
}
