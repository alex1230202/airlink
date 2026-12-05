CXX ?= g++
CPPFLAGS += -Iinclude
CXXFLAGS ?= -O3
override CXXFLAGS += -std=c++20 -Wall -Wextra -Wpedantic
.PHONY: all test clean report
all: build/airlink
build:
	mkdir -p build
build/airlink: src/main.cpp src/airlink.cpp include/airlink.hpp | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) src/main.cpp src/airlink.cpp $(LDFLAGS) -o $@
build/test: tests/test.cpp src/airlink.cpp include/airlink.hpp | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) tests/test.cpp src/airlink.cpp $(LDFLAGS) -o $@
test: build/test build/airlink
	./build/test
	python3 tests/reference.py build/airlink
report: build/airlink
	./build/airlink bench build/sweep.csv 100
	./build/airlink demo build/demo.cf32 build/demo.jsonl
	./build/airlink bench-cfo build/cfo.csv 60
	./build/airlink bench-clock build/clock.csv 40
	./build/airlink diagnose build/diagnosis.csv 40
	./build/airlink bench-retry build/retry.csv 40
	./build/airlink soak build/soak.csv 120
	python3 docs/report.py build/sweep.csv build/report.html build/demo.jsonl build/cfo.csv build/clock.csv build/diagnosis.csv build/retry.csv build/soak.csv
clean:
	rm -rf build
