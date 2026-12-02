CC = gcc
CFLAGS = -Wall -Wextra -std=c17
LDFLAGS = -lpthread
TARGET = simulito
SRC = simulito.c

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) $(SRC) -o $(TARGET) $(LDFLAGS)

run: $(TARGET)
	./$(TARGET)

clean:
	rm -f $(TARGET)

.PHONY: all run clean
