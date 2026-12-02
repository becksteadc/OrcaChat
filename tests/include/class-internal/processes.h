#ifndef COMMAND_H
#define COMMAND_H

#ifdef _WIN32

// TODO

#else // End Windows impl

#include <sys/select.h>
#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <ctype.h>
#include <errno.h>

#include "remimu.h"
#include "class-internal/timeutil.h"

struct out_buffer {
	int fd;
	FILE* file;
	char* buffer;
	size_t buffer_len;
	size_t buffer_offset;
	size_t prev_buffer_offset;
};

struct process {
	pid_t pid;
	int stdin_fd;
	FILE* stdin_file;

	struct out_buffer stdout_buffer;
	struct out_buffer stderr_buffer;
};

static inline char** args_va_list_to_array(char* command, va_list args) {
	char** array = malloc(sizeof(char*));
	size_t array_size = 1;
	array[0] = command;
	char* latest_arg;
	do {
		latest_arg = va_arg(args, char*);
		array = realloc(array, sizeof(char*) * (array_size + 1));
		++array_size;
		array[array_size - 1] = latest_arg;
	} while(latest_arg);

	return array;
}

static inline struct process _start_command_with_args_array(char* command, char** args_array) {
	int stdin_pipe_fds[2];
	int stdout_pipe_fds[2];
	int stderr_pipe_fds[2];

	pipe(stdin_pipe_fds);
	pipe(stdout_pipe_fds);
	pipe(stderr_pipe_fds);

	pid_t fork_result = fork();
	
	if (fork_result == 0) {
		// Child process
		close(stdin_pipe_fds[1]);
		close(stdout_pipe_fds[0]);
		close(stderr_pipe_fds[0]);

		dup2(stdin_pipe_fds[0], STDIN_FILENO);
		dup2(stdout_pipe_fds[1], STDOUT_FILENO);
		dup2(stderr_pipe_fds[1], STDERR_FILENO);

		close(stdin_pipe_fds[0]);
		close(stdout_pipe_fds[1]);
		close(stderr_pipe_fds[1]);

		execvp(command, args_array);
		exit(1);
	}
	
	// Parent process
	close(stdin_pipe_fds[0]);
	close(stdout_pipe_fds[1]);
	close(stderr_pipe_fds[1]);
	struct process result = {
		.pid = fork_result,
		.stdin_fd = stdin_pipe_fds[1],
		.stdin_file = fdopen(stdin_pipe_fds[1], "w"),
		.stdout_buffer = {
			.fd = stdout_pipe_fds[0],
			.file = fdopen(stdout_pipe_fds[0], "r"),
			.buffer = NULL,
			.buffer_len = 0,
			.buffer_offset = 0,
			.prev_buffer_offset = 0,
		},
		.stderr_buffer = {
			.fd = stderr_pipe_fds[0],
			.file = fdopen(stderr_pipe_fds[0], "r"),
			.buffer = NULL,
			.buffer_len = 0,
			.buffer_offset = 0,
			.prev_buffer_offset = 0
		}
	};

	return result;
}

static inline struct process start_command(char* command, ...) {
	va_list args;
	va_start(args, command);
	
	char** args_array = args_va_list_to_array(command, args);

	struct process result = _start_command_with_args_array(
		command,
		args_array
	);

	free(args_array);
	va_end(args);

	return result;
}

static inline void write_text_to_stdin(struct process* p, const char* data) {
	fwrite(data, sizeof(char), strlen(data), p->stdin_file);
	fflush(p->stdin_file);
}

