#ifndef SERVER_REGISTRY_H
#define SERVER_REGISTRY_H 1

#include <pthread.h>
#include <stdio.h> //FILE *
#include <stdlib.h> //malloc / free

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
 * */
struct C_Reg_Table {
	struct Client_Reg_Entry *head;
	struct Client_Reg_Entry *tail;
	pthread_mutex_t mutex;
};
struct Client_Reg_Entry {
	int client_sockfd;
	char *client_name;
	struct Client_Reg_Entry *next;
	FILE *send_stream;
	pthread_t *thread_handle;
};

extern struct C_Reg_Table client_registry; //server_registry.c

int client_register(FILE *send_stream, int sockfd, char *client_name, pthread_t *th);
int client_unregister(int sockfd);

#endif
