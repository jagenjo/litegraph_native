# Builds the console app (graph runner and tests) with g++ or clang: make, make test
# make canvas IMGUI_DIR=path/to/imgui compiles the ImGui canvas too (only a check: it has no app)
CXX ?= g++
CC ?= gcc
CXXFLAGS ?= -std=c++14 -O2 -Wall
CFLAGS ?= -O2
BUILD = build
SOURCES = src/litegraph.cpp src/litegraph_data.cpp src/litegraph_nodes.cpp tests/tests.cpp visualstudio/litegraph_cpp/main.cpp
OBJECTS = $(patsubst %.cpp,$(BUILD)/%.o,$(SOURCES)) $(BUILD)/src/libs/cJSON.o

litegraph_cpp: $(OBJECTS)
	$(CXX) $(CXXFLAGS) -o $@ $(OBJECTS)

$(BUILD)/%.o: %.cpp src/litegraph.h src/litegraph_data.h
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/src/libs/cJSON.o: src/libs/cJSON.c src/libs/cJSON.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

test: litegraph_cpp
	./litegraph_cpp --test data

canvas:
	$(CXX) $(CXXFLAGS) -I$(IMGUI_DIR) -fsyntax-only src/litegraph_canvas.cpp

clean:
	rm -rf $(BUILD) litegraph_cpp

.PHONY: test canvas clean
