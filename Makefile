CXX ?= c++
CPPFLAGS += -Iinclude
CXXFLAGS ?= -O2
WARN = -Wall -Wextra -Wpedantic -Wshadow
STD = -std=c++17
BUILD ?= build
LIB = formats packing renderer fixtures demo
OBJECTS = $(addprefix $(BUILD)/,$(addsuffix .o,$(LIB)))
CLI = $(BUILD)/glyphloom
PYTHON ?= python3

.PHONY: all test demo sanitize archive clean
all: $(CLI)

$(BUILD):
	mkdir -p $@

$(BUILD)/%.o: src/%.cpp include/glyphloom.hpp | $(BUILD)
	$(CXX) $(STD) $(WARN) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

$(CLI): $(OBJECTS) $(BUILD)/main.o
	$(CXX) $(CXXFLAGS) $(LDFLAGS) $^ $(LDLIBS) -o $@

$(BUILD)/core_test: tests/core.cpp $(OBJECTS) include/glyphloom.hpp
	$(CXX) $(STD) $(WARN) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) $< $(OBJECTS) $(LDLIBS) -o $@

test: $(CLI) $(BUILD)/core_test
	$(BUILD)/core_test
	$(PYTHON) tests/cli.py $(CLI)
	$(PYTHON) tests/reference.py $(CLI)
	$(PYTHON) tests/render_reference.py $(CLI)

demo: $(CLI)
	$(CLI) demo $(BUILD)/demo

sanitize:
	$(MAKE) BUILD=build/sanitize CXXFLAGS="-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie" LDFLAGS=-no-pie test

archive: test
	$(PYTHON) tools/archive.py $(BUILD)/glyphloom-1.0.0-source.zip

clean:
	$(RM) -r build
