# SPDX-License-Identifier: BSD-3-Clause
# Copyright (c) 2026 David Sheffield
# powermac-sim: the Power Macintosh platform for somerset's ISS.
#   make            -> ppc_iss, somerset's ISS with the Mac board (--mac)
# SOM is a somerset checkout (default: a sibling); its ISS sources are built
# here with its own machine.vh flags (iss_flags.mk), so state_t matches.
SOM ?= ../somerset
UNAME_S = $(shell uname -s)

ifeq ($(UNAME_S),Linux)
	CXX = clang++-16 -flto
	MAKE = make
	EXTRA_LD = -lcapstone -lboost_program_options -lboost_serialization
endif
ifeq ($(UNAME_S),Darwin)
	CXX = clang++ -I/opt/local/include -flto
	EXTRA_LD = -L/opt/local/lib -lboost_program_options-mt -lboost_serialization-mt -lcapstone
endif

OPT = -O3 -g -std=c++14
CXXFLAGS = $(OPT) -I. -I$(SOM) -I$(SOM)/softfloat/source/include
LIBS = $(EXTRA_LD) -lpthread
ifneq ($(MAKECMDGOALS),clean)
ifeq ($(wildcard $(SOM)/iss_flags.mk),)
$(error SOM=$(SOM) is not a somerset checkout with iss_flags.mk)
endif
include $(SOM)/iss_flags.mk
endif

SF_BUILD = $(SOM)/softfloat/build/Linux-x86_64-GCC
SF_LIB   = $(SF_BUILD)/softfloat.a

# somerset's ISS (built from $(SOM)) and this platform
SOM_SRC = iss_main.cc gdb_stub.cc interpret.cc fp_iss.cc disassemble.cc loadelf.cc helper.cc sparse_mem.cc
MAC_SRC = mac_platform.cc mac_board.cc mac_cuda.cc mac_dbdma.cc mac_scsi.cc mac_53c94.cc mac_control.cc mac_swim3.cc mac_mace.cc mac_escc.cc mac_sst1.cc
OBJ = $(addprefix obj/,$(SOM_SRC:.cc=.o) $(MAC_SRC:.cc=.o) sst1ref.o)

.DEFAULT_GOAL := ppc_iss
.PHONY : clean

ppc_iss : $(OBJ) $(SF_LIB)
	$(CXX) -o $@ $(OBJ) $(SF_LIB) $(LIBS)

$(SF_LIB):
	$(MAKE) -C $(SF_BUILD)

obj/%.o: $(SOM)/%.cc $(SOM)/machine.vh | obj
	$(CXX) -MMD $(CXXFLAGS) -c $< -o $@

obj/%.o: %.cc $(SOM)/machine.vh | obj
	$(CXX) -MMD $(CXXFLAGS) -c $< -o $@

# the reference model of the 3dfx SST-1 (git submodule ./sst1ref), --sst1's card
obj/sst1ref.o: sst1ref/sst1ref.c | obj
	$(CC) -O2 -std=c99 -c $< -o $@

obj:
	mkdir -p obj

-include $(OBJ:.o=.d)

clean:
	rm -rf obj ppc_iss
