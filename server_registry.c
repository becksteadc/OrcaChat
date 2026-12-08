#include "server_registry.h"

struct C_Reg_Table client_registry = {
	.head = NULL,
	.tail = NULL,
	.mutex = PTHREAD_MUTEX_INITIALIZER,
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
		//fprintf(stderr, "client_registry.tail was null unexpectedly.\n");
		goto return_failure;
	}
	client_registry.tail->next = entry;
	client_registry.tail = entry;
	goto return_success;

return_failure:
	retval = 1;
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
	//fprintf(stderr, "unregistering a client failed.\n");
return_success:
	pthread_mutex_unlock(&client_registry.mutex);
	return retval;
}


