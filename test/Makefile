# Host-side unit tests for the chess logic.
#
#   make -C test            # build and run all tests
#   make -C test run FILTER=castling
#   make -C test CXX=clang++
#
# Firmware sources listed in FIRMWARE_SRCS are compiled for the host against
# the stub Arduino.h in test/stubs.

CXX ?= g++
CXXFLAGS ?= -std=c++17 -O1 -g -Wall -Wextra -Wno-unused-parameter
CPPFLAGS += -I. -Istubs -I..

FIRMWARE_SRCS = \
	../chess_position.cpp \
	../chess_game_record.cpp \
	../move_input.cpp \
	../stockfish_api.cpp \
	../stockfish_client.cpp \
	../json_util.cpp \
	../sensor_test.cpp \
	../board_driver.cpp \
	../unified_chess_game.cpp

TEST_SRCS = $(wildcard test_*.cpp) stubs/arduino_stub.cpp

BUILD = build
BIN = $(BUILD)/run_tests

.PHONY: all run clean

all: run

$(BIN): $(FIRMWARE_SRCS) $(TEST_SRCS) $(wildcard *.h) $(wildcard stubs/*.h) $(wildcard ../*.h)
	@mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -o $@ $(FIRMWARE_SRCS) $(TEST_SRCS)

run: $(BIN)
	./$(BIN) $(FILTER)

clean:
	rm -rf $(BUILD)
