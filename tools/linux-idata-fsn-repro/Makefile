CC ?= cc
PKG_CONFIG ?= pkg-config
CFLAGS ?= -O2 -g
CFLAGS += -Wall -Wextra -Wpedantic
USRSCTP_CFLAGS ?= $(shell $(PKG_CONFIG) --cflags usrsctp 2>/dev/null)
USRSCTP_LIBS ?= $(shell $(PKG_CONFIG) --libs usrsctp 2>/dev/null)

.PHONY: all clean
all: idata-usrsctp-client idata-linux-kernel-server

idata-usrsctp-client: client.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(USRSCTP_CFLAGS) -o $@ $< $(LDFLAGS) $(USRSCTP_LIBS)

idata-linux-kernel-server: server.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $< $(LDFLAGS) -lsctp

clean:
	rm -f idata-usrsctp-client idata-linux-kernel-server
