# tools/balance/Makefile — builds the balance tools against the game's
# headless simulation (src/sim). Not part of the game's build: run it
# through build.sh (or `make balance` at the top level), which picks the
# source tree (the repo's, or a patched copy for a sweep) and the output dir.
#
#   make -f tools/balance/Makefile SRC=<tree with src/sim> OUT=<dir> -j4

SRC ?= .
OUT ?= build-balance/base
TOOLS_DIR := $(dir $(lastword $(MAKEFILE_LIST)))
CXX ?= g++
CXXFLAGS = -std=c++20 -O2 -I$(SRC)/src -I$(TOOLS_DIR) -Wall -Wextra -DJSON_DISABLE_ENUM_SERIALIZATION=1 -MMD -MP

SIM_SOURCES := $(wildcard $(SRC)/src/sim/*.cpp)
SIM_OBJS := $(patsubst $(SRC)/src/sim/%.cpp,$(OUT)/obj/sim/%.o,$(SIM_SOURCES))
TOOLS := tables groundtruth model
TOOL_BINS := $(addprefix $(OUT)/bin/,$(TOOLS))

all: $(TOOL_BINS)

$(OUT)/obj/sim/%.o: $(SRC)/src/sim/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/obj/tools/%.o: $(TOOLS_DIR)%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/bin/%: $(OUT)/obj/tools/%.o $(SIM_OBJS)
	@mkdir -p $(dir $@)
	$(CXX) -o $@ $^

-include $(SIM_OBJS:.o=.d) $(addprefix $(OUT)/obj/tools/,$(TOOLS:=.d))

.PHONY: all
