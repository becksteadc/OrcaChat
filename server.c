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

#include "server_ring_queue.h"

void *broadcast_routine(void *args);

struct Queue message_queue;

struct Client_Handler_Args {
	int conn_fd;
};
/* Note: *next and *prev could be combined into one field w/ xor linked list trick
 * 	but it isn't impactful enough to justify.
 *
 * Note: It would probably be more performant to use something more similar to the ring
 * queue setup I have for the outgoing messages, since linked lists and constant
 * dynamic allocations are not ideal. Not to mention that it doesn't scale well to very
 * large numbers of clients.
 *
 * On the other hand, the ring structure doesn't handle holes well (clients leaving
 * out of order) which would be a common occurrence, so I can't use the ring setup
 * in use for message entries after all.
 *
 * */
struct C_Reg_Table {
	struct Client_Reg_Entry *head;
	struct Client_Reg_Entry *tail;
	pthread_mutex_t mutex;
};
struct C_Reg_Table client_registry = {
	.head = NULL,
	.tail = NULL,
	.mutex = PTHREAD_MUTEX_INITIALIZER,
};
struct Client_Reg_Entry {
	int client_sockfd;
	struct Client_Reg_Entry *next;
	FILE *send_stream;
};
/* defun client_register
 * Return Values: 0 on success, 1 on failure.
 * Warning: upon receipt of nonzero return value, the process should likely be aborted.
 * This decision is left to the caller.
 * */
int client_register(FILE *send_stream, int sockfd, char *client_name) {
	int retval = 0;
	struct Client_Reg_Entry *entry = malloc(sizeof(*entry));
	*entry = (struct Client_Reg_Entry) {
		.send_stream = send_stream,
		.client_sockfd = sockfd,
		.next = NULL,
	};

	pthread_mutex_lock(&client_registry.mutex);

	if (client_registry.head == NULL) {
		client_registry.head = entry;
		client_registry.tail = entry;
		goto return_success;
	} else if (client_registry.tail == NULL) {
		fprintf(stderr, "client_registry.tail was null unexpectedly.\n");
		goto return_failure;
	}
	client_registry.tail->next = entry;
	client_registry.tail = entry;
	goto return_success;

return_failure:
	retval = 1;
	exit(1); //XXX Debug - destroy it all.
return_success: //hack: retval is initialized to zero, so no need to change.
	pthread_mutex_unlock(&client_registry.mutex);
	return retval;
}

/* defun client_unregister
 * Return values: 0 for success, nonzero for failure (e.g. the requested client sockfd
 * was not found in the registry list.)
 *
 * */
int client_unregister(int sockfd) {
	int retval = 0;
	pthread_mutex_lock(&client_registry.mutex);
	if (client_registry.head == NULL) goto return_failure;
	struct Client_Reg_Entry *itr = client_registry.head;
	struct Client_Reg_Entry *prev = NULL;
	while (itr) {
		if (itr->client_sockfd == sockfd) {
			if (prev == NULL) {
				client_registry.head = itr->next;
				if (itr->next == NULL)
					client_registry.tail = NULL;
			} else {
				prev->next = itr->next;
			}
			free(itr);
			goto return_success;
		} else {
			prev = itr;
			itr = itr->next;
		}
	}
return_failure:
	retval = 1;
	fprintf(stderr, "unregistering a client failed.\n");
	exit(1);
return_success:
	pthread_mutex_unlock(&client_registry.mutex);
	return retval;
}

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
	queue_init(&message_queue);
	pthread_t broadcast_thread;
	pthread_create(&broadcast_thread, NULL, broadcast_routine, NULL);

	while (1) {
		int conn_socket = accept(listen_socket, NULL, NULL);
		if (conn_socket <= -1) {
			fprintf(stderr, "debug: Accept error, errno=%d\n", errno);
		}
		pthread_t thread;
		struct Client_Handler_Args *args = malloc(sizeof(*args));
		// *args = (struct Client_Handler_Args) { .conn_fd = conn_socket };
		args->conn_fd = conn_socket;
		//printf("debug: creating thread w/ conn_socket=%d\n", args->conn_fd);
		pthread_create(&thread, NULL, client_handler, args);
		pthread_detach(thread);
	}


	//For now... [[unreachable]] (no graceful termination.
	pthread_join(broadcast_thread, NULL);
	queue_deinit(&message_queue);
	close(listen_socket);
}

