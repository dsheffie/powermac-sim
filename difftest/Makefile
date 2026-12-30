# SPDX-License-Identifier: BSD-3-Clause
# Copyright (c) 2026 David Sheffield
# difftest/replay: DBDMA trace replay against several models (replay.cc).
# Needs the powermac-sim objects (make in ..) built against $(SOM).
SOM ?= ../../somerset
CXX = clang++-16
CC = clang-16
CXXFLAGS = -O2 -g -std=c++14 -I. -I.. -Iqemu -I$(SOM) -I$(SOM)/softfloat/source/include -DFP_FLUSH_TO_ZERO
OBJ = $(filter-out ../obj/iss_main.o ../obj/mac_platform.o ../obj/gdb_stub.o, $(wildcard ../obj/*.o))

KANSAS ?= ../../kansas-split
VLT = /home/dsheffie/local/share/verilator/include
RTLFLAGS = -DWITH_RTL -I$(KANSAS)/tb/obj_dbdma -I$(VLT) -I$(VLT)/vltstd
RTLOBJ = $(KANSAS)/tb/obj_dbdma/Vdbdma_engine__ALL.a $(KANSAS)/tb/verilated.o

all: replay explore

# the same, with Kansas's dbdma_engine.sv (already Verilated in $(KANSAS)/tb) as a third model
rtl: replay_rtl explore_rtl

replay_rtl: replay.cc models.hh rtl_model.hh mame_model.hh qemu_glue.o mame_glue.o $(OBJ)
	$(CXX) -flto $(CXXFLAGS) $(RTLFLAGS) -o $@ replay.cc qemu_glue.o mame_glue.o $(OBJ) $(RTLOBJ) $(SOM)/softfloat/build/Linux-x86_64-GCC/softfloat.a -lcapstone -lboost_program_options -lboost_serialization -lpthread

explore_rtl: explore.cc models.hh rtl_model.hh mame_model.hh qemu_glue.o mame_glue.o $(OBJ)
	$(CXX) -flto $(CXXFLAGS) $(RTLFLAGS) -o $@ explore.cc qemu_glue.o mame_glue.o $(OBJ) $(RTLOBJ) $(SOM)/softfloat/build/Linux-x86_64-GCC/softfloat.a -lcapstone -lboost_program_options -lboost_serialization -lpthread

replay: replay.o qemu_glue.o mame_glue.o $(OBJ)
	$(CXX) -flto -o $@ $^ $(SOM)/softfloat/build/Linux-x86_64-GCC/softfloat.a -lcapstone -lboost_program_options -lboost_serialization -lpthread

replay.o: replay.cc models.hh mame_model.hh ../mac_board.hh ../dbdma_trace.hh qemu_glue.h
	$(CXX) $(CXXFLAGS) -c $< -o $@

explore: explore.o qemu_glue.o mame_glue.o $(OBJ)
	$(CXX) -flto -o $@ $^ $(SOM)/softfloat/build/Linux-x86_64-GCC/softfloat.a -lcapstone -lboost_program_options -lboost_serialization -lpthread

explore.o: explore.cc models.hh mame_model.hh ../mac_board.hh qemu_glue.h
	$(CXX) $(CXXFLAGS) -c $< -o $@

mame_glue.o: mame_glue.cc mame_glue.hh mame/dbdma.cpp mame/dbdma.h mame/emu.h
	$(CXX) -O2 -g -std=c++17 -I. -Imame -c $< -o $@

qemu_glue.o: qemu_glue.c qemu/mac_dbdma.c qemu/hw/ppc/mac_dbdma.h qemu_glue.h
	$(CC) -O2 -g -std=gnu11 -I. -Iqemu -c $< -o $@

clean:
	rm -f replay explore replay_rtl explore_rtl *.o

# MACE / ESCC / SWIM3 trace replay (ppc_iss --gcdev-trace)
gcdev_replay: gcdev_replay.cc ../mac_board.hh ../gcdev_trace.hh $(OBJ)
	$(CXX) -flto $(CXXFLAGS) -o $@ gcdev_replay.cc $(OBJ) $(SOM)/softfloat/build/Linux-x86_64-GCC/softfloat.a -lcapstone -lboost_program_options -lboost_serialization -lpthread
