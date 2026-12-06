#include <stdlib.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include <pthread.h>

struct Receiver_Args {
	int socket;
};

void *receiver_routine(void *args);

int main(int argc, char **argv) {
	if (argc != 4) {
		fprintf(stderr, "%s <hostname> <port> <display-name>\n", argv[0]);
		return 1;
	}

	int soc = socket(AF_INET, SOCK_STREAM, 0);
	struct addrinfo hints = {
		.ai_family = AF_INET,
		.ai_socktype = SOCK_STREAM,
		.ai_protocol = 0,
	};
	struct addrinfo *res;
	int gai_code = getaddrinfo(argv[1], argv[2], &hints, &res);
	if (gai_code) {
		fprintf(stderr, "getaddrinfo failure=%d\n", gai_code);
		return 1;
	}
	struct addrinfo *itr = res;
	int conn_res = -1;
	while (itr) {
		conn_res = connect(soc, itr->ai_addr, itr->ai_addrlen);
		if (!conn_res) break;
		itr = itr->ai_next;
	}
	if (conn_res) {
		fprintf(stderr, "Failed to get server address information\n");
		return 1;
	}

	size_t name_len = strlen(argv[3]);
	ssize_t written = 0;
	while (name_len - written > 0) {
		ssize_t write_res = write(soc, argv[3] + written, name_len - written);
		if (write_res == -1) {
			fprintf(stderr, "Error writing display name to socket\n");
			break;
		}
		else {
			written += write_res;
		}
	}
	if (write(soc, "\n", 1) != 1) {
		fprintf(stderr, "Failed to write newline after display name\n");
		return 1;
	}

	pthread_t receiver_thread;
	struct Receiver_Args r_args = {
		.socket = soc
	};
	pthread_create(&receiver_thread, NULL, receiver_routine, &r_args);

	size_t buflen = 2048;
	char *buf = malloc(sizeof(*buf) * buflen);
	while (1) {
		ssize_t b_read = getline(&buf, &buflen, stdin);
		if (b_read == -1) {
			fprintf(stderr, "getline() in sender failed\n");
			return 1;
		}
		ssize_t b_written = 0;
		while (b_read - b_written > 0) {
			ssize_t tmp = write(soc, buf, b_read);
			if (tmp == -1) {
				fprintf(stderr, "write() failed in sender\n");
				return 1;
			}
			b_written += tmp;
		}

	}

	return 0; //[[unreachable]]
}


void *receiver_routine(void *args) {
	struct Receiver_Args *a = args;
	const uint16_t BUFFER_LEN = 2048;
	char buffer[BUFFER_LEN];
	while (1) {
		ssize_t bytes_read = read(a->socket, buffer, BUFFER_LEN);
		ssize_t written = 0;
		while (bytes_read - written > 0) {
			ssize_t s;
			s = write(STDOUT_FILENO, buffer + written, bytes_read - written);
			if (s == -1) {
				fprintf(stderr, "receiver_routine failed to write()\n");
				break;
			}
			written += s;
		}
	}
}
