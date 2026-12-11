CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wpedantic -pthread -Iinclude
SRC      := src/order_book.cpp

all: build/trading_sim build/test_order_book

build/trading_sim: $(SRC) src/main.cpp $(wildcard include/*.hpp)
	@mkdir -p build && $(CXX) $(CXXFLAGS) $(SRC) src/main.cpp -o $@

build/test_order_book: $(SRC) tests/test_order_book.cpp $(wildcard include/*.hpp)
	@mkdir -p build && $(CXX) $(CXXFLAGS) $(SRC) tests/test_order_book.cpp -o $@

test: build/test_order_book
	./build/test_order_book

run: build/trading_sim
	./build/trading_sim

# Thread sanitizer build of the tests and simulator
tsan:
	@mkdir -p build
	$(CXX) -std=c++17 -O1 -g -fsanitize=thread -pthread -Iinclude $(SRC) tests/test_order_book.cpp -o build/test_tsan
	./build/test_tsan

clean:
	rm -rf build

.PHONY: all test run tsan clean
