#ifndef SERVER_RING_QUEUE_H
#define SERVER_RING_QUEUE_H 1

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <pthread.h>

/* Provides a simple ring queue.
 * The code is derived from my submission for assignment 3, with modifications.
 *
 * Note that Ring and Queue are tightly coupled, e.g. one uses ring_enqueue
 * directly on the ring within the queue. The queue itself is only really 
 * there to bundle the mutex, condition variable, and open/closed status.
 * */

#define RE_STATIC 0x1
#define RE_DYNAMIC 0x2

/* [Transient / scratch comment] Uses for the ring in this application:
 * 1: messages added by the client threads into a shared queue for the broadcast thread to
 *    pull from. data_id is used to identify the client and not send the broadcast to that
 *    client.
 * */
struct Ring_Entry {
	void *data; //64
	uint8_t flags; //8
	uint8_t reserved; //8
	uint16_t reserved2; //16
	int32_t client_fd; //32 Used to identify the client, as a sort of ID
};

struct Ring {
	size_t capacity;
	size_t front;
	size_t num_stored; 
	struct Ring_Entry **entries;
};

struct Queue {
	pthread_mutex_t mutex;
	pthread_cond_t cond_var;
	_Bool closed;
	struct Ring task_ring; //Protected by mutex
};

/* fn ring_enqueue, fn ring_dequeue, fn ring_init
 * ring_dequeue Return Value: 0 on success, nonzero on failure
 * ring_init Return Value: 0 on success, nonzero on failure
 * */
void ring_enqueue(struct Ring *r, struct Ring_Entry *entry);
int ring_dequeue(struct Ring *r, struct Ring_Entry **entry);
int ring_init(struct Ring *r, size_t initial_capacity);
void ring_deinit(struct Ring *r);
void queue_init(struct Queue *q);
void queue_deinit(struct Queue *q);

#endif