static inline char* read_text_from_out_buffer(struct out_buffer* buf, size_t n_chars) {
	ssize_t n_unbuffered;
	if (buf->buffer) {
		n_unbuffered = (ssize_t) n_chars - strlen(buf->buffer + buf->buffer_offset);
	} else {
		n_unbuffered = n_chars;
	}

	if (n_unbuffered > 0) {
		buf->buffer = (char*) realloc(buf->buffer, sizeof(char) * (buf->buffer_len + n_unbuffered + 1));
		memset(buf->buffer + buf->buffer_len, '\0', n_unbuffered + 1);
		size_t n_read = fread(buf->buffer + buf->buffer_len, sizeof(char), n_unbuffered, buf->file);
		buf->buffer_len += n_read;
	}

	char* result = (char*) malloc(sizeof(char) * (n_chars + 1));
	result[n_chars] = '\0';
	strncpy(result, buf->buffer + buf->buffer_offset, n_chars);
	buf->prev_buffer_offset = buf->buffer_offset;
	buf->buffer_offset += strlen(result);

	return result;
}

static inline char* read_text_from_stdout(struct process* p, size_t n_chars) {
	return read_text_from_out_buffer(&p->stdout_buffer, n_chars);
}

static inline char* read_text_from_stderr(struct process* p, size_t n_chars) {
	return read_text_from_out_buffer(&p->stderr_buffer, n_chars);
}

static inline char* getline_from_out_buffer(struct out_buffer* buf) {
	char* delimiter_loc = NULL;
	if (!(delimiter_loc = strstr(buf->buffer + buf->buffer_offset, "\n"))) {
		// No newline character in buffer. Read line from process out_buffer.
		char* line = NULL;
		size_t n = 0;
		ssize_t line_len = getline(&line, &n, buf->file);
		
		// Append to buffer
		buf->buffer = (char*) realloc(buf->buffer, sizeof(char) * (buf->buffer_len + line_len + 1));
		strcpy(buf->buffer + buf->buffer_len, line);
		buf->buffer_len += line_len;
		
		// Free line
		free(line);

		// Compute location of \n
		delimiter_loc = buf->buffer + buf->buffer_len + line_len - 1;
	}

	// Copy line from buffer
	size_t line_length = delimiter_loc - (buf->buffer + buf->buffer_offset) + 1;
	char* line = (char*) malloc(sizeof(char) * (line_length + 1));
	line[line_length] = '\0';
	strncpy(line, buf->buffer + buf->buffer_offset, line_length);

	// Advance buffer offset
	buf->prev_buffer_offset = buf->buffer_offset;
	buf->buffer_offset += line_length;

	// Return line
	return line;
}

static inline char* getline_from_stdout(struct process* p) {
	return getline_from_out_buffer(&p->stdout_buffer);
}

static inline char* getline_from_stderr(struct process* p) {
	return getline_from_out_buffer(&p->stderr_buffer);
}

static inline char* getlines_from_out_buffer(struct out_buffer* buf, int n_lines) {
	char* res = NULL;
	size_t res_len = 0;

	for (int i = 0; i < n_lines; ++i) {
		char* line = getline_from_out_buffer(buf);
		size_t line_len = strlen(line);
		res = (char*) realloc(res, sizeof(char) * (res_len + line_len + 1));
		res_len += line_len;
		strcat(res, line);
		free(line);
	}

	return res;
}

static inline char* getlines_from_stdout(struct process* p, int n_lines) {
	return getlines_from_out_buffer(&p->stdout_buffer, n_lines);
}

static inline char* getlines_from_stderr(struct process* p, int n_lines) {
	return getlines_from_out_buffer(&p->stderr_buffer, n_lines);
}

static inline int prefetch_from_out_buffer(struct out_buffer *buf, suseconds_t timeout_usec) {
	fd_set set;
	FD_ZERO(&set);
	FD_SET(buf->fd, &set);

	struct timeval timeout = {
		.tv_sec = 0,
		.tv_usec = timeout_usec
	};

	int select_result;
	do {
		select_result = select(buf->fd + 1, &set, NULL, NULL, &timeout);
		if (select_result == -1 && errno == EBADF) {
			// File descriptor bad (e.g., already closed).
			// Treat as timeout.
			select_result = 0;
		}
	} while (select_result < 0); // Repeat until success or timeout

	if (select_result == 0) {
		// Timed out
		return 1;
	}

	// Data is available. Read up to 1024 chars and append to
	// out_buffer.
	char buffer[1025];
	size_t n_read = read(buf->fd, buffer, 1024);
	if (n_read == 0) {
		return 1; // Buffer closed (process exited). Treat as timeout.
	}
	buffer[n_read] = '\0';
	
	buf->buffer = realloc(buf->buffer, sizeof(char) * (buf->buffer_len + n_read + 1));
	strcpy(buf->buffer + buf->buffer_len, buffer);
	buf->buffer_len += n_read;

	return 0;
}

