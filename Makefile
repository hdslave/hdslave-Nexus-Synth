# Nexus: Plaits' 24 models as a CLAP synthesizer for the Akai MPC Sample (64-bit ARM Linux, Cortex-A55).
# Build inside a Linux arm64 image with ./build.sh, which runs `make all test`.
#   make            build/Nexus.clap
#   make test       the tests against the built plug-in (tests/host.cpp) and the sound's fingerprint
#                   (tests/fingerprint.cpp: the output to the bit, against tests/fingerprint.txt)
#   make bench      build/bench: renders busy patches; tools/bench.sh counts their instructions
#   make sanitize   the host tests against a build with AddressSanitizer and UBSan (any error stops it)
#   make render     build/render: renders a note script (tests/render.cpp), for listening and comparing
# The SP-16 edition (the same sources with NEXUS_SP16), in the SP-16 toolchain image (NEXUS_IMAGE=sp16-toolchain:gcc11-egl):
#   make sp16                   build/Nexus-sp16.clap for the unit (ARMv7-A, Cortex-A9, NEON, softfp)
#   make sp16-test              its glibc check, then under qemu-arm: the page's tests (tests/sp16.cpp), the host tests
#                               (tests/host.cpp) and the sound's fingerprint against tests/fingerprint-sp16.txt
#   make sp16-preview           an arm64 Linux copy for DriftOS's desktop preview, build/preview/data/driftos/Plugins/Nexus.clap
#   make sp16-fingerprint-update  tests/fingerprint-sp16.txt again, after a change meant to change the sound
CXX ?= g++
OUT := build
WARN := -Wall -Wextra -Werror
# The MPC's cores. -ffp-contract=fast lets the compiler fuse multiply-adds; nothing here relies on IEEE errno, traps or
# exceptions.
OPT := -O3 -mcpu=cortex-a55 -ffp-contract=fast -fno-math-errno -fno-trapping-math
# Mutable Instruments' code (third_party/eurorack) builds as the module's test builds do (TEST: no ARM assembly).
BASE := -std=c++17 -fno-exceptions -fno-rtti -fvisibility=hidden -fPIC -DTEST -isystem third_party/eurorack -Ithird_party/clap/include -Isrc
CXXFLAGS := $(BASE) $(OPT)
# Only clap_entry is exported; libstdc++ and libgcc are linked in so the MPC needs nothing beyond libc and libm. -s leaves
# out the symbol table.
LDFLAGS := -shared -s -static-libgcc -static-libstdc++ -Wl,--gc-sections -Wl,-z,now -Wl,-O1 -Wl,--version-script=src/exports.map

