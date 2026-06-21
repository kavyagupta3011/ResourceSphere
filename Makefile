CXX := g++
CXXFLAGS := -std=c++20 -O2 -Wall -Wextra -Iinclude -pthread
SRC := src/main.cpp src/core/UserManager.cpp src/core/ResourceManager.cpp src/core/RequestManager.cpp
BIN := rsphere

.PHONY: all clean run

all: $(BIN)

$(BIN): $(SRC)
	mkdir -p logs data
	$(CXX) $(CXXFLAGS) $(SRC) -o $(BIN)

run: all
	./$(BIN)

clean:
	rm -f $(BIN)
