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
#include <string.h>
#include <fcntl.h>

#include "server_ring_queue.h"
#include "server_registry.h"

void *broadcast_routine(void *args);
void send_client_names(FILE *client);
enum cmds_enums parse_cmds(char *cmd);
enum cmds_enums_server parse_cmds_server(char *cmd);
void *cli_routine(void *args);

struct Queue message_queue;

struct Client_Handler_Args {
	int conn_fd;
};

enum cmds_enums {
	CMD_LIST,
	CMD_ORCA,
	CMD_NONE
};

enum cmds_enums_server {
    SCMD_QUIT,
	SCMD_NONE
};

enum cmds_enums_server parse_cmds_server(char *cmd){
	if(strncmp(cmd, "--quit", strlen("--quit")) == 0){
		return SCMD_QUIT;
	}
    return SCMD_NONE;

}

enum cmds_enums parse_cmds(char *cmd){
	if(strncmp(cmd, "--list", strlen("--list")) == 0){
		return CMD_LIST;
	}
	if(strncmp(cmd, "--orca", strlen("--orca")) == 0){
		return CMD_ORCA;
	}
	return CMD_NONE;
}

/*
 * defun cli_routine
 * */
void *cli_routine(void *args){
    while(true){
        char *buf = NULL;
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
    int sock_flags = fcntl(listen_socket, F_GETFL);
    sock_flags |= O_NONBLOCK;
    fcntl(listen_socket, F_SETFL, sock_flags);
	queue_init(&message_queue);
	pthread_t broadcast_thread;
	pthread_t cli_thread;
	pthread_create(&broadcast_thread, NULL, broadcast_routine, NULL);
	pthread_create(&cli_thread, NULL, cli_routine, NULL);

	while (1) {
        pthread_mutex_lock(&message_queue.mutex);
        if(message_queue.closed == true){
            break;
        }
        pthread_mutex_unlock(&message_queue.mutex);
		int conn_socket = accept(listen_socket, NULL, NULL);
		if (conn_socket <= -1) {
            if (errno == EWOULDBLOCK || errno == EAGAIN) sleep(1);
            else fprintf(stderr, "debug: Accept error, errno=%d\n", errno);
			continue;
		}
		pthread_t thread;
		struct Client_Handler_Args *args = malloc(sizeof(*args));
		args->conn_fd = conn_socket;
		pthread_create(&thread, NULL, client_handler, args);
		pthread_detach(thread);
	}


	//For now... [[unreachable]] (no graceful termination.
	pthread_join(broadcast_thread, NULL);
	pthread_join(cli_thread, NULL);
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
	struct Ring_Entry *msg_entry = NULL;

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
		buf = NULL; //hand ownership of message buffer to the message_queue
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
	return NULL;
}

/*
 * defun send_client_names
 * */

void send_client_names(FILE *client){
	pthread_mutex_lock(&client_registry.mutex);
	struct Client_Reg_Entry *client_entry = client_registry.head;
	while(client_entry != NULL){
		fprintf(client, "Name: %s\n", client_entry->client_name);
		client_entry = client_entry->next;
	}
	fflush(client);
	pthread_mutex_unlock(&client_registry.mutex);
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
