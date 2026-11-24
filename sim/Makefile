# This file is part of rmYamahaFM, the Yamaha FM sound chips (OPN, OPM and OPL) in SystemVerilog.
# Copyright (c) 2026 Umberto Parisi (rmonic79)
#
# rmYamahaFM is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
# License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any
# later version. It is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the
# implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
# more details: LICENSE in the root of the repository, or <https://www.gnu.org/licenses/>.
#
# A commercial license, for use without the obligations of the GPL (for example in closed-source products), is
# available from the author, who can also be contacted for other licensing needs.

# rmYamahaFM - self-contained bench of rmYM2203 (Verilator 5.x, C++17). No ROMs, no external cores, no configuration.
# The SSG is a separate repository, rmYamahaSSG_PSG, cloned beside this one (../../rmYamahaSSG_PSG).
#   make test        build and run the bench for the four models (obj_<model>/Vrm): every model runs even if an
#                    earlier one fails; the exit code is non-zero if any model has a FAIL. The Verilator build
#                    takes some minutes per model, the runs take seconds.
#   make test_2203   one model (2203, 2612, 2610, 2608)
#   make test_opl    the OPL models (YM3526 and YM3812 together, bench tb_rmopl.cpp): the numbers of the manuals and the save
#                    state on the RTL as it is (obj_opl), the recorded vectors of opl_vectors/ on the RTL built with
#                    -DRM_OPL_REF (obj_opl_ref; see docs/09-opl-behaviour.md section 11). The save state part takes a few
#                    minutes. `make test` runs it after the four models
#   make lint        Verilator --lint-only of the RTL, every model (the YM2151 too, which has no checks here), with the
#                    waivers of lint.vlt
#   make clean       remove the build directories
VERILATOR ?= verilator
RTL_DIR   := ../rtl
SSG_RTL   := ../../rmYamahaSSG_PSG/rtl/rmYM2149.sv
RTL       := $(RTL_DIR)/rmYM2203_pkg.sv $(SSG_RTL) $(RTL_DIR)/rmYM2203_fm.sv $(RTL_DIR)/rmYM2203_adpcma.sv \
             $(RTL_DIR)/rmYM2203_adpcmb.sv $(RTL_DIR)/rmYM2203_opl.sv $(RTL_DIR)/rmYM2203.sv
MODELS    := 2203 2612 2610 2608
LINT      := $(MODELS) 2151 3812 3526
VFLAGS    := --cc --exe --build -j 0 -O3 -Wall -Wno-fatal --top-module rmYM2203 --prefix Vrm -I$(RTL_DIR) lint.vlt \
             -LDFLAGS "-static -static-libgcc -static-libstdc++"

OPLFLAGS  := --cc --exe --build -j 0 -O3 -Wall -Wno-fatal --top-module rm_top_opl -I$(RTL_DIR) lint.vlt \
             -CFLAGS "-O2 -std=c++17" -LDFLAGS "-static -static-libgcc -static-libstdc++"

TESTS     := $(addprefix test_,$(MODELS))
BINS      := $(foreach m,$(MODELS),obj_$(m)/Vrm)
OPLBINS   := obj_opl/Vrm_top_opl obj_opl_ref/Vrm_top_opl

.PHONY: test build lint clean test_opl $(TESTS)
test: $(BINS) $(OPLBINS)
	@rc=0; for m in $(MODELS); do ./obj_$$m/Vrm || rc=1; done; \
	./obj_opl/Vrm_top_opl numbers || rc=1; ./obj_opl/Vrm_top_opl savestate || rc=1; \
	./obj_opl_ref/Vrm_top_opl vectors opl_vectors || rc=1; \
	if [ $$rc -ne 0 ]; then echo "make test: at least one model reports a FAIL (see above)"; fi; exit $$rc
test_opl: $(OPLBINS)
	@rc=0; ./obj_opl/Vrm_top_opl numbers || rc=1; ./obj_opl/Vrm_top_opl savestate || rc=1; \
	./obj_opl_ref/Vrm_top_opl vectors opl_vectors || rc=1; exit $$rc
$(TESTS): test_%: obj_%/Vrm
	./obj_$*/Vrm
build: $(BINS) $(OPLBINS)
obj_%/Vrm: $(RTL) tb_rmYM2203.cpp lint.vlt
	$(VERILATOR) $(VFLAGS) --Mdir obj_$* -GMODEL='"YM$*"' -CFLAGS "-O2 -std=c++17 -DMODEL=$*" $(RTL) tb_rmYM2203.cpp
obj_opl/Vrm_top_opl: $(RTL) rm_top_opl.sv tb_rmopl.cpp lint.vlt
	$(VERILATOR) $(OPLFLAGS) --Mdir obj_opl rm_top_opl.sv $(RTL) tb_rmopl.cpp
obj_opl_ref/Vrm_top_opl: $(RTL) rm_top_opl.sv tb_rmopl.cpp lint.vlt
	$(VERILATOR) $(OPLFLAGS) -DRM_OPL_REF --Mdir obj_opl_ref rm_top_opl.sv $(RTL) tb_rmopl.cpp
lint:
	for m in $(LINT); do \
	  $(VERILATOR) --lint-only -Wall --no-std --no-std-waiver -I$(RTL_DIR) --top-module rmYM2203 -GMODEL="\"YM$$m\"" lint.vlt $(RTL) || exit 1; \
	done
clean:
	rm -rf $(foreach m,$(MODELS),obj_$(m)) obj_opl obj_opl_ref
