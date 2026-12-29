# Builds the command-line test tools. For the Mac app, use build.sh.
CXX ?= c++
CXXFLAGS ?= -O2 -std=c++17 -Wall -Wextra
CORE := $(wildcard core/*.cpp)
OBJ := $(CORE:core/%.cpp=build/obj/%.o)

all: build/headless build/cputest build/linktest build/statetest
build/obj/%.o: core/%.cpp $(wildcard core/*.h)
	@mkdir -p build/obj
	$(CXX) $(CXXFLAGS) -c $< -o $@
build/headless: tools/headless.cpp $(OBJ)
	$(CXX) $(CXXFLAGS) $^ -lz -o $@
build/cputest: tests/cputest.cpp core/cpu6502.cpp core/cpu6502.h
	$(CXX) $(CXXFLAGS) tests/cputest.cpp core/cpu6502.cpp -o $@
build/linktest: tests/linktest.cpp build/obj/files.o
	$(CXX) $(CXXFLAGS) $^ -lz -o $@
build/statetest: tests/statetest.cpp $(OBJ)
	$(CXX) $(CXXFLAGS) $^ -lz -o $@
clean:
	rm -rf build