/* defun broadcast_routine
 * This function is the thread routine for the broadcast thread, whose purpose is to
 * consume messages entered by the client threads into the message_queue, and broadcast
 * these messages to all clients _other_ than the one that sent the message.
 * 
 * Note that despite accepting a void *args, it does not use any arguments, so args
 * is currently set to NULL.
 * */
void *broadcast_routine(void *args) {
	pthread_mutex_lock(&message_queue.mutex);
	while (1) {
		while (message_queue.task_ring.num_stored < 1) {
			pthread_cond_wait(&message_queue.cond_var,
				&message_queue.mutex);
		}
		//printf("debug: broadcast thread woke up\n");
		struct Ring_Entry *entry;
		if (ring_dequeue(&message_queue.task_ring, &entry)) {
			fprintf(stderr, "message queue was unexpectedly empty\n");
		}

		//XXX todo broadcast the entry message to all clients other than
		//the sender.

		struct Client_Reg_Entry *client = client_registry.head;
		while (client) {
			if (client->client_sockfd == entry->client_fd) {
				printf("debug: skipping: cl: %d entry: %d\n",
					client->client_sockfd, entry->client_fd);
			}
			else {
				printf("debug: sending msg to cl %d\n", client->client_sockfd);
				fprintf(client->send_stream, "%s: %s",
					entry->client_name, entry->data);
				fflush(client->send_stream);
			}
			client = client->next;
		}

		if (entry->flags & RE_DATA_DYNAMIC)
			free(entry->data);
		if (entry->flags & RE_DYNAMIC)
			free(entry);
	}
	pthread_mutex_unlock(&message_queue.mutex);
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
	ssize_t buf_len = 256;
	char *buf = malloc(buf_len * sizeof(*buf));
	ssize_t bytes_read = 0;
	int in_fd = dup(a->conn_fd);
	if (in_fd == -1) {
		fprintf(stderr, "Failed to dup() conn_fd=%d, errno=%d\n",
			a->conn_fd, errno);
		goto cleanup_conn_socket;
	}
	int out_fd = dup(a->conn_fd);
	if (out_fd == -1) {
		fprintf(stderr, "Failed to dup() conn_fd=%d, errno=%d\n",
			a->conn_fd, errno);
		goto cleanup_in_fd;
	}

	FILE *conn_in = fdopen(in_fd, "r");
	if (!conn_in) goto cleanup_all_fds;
	FILE *conn_out = fdopen(out_fd, "w");
	if (!conn_out) {
		fclose(conn_in);
		close(out_fd);
		goto cleanup_conn_socket;
	}
	bytes_read = getline(&client_name, &name_len, conn_in);
	if (bytes_read == -1) {
		fprintf(stderr, "getline() failed in client handler\n");
		free(client_name);
	}
	client_name[bytes_read-1] = '\0';
	//printf("%s joined\n", client_name); //XXX debug

	client_register(conn_out, a->conn_fd, client_name);

	//TODO -- Complete function
	while(1) {
		ssize_t b_read = getline(&buf, &buf_len, conn_in);
		if (b_read == -1) {
			free(buf);
			if (ferror(conn_in)) {
				fprintf(stderr, "error on stream is set, errno=%d\n", errno);
			} else if (feof(conn_in)) {
				fprintf(stderr, "eof on stream is set\n");
			}
			fprintf(stderr, "Breaking from user: <%s>'s client loop\n", client_name);
			free(client_name);
			goto cleanup_conn_socket;
		}
		//TODO add received message to shared broadcast queue
		//XXX DEBUG: printf("%s: %s\n", client_name, buf);
		pthread_mutex_lock(&message_queue.mutex);
		struct Ring_Entry *msg_entry = malloc(sizeof(*msg_entry));
		*msg_entry = (struct Ring_Entry) {
			.data = buf,
			.flags = RE_DYNAMIC | RE_DATA_DYNAMIC,
			.client_fd = a->conn_fd,
			.client_name = client_name,
		};
		ring_enqueue(&message_queue.task_ring, msg_entry);
		buf = NULL; //hand ownership of message buffer to the message_queue
		pthread_cond_signal(&message_queue.cond_var);
		pthread_mutex_unlock(&message_queue.mutex);
	}

	free(client_name);
cleanup_all_fds:
	close(out_fd);
cleanup_in_fd:
	close(in_fd);
cleanup_conn_socket:
	close(a->conn_fd);
	free(args);
	return NULL;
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
