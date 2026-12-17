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

# C++ that proplib generates from a worldfile (see wasm/README.md). Desktop
# Polyworld compiles and dlopen()s it at runtime; here it is compiled in,
# together with a copy of its text for a startup consistency check.
GEN_SRC  := $(wildcard $(OUT)/cppprops/generated.cc)
ifneq ($(GEN_SRC),)
GEN_SRC  += $(OUT)/cppprops/embed.cc
endif

OBJS := $(patsubst %.cc,$(BLD)/%.o,$(LIB_SRCS) $(WASM_SRCS) $(GEN_SRC))

# Browser build: same objects minus the Node driver, plus the JS-facing API.
WEB_SRCS := $(shell find wasm/web_src -name '*.cc')
WEB_OBJS := $(filter-out $(BLD)/wasm/src/main_headless.o,$(OBJS)) \
            $(patsubst %.cc,$(BLD)/%.o,$(WEB_SRCS))
WEB_OUT  := wasm/web/build
WORLDFILES := $(wildcard worldfiles/*.wf)

LDFLAGS := -O2 -Wl,--error-limit=0 -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=8MB -sEXIT_RUNTIME=1 \
           -sNODERAWFS=1 -sENVIRONMENT=node -lnodefs.js \
           -L$(DEPS)/lib -lgsl -lgslcblas -sUSE_ZLIB=1

.PHONY: all web objs clean
all: $(OUT)/polyworld.js
web: $(WEB_OUT)/polyworld.mjs
objs: $(OBJS)

WEB_LDFLAGS := -O2 -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=8MB \
               -sMODULARIZE=1 -sEXPORT_ES6=1 -sENVIRONMENT=worker \
               -sEXPORTED_RUNTIME_METHODS=ccall,HEAPF32,HEAPU8 \
               -L$(DEPS)/lib -lgsl -lgslcblas -sUSE_ZLIB=1 \
               --embed-file etc/worldfile.wfs@/etc/worldfile.wfs \
               --embed-file etc/objects@/etc/objects \
               $(foreach f,$(WORLDFILES),--embed-file $(f)@/$(f))

$(WEB_OUT)/polyworld.mjs: $(WEB_OBJS) etc/worldfile.wfs $(WORLDFILES)
	@mkdir -p $(WEB_OUT)
	$(CXX) -o $@ $(WEB_OBJS) $(WEB_LDFLAGS)

$(OUT)/polyworld.js: $(OBJS)
	$(CXX) -o $@ $(OBJS) $(LDFLAGS)

$(OUT)/cppprops/embed.cc: $(OUT)/cppprops/generated.cc wasm/embed_source.py
	python3 wasm/embed_source.py $< $@

$(BLD)/%.o: %.cc
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -sUSE_ZLIB=1 -c -o $@ $<

clean:
	rm -rf $(OUT)

-include $(OBJS:.o=.d) $(WEB_OBJS:.o=.d)
