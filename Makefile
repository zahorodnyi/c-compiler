CXX      := clang++
LEX      := flex
YACC     := bison
CXXFLAGS := -std=c++23 -Wall -Wextra -Werror -pedantic -O2 -MMD -MP -Isrc -Ibuild

BUILD_DIR := build
SRC_DIR   := src
TARGET    := $(BUILD_DIR)/c-compiler

BISON_C := $(BUILD_DIR)/parser.tab.cpp
BISON_H := $(BUILD_DIR)/parser.tab.hpp
FLEX_C  := $(BUILD_DIR)/lex.yy.cpp

SRCS := $(wildcard $(SRC_DIR)/*.cpp)
OBJS := $(patsubst $(SRC_DIR)/%.cpp,$(BUILD_DIR)/%.o,$(SRCS)) \
        $(BUILD_DIR)/parser.tab.o \
        $(BUILD_DIR)/lex.yy.o
DEPS := $(OBJS:.o=.d)

GEN_WARN_FLAGS := -Wno-unused-function \
                  -Wno-unneeded-internal-declaration \
                  -Wno-unused-parameter \
                  -Wno-deprecated-register \
                  -Wno-sign-compare

.PHONY: all test clean

all: $(TARGET)

$(BUILD_DIR):
	@mkdir -p $(BUILD_DIR)

$(TARGET): $(OBJS) | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) -o $@ $(OBJS)

$(BUILD_DIR)/%.tab.cpp $(BUILD_DIR)/%.tab.hpp: $(SRC_DIR)/%.y | $(BUILD_DIR)
	$(YACC) -d -v -o $(BUILD_DIR)/$*.tab.cpp $<

$(FLEX_C): $(SRC_DIR)/lexer.l $(BISON_H) | $(BUILD_DIR)
	$(LEX) -o $@ $<

$(BUILD_DIR)/parser.tab.o: $(BISON_C)
	$(CXX) $(CXXFLAGS) $(GEN_WARN_FLAGS) -c $< -o $@

$(BUILD_DIR)/lex.yy.o: $(FLEX_C) $(BISON_H)
	$(CXX) $(CXXFLAGS) $(GEN_WARN_FLAGS) -c $< -o $@

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.cpp | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) -c $< -o $@

test: $(TARGET)
	@./tests/run_tests.sh

clean:
	rm -rf $(BUILD_DIR)

-include $(DEPS)
