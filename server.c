/* Simple TCP chat room server.
 * Operating Systems I, OSU Fall 2026
 *
 * Program plan:
 * 1. Create listening socket infrastructure.
 * 2. Implement mechanisms for accept multithreading: one thread per client.
 * 3. Implement broadcasting thread, which will send messages received from 
 *    a user to all other users. This will use the ring queue structures I've
 *    included.
 * 4. Implement client barebones to test server implementation.
 *
 * Current step: 2
 *
 * Some transient notes:
 * - Need to set up the ring buffer / queue mechanism so that the client threads
 *   can append in received messages, that are then picked up by the broadcasting
 *   thread and sent out to all *other* client threads.
 *   - This means there needs to be some sort of identification in the queue entry of
 *   which thread sent out the message, so it doesn't receive it again.
 * - Don't have to make it terribly robust, just have the broadcast thread loop over
 *   the queue entries and send them out. Queue is, of course, protected by a mutex.
 *
 * [On the problem of needing client IDs...]
 * - What if you just use the file descriptor number for the client connection socket?
 *   That's guaranteed to be unique for each client, and it's just an integer which
 *   you can compare.
 *
 */

#include <sys/socket.h>
#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <unistd.h>
#include <pthread.h>
#include <errno.h>
#include <uuid.h>

#include "server_ring_queue.h"

struct Client_Handler_Args {
	int conn_fd;
	struct Queue *queue; //Appended to by client threads, consumed by broadcast thrd.
};

struct Queue client_registry;
/* fn register_client
 * The client thread passes in an outgoing connection to its socket as a filestream.
 * Additionally, the client passes in the address of a uuid_t, which will be written
 * to so that the calling client has access to their uuid that gets generated.
 * This value will also be stored into the global client_registry
 *
 * */
void client_register(FILE *out_stream, uuid_t *id);
void client_unregister(int client_sockfd);


/* def Client_Registry type
 * Note: *next and *prev could be combined into one field w/ xor linked list trick
 * 	but it isn't impactful enough to justify.
 * Note: uuid_t use should prevent client id duplication via statistical means, avoiding
 * the need for expensive id reference counting & cleanup.
 *
 * Note: It would probably be more performant to use something more similar to the ring
 * queue setup I have for the outgoing messages, since linked lists and constant
 * dynamic allocations are not ideal. Not to mention that it doesn't scale well to very
 * large numbers of clients.
 *
 * Design choice: moving away from the linked list impl. Leaving comment & reasoning
 * here for reference.
 * */
/* ================== Commented out, but left for reference ===================
struct C_Reg_Table {
	struct Client_Registry *head;
	struct Client_Registry *tail;
};
struct Client_Registry {
	struct Client_Registry *next;
	struct Client_Registry *prev;
	FILE *send_stream;
	uuid_t client_id;
};
void register_client(FILE *send_stream) { }
==============================================================================*/

#define CLIENT_BUFFER_LEN 4096

/* fn setup_listener
 * Boilerplate factoring function to reduce the size of main for easier reading.
 * Creates a socket, binds it to all interfaces, and sets it to listen.
 * */
static int setup_listener(int *listener, uint16_t port);
/* fn client_handler
 * Thread routine to handle an incoming client connection. Detached from the
 * main kernel thread by the main function.
 * */
void *client_handler(void *);

/* defun main */
int main(int argc, char **argv) {
	if (argc != 2) {
		fprintf(stderr, "USAGE: %s <listen_port_number>\n");
		return 1;
	}
	int listen_socket;
	uint16_t port = atoi(argv[1]);
	if (setup_listener(&listen_socket, port)) return 1;

	while (1) {
		int conn_socket = accept(listen_socket, NULL, NULL);
		if (conn_socket == -1) {
			fprintf(stderr, "debug: Accept error, errno=%d\n", errno);
		}
		pthread_t thread;
		struct Client_Handler_Args args = { .conn_fd = conn_socket };
		pthread_create(&thread, NULL, client_handler, &args);
		pthread_detach(thread);
	}

	close(listen_socket);
}

/* defun client_handler 
 * Note: it could be more memory-efficient to use dynamically sized buffers for
 * the client_name, in exchange for slower performance.
 * @assumption: MAX_NAME_LEN <= CLIENT_BUFFER_LEN
 * */
#if MAX_NAME_LEN > CLIENT_BUFFER_LEN
#error "Maximum Name Length cannot be larger than the allowed buffer"
#endif
void *client_handler(void *args) {
	struct Client_Handler_Args *a = args;
	size_t name_len = 64;
	char *client_name = malloc(name_len * sizeof(*client_name));
	ssize_t buf_len = 1024;
	char *buf = malloc(buf_len * sizeof(*buf));
	ssize_t bytes_read = 0;
	int in_fd = dup(a->conn_fd);
	if (in_fd == -1) {
		fprintf(stderr, "Failed to dup() conn_fd, errno=%d\n", errno);
		goto cleanup_conn_socket;
	}
	int out_fd = dup(a->conn_fd);
	if (out_fd == -1) {
		fprintf(stderr, "Failed to dup() conn_fd, errno=%d\n", errno);
		goto cleanup_in_fd;
	}

	FILE *conn_in = fdopen(in_fd, "r");
	if (!conn_in) goto cleanup_all_fds;
	FILE *conn_out = fdopen(out_fd, "w");
	bytes_read = getline(&client_name, &name_len, conn_in);
	//printf("%s\n", client_name); //XXX debug

	//TODO -- Complete function
	while(1) {
		ssize_t b_read = getline(&buf, &buf_len, conn_in);
	}

cleanup_all_fds:
	close(out_fd);
cleanup_in_fd:
	close(in_fd);
cleanup_conn_socket:
	close(a->conn_fd);
	return NULL;
	//TODO - use getline() & such to nicely handle buffering for you
}

/* defun setup_listener */
static int setup_listener(int *listener, uint16_t port) {
	*listener = socket(AF_INET, SOCK_STREAM, 0);
	if (*listener == -1) {
		fprintf(stderr, "Failed to create listener socket. Errno=%d\n");
		return 1;
	}
	struct sockaddr_in srv_addr = {0};
	srv_addr.sin_family = AF_INET;
	srv_addr.sin_port = htons(port);
	srv_addr.sin_addr.s_addr = htonl(INADDR_ANY);
	if (bind(
		*listener,
		(struct sockaddr *) &srv_addr,
		sizeof(struct sockaddr_in))
	) {
		fprintf(stderr, "Failed to bind\n");
		return 1;
	}
	if (listen(*listener, SOMAXCONN)) {
		fprintf(stderr, "Failed to listen\n");
		return 1;
	}

	return 0;
}
