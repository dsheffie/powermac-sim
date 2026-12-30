/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026 David Sheffield (see THIRD_PARTY.md). */
#include <cstdio>
#include <iostream>
#include <string>
#include <boost/program_options.hpp>

#include "iss_platform.hh"
#include "interpret.hh"
#include "mac_board.hh"
#include "mac_sst1.hh"

/* ppc_iss's Power Macintosh platform (somerset iss_platform.hh): --mac boots
 * the 8600's Old World ROM on mac_board_t, with its disks, NVRAM, input, sound
 * and the optional SST-1 card.  Moved here from somerset's iss_main.cc. */

class mac_platform_t : public iss_platform_t {
  std::string mac_rom, cdr, hd, input, fbdump, nvram, snd_wav, sst1_dump, scsi_log, dbdma_trace, gcdev_trace;
  bool snd_paced = false, mouse_rel = false, scsi_fsm = false, sst1 = false;
  uint32_t icnt_shift = 4;
  uint64_t scsi_irq_delay_ns = 0;
  mac_board_t *mac = nullptr;
  mac_sst1_t *sst1_card = nullptr;
public:
  void add_options(boost::program_options::options_description &desc) override {
    namespace po = boost::program_options;
    desc.add_options()
      ("mac", po::value<std::string>(&mac_rom), "boot a Power Macintosh 8600 from this 4MB Old World ROM (no ELF)")
      ("cdr", po::value<std::string>(&cdr), "--mac: a CD-ROM image on the external SCSI bus (ID 3)")
      ("hd", po::value<std::string>(&hd), "--mac: a hard disk image (written in place) on the external SCSI bus (ID 0)")
      ("nvram", po::value<std::string>(&nvram), "--mac: the 8KB NVRAM image: read at start if it exists, written at exit")
      ("icnt-shift", po::value<uint32_t>(&icnt_shift), "--mac: one instruction takes 1 << N ns of guest time (default 4, as DingusPPC; 2 for Rhapsody's timebase calibration)")
      ("input", po::value<std::string>(&input), "--mac: a script of mouse/keyboard input (mac_board.cc input_step; may be a FIFO)")
      ("scsi-irq-delay-ns", po::value<uint64_t>(&scsi_irq_delay_ns), "--mac debug: hold each rising 53C94 interrupt this many ns")
      ("dbdma-trace", po::value<std::string>(&dbdma_trace), "--mac difftest: record every DBDMA channel's inputs to this file (dbdma_trace.hh)")
      ("gcdev-trace", po::value<std::string>(&gcdev_trace), "--mac difftest: record MACE, ESCC and SWIM3's register accesses, interrupts and I/O to this file (gcdev_trace.hh)")
      ("scsi-fsm", po::bool_switch(&scsi_fsm), "--mac: Curio's 53C94 is the state machine model (mac_53c94.hh), the RTL's reference")
      ("scsi-log", po::value<std::string>(&scsi_log), "--mac debug: write the 53C94's register accesses, interrupts, DMA and the CDBs to this file (mac_scsi.hh log_ev)")
      ("mouse-rel", po::bool_switch(&mouse_rel), "--input: move sends the pointer's motion as ADB moves, open loop (a guest without the Mac OS RawMouse global, e.g. Rhapsody)")
      ("fbdump", po::value<std::string>(&fbdump), "--mac: at exit, write the screen as a PPM")
      ("snd-wav", po::value<std::string>(&snd_wav), "--mac: write the sound output as a .wav")
      ("snd-paced", po::bool_switch(&snd_paced), "--mac: take the sound output at its sample rate (rate / 100 frames each 10ms), as the RTL sink, not the whole queue")
      ("sst1", po::bool_switch(&sst1), "--mac: a 3dfx Voodoo Graphics (SST-1) card in PCI slot A1")
      ("sst1-dump", po::value<std::string>(&sst1_dump), "--sst1: write each displayed frame to DIR/sst1_NNNN.ppm");
  }
  bool selected() const override {
    return not mac_rom.empty();
  }
  /* hard reset -- real mode, vectors at 0xfff00000, the ROM's reset vector;
   * DEC all ones (as DingusPPC) */
  bool setup(state_t *s) override {
    s->oea = true;
    s->msr = MSR_IP;
    s->dec = 0xffffffffu;
    mac = new mac_board_t(s);
    s->board = mac;
    mac->icnt_shift = icnt_shift;
    mac->snd_paced = snd_paced;
    if(not snd_wav.empty() and not mac->snd_wav_open(snd_wav)) {
      std::cerr << "ISS: cannot write " << snd_wav << "\n";
      return false;
    }
    if(not mac->load_rom(mac_rom)) {
      std::cerr << "ISS: " << mac_rom << " is not a 4MB ROM image\n";
      return false;
    }
    if(sst1) {
      sst1_card = new mac_sst1_t(mac, sst1_dump);
      mac->attach_card(sst1_card);
    }
    if(not mac->attach_cdrom(cdr)) {
      std::cerr << "ISS: cannot open CD-ROM image " << cdr << "\n";
      return false;
    }
    if(not hd.empty() and not mac->attach_hd(hd)) {
      std::cerr << "ISS: cannot open hard disk image " << hd << "\n";
      return false;
    }
    /* both ports to stdout: A is Open Firmware's ttya, B AIX's console */
    mac->serial_out = [](int ch, uint8_t v) {
      (void)ch;
      fputc(v, stdout);
      fflush(stdout);
    };
    if(not nvram.empty() and not mac->nvram_open(nvram)) {
      std::cerr << "ISS: cannot read NVRAM image " << nvram << "\n";
      return false;
    }
    mac->host_mouse_rel(mouse_rel);
    if(scsi_fsm) {
      if(scsi_irq_delay_ns) {
	std::cerr << "ISS: --scsi-irq-delay-ns needs the other 53C94 model\n";
	return false;
      }
      mac->scsi_fsm();
    }
    mac->scsi_irq_delay(scsi_irq_delay_ns);
    if(not dbdma_trace.empty() and not mac->dbdma_trace_open(dbdma_trace)) {
      std::cerr << "ISS: cannot open " << dbdma_trace << "\n";
      return false;
    }
    if(not gcdev_trace.empty() and not mac->gcdev_trace_open(gcdev_trace)) {
      std::cerr << "ISS: cannot open " << gcdev_trace << "\n";
      return false;
    }
    if(not scsi_log.empty() and not mac->scsi_log_open(scsi_log)) {
      std::cerr << "ISS: cannot open " << scsi_log << "\n";
      return false;
    }
    if(not input.empty() and not mac->input_open(input)) {
      std::cerr << "ISS: cannot open input script " << input << "\n";
      return false;
    }
    s->pc = mac_board_t::RESET_PC;
    return true;
  }
  void after_step(state_t *s, bool insn) override {
    if(not mac) {
      return;
    }
    mac->after_insn(insn, s->sync_exc);
    if(s->icnt >= mac->input_wake) {
      mac->input_step();
    }
  }
  void finish(state_t *s) override {
    if(not mac) {
      return;
    }
    mac->report();
    if(not fbdump.empty()) {
      mac->fb_dump(fbdump.c_str());
    }
    mac->nvram_save();
    delete mac;
    delete sst1_card;
    mac = nullptr;
    s->board = nullptr;
  }
};

iss_platform_t *iss_platform() {
  static mac_platform_t plat;
  return &plat;
}
