CC      = gcc
CFLAGS  = -std=c11 -Wall -Wextra -g $(shell pkg-config --cflags gtk+-3.0 sqlite3)
LIBS    = $(shell pkg-config --libs gtk+-3.0 sqlite3)

inventory.exe: main.c db.c db.h
	$(CC) $(CFLAGS) main.c db.c -o inventory.exe $(LIBS)

run: inventory.exe
	./inventory.exe

clean:
	rm -f inventory.exe
