#include "server_ring_queue.h"

int ring_enqueue(struct Ring *r, struct Ring_Entry *entry) {
	const size_t end_index = (r->num_stored + r->front) % r->capacity;
	if (r->num_stored < r->capacity) {
		r->entries[end_index] = entry;
		++(r->num_stored);
	} else {
		struct Ring_Entry **new_array = malloc(sizeof(*new_array) * r->capacity * 2);
		if (new_array == nullptr) {
			fprintf(stderr, "malloc failed to create a larger ring array\n");
			return 1;
		}
		for (size_t i = 0; i < r->capacity; ++i) {
			new_array[i] = r->entries[i];
		}
		free(r->entries);
		r->entries = new_array;
		r->front = 0;
		r->capacity *= 2;
		r->entries[(r->num_stored + r->front) % r->capacity] = entry;
		++(r->num_stored);
	}
	return 0;
}

//return 0 on success, 1 on queue empty
int ring_dequeue(struct Ring *r, struct Ring_Entry **entry) {
	if (r->num_stored == 0) return 1;
	*entry = r->entries[r->front];
	r->front = (r->front + 1 ) % r->capacity;
	--(r->num_stored);
	return 0;
}

//0 on success, 1 on failure
int ring_init(struct Ring *r, size_t initial_capacity) {
	*r = (struct Ring) {
		.capacity = initial_capacity,
		.entries = malloc(sizeof(*(r->entries)) * initial_capacity),
		.front = 0,
		.num_stored = 0,
	};
	if (r->entries == nullptr) return 1;
	else return 0;
}

void ring_deinit(struct Ring *r) {
	free(r->entries);
}

#define STARTING_CAPACITY 16
void queue_init(struct Queue *q) {
	pthread_mutex_init(&(q->mutex), nullptr);
	if (pthread_cond_init(&(q->cond_var), nullptr)) {
		fprintf(stderr, "queue_init could not initialize condition var\n");
		abort();
	}
	ring_init(&(q->task_ring), STARTING_CAPACITY);
	q->closed = 0;
}

void queue_deinit(struct Queue *q) {
	pthread_mutex_destroy(&(q->mutex));
	pthread_cond_destroy(&(q->cond_var));
	ring_deinit(&(q->task_ring));
}