VENDOR := $(sort $(filter-out third_party/eurorack/plaits/dsp/voice.cc,$(shell find third_party/eurorack -name '*.cc')))
VENDOR_HEADERS := $(shell find third_party/eurorack -name '*.h')
HEADERS := $(wildcard src/*.h src/ui/*.h) $(VENDOR_HEADERS)
VENDOR_OBJ := $(patsubst %.cc,$(OUT)/obj/%.o,$(VENDOR))
OBJ := $(VENDOR_OBJ) $(OUT)/obj/plaits_voice.o

.PHONY: all test bench clean fingerprint-update sanitize render sp16 sp16-test sp16-preview sp16-fingerprint-update sp16-neon-parity sp16-sanitize
all: $(OUT)/Nexus.clap

$(OUT)/obj/%.o: %.cc $(VENDOR_HEADERS) Makefile
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -w -ffunction-sections -fdata-sections -c $< -o $@

$(OUT)/obj/plaits_voice.o: src/plaits_voice.cc src/plaits_voice.h $(VENDOR_HEADERS) Makefile
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(WARN) -ffunction-sections -fdata-sections -c $< -o $@

$(OUT)/obj/nexus.o: src/nexus.cpp $(HEADERS) Makefile
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(WARN) -ffunction-sections -fdata-sections -c $< -o $@

$(OUT)/Nexus.clap: $(OUT)/obj/nexus.o $(OBJ) src/exports.map
	$(CXX) $(CXXFLAGS) $(OUT)/obj/nexus.o $(OBJ) $(LDFLAGS) -o $@

$(OUT)/host: tests/host.cpp tests/wav.h tests/png.h $(HEADERS) Makefile
	@mkdir -p $(OUT)
	$(CXX) -std=c++17 -O2 $(WARN) -Wno-stringop-overflow -isystem third_party/eurorack -Ithird_party/clap/include -DTEST tests/host.cpp -ldl -o $@

$(OUT)/fingerprint: tests/fingerprint.cpp src/presets.h src/params.h Makefile
	@mkdir -p $(OUT)
	$(CXX) -std=c++17 -O2 $(WARN) -Ithird_party/clap/include tests/fingerprint.cpp -ldl -o $@

$(OUT)/render: tests/render.cpp tests/wav.h src/params.h Makefile
	@mkdir -p $(OUT)
	$(CXX) -std=c++17 -O2 $(WARN) -Ithird_party/clap/include -Isrc tests/render.cpp -ldl -o $@

render: $(OUT)/render $(OUT)/Nexus.clap

test: $(OUT)/Nexus.clap $(OUT)/host $(OUT)/fingerprint
	$(OUT)/host $(OUT)/Nexus.clap $(OUT)
	$(OUT)/fingerprint $(OUT)/Nexus.clap tests/fingerprint.txt > /dev/null

# The sound's hashes after a change meant to change the sound (see tests/fingerprint.cpp).
fingerprint-update: $(OUT)/Nexus.clap $(OUT)/fingerprint
	$(OUT)/fingerprint $(OUT)/Nexus.clap > tests/fingerprint.txt

SAN := -fsanitize=address,undefined -fno-sanitize=shift-base -fno-sanitize-recover=undefined -fno-omit-frame-pointer -g -O1
sanitize: $(HEADERS) src/nexus.cpp src/plaits_voice.cc tests/host.cpp tests/wav.h tests/png.h Makefile
	@mkdir -p $(OUT)/san
	$(CXX) $(BASE) $(SAN) -mcpu=cortex-a55 -w -shared src/nexus.cpp src/plaits_voice.cc $(VENDOR) -o $(OUT)/san/Nexus.clap
	$(CXX) -std=c++17 $(SAN) $(WARN) -Wno-stringop-overflow -isystem third_party/eurorack -Ithird_party/clap/include -DTEST tests/host.cpp -ldl -o $(OUT)/san/host
	ASAN_OPTIONS=abort_on_error=1:detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1:abort_on_error=1:print_stacktrace=1 \
	    $(OUT)/san/host $(OUT)/san/Nexus.clap $(OUT)/san

$(OUT)/bench: tests/bench.cpp src/nexus.cpp $(OBJ) $(HEADERS) Makefile
	@mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) $(WARN) -g tests/bench.cpp $(OBJ) -o $@

bench: $(OUT)/bench

# --- The SP-16 edition ------------------------------------------------------------------------------------------------
SP16_CXX ?= arm-linux-gnueabi-g++
SP16_VERSION := 0.1.12-sp16.2
SP16_OPT := -O3 -march=armv7-a -mtune=cortex-a9 -mfpu=neon -mfloat-abi=softfp -ffp-contract=fast -fno-math-errno -fno-trapping-math
SP16_CXXFLAGS := $(BASE) $(SP16_OPT) -Wno-psabi
SP16_FLAGS := -DNEXUS_SP16 -DNEXUS_VERSION='"$(SP16_VERSION)"' -Ithird_party/sp16plugins
SP16_HEADERS := $(HEADERS) $(wildcard third_party/sp16plugins/sixteen/*.h)
SP16_RUN ?= qemu-arm -cpu cortex-a9 -L /opt/sp16/sysroot
# Test programs carry their C++ runtime, so they run under qemu with only the SP-16 sysroot's libc.
SP16_TEST_FLAGS := -std=c++17 -O2 $(WARN) -Wno-psabi -Wno-stringop-overflow -isystem third_party/eurorack -Ithird_party/clap/include \
                   -Ithird_party/sp16plugins -DTEST
SP16_VENDOR_OBJ := $(patsubst %.cc,$(OUT)/sp16/obj/%.o,$(VENDOR))
SP16_OBJ := $(SP16_VENDOR_OBJ) $(OUT)/sp16/obj/plaits_voice.o $(OUT)/sp16/obj/nexus.o
PREVIEW_OBJ := $(patsubst %.cc,$(OUT)/preview/obj/%.o,$(VENDOR)) $(OUT)/preview/obj/plaits_voice.o $(OUT)/preview/obj/nexus.o

sp16: $(OUT)/Nexus-sp16.clap
sp16-preview: $(OUT)/preview/data/driftos/Plugins/Nexus.clap

$(OUT)/sp16/obj/%.o: %.cc $(VENDOR_HEADERS) Makefile
	@mkdir -p $(dir $@)
	$(SP16_CXX) $(SP16_CXXFLAGS) -w -ffunction-sections -fdata-sections -c $< -o $@

$(OUT)/sp16/obj/plaits_voice.o: src/plaits_voice.cc src/plaits_voice.h $(VENDOR_HEADERS) Makefile
	@mkdir -p $(dir $@)
	$(SP16_CXX) $(SP16_CXXFLAGS) $(WARN) -ffunction-sections -fdata-sections -c $< -o $@

$(OUT)/sp16/obj/nexus.o: src/nexus.cpp $(SP16_HEADERS) Makefile
	@mkdir -p $(dir $@)
	$(SP16_CXX) $(SP16_CXXFLAGS) $(SP16_FLAGS) $(WARN) -ffunction-sections -fdata-sections -c $< -o $@

$(OUT)/Nexus-sp16.clap: $(SP16_OBJ) src/exports.map
	$(SP16_CXX) $(SP16_CXXFLAGS) $(SP16_OBJ) $(LDFLAGS) -o $@

$(OUT)/preview/obj/%.o: %.cc $(VENDOR_HEADERS) Makefile
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -w -ffunction-sections -fdata-sections -c $< -o $@

$(OUT)/preview/obj/plaits_voice.o: src/plaits_voice.cc src/plaits_voice.h $(VENDOR_HEADERS) Makefile
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(WARN) -ffunction-sections -fdata-sections -c $< -o $@

$(OUT)/preview/obj/nexus.o: src/nexus.cpp $(SP16_HEADERS) Makefile
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(SP16_FLAGS) $(WARN) -ffunction-sections -fdata-sections -c $< -o $@

$(OUT)/preview/data/driftos/Plugins/Nexus.clap: $(PREVIEW_OBJ) src/exports.map
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(PREVIEW_OBJ) $(LDFLAGS) -o $@

$(OUT)/sp16/panel: tests/sp16.cpp tests/png.h src/params.h src/sp16.h $(wildcard third_party/sp16plugins/sixteen/*.h) Makefile
	@mkdir -p $(dir $@)
	$(SP16_CXX) $(SP16_TEST_FLAGS) -DNEXUS_SP16 tests/sp16.cpp -static-libstdc++ -static-libgcc -ldl -o $@

$(OUT)/sp16/host: tests/host.cpp tests/wav.h tests/png.h $(SP16_HEADERS) Makefile
	@mkdir -p $(dir $@)
	$(SP16_CXX) $(SP16_TEST_FLAGS) -DNEXUS_SP16 tests/host.cpp -static-libstdc++ -static-libgcc -ldl -o $@

$(OUT)/sp16/fingerprint: tests/fingerprint.cpp src/presets.h src/params.h Makefile
	@mkdir -p $(dir $@)
	$(SP16_CXX) $(SP16_TEST_FLAGS) tests/fingerprint.cpp -static-libstdc++ -static-libgcc -ldl -o $@

sp16-test: $(OUT)/Nexus-sp16.clap $(OUT)/sp16/panel $(OUT)/sp16/host $(OUT)/sp16/fingerprint
	sp16-check-glibc $(OUT)/Nexus-sp16.clap
	$(SP16_RUN) $(OUT)/sp16/panel $(OUT)/Nexus-sp16.clap $(OUT)/sp16
	$(SP16_RUN) $(OUT)/sp16/host $(OUT)/Nexus-sp16.clap $(OUT)/sp16
	$(SP16_RUN) $(OUT)/sp16/fingerprint $(OUT)/Nexus-sp16.clap tests/fingerprint-sp16.txt > $(OUT)/sp16/fingerprint.log

# The resampler's NEON loop stands in for the scalar one only where the FPSCR rounds as NEON does (nearest, flush to
# zero). The build without NEON must match the fingerprints, and under rounding toward +infinity both builds must give
# the same hashes (the NEON build falling back to the scalar loop).
$(OUT)/sp16-vfp/nexus.o: src/nexus.cpp $(SP16_HEADERS) Makefile
	@mkdir -p $(dir $@)
	$(SP16_CXX) $(SP16_CXXFLAGS) $(SP16_FLAGS) -DNEXUS_NO_NEON $(WARN) -ffunction-sections -fdata-sections -c $< -o $@

$(OUT)/sp16-vfp/resonator.o: third_party/eurorack/plaits/dsp/physical_modelling/resonator.cc $(VENDOR_HEADERS) Makefile
	@mkdir -p $(dir $@)
	$(SP16_CXX) $(SP16_CXXFLAGS) -DNEXUS_NO_NEON -w -ffunction-sections -fdata-sections -c $< -o $@

$(OUT)/Nexus-sp16-vfp.clap: $(filter-out $(OUT)/sp16/obj/third_party/eurorack/plaits/dsp/physical_modelling/resonator.o,$(SP16_VENDOR_OBJ)) $(OUT)/sp16-vfp/resonator.o $(OUT)/sp16/obj/plaits_voice.o $(OUT)/sp16-vfp/nexus.o src/exports.map
	$(SP16_CXX) $(SP16_CXXFLAGS) $(filter %.o,$^) $(LDFLAGS) -o $@

sp16-neon-parity: $(OUT)/Nexus-sp16.clap $(OUT)/Nexus-sp16-vfp.clap $(OUT)/sp16/fingerprint
	@mkdir -p $(OUT)/sp16
	$(SP16_RUN) $(OUT)/sp16/fingerprint $(OUT)/Nexus-sp16-vfp.clap tests/fingerprint-sp16.txt > $(OUT)/sp16/neon-parity-nearest.txt
	NEXUS_SP16_FPSCR=upward $(SP16_RUN) $(OUT)/sp16/fingerprint $(OUT)/Nexus-sp16-vfp.clap > $(OUT)/sp16/neon-parity-vfp.txt
	NEXUS_SP16_FPSCR=upward $(SP16_RUN) $(OUT)/sp16/fingerprint $(OUT)/Nexus-sp16.clap > $(OUT)/sp16/neon-parity-neon.txt
	cmp $(OUT)/sp16/neon-parity-vfp.txt $(OUT)/sp16/neon-parity-neon.txt
	@echo "SP-16 NEON parity: $$(wc -l < $(OUT)/sp16/neon-parity-neon.txt) renders rounding upward match the build without NEON"

sp16-fingerprint-update: $(OUT)/Nexus-sp16.clap $(OUT)/sp16/fingerprint
	$(SP16_RUN) $(OUT)/sp16/fingerprint $(OUT)/Nexus-sp16.clap > tests/fingerprint-sp16.txt

sp16-sanitize: $(SP16_HEADERS) src/nexus.cpp src/plaits_voice.cc tests/sp16.cpp tests/host.cpp tests/wav.h tests/png.h Makefile
	@mkdir -p $(OUT)/sp16-san
	$(CXX) $(BASE) $(SP16_FLAGS) $(SAN) -mcpu=cortex-a55 -w -shared src/nexus.cpp src/plaits_voice.cc $(VENDOR) -o $(OUT)/sp16-san/Nexus-sp16.clap
	$(CXX) -std=c++17 $(SAN) $(WARN) -Wno-stringop-overflow -isystem third_party/eurorack -Ithird_party/clap/include -Ithird_party/sp16plugins -DTEST -DNEXUS_SP16 tests/sp16.cpp -ldl -o $(OUT)/sp16-san/panel
	$(CXX) -std=c++17 $(SAN) $(WARN) -Wno-stringop-overflow -isystem third_party/eurorack -Ithird_party/clap/include -Ithird_party/sp16plugins -DTEST -DNEXUS_SP16 tests/host.cpp -ldl -o $(OUT)/sp16-san/host
	ASAN_OPTIONS=abort_on_error=1:detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1:abort_on_error=1:print_stacktrace=1 \
	    $(OUT)/sp16-san/panel $(OUT)/sp16-san/Nexus-sp16.clap $(OUT)/sp16-san
	ASAN_OPTIONS=abort_on_error=1:detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1:abort_on_error=1:print_stacktrace=1 \
	    $(OUT)/sp16-san/host $(OUT)/sp16-san/Nexus-sp16.clap $(OUT)/sp16-san

clean:
	rm -rf $(OUT)
