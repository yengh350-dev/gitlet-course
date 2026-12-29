CXX ?= c++
CXXFLAGS ?= -std=c++17 -Wall -Wextra -Wpedantic -O2
SOURCES = src/main.cpp src/store.cpp src/merge.cpp src/lines.cpp
HEADERS = src/store.hpp src/merge.hpp src/graph.hpp src/lines.hpp

.PHONY: all test demo clean
all: gitlet

gitlet: $(SOURCES) $(HEADERS)
	$(CXX) $(CXXFLAGS) $(SOURCES) -o $@

test_graph: tests/graph.cpp $(HEADERS)
	$(CXX) $(CXXFLAGS) -Isrc tests/graph.cpp -o $@

test_lines: tests/lines.cpp src/lines.cpp src/lines.hpp
	$(CXX) $(CXXFLAGS) -Isrc tests/lines.cpp src/lines.cpp -o $@

gitlet_fault: $(SOURCES) $(HEADERS)
	$(CXX) $(CXXFLAGS) -DGITLET_TEST_FAULTS $(SOURCES) -o $@

test: gitlet test_graph test_lines gitlet_fault
	./test_graph
	./test_lines
	python3 tests/cli.py
	python3 tests/recovery.py

demo: gitlet
	python3 tools/demo.py

clean:
	$(RM) gitlet test_graph test_lines bench_graph gitlet_fault test_mirror

.PHONY: bench
bench_graph: tools/bench.cpp src/store.cpp src/store.hpp src/graph.hpp
	$(CXX) $(CXXFLAGS) -Isrc tools/bench.cpp src/store.cpp -o $@

bench: bench_graph
	./bench_graph

.PHONY: mirror
test_mirror: tests/mirror.cpp src/lines.cpp src/lines.hpp
	$(CXX) $(CXXFLAGS) -Isrc tests/mirror.cpp src/lines.cpp -o $@

mirror: test_mirror
	node tests/mirror.cjs

.PHONY: lab
lab: gitlet
	python3 tools/conflict.py