static inline int prefetch_from_stdout(struct process* p, suseconds_t timeout_usec) {
	return prefetch_from_out_buffer(&p->stdout_buffer, timeout_usec);
}

static inline int prefetch_from_stderr(struct process* p, suseconds_t timeout_usec) {
	return prefetch_from_out_buffer(&p->stderr_buffer, timeout_usec);
}

static inline void prefetch_all_from_out_buffer(struct out_buffer* buf) {
	while(!prefetch_from_out_buffer(buf, 0));
}

static inline void prefetch_all_from_stdout(struct process* p) {
	return prefetch_all_from_out_buffer(&p->stdout_buffer);
}

static inline void prefetch_all_from_stderr(struct process* p) {
	return prefetch_all_from_out_buffer(&p->stderr_buffer);
}

const int ERR_BAD_REGEX = -1;
const suseconds_t TIMEOUT_USEC = 10000000;

static inline int out_buffer_contains_regex(struct out_buffer *buf, const char* regex_pattern, _Bool convert_out_buffer_to_lower, const suseconds_t* timeout_usec) {
	suseconds_t timeout;
	if (timeout_usec) {
		timeout = *timeout_usec;
	} else {
		timeout = TIMEOUT_USEC;
	}

	RegexToken tokens[1024];
	int16_t token_count = 1024;

	if (regex_pattern[0] == '^') {
		regex_pattern += 1;
	}

	char* pattern_prefix = "^.*";
	char* complete_pattern = malloc(sizeof(char) * (strlen(pattern_prefix) + strlen(regex_pattern) + 1));
	strcpy(complete_pattern, pattern_prefix);
	strcat(complete_pattern, regex_pattern);

	int e = regex_parse(complete_pattern, tokens, &token_count, 0);
	if (e) {
		free(complete_pattern);
		return ERR_BAD_REGEX;
	}
	
	int timed_out = 0;
	int64_t match_len;
	char* text_buffer = NULL;
	size_t text_buffer_len = 0;

	if (buf->buffer != NULL && !convert_out_buffer_to_lower) {
		text_buffer = buf->buffer + buf->buffer_offset;
		text_buffer_len = strlen(text_buffer);
	} else if (buf->buffer != NULL && convert_out_buffer_to_lower) {
		text_buffer_len = strlen(buf->buffer + buf->buffer_offset);
		text_buffer = malloc(sizeof(char) * (text_buffer_len + 1));
		text_buffer[text_buffer_len] = '\0';
		
		for (char* src_itr = buf->buffer + buf->buffer_offset,
					*dst_itr = text_buffer;
				*src_itr != '\0';
				++src_itr, ++dst_itr) {
			*dst_itr = tolower(*src_itr);
		}
	}

	do {
		if (text_buffer) {
			match_len = regex_match(tokens, text_buffer, 0, 0, 0, 0);
		} else {
			match_len = regex_match(tokens, "", 0, 0, 0, 0);
		}

		if (match_len == -1) {
			// Match not found. Read more characters
			// from process out_buffer
			timed_out = prefetch_from_out_buffer(buf, timeout);

			if (timed_out) {
				break;
			}
			
			// Update text_buffer
			if (!convert_out_buffer_to_lower) {
				text_buffer = buf->buffer + buf->buffer_offset;
				text_buffer_len = strlen(text_buffer);
			} else {
				size_t new_text_buffer_len = strlen(buf->buffer + buf->buffer_offset);
				text_buffer = realloc(text_buffer, sizeof(char) * (new_text_buffer_len + 1));
				text_buffer[new_text_buffer_len] = '\0';
				
				for (char* src_itr = buf->buffer + buf->buffer_offset + text_buffer_len,
							*dst_itr = text_buffer + text_buffer_len;
						*src_itr != '\0';
						++src_itr, ++dst_itr) {
					*dst_itr = tolower(*src_itr);
				}
				text_buffer_len = new_text_buffer_len;
			}
		}
	} while(!timed_out && match_len == -1);

	// Free text buffer if dynamically allocated
	if (convert_out_buffer_to_lower) {
		free(text_buffer);
		text_buffer = NULL;
		text_buffer_len = 0;
	}

	// Free pattern
	free(complete_pattern);

	if (timed_out) {
		// prefetch_from_out_buffer returned timeout error.
		// return false for no match.
		return 0;
	}

	// No timeout, match found. Advance buffer offset to end of
	// match (match must start at beginning of buffer offset
	// due to prepended ^.*, so simply advance by match length)
	buf->prev_buffer_offset = buf->buffer_offset;
	buf->buffer_offset += match_len;
	
	return 1;
}

