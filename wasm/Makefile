# WebAssembly build of the Polyworld simulation core (no Qt, no OpenGL).
# Run inside the emscripten/emsdk container from the repo root:
#   emmake make -f wasm/Makefile -j$(nproc)

PWHOME   := /src
OUT      := wasm/out
BLD      := $(OUT)/obj
DEPS     := wasm/.deps/prefix

CXX      := em++
CXXFLAGS := -std=c++14 -O2 -MMD -Wall -Wno-unknown-pragmas -Wno-unused-variable \
            -Wno-deprecated-declarations -Wno-unused-but-set-variable \
            -Isrc/library -Iwasm/src -I$(DEPS)/include \
            -I$(EMSDK)/upstream/emscripten/cache/sysroot/include/GL \
            -DPWHOME='"$(PWHOME)"' -DCPPPROPS_TARGET='"libcppprops.so"' \
            -DPW_WASM=1

# Library sources, minus code that only exists for the Qt/OpenGL desktop app
# or for offline analysis.
LIB_SRCS := $(shell find src/library -name '*.cc')
WASM_SRCS := $(shell find wasm/src -name '*.cc')

# C++ that proplib generates from a worldfile's dyn properties (see
# wasm/README.md). Desktop Polyworld compiles and dlopen()s it at runtime;
# here every variant in $(OUT)/cppprops/variants/ (written by
# wasm/gen_variants.sh) is compiled in, with a table to pick from at startup.
# The wrappers and table are refreshed each time make starts.
VARIANT_GEN := $(OUT)/cppprops/gen
_ := $(shell python3 wasm/cppprops_variants.py $(OUT)/cppprops/variants $(VARIANT_GEN) >&2)
GEN_SRC  := $(wildcard $(VARIANT_GEN)/*.cc)

OBJS := $(patsubst %.cc,$(BLD)/%.o,$(LIB_SRCS) $(WASM_SRCS) $(GEN_SRC))

# Browser build: same objects minus the Node driver, plus the JS-facing API.
WEB_SRCS := $(shell find wasm/web_src -name '*.cc')
WEB_OBJS := $(filter-out $(BLD)/wasm/src/main_headless.o,$(OBJS)) \
            $(patsubst %.cc,$(BLD)/%.o,$(WEB_SRCS))
WEB_OUT  := wasm/web/build

# Built-in worlds for the browser (wasm/worlds/worlds.json).
WORLD_SRCS := $(shell python3 wasm/stage_worlds.py sources)

# pyexpr.cc (the worldfile expression evaluator) reports errors with C++
# exceptions; use WebAssembly's native exception handling for it.
EXC := -fwasm-exceptions
$(BLD)/src/library/proplib/pyexpr.o: CXXFLAGS += $(EXC)

LDFLAGS := -O2 $(EXC) -Wl,--error-limit=0 -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=8MB -sEXIT_RUNTIME=1 \
           -sNODERAWFS=1 -sENVIRONMENT=node -lnodefs.js \
           -L$(DEPS)/lib -lgsl -lgslcblas -sUSE_ZLIB=1

.PHONY: all web worlds objs clean
all: $(OUT)/polyworld.js
web: $(WEB_OUT)/polyworld.mjs $(WEB_OUT)/LICENSE.txt worlds
worlds: $(WEB_OUT)/worlds/worlds.json
objs: $(OBJS)

WEB_LDFLAGS := -O2 $(EXC) -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=8MB \
               -sMODULARIZE=1 -sEXPORT_ES6=1 -sENVIRONMENT=worker \
               -sEXPORTED_RUNTIME_METHODS=ccall,FS,HEAPF32,HEAPU8 \
               -L$(DEPS)/lib -lgsl -lgslcblas -sUSE_ZLIB=1 \
               --embed-file etc/worldfile.wfs@/etc/worldfile.wfs \
               --embed-file etc/objects@/etc/objects \
               --extern-pre-js wasm/web_src/notice.js

$(WEB_OUT)/polyworld.mjs: $(WEB_OBJS) etc/worldfile.wfs wasm/web_src/notice.js
	@mkdir -p $(WEB_OUT)
	$(CXX) -o $@ $(WEB_OBJS) $(WEB_LDFLAGS)

# APSL 2.0 section 2.1(b): the License goes with every deployed copy.
$(WEB_OUT)/LICENSE.txt: LICENSE.txt
	@mkdir -p $(WEB_OUT)
	cp $< $@

# The page fetches each world's text, so the user can view and edit it.
$(WEB_OUT)/worlds/worlds.json: wasm/worlds/worlds.json wasm/stage_worlds.py $(WORLD_SRCS)
	python3 wasm/stage_worlds.py stage $(WEB_OUT)/worlds

$(OUT)/polyworld.js: $(OBJS)
	$(CXX) -o $@ $(OBJS) $(LDFLAGS)

$(BLD)/%.o: %.cc
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -sUSE_ZLIB=1 -c -o $@ $<

clean:
	rm -rf $(OUT)

-include $(OBJS:.o=.d) $(WEB_OBJS:.o=.d)
