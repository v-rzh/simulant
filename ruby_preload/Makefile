CC=gcc
CFLAGS=-shared -fPIC
LDFLAGS=-ldl
SRC=ruby_preload.c
LIB=ruby_preload.so

.PHONY: default clean

default: $(LIB)

$(LIB): $(SRC)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^

clean:
	-rm $(LIB)
