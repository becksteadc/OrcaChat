CC=gcc
FL=-std=gnu99

all: chat-client chat-server

.PHONY: clean
clean:
	rm chat-client chat-server

chat-server:
	$(CC) $(FL) -o chat-server server*.c

chat-client:
	$(CC) $(FL) -o chat-client client*.c
