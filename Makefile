CXX ?= c++
CXXFLAGS ?= -std=c++17 -Wall -Wextra -Wpedantic -O2
SOURCES = src/main.cpp src/store.cpp src/merge.cpp
HEADERS = src/store.hpp src/merge.hpp src/graph.hpp

.PHONY: all test demo clean
all: gitlet

gitlet: $(SOURCES) $(HEADERS)
	$(CXX) $(CXXFLAGS) $(SOURCES) -o $@

test_graph: tests/graph.cpp $(HEADERS)
	$(CXX) $(CXXFLAGS) -Isrc tests/graph.cpp -o $@

test: gitlet test_graph
	./test_graph
	python3 tests/cli.py

demo: gitlet
	python3 tools/demo.py

clean:
	$(RM) gitlet test_graph