static inline int stdout_contains_regex(struct process* p, const char* regex_pattern, _Bool convert_out_buffer_to_lower, const suseconds_t* timeout_usec) {
	return out_buffer_contains_regex(&p->stdout_buffer, regex_pattern, convert_out_buffer_to_lower, timeout_usec);
}

static inline int stderr_contains_regex(struct process* p, const char* regex_pattern, _Bool convert_out_buffer_to_lower, const suseconds_t* timeout_usec) {
	return out_buffer_contains_regex(&p->stderr_buffer, regex_pattern, convert_out_buffer_to_lower, timeout_usec);
}

static inline int string_contains_regex(const char *s, const char* regex_pattern, _Bool convert_string_to_lower, const char** end_of_match) {
	if (!s) {
		return 0;
	}

	RegexToken tokens[1024];
	int16_t token_count = 1024;

	if (regex_pattern[0] == '^') {
		regex_pattern += 1;
	}

	char* pattern_prefix = "^.*";
	char* complete_pattern = malloc(sizeof(char) * (strlen(pattern_prefix) + strlen(regex_pattern) + 1));
	strcpy(complete_pattern, pattern_prefix);
	strcat(complete_pattern, regex_pattern);

	int e = regex_parse(complete_pattern, tokens, &token_count, 0);
	if (e) {
		free(complete_pattern);
		return ERR_BAD_REGEX;
	}
	
	int timed_out = 0;
	int64_t match_len;
	char* text_buffer = NULL;

	size_t text_buffer_len = strlen(s);
	text_buffer = malloc(sizeof(char) * (text_buffer_len + 1));
	if (convert_string_to_lower) {
		text_buffer[text_buffer_len] = '\0';
		
		const char* src_itr;
		char* dst_itr;
		for (src_itr = s, dst_itr = text_buffer;
				*src_itr != '\0';
				++src_itr, ++dst_itr) {
			*dst_itr = tolower(*src_itr);
		}
	} else {
		strcpy(text_buffer, s);
	}

	match_len = regex_match(tokens, text_buffer, 0, 0, 0, 0);

	// Free text buffer
	free(text_buffer);
	text_buffer = NULL;
	text_buffer_len = 0;

	// Free pattern
	free(complete_pattern);
	
	if (end_of_match && match_len != -1) {
		// Update *end_of_match to point to end of match
		*end_of_match = s + match_len;
	}

	return match_len != -1;
}

static inline void rewind_out_buffer(struct out_buffer* buf) {
	buf->buffer_offset = buf->prev_buffer_offset;
}

static inline void rewind_stdout(struct process* p) {
	rewind_out_buffer(&p->stdout_buffer);
}

