#include <unistd.h>
#include "net_utils.h"

int fullSend(int sock_fd, void *bytes, size_t count) {
	ssize_t written = 0;
	while (count - written > 0) {
		ssize_t s;
		s = write(sock_fd, bytes + written, count - written);
		if (s == -1) {
			return 1;
		}
		written += s;
	}
	return 0;
}
