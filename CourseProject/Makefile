CXX = clang++
CXXFLAGS = -std=c++17 -Wall -Wextra -Iinclude
SRC = src/main.cpp src/config.cpp src/scheduler.cpp
TARGET = dag_scheduler

all: $(TARGET)

$(TARGET): $(SRC) include/config.hpp include/scheduler.hpp
	$(CXX) $(CXXFLAGS) $(SRC) -o $(TARGET)

run: $(TARGET)
	./$(TARGET) config.yaml

test: $(TARGET)
	sh test.sh

clean:
	rm -f $(TARGET)

.PHONY: all run test clean