# Makefile for the C++23 Lua implementation.
CXX      ?= g++
CXXFLAGS ?= -std=c++23 -O2 -Iinclude -Wall -Wextra -MMD -MP -pthread
LDFLAGS  ?= -pthread

SRC := $(wildcard src/*.cpp)
OBJ := $(SRC:.cpp=.o)
DEP := $(OBJ:.o=.d)
BIN := lua

all: $(BIN)

$(BIN): $(OBJ)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDFLAGS)

%.o: %.cpp
	$(CXX) $(CXXFLAGS) -c -o $@ $<

test: $(BIN)
	@bash tests/run_tests.sh

clean:
	rm -f $(OBJ) $(DEP) $(BIN)

-include $(DEP)

.PHONY: all clean test
