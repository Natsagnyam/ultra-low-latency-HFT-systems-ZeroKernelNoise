# Natska_Rule++ HFT Engine — Makefile
# Domain: Ultra-low latency, deterministic performance
# Standard: C++20, x86-64, Linux

CXX := g++
CXXFLAGS := -std=c++20 -O3 -march=native -mtune=native -fno-exceptions -fno-rtti -DNDEBUG -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wcast-align -Wstrict-overflow=5 -fomit-frame-pointer -funroll-loops -falign-functions=64 -falign-loops=64 -falign-jumps=64 -ffast-math -fno-math-errno -fdata-sections -ffunction-sections -Wl,--gc-sections

AS := as
ASFLAGS := -64

LDFLAGS := -lpthread -lnuma -lrt

TARGET := natska_engine

CPP_SOURCES := main.cpp
ASM_SOURCES := natska_asm.S
OBJECTS := $(CPP_SOURCES:.cpp=.o) $(ASM_SOURCES:.S=.o)

all: $(TARGET)

$(TARGET): $(OBJECTS)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDFLAGS)

%.o: %.cpp natska_ring_buffer.hpp natska_asm.hpp natska_engine.hpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

%.o: %.S
	$(CXX) $(CXXFLAGS) -c $< -o $@

clean:
	rm -f $(TARGET) $(OBJECTS)

run: $(TARGET)
	sudo ./$(TARGET)

debug: CXXFLAGS := -std=c++20 -O0 -g -fno-exceptions -fno-rtti -Wall -Wextra -Wpedantic
debug: $(TARGET)

pgo-generate: CXXFLAGS += -fprofile-generate
pgo-generate: $(TARGET)
	./$(TARGET)
	$(CXX) $(CXXFLAGS) -fprofile-use -o $(TARGET) $(OBJECTS) $(LDFLAGS)

analyze:
	cppcheck --enable=all --std=c++20 --suppress=missingIncludeSystem --suppress=unusedFunction $(CPP_SOURCES)

format:
	clang-format -i $(CPP_SOURCES) natska_ring_buffer.hpp natska_asm.hpp natska_engine.hpp

.PHONY: all clean run debug pgo-generate analyze format
