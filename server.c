/* Simple TCP chat room server.
 * Operating Systems I, OSU Fall 2026
 */

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "server_commands.h"
#include "server_registry.h"
#include "server_ring_queue.h"

#define CLIENT_BUFFER_LEN 4096

void *broadcast_routine(void *args);
void *client_handler(void *);
void *cli_routine(void *args);
void send_client_names(FILE *client);
static int setup_listener(int *listener, uint16_t port);

/*
 * fn broadcast_routine
 * This function is the thread routine for the broadcast thread, whose purpose is to
 * consume messages entered by the client threads into the message_queue, and broadcast
 * these messages to all clients _other_ than the one that sent the message.
 *
 * fn client_handler
 * Thread routine to handle an incoming client connection. Detached from the
 * main kernel thread by the main function.
 *
 * fn cli_routine
 * Reads from the server's stdin for server admin commands.
 *
 * fn send_client_names
 * Sends a list of all the attached client names to a given client.
 * (In response to a command from that client)
 *
 * fn setup_listener
 * Boilerplate factoring function to reduce the size of main for easier reading.
 * Creates a socket, binds it to all interfaces, and sets it to listen.
 *
 * */


/* var message_queue
 * A rather core global part of the program. This shared message queue is the
 * main link between the client_handler threads, and the broadcast_routine.
 * Every client thread copies messages into this queue, and the broadcast
 * routine consumes them and sends them out to all other connected clients.
 *
 * The definition for struct Queue is in server_ring_queue.h
 */
struct Queue message_queue;

struct Client_Handler_Args {
	int conn_fd;
};

/*
 * defun cli_routine
 * */
void *cli_routine(void *args){
    while(true){
        char *buf = nullptr;
        size_t n = 1024;
        getline(&buf, &n, stdin);
        enum cmds_enums_server cmd = parse_cmds_server(buf);
        switch(cmd){
        case SCMD_QUIT:
            pthread_mutex_lock(&message_queue.mutex);
            message_queue.closed = true;
            pthread_cond_signal(&message_queue.cond_var);
            pthread_mutex_unlock(&message_queue.mutex);
            return nullptr;
        }
        
    }
}
/* defun main */
int main(int argc, char **argv) {
	if (argc != 2) {
		fprintf(stderr, "USAGE: %s <listen_port_number>\n");
		return 1;
	}
	int listen_socket;
	uint16_t port = atoi(argv[1]);
	if (setup_listener(&listen_socket, port)) return 1;
	int sock_flags = fcntl(listen_socket, F_GETFL);
	sock_flags |= O_NONBLOCK;
	fcntl(listen_socket, F_SETFL, sock_flags);
	queue_init(&message_queue);
	pthread_t broadcast_thread;
	pthread_t cli_thread;
	pthread_create(&broadcast_thread, nullptr, broadcast_routine, nullptr);
	pthread_create(&cli_thread, nullptr, cli_routine, nullptr);

	while (1) {
        pthread_mutex_lock(&message_queue.mutex);
        if(message_queue.closed == true){
            break;
        }
        pthread_mutex_unlock(&message_queue.mutex);
		int conn_socket = accept(listen_socket, nullptr, nullptr);
		if (conn_socket <= -1) {
            if (errno == EWOULDBLOCK || errno == EAGAIN) sleep(1);
            else fprintf(stderr, "debug: Accept error, errno=%d\n", errno);
			continue;
		}
		pthread_t thread;
		struct Client_Handler_Args *args = malloc(sizeof(*args));
		args->conn_fd = conn_socket;
		pthread_create(&thread, nullptr, client_handler, args);
		pthread_detach(thread);
	}


	pthread_join(broadcast_thread, nullptr);
	pthread_join(cli_thread, nullptr);
	queue_deinit(&message_queue);
	close(listen_socket);
}

/* defun broadcast_routine
 * Note that despite accepting a void *args, it does not use any arguments, so args
 * is currently set to nullptr.
 * */
