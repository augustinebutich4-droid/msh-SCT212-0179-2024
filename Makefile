
CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -Wpedantic -g
TARGET = msh

.PHONY: all clean

all: $(TARGET)

$(TARGET): msh.c
	$(CC) $(CFLAGS) -o $(TARGET) msh.c

clean:
	rm -f $(TARGET) *.o f.txt
