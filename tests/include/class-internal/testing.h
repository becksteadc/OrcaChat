#ifndef TESTING_H
#define TESTING_H

#define TESTING_EXPORT_FORMAT_STDOUT 1
#define TESTING_EXPORT_FORMAT_GRADESCOPE 2

#ifndef TESTING_EXPORT_FORMAT
#define TESTING_EXPORT_FORMAT TESTING_EXPORT_FORMAT_STDOUT
#endif

struct test_result {
	double score;
	double max_score;
};

struct test {
	struct test_result (*test_function)(void);
	const char* name;
};

struct test_registry {
	struct test* tests;
	size_t n_tests;
};

struct test_registry TEST_REGISTRY = {
	.tests = NULL,
	.n_tests = 0
};

static inline void __add_test(struct test_registry* r, struct test t) {
	r->tests = (struct test*) realloc(r->tests, sizeof(struct test) * (r->n_tests + 1));
	r->tests[r->n_tests] = t;
	++r->n_tests;
}

static inline void __free_registry(struct test_registry* r) {
	free(r->tests);
	r->tests = NULL;
	r->n_tests = 0;
}

#define DEF_TEST(NAME) struct test_result test_##NAME(void);\
void __attribute__((constructor)) __add_test_##NAME(void) {\
	__add_test(\
		&TEST_REGISTRY,\
		(struct test) {\
			.name = "test_"#NAME,\
			.test_function = test_##NAME\
		}\
	);\
}\
struct test_result test_##NAME(void)

#if TESTING_EXPORT_FORMAT == TESTING_EXPORT_FORMAT_GRADESCOPE

void export_test_results(struct test_registry* r, struct test_result* test_results) {
	// Generate string of all per-test JSON objects
	char* test_json_objects = NULL;
	for (int i = 0; i < r->n_tests; ++i) {
		const char* format = "{\"score\":%.2lf,\"max_score\":%.2lf,\"name\":\"%s\"}%s";
		int n_chars = strlen("{\"score\":,\"max_score\":,\"name\":\"\"}");

		int n_digits = (int) test_results[i].score / 10 + 1;
		n_chars += n_digits + 3; // decimal point and hundredths
		n_digits = (int) test_results[i].max_score / 10 + 1;
		n_chars += n_digits + 3;
		n_chars += strlen(r->tests[i].name);
		if (i < r->n_tests - 1) {
			n_chars += 1; // comma between test objects
		}

		char* test_json_object = malloc(sizeof(char) * (n_chars + 1));
		sprintf(
			test_json_object,
			format,
			test_results[i].score,
			test_results[i].max_score,
			r->tests[i].name,
			i < r->n_tests - 1 ? "," : ""
		);

		if (test_json_objects) {
			n_chars += strlen(test_json_objects);
			test_json_objects = realloc(test_json_objects, sizeof(char) * (n_chars + 1));
		} else {
			test_json_objects = malloc(sizeof(char) * (n_chars + 1));
			test_json_objects[0] = '\0';
		}

		strcat(test_json_objects, test_json_object);

		free(test_json_object);
	}

	// Construct final results JSON object, embedding per-test JSON
	// objects in internal `scores` JSON array
	const char* format = "{\"stdout_visibility\":\"visible\",\"tests\":[%s]}";
	int n_chars = strlen("{\"stdout_visibility\":\"visible\",\"tests\":[]}");
	n_chars += strlen(test_json_objects);
	char* results_json = malloc(sizeof(char) * (n_chars + 1));
	sprintf(results_json, format, test_json_objects);
	free(test_json_objects);

	// Write results to file
	FILE* f = fopen("results.json", "w");
	fprintf(f, "%s", results_json);
	fclose(f);
	free(results_json);
}

#elif TESTING_EXPORT_FORMAT == TESTING_EXPORT_FORMAT_STDOUT

void export_test_results(struct test_registry* r, struct test_result* test_results) {
	double total_score = 0.0;
	double total_max_score = 0.0;
	for (int i = 0; i < r->n_tests; ++i) {
		total_score += test_results[i].score;
		total_max_score += test_results[i].max_score;

		printf("Score for %s: %.2lf / %.2lf\n", r->tests[i].name, test_results[i].score, test_results[i].max_score);
	}
	printf("\nTotal score: %.2lf / %.2lf\n", total_score, total_max_score);
}

#endif

#ifdef DEF_TESTING_MAIN

int main(void) {
	struct test_result* test_results = malloc(sizeof(struct test_result) * (TEST_REGISTRY.n_tests));
	for (int i = 0; i < TEST_REGISTRY.n_tests; ++i) {
		test_results[i] = TEST_REGISTRY.tests[i].test_function();
	}
	
	export_test_results(&TEST_REGISTRY, test_results);
	free(test_results);
	__free_registry(&TEST_REGISTRY);
}

#endif

#endif
