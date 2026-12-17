CC=gcc
FL=-std=gnu23

all: chat-client chat-server

.PHONY: clean debug
clean:
	rm chat-client chat-server

debug:
	$(CC) $(FL) -g -o chat-server server*.c net_utils.c
	$(CC) $(FL) -g -o chat-client client*.c net_utils.c

chat-server: server*.c
	$(CC) $(FL) -o chat-server server*.c net_utils.c

chat-client: client*.c
	$(CC) $(FL) -o chat-client client*.c net_utils.c