static inline void rewind_stderr(struct process* p) {
	rewind_out_buffer(&p->stderr_buffer);
}

// Returns -1 if process does not terminate within timeout period.
// Returns -2 if process is killed by signal.
// Otherwise, returns process's exit status.
static inline int wait_for_process_exit_with_timeout(
		struct process* p,
		unsigned long timeout_ms) {
	unsigned long remaining_ms = timeout_ms;

	int status;
	_Bool exited = false;
	for (int i = 0; i < timeout_ms / 100 + 1; ++i) {
		int wait_result = waitpid(p->pid, &status, WNOHANG);
		if (wait_result) {
			if (WIFEXITED(status)) {
				// Return process exit status.
				return WEXITSTATUS(status);
			}
			return -2; // Killed by signal
		} else {
			// Has not exited. Wait 100ms before checking again.
			sleep_ms(100);
		}
	}

	return -1; // Did not terminate within timeout.
}

static inline int wait_for_process_exit(struct process* p) {
	int status;
	waitpid(p->pid, &status, 0);
	if (WIFEXITED(status)) {
		return WEXITSTATUS(status);
	}
	return -1;
}

static inline void close_stdio(struct process* p) {
	fclose(p->stdin_file);
	fclose(p->stdout_buffer.file);
	fclose(p->stderr_buffer.file);
	free(p->stdout_buffer.buffer);
	p->stdout_buffer.buffer = NULL;
	p->stdout_buffer.buffer_len = 0;
	p->stdout_buffer.buffer_offset = 0;
	p->stdout_buffer.prev_buffer_offset = 0;
	free(p->stderr_buffer.buffer);
	p->stderr_buffer.buffer = NULL;
	p->stderr_buffer.buffer_len = 0;
	p->stderr_buffer.buffer_offset = 0;
	p->stderr_buffer.prev_buffer_offset = 0;
}

static inline char* run_to_completion(char* stdin_data, int* exit_status, char* command, ...) {
	va_list args;
	va_start(args, command);
	
	char** args_array = args_va_list_to_array(command, args);

	struct process p = _start_command_with_args_array(
		command,
		args_array
	);

	free(args_array);
	va_end(args);

	if (stdin_data) {
		write_text_to_stdin(&p, stdin_data);
	}

	*exit_status = wait_for_process_exit(&p);

	prefetch_all_from_stdout(&p);

	// Move stdout_buffer.buffer to result
	char* result = p.stdout_buffer.buffer;
	p.stdout_buffer.buffer = NULL;

	// Free other stdio resources
	close_stdio(&p);

	return result;
}

char* run_system_command_to_completion(const char* command) {
	int pipe_fds[2];
	int pipe_result = pipe(pipe_fds);
	
	pid_t fork_result = fork();
	if (fork_result == 0) {
		close(pipe_fds[0]);
		dup2(pipe_fds[1], STDOUT_FILENO);
		close(pipe_fds[1]);
		system(command);
		exit(1);
		return NULL;
	} else if (fork_result > 0) {
		// Capture stdout from child
		close(pipe_fds[1]);
		char* captured = NULL;
		size_t len = 0; 
		char buffer[256];
		
		int read_result;
		size_t total_bytes_read = 0;
		while ((read_result = read(
					pipe_fds[0],
					buffer,
					256)
				) > 0) {
			captured = realloc(
				captured,
				sizeof(char) * (len + read_result + 1)
			);
			memcpy(captured + len, buffer, read_result);
			len += read_result;
			captured[len] = '\0';
		}

		close(pipe_fds[0]);

		if (read_result != 0) {
			free(captured);
			return NULL;
		}

		int termination_info;
		waitpid(fork_result, &termination_info, 0);

		return captured;
	} else {
		close(pipe_fds[0]);
		close(pipe_fds[1]);
		return NULL;
	}
}

#endif // End Linux impl

#endif // End header guards