void *broadcast_routine(void *args) {
	pthread_mutex_lock(&message_queue.mutex);
	while (1) {
		while (message_queue.task_ring.num_stored < 1) {
			if(message_queue.closed == true){
				pthread_mutex_unlock(&message_queue.mutex);
				return nullptr;
			}
			pthread_cond_wait(&message_queue.cond_var, &message_queue.mutex);
		}
		struct Ring_Entry *entry;
		if (ring_dequeue(&message_queue.task_ring, &entry)) {
			fprintf(stderr, "message queue was unexpectedly empty\n");
			continue;
		}

		switch(parse_cmds(entry->data)){
		case CMD_LIST:
			send_client_names(entry->client_stream);
			break;
		default:
			fprintf(stderr, "Unimplemented command\n");
			break;
		}

		struct Client_Reg_Entry *client = client_registry.head;
		while (client) {
			if (client->client_sockfd == entry->client_fd) { } //skip
			else {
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
	uint8_t mem_mgmt_flag = 0;
	enum mem_mgmt_map {
		CLIENT_NAME = 0x1, //1
		BUF = 0x2, //2
		CONN_FD = 0x4, //4
		IN_FD = 0x8, //8
		OUT_FD = 0x10, //16
		CONN_IN = 0x20, //32
		CONN_OUT = 0x40, //64
		MSG_ENTRY = 0x80, //128
	};
	struct Client_Handler_Args *a = args;
	mem_mgmt_flag |= CONN_FD; //a->conn_fd file descriptor, passed in as arg.
	size_t name_len = 64;
	ssize_t buf_len = 256;
	ssize_t bytes_read = 0;
	struct Ring_Entry *msg_entry = nullptr;

	char *client_name = malloc(name_len * sizeof(*client_name));
	mem_mgmt_flag |= CLIENT_NAME;
	char *buf = malloc(buf_len * sizeof(*buf));
	mem_mgmt_flag |= BUF;

	int in_fd = dup(a->conn_fd);
	if (in_fd == -1) {
		fprintf(stderr, "Failed to dup() conn_fd=%d, errno=%d\n",
			a->conn_fd, errno);
		goto cleanup;
	}
	mem_mgmt_flag |= IN_FD;

	int out_fd = dup(a->conn_fd);
	if (out_fd == -1) {
		fprintf(stderr, "Failed to dup() conn_fd=%d, errno=%d\n",
			a->conn_fd, errno);
		goto cleanup;
	}
	mem_mgmt_flag |= OUT_FD;

	FILE *conn_in = fdopen(in_fd, "r");
	if (!conn_in) goto cleanup;
	mem_mgmt_flag &= ~(IN_FD);
	mem_mgmt_flag |= CONN_IN;

	FILE *conn_out = fdopen(out_fd, "w");
	if (!conn_out) goto cleanup;
	mem_mgmt_flag &= ~(OUT_FD);
	mem_mgmt_flag |= CONN_OUT;

	bytes_read = getline(&client_name, &name_len, conn_in);
	mem_mgmt_flag |= CLIENT_NAME;

	if (bytes_read == -1) {
		fprintf(stderr, "getline() failed in client handler\n");
		goto cleanup;
	}
	client_name[bytes_read-1] = '\0';

	if (client_register(conn_out, a->conn_fd, client_name))
		fprintf(stderr, "client_register() failed unexpectedly.\n");

	while(1) {
		ssize_t b_read = getline(&buf, &buf_len, conn_in);
		mem_mgmt_flag |= BUF;
		if (b_read == -1) {
			//free(buf);
			if (ferror(conn_in)) {
				fprintf(stderr, "error on stream is set, errno=%d\n", errno);
			} else if (feof(conn_in)) {
				fprintf(stderr, "eof on stream is set\n");
			}
			fprintf(stderr, "Breaking from user: <%s>'s client loop\n", client_name);
			goto cleanup;
		}
		pthread_mutex_lock(&message_queue.mutex);
        if (message_queue.closed == true) {
            pthread_mutex_unlock(&message_queue.mutex);
            fprintf(stderr, "orca\n");
            goto cleanup;
        }
		msg_entry = malloc(sizeof(*msg_entry));
		mem_mgmt_flag |= MSG_ENTRY;
		*msg_entry = (struct Ring_Entry) {
			.data = buf,
			.flags = RE_DYNAMIC | RE_DATA_DYNAMIC,
			.client_fd = a->conn_fd,
			.client_name = client_name,
			.client_stream = conn_out
		};
		if (ring_enqueue(&message_queue.task_ring, msg_entry)) {
			fprintf(stderr, "ring_enqueue failed\n");
			goto cleanup;
		}
		mem_mgmt_flag &= ~(MSG_ENTRY);
		buf = nullptr; //hand ownership of message buffer to the message_queue
		mem_mgmt_flag &= ~(BUF);
		pthread_cond_signal(&message_queue.cond_var);
		pthread_mutex_unlock(&message_queue.mutex);
	}

cleanup:
	uint8_t clean_idx = 0x01;
	client_unregister(a->conn_fd);
	while (clean_idx) {
		switch (clean_idx) {
		case CLIENT_NAME:
			if (mem_mgmt_flag & CLIENT_NAME) free(client_name);
			break;
		case BUF:
			if (mem_mgmt_flag & BUF) free(buf);
			break;
		case CONN_FD:
			if (mem_mgmt_flag & CONN_FD) close(a->conn_fd);
			break;
		case IN_FD:
			if (mem_mgmt_flag & IN_FD) close(in_fd);
			break;
		case OUT_FD:
			if (mem_mgmt_flag & OUT_FD) close(out_fd);
			break;
		case CONN_IN:
			if (mem_mgmt_flag & CONN_IN) fclose(conn_in);
			break;
		case CONN_OUT:
			if (mem_mgmt_flag & CONN_OUT) fclose(conn_out);
			break;
		case MSG_ENTRY:
			if (mem_mgmt_flag & MSG_ENTRY) free(msg_entry);
			break;
		}
		clean_idx = clean_idx << 0x01;
		//using unsigned left shift overflow to abort the while loop
	}
	free(a);
	return nullptr;
}

/*
 * defun send_client_names
 * */
void send_client_names(FILE *client){
	pthread_mutex_lock(&client_registry.mutex);
	struct Client_Reg_Entry *client_entry = client_registry.head;
	while(client_entry != nullptr){
		fprintf(client, "Name: %s\n", client_entry->client_name);
		client_entry = client_entry->next;
	}
	fflush(client);
	pthread_mutex_unlock(&client_registry.mutex);
}

/* defun setup_listener
 * A simple convenience function that serves only to set the server's listener
 * socket up initially. Called once in the program, and not exported (static).
 * */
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
