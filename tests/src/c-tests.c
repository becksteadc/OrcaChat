#include <netdb.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>
#include <errno.h>
#include <stdio.h>
#include <sys/types.h>
#include <sys/stat.h>

#include "class-internal/processes.h"

#define DEF_TESTING_MAIN
#ifndef TESTING_EXPORT_FORMAT
#define TESTING_EXPORT_FORMAT TESTING_EXPORT_FORMAT_STDOUT
#endif
#include "class-internal/timeutil.h"
#include "class-internal/testing.h"
#include <sys/stat.h>

const char* server_valgrind_log_file = "tests/data/server.valgrind.log";
const char* client1_valgrind_log_file = "tests/data/client1.valgrind.log";
const char* client2_valgrind_log_file = "tests/data/client2.valgrind.log";

char* read_file(const char* file_path) {
	FILE* f = fopen(file_path, "r");
	if (!f) {
		return NULL;
	}

	char* result = NULL;
	size_t result_len = 0;

	ssize_t getline_ret;
	do {
		char* line = NULL;
		size_t n = 0;
		getline_ret = getline(&line, &n, f);
		if (getline_ret > 0) {
			result = realloc(result, sizeof(char) * (result_len + getline_ret + 1));
			strcpy(result + result_len, line);
			result_len += getline_ret;
		}
		free(line);
	} while(getline_ret >= 0);

	fclose(f);

	return result;
}

_Bool is_server_running(int port) {
	char command[1024];
	sprintf(command, "ss -tln | grep ':%d' | wc -l", port);
	char* ss_result = run_system_command_to_completion(command);
	int wc = strtol(ss_result, NULL, 10);
	free(ss_result);
	return wc != 0;
}

int random_available_port() {
	_Bool found = false;
	int port;
	while (!found) {
		port = rand() % 20000 + 40000;
		if (!is_server_running(port)) {
			found = true;
		}
	}
	return port;
}

int start_server(int port, struct process* p, _Bool valgrind) {
	char port_str[256];
	sprintf(port_str, "%d", port);
	_Bool restart = true;
	_Bool started = false;
	for (int i = 0; i < 5 && restart; ++i) {
		restart = false;
		if (valgrind) {
			char log_file_arg[256];
			sprintf(log_file_arg, "--log-file=%s", server_valgrind_log_file);
			*p = start_command("valgrind", log_file_arg, "./chat-server", port_str, NULL);
		} else {
			*p = start_command("./chat-server", port_str, NULL);
		}
		for (int j = 0; j < 5; ++j) {
			sleep_ms(valgrind ? 1000 : 100);
			if (is_server_running(port)) {
				started = true;
				break;
			}
			suseconds_t timeout_usec = 0;
			int stderr_contains_bind_failure = stderr_contains_regex(p, "failed to bind", true, &timeout_usec);
			rewind_stderr(p);
			int stderr_contains_listen_failure = stderr_contains_regex(p, "failed to listen", true, &timeout_usec);
			rewind_stderr(p);
			if (stderr_contains_bind_failure || stderr_contains_listen_failure) {
				// Failed to bind. Wait a moment before restarting
				// server.
				kill(p->pid, SIGKILL);
				wait_for_process_exit(p);
				close_stdio(p);
				sleep_ms(valgrind ? 3000 : 1000);
				restart = true;
				break;
			}
		}

		if (!started && !restart) { // timeout
			kill(p->pid, SIGKILL);
			wait_for_process_exit(p);
			close_stdio(p);
		}
	}

	return started ? 0 : 1;
}

// Returns -1 on failure port number on success
int start_server_n_attempts(struct process *p, int n, _Bool valgrind) {
	_Bool started = false;
	int port;
	for (int i = 0; i < n && !started; ++i) {
		port = random_available_port();
		int start_server_res = start_server(port, p, valgrind);
		if (start_server_res == 0) {
			started = true;
		}
	}

	if (started) {
		return port;
	}
	return -1;
}

DEF_TEST(server_binds_correctly_and_blocks_on_available_port) {
	struct test_result res = {
		.score = 0,
		.max_score = 5
	};

	struct process server_process_1;
	int port = start_server_n_attempts(&server_process_1, 3, false);
	if (port < 0) {
		puts("Error: Made several attempts to start server on various available ports, but the server did not start, or it did not bind to the port specified via the command-line argument, or it bound to the port but immediately exited.");
		return res;
	}

	kill(server_process_1.pid, SIGKILL);
	wait_for_process_exit(&server_process_1);
	close_stdio(&server_process_1);

	res.score = res.max_score;
	return res;
}


DEF_TEST(server_prints_bind_failure_message) {
	struct test_result res = {
		.score = 0,
		.max_score = 5
	};

	struct process server_process_1;
	int port = start_server_n_attempts(&server_process_1, 3, false);
	if (port < 0) {
		puts("Error: Made several attempts to start server on various available ports, but the server did not start, or it did not bind to the port specified via the command-line argument, or it bound to the port but immediately exited.");
		return res;
	}

	char port_str[256];
	sprintf(port_str, "%d", port);
	struct process server_process_2 = start_command("./chat-server", port_str, NULL);
	suseconds_t timeout_usec = 1000000;
	int contains_failure = stderr_contains_regex(&server_process_2, "failed to bind", true, &timeout_usec);
	if (!contains_failure) {
		rewind_stderr(&server_process_2);
		timeout_usec = 0;
		contains_failure = stderr_contains_regex(&server_process_2, "failed to listen", true, &timeout_usec);
	}

	kill(server_process_1.pid, SIGKILL);
	wait_for_process_exit(&server_process_1);
	close_stdio(&server_process_1);
	kill(server_process_2.pid, SIGKILL);
	wait_for_process_exit(&server_process_2);
	close_stdio(&server_process_2);

	if (!contains_failure) {
		puts("Error: Expected server to print 'failed to bind' or 'failed to listen' (verbatim) to STANDARD ERROR when given a port number that\'s currently in use, but it didn\'t.");
		return res;
	}

	res.score = res.max_score;
	return res;
}


DEF_TEST(server_listens_and_accepts_multiple_clients) {
	struct test_result res = {
		.score = 0,
		.max_score = 5
	};

	struct process server_process;
	int port = start_server_n_attempts(&server_process, 3, false);
	if (port < 0) {
		puts("Error: Made several attempts to start server on various available ports, but the server did not start, or it did not bind to the port specified via the command-line argument, or it bound to the port but immediately exited.");
		return res;
	}

	// Connect to server
	int client_1_socket_fd = socket(AF_INET, SOCK_STREAM, 0);
	int client_2_socket_fd = socket(AF_INET, SOCK_STREAM, 0);

	/*
	struct sockaddr_in addr = {0};
	addr.sin_family = AF_INET;
	addr.sin_port = htons(port);
	inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
	
	int connect_result = connect(client_1_socket_fd, (struct sockaddr*) &addr, sizeof(addr));
	*/

	char port_str[256];
	sprintf(port_str, "%d", port);
	struct addrinfo* list;
	struct addrinfo hints = {0};
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	hints.ai_protocol = 0;
	int getaddrinfo_res = getaddrinfo("localhost", port_str, &hints, &list);
	if (getaddrinfo_res) {
		printf("Error: After starting server via './chat-server %d', failed to get server address information via getaddrinfo().\n", port);
		close(client_1_socket_fd);
		close(client_2_socket_fd);
		close_stdio(&server_process);
		return res;
	}

	struct addrinfo* itr = list;
	int connect_result = -1;
	while (connect_result != 0 && itr) {
		connect_result = connect(client_1_socket_fd, itr->ai_addr, itr->ai_addrlen);
		if (connect_result != 0) {
			// Failure. Try next addrinfo, if any
			itr = itr->ai_next;
		}
	}

	if (connect_result != 0) {
		printf("Error: After starting server via './chat-server %d', failed to connect to server on localhost (IPv4 address '127.0.0.1', TCP port %d) via connect().\n", port, port);
		close(client_1_socket_fd);
		close(client_2_socket_fd);
		close_stdio(&server_process);
		return res;
	}

	// connect_result = connect(client_2_socket_fd, (struct sockaddr*) &addr, sizeof(addr));

	itr = list;
	connect_result = -1;
	while (connect_result != 0 && itr) {
		connect_result = connect(client_2_socket_fd, itr->ai_addr, itr->ai_addrlen);
		if (connect_result != 0) {
			// Failure. Try next addrinfo, if any
			itr = itr->ai_next;
		}
	}

	if (connect_result != 0) {
		printf("Error: After starting server via './chat-server %d', failed to connect SECOND concurrent client to server on localhost (IPv4 address '127.0.0.1', TCP port %d) via connect().\n", port, port);
		close(client_1_socket_fd);
		close(client_2_socket_fd);
		close_stdio(&server_process);
		return res;
	}

	freeaddrinfo(list);

	kill(server_process.pid, SIGKILL);
	wait_for_process_exit(&server_process);
	close(client_1_socket_fd);
	close(client_2_socket_fd);
	close_stdio(&server_process);

	res.score = res.max_score;
	return res;
}


DEF_TEST(server_can_relay_one_message_to_other_clients) {
	struct test_result res = {
		.score = 0,
		.max_score = 15
	};

	struct process server_process;
	int port = start_server_n_attempts(&server_process, 3, false);
	if (port < 0) {
		puts("Error: Made several attempts to start server on various available ports, but the server did not start, or it did not bind to the port specified via the command-line argument, or it bound to the port but immediately exited.");
		return res;
	}

	// Connect to server
	int client_1_socket_fd = socket(AF_INET, SOCK_STREAM, 0);
	int client_2_socket_fd = socket(AF_INET, SOCK_STREAM, 0);

	struct sockaddr_in addr = {0};
	addr.sin_family = AF_INET;
	addr.sin_port = htons(port);
	inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
	
	int connect_result = connect(client_1_socket_fd, (struct sockaddr*) &addr, sizeof(addr));
	if (connect_result != 0) {
		printf("Error: After starting server via './chat-server %d', failed to connect to server on localhost (IPv4 address '127.0.0.1', TCP port %d) via connect().\n", port, port);
		close(client_1_socket_fd);
		close(client_2_socket_fd);
		close_stdio(&server_process);
		return res;
	}

	connect_result = connect(client_2_socket_fd, (struct sockaddr*) &addr, sizeof(addr));
	if (connect_result != 0) {
		printf("Error: After starting server via './chat-server %d', failed to connect SECOND concurrent client to server on localhost (IPv4 address '127.0.0.1', TCP port %d) via connect().\n", port, port);
		close(client_1_socket_fd);
		close(client_2_socket_fd);
		close_stdio(&server_process);
		return res;
	}

	// Wait a moment to make sure server has accepted both connections
	// and is prepared to relay messages between tjem
	sleep_ms(500);
	
	int flags = fcntl(client_1_socket_fd, F_GETFL, 0);
	fcntl(client_1_socket_fd, F_SETFL, flags | O_NONBLOCK);
	flags = fcntl(client_2_socket_fd, F_GETFL, 0);
	fcntl(client_2_socket_fd, F_SETFL, flags | O_NONBLOCK);

	int client_1_write_socket_fd = dup(client_1_socket_fd);
	FILE* client_1_socket_read_file = fdopen(client_1_socket_fd, "r");
	FILE* client_1_socket_write_file = fdopen(client_1_write_socket_fd, "w");
	int client_2_write_socket_fd = dup(client_2_socket_fd);
	FILE* client_2_socket_read_file = fdopen(client_2_socket_fd, "r");
	FILE* client_2_socket_write_file = fdopen(client_2_write_socket_fd, "w");

	// Send screen names of both clients
	fprintf(client_1_socket_write_file, "client 1\n");
	fflush(client_1_socket_write_file);
	fprintf(client_2_socket_write_file, "client 2\n");
	fflush(client_2_socket_write_file);

	// Send message from client 1 to client 2
	fprintf(client_1_socket_write_file, "hello\n");
	fflush(client_1_socket_write_file);

	// Client 2 should either receive screen name (client 1) or
	// actual message (hello). It should receive screen name if and only
	// if screen names aren't properly implemented
	sleep_ms(500); // Wait a moment to make sure client 2's socket buffer has the full message
	char* line = NULL;
	size_t n = 0;
	ssize_t line_length = getline(&line, &n, client_2_socket_read_file);
	if (line_length == -1) {
		puts("Error: Simulated client 1 sent screen name 'client 1\\n' followed by message 'hello\\n' to server, but simulated client 2 was unable to read the message via getline() on its socket. Make sure that messages are formatted properly, including \\n at the end of every message sent.");
		kill(server_process.pid, SIGKILL);
		wait_for_process_exit(&server_process);
		fclose(client_1_socket_read_file);
		fclose(client_1_socket_write_file);
		fclose(client_2_socket_read_file);
		fclose(client_2_socket_write_file);
		free(line);
		close_stdio(&server_process);
		return res;
	}

	line[line_length - 1] = '\0'; // Remove \n for printing errors below

	if (strstr(line, "hello") == NULL && strstr(line, "client 1") == NULL) {
		printf("Error: Simulated client 1 sent screen name 'client 1\\n' followed by message 'hello\\n' to server; expected simulated client 2's received message to contain 'hello', but it didn't. Received message '%s\\n'\n", line);
		kill(server_process.pid, SIGKILL);
		wait_for_process_exit(&server_process);
		fclose(client_1_socket_read_file);
		fclose(client_1_socket_write_file);
		fclose(client_2_socket_read_file);
		fclose(client_2_socket_write_file);
		free(line);
		close_stdio(&server_process);
		return res;
	}

	kill(server_process.pid, SIGKILL);
	wait_for_process_exit(&server_process);
	fclose(client_1_socket_read_file);
	fclose(client_1_socket_write_file);
	fclose(client_2_socket_read_file);
	fclose(client_2_socket_write_file);
	free(line);
	close_stdio(&server_process);

	res.score = res.max_score;
	return res;
}


DEF_TEST(server_relayed_messages_contain_screen_names_of_senders) {
	struct test_result res = {
		.score = 0,
		.max_score = 10
	};

	struct process server_process;
	int port = start_server_n_attempts(&server_process, 3, false);
	if (port < 0) {
		puts("Error: Made several attempts to start server on various available ports, but the server did not start, or it did not bind to the port specified via the command-line argument, or it bound to the port but immediately exited.");
		return res;
	}

	// Connect to server
	int client_1_socket_fd = socket(AF_INET, SOCK_STREAM, 0);
	int client_2_socket_fd = socket(AF_INET, SOCK_STREAM, 0);

	struct sockaddr_in addr = {0};
	addr.sin_family = AF_INET;
	addr.sin_port = htons(port);
	inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
	
	int connect_result = connect(client_1_socket_fd, (struct sockaddr*) &addr, sizeof(addr));
	if (connect_result != 0) {
		printf("Error: After starting server via './chat-server %d', failed to connect to server on localhost (IPv4 address '127.0.0.1', TCP port %d) via connect().\n", port, port);
		close(client_1_socket_fd);
		close(client_2_socket_fd);
		close_stdio(&server_process);
		return res;
	}

	connect_result = connect(client_2_socket_fd, (struct sockaddr*) &addr, sizeof(addr));
	if (connect_result != 0) {
		printf("Error: After starting server via './chat-server %d', failed to connect SECOND concurrent client to server on localhost (IPv4 address '127.0.0.1', TCP port %d) via connect().\n", port, port);
		close(client_1_socket_fd);
		close(client_2_socket_fd);
		close_stdio(&server_process);
		return res;
	}

	// Wait a moment to make sure server has accepted both connections
	// and is prepared to relay messages between tjem
	sleep_ms(500);
	
	int flags = fcntl(client_1_socket_fd, F_GETFL, 0);
	fcntl(client_1_socket_fd, F_SETFL, flags | O_NONBLOCK);
	flags = fcntl(client_2_socket_fd, F_GETFL, 0);
	fcntl(client_2_socket_fd, F_SETFL, flags | O_NONBLOCK);

	int client_1_write_socket_fd = dup(client_1_socket_fd);
	FILE* client_1_socket_read_file = fdopen(client_1_socket_fd, "r");
	FILE* client_1_socket_write_file = fdopen(client_1_write_socket_fd, "w");
	int client_2_write_socket_fd = dup(client_2_socket_fd);
	FILE* client_2_socket_read_file = fdopen(client_2_socket_fd, "r");
	FILE* client_2_socket_write_file = fdopen(client_2_write_socket_fd, "w");

	// Send screen names of both clients
	fprintf(client_1_socket_write_file, "client 1\n");
	fflush(client_1_socket_write_file);
	fprintf(client_2_socket_write_file, "client 2\n");
	fflush(client_2_socket_write_file);

	// Send message from client 1 to client 2
	fprintf(client_1_socket_write_file, "hello\n");
	fflush(client_1_socket_write_file);

	// Message received by client 2 should start with "client 1:"
	sleep_ms(500); // Wait a moment to make sure client 2's socket buffer has the full message
	char* line = NULL;
	size_t n = 0;
	ssize_t line_length = getline(&line, &n, client_2_socket_read_file);
	if (line_length == -1) {
		puts("Error: Simulated client 1 sent screen name 'client 1\\n' followed by message 'hello\\n' to server, but simulated client 2 was unable to read the message via getline() on its socket. Make sure that messages are formatted properly, including \\n at the end of every message sent.");
		kill(server_process.pid, SIGKILL);
		wait_for_process_exit(&server_process);
		fclose(client_1_socket_read_file);
		fclose(client_1_socket_write_file);
		fclose(client_2_socket_read_file);
		fclose(client_2_socket_write_file);
		free(line);
		close_stdio(&server_process);
		return res;
	}

	line[line_length - 1] = '\0'; // Remove \n for printing errors below

	if (strstr(line, "client 1:") != line) {
		printf("Error: Simulated client 1 sent screen name 'client 1\\n' followed by message 'hello\\n' to server; expected simulated client 2's received message to start with 'client 1:' (i.e., the screen name of client 1), but it didn't. Received message '%s\\n'\n", line);
		kill(server_process.pid, SIGKILL);
		wait_for_process_exit(&server_process);
		fclose(client_1_socket_read_file);
		fclose(client_1_socket_write_file);
		fclose(client_2_socket_read_file);
		fclose(client_2_socket_write_file);
		free(line);
		close_stdio(&server_process);
		return res;
	}

	kill(server_process.pid, SIGKILL);
	wait_for_process_exit(&server_process);
	fclose(client_1_socket_read_file);
	fclose(client_1_socket_write_file);
	fclose(client_2_socket_read_file);
	fclose(client_2_socket_write_file);
	free(line);
	close_stdio(&server_process);

	res.score = res.max_score;
	return res;
}


DEF_TEST(server_can_relay_multiple_messages_to_other_clients) {
	struct test_result res = {
		.score = 0,
		.max_score = 10
	};

	struct process server_process;
	int port = start_server_n_attempts(&server_process, 3, false);
	if (port < 0) {
		puts("Error: Made several attempts to start server on various available ports, but the server did not start, or it did not bind to the port specified via the command-line argument, or it bound to the port but immediately exited.");
		return res;
	}

	// Connect to server
	int client_1_socket_fd = socket(AF_INET, SOCK_STREAM, 0);
	int client_2_socket_fd = socket(AF_INET, SOCK_STREAM, 0);

	struct sockaddr_in addr = {0};
	addr.sin_family = AF_INET;
	addr.sin_port = htons(port);
	inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
	
	int connect_result = connect(client_1_socket_fd, (struct sockaddr*) &addr, sizeof(addr));
	if (connect_result != 0) {
		printf("Error: After starting server via './chat-server %d', failed to connect to server on localhost (IPv4 address '127.0.0.1', TCP port %d) via connect().\n", port, port);
		close(client_1_socket_fd);
		close(client_2_socket_fd);
		close_stdio(&server_process);
		return res;
	}

	connect_result = connect(client_2_socket_fd, (struct sockaddr*) &addr, sizeof(addr));
	if (connect_result != 0) {
		printf("Error: After starting server via './chat-server %d', failed to connect SECOND concurrent client to server on localhost (IPv4 address '127.0.0.1', TCP port %d) via connect().\n", port, port);
		close(client_1_socket_fd);
		close(client_2_socket_fd);
		close_stdio(&server_process);
		return res;
	}

	// Wait a moment to make sure server has accepted both connections
	// and is prepared to relay messages between tjem
	sleep_ms(500);
	
	int flags = fcntl(client_1_socket_fd, F_GETFL, 0);
	fcntl(client_1_socket_fd, F_SETFL, flags | O_NONBLOCK);
	flags = fcntl(client_2_socket_fd, F_GETFL, 0);
	fcntl(client_2_socket_fd, F_SETFL, flags | O_NONBLOCK);

	int client_1_write_socket_fd = dup(client_1_socket_fd);
	FILE* client_1_socket_read_file = fdopen(client_1_socket_fd, "r");
	FILE* client_1_socket_write_file = fdopen(client_1_write_socket_fd, "w");
	int client_2_write_socket_fd = dup(client_2_socket_fd);
	FILE* client_2_socket_read_file = fdopen(client_2_socket_fd, "r");
	FILE* client_2_socket_write_file = fdopen(client_2_write_socket_fd, "w");

	// Send screen names of both clients
	fprintf(client_1_socket_write_file, "client 1\n");
	fflush(client_1_socket_write_file);
	fprintf(client_2_socket_write_file, "client 2\n");
	fflush(client_2_socket_write_file);

	// Send two messages from client 1 to client 2
	fprintf(client_1_socket_write_file, "hello1\ngoodbye1\n");
	fflush(client_1_socket_write_file);

	// Send two messages from client 2 to client 1
	fprintf(client_2_socket_write_file, "hello2\ngoodbye2\n");
	fflush(client_2_socket_write_file);

	// Make sure all messages are received
	sleep_ms(500); // Wait a moment to make sure messages are in socket buffers
	char* line = NULL;
	size_t n = 0;
	ssize_t line_length = getline(&line, &n, client_2_socket_read_file);
	if (line_length == -1) {
		puts("Error: Simulated clients 1 and 2 both sent screen names followed by several messages to server, but one or both clients were unable to read the messages via getline() on their sockets. Make sure that messages are formatted properly, including \\n at the end of every message sent.");
		kill(server_process.pid, SIGKILL);
		wait_for_process_exit(&server_process);
		fclose(client_1_socket_read_file);
		fclose(client_1_socket_write_file);
		fclose(client_2_socket_read_file);
		fclose(client_2_socket_write_file);
		free(line);
		close_stdio(&server_process);
		return res;
	}

	line[line_length - 1] = '\0'; // Remove \n for printing errors below

	if (strstr(line, "hello1") == NULL && strstr(line, "client 1") == NULL) {
		printf("Error: Simulated client 1 sent screen name 'client 1\\n' followed by message 'hello1\\n' and then 'goodbye1\\n' to server; expected simulated client 2's first received message to contain 'hello1', but it didn't. Received message '%s\\n'\n", line);
		kill(server_process.pid, SIGKILL);
		wait_for_process_exit(&server_process);
		fclose(client_1_socket_read_file);
		fclose(client_1_socket_write_file);
		fclose(client_2_socket_read_file);
		fclose(client_2_socket_write_file);
		free(line);
		close_stdio(&server_process);
		return res;
	}

	free(line);

	line = NULL;
	n = 0;
	line_length = getline(&line, &n, client_2_socket_read_file);
	if (line_length == -1) {
		puts("Error: Simulated clients 1 and 2 both sent screen names followed by several messages to server, but one or both clients were unable to read the messages via getline() on their sockets. Make sure that messages are formatted properly, including \\n at the end of every message sent.");
		kill(server_process.pid, SIGKILL);
		wait_for_process_exit(&server_process);
		fclose(client_1_socket_read_file);
		fclose(client_1_socket_write_file);
		fclose(client_2_socket_read_file);
		fclose(client_2_socket_write_file);
		free(line);
		close_stdio(&server_process);
		return res;
	}

	line[line_length - 1] = '\0'; // Remove \n for printing errors below

	if (strstr(line, "goodbye1") == NULL && strstr(line, "hello1") == NULL) {
		printf("Error: Simulated client 1 sent screen name 'client 1\\n' followed by message 'hello1\\n' and then 'goodbye1\\n' to server; expected simulated client 2's second received message to contain 'goodbye1', but it didn't. Received message '%s\\n'\n", line);
		kill(server_process.pid, SIGKILL);
		wait_for_process_exit(&server_process);
		fclose(client_1_socket_read_file);
		fclose(client_1_socket_write_file);
		fclose(client_2_socket_read_file);
		fclose(client_2_socket_write_file);
		free(line);
		close_stdio(&server_process);
		return res;
	}

	free(line);

	line = NULL;
	n = 0;
	line_length = getline(&line, &n, client_1_socket_read_file);
	if (line_length == -1) {
		puts("Error: Simulated clients 1 and 2 both sent screen names followed by several messages to server, but one or both clients were unable to read the messages via getline() on their sockets. Make sure that messages are formatted properly, including \\n at the end of every message sent.");
		kill(server_process.pid, SIGKILL);
		wait_for_process_exit(&server_process);
		fclose(client_1_socket_read_file);
		fclose(client_1_socket_write_file);
		fclose(client_2_socket_read_file);
		fclose(client_2_socket_write_file);
		free(line);
		close_stdio(&server_process);
		return res;
	}

	line[line_length - 1] = '\0'; // Remove \n for printing errors below

	if (strstr(line, "hello2") == NULL && strstr(line, "client 2") == NULL) {
		printf("Error: Simulated client 2 sent screen name 'client 2\\n' followed by message 'hello2\\n' and then 'goodbye2\\n' to server; expected simulated client 1's first received message to contain 'hello2', but it didn't. Received message '%s\\n'\n", line);
		kill(server_process.pid, SIGKILL);
		wait_for_process_exit(&server_process);
		fclose(client_1_socket_read_file);
		fclose(client_1_socket_write_file);
		fclose(client_2_socket_read_file);
		fclose(client_2_socket_write_file);
		free(line);
		close_stdio(&server_process);
		return res;
	}

	free(line);

	line = NULL;
	n = 0;
	line_length = getline(&line, &n, client_1_socket_read_file);
	if (line_length == -1) {
		puts("Error: Simulated clients 1 and 2 both sent screen names followed by several messages to server, but one or both clients were unable to read the messages via getline() on their sockets. Make sure that messages are formatted properly, including \\n at the end of every message sent.");
		kill(server_process.pid, SIGKILL);
		wait_for_process_exit(&server_process);
		fclose(client_1_socket_read_file);
		fclose(client_1_socket_write_file);
		fclose(client_2_socket_read_file);
		fclose(client_2_socket_write_file);
		free(line);
		close_stdio(&server_process);
		return res;
	}

	line[line_length - 1] = '\0'; // Remove \n for printing errors below

	if (strstr(line, "goodbye2") == NULL && strstr(line, "hello2") == NULL) {
		printf("Error: Simulated client 2 sent screen name 'client 2\\n' followed by message 'hello2\\n' and then 'goodbye2\\n' to server; expected simulated client 1's second received message to contain 'goodbye2', but it didn't. Received message '%s\\n'\n", line);
		kill(server_process.pid, SIGKILL);
		wait_for_process_exit(&server_process);
		fclose(client_1_socket_read_file);
		fclose(client_1_socket_write_file);
		fclose(client_2_socket_read_file);
		fclose(client_2_socket_write_file);
		free(line);
		close_stdio(&server_process);
		return res;
	}

	free(line);

	kill(server_process.pid, SIGKILL);
	wait_for_process_exit(&server_process);
	fclose(client_1_socket_read_file);
	fclose(client_1_socket_write_file);
	fclose(client_2_socket_read_file);
	fclose(client_2_socket_write_file);
	close_stdio(&server_process);

	res.score = res.max_score;
	return res;
}


int simulate_server_n_attempts(int n, int* sockfd, int* port) {
	*sockfd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
	if (*sockfd == -1) {
		return 1;
	}

	_Bool started = false;
	for (int i = 0; i < n && !started; ++i) {
		struct sockaddr_in addr = {0};
		addr.sin_family = AF_INET;
		*port = random_available_port();
		addr.sin_port = htons(*port);
		addr.sin_addr.s_addr = INADDR_ANY;
		int bind_result = bind(*sockfd, (struct sockaddr*) &addr, sizeof(addr));
		if (bind_result != 0) {
			continue;
		}

		int listen_result = listen(*sockfd, SOMAXCONN);
		if (listen_result != 0) {
			continue;
		}

		started = true;
	}

	if (!started) {
		close(*sockfd);
		return -1;
	}

	return 0;
}


DEF_TEST(client_can_connect_to_server) {
	struct test_result res = {
		.score = 0,
		.max_score = 10
	};

	// Simulate server
	int listen_socket_fd, port;
	int simulate_server_result = simulate_server_n_attempts(3, &listen_socket_fd, &port);
	if (simulate_server_result != 0) {
		puts("Internal error: Failed to simulate server. Please try running tests again.");
		return res;
	}

	char port_str[256];
	sprintf(port_str, "%d", port);

	// Start client, which should attempt to connect (server is listening,
	// so its connection should be added to backlog)
	struct process client_process = start_command("./chat-client", "localhost", port_str, "client 1", NULL);

	// Wait a moment for client to connect()
	sleep_ms(1000);

	// Call accept() (simulated server is non-blocking). Make sure it
	// returns positive fd.
	int comm_socket_fd = accept(listen_socket_fd, NULL, NULL);

	if (comm_socket_fd == -1) {
		printf("Error: Simulated server on port %d, then ran client via './chat-client localhost %d \"client 1\"'. The server's accept() call failed to accept the client, suggesting that the client did not call connect() properly.\n", port, port);
		kill(client_process.pid, SIGKILL);
		wait_for_process_exit(&client_process);
		close_stdio(&client_process);
		close(listen_socket_fd);
		return res;
	}

	kill(client_process.pid, SIGKILL);
	wait_for_process_exit(&client_process);
	close_stdio(&client_process);
	close(comm_socket_fd);
	close(listen_socket_fd);

	res.score = res.max_score;
	return res;
}


DEF_TEST(client_prints_getaddrinfo_failed_message) {
	struct test_result res = {
		.score = 0,
		.max_score = 5
	};

	// Start client, which should fail to get server address info
	// due to bad hostname
	struct process p = start_command("./chat-client", "host.that.doesnt.exist", "12345", "client 1", NULL);
	
	suseconds_t timeout_usec = 5000000; // 5 seconds
	int stderr_contains_getaddrinfo_failure = stderr_contains_regex(&p, "failed to get server address information", true, &timeout_usec);
	kill(p.pid, SIGKILL);
	wait_for_process_exit(&p);
	close_stdio(&p);
	if (!stderr_contains_getaddrinfo_failure) {
		puts("Error: Expected './chat-client host.that.doesnt.exist 12345 \"client 1\"' to print 'Failed to get server address information' (verbatim) to STANDARD ERROR, but it didn't.");
		return res;
	}

	res.score = res.max_score;
	return res;
}


DEF_TEST(client_prints_connection_failed_message) {
	struct test_result res = {
		.score = 0,
		.max_score = 5
	};

	// Start client, which should fail to get server address info
	// due to bad hostname
	int port = random_available_port();
	char port_str[256];
	sprintf(port_str, "%d", port);
	struct process p = start_command("./chat-client", "localhost", port_str, "client 1", NULL);
	
	suseconds_t timeout_usec = 500000; // 0.5 seconds
	int stderr_contains_getaddrinfo_failure = stderr_contains_regex(&p, "failed to connect to server", true, &timeout_usec);
	kill(p.pid, SIGKILL);
	wait_for_process_exit(&p);
	close_stdio(&p);
	if (!stderr_contains_getaddrinfo_failure) {
		printf("Error: Expected './chat-client localhost %d \"client 1\"' (where %d is a port with no server running) to print 'Failed to connect to server' (verbatim) to STANDARD ERROR, but it didn't.\n", port, port);
		return res;
	}

	res.score = res.max_score;
	return res;
}


DEF_TEST(client_immediately_sends_screen_name) {
	struct test_result res = {
		.score = 0,
		.max_score = 10
	};

	// Simulate server
	int listen_socket_fd, port;
	int simulate_server_result = simulate_server_n_attempts(3, &listen_socket_fd, &port);
	if (simulate_server_result != 0) {
		puts("Internal error: Failed to simulate server. Please try running tests again.");
		return res;
	}

	char port_str[256];
	sprintf(port_str, "%d", port);

	// Start client, which should attempt to connect (server is listening,
	// so its connection should be added to backlog)
	struct process client_process = start_command("./chat-client", "localhost", port_str, "client 1", NULL);

	// Wait a moment for client to connect() and send first message
	// (should enter backlog, and message should be buffered by server's
	// OS kernel)
	sleep_ms(500);

	// Call accept() (simulated server is non-blocking). Make sure it
	// returns positive fd.
	int comm_socket_fd = accept(listen_socket_fd, NULL, NULL);

	if (comm_socket_fd == -1) {
		printf("Error: Simulated server on port %d, then ran client via './chat-client localhost %d \"client 1\"'. The server's accept() call failed to accept the client, suggesting that the client did not call connect() properly.\n", port, port);
		kill(client_process.pid, SIGKILL);
		wait_for_process_exit(&client_process);
		close_stdio(&client_process);
		close(listen_socket_fd);
		return res;
	}

	// Receive first message via getline()
	
	int flags = fcntl(comm_socket_fd, F_GETFL, 0);
	fcntl(comm_socket_fd, F_SETFL, flags | O_NONBLOCK);
	FILE* comm_socket_read_file = fdopen(comm_socket_fd, "r");
	char* line = NULL;
	size_t n = 0;
	ssize_t line_length = getline(&line, &n, comm_socket_read_file);
	if (line_length == -1) {
		printf("Error: Simulated server on port %d, then ran client via './chat-client localhost %d \"client 1\"'. Server accepted connection and called getline() on communication socket. Expected client to immediately send screen name message, but server's getline() call on the socket failed to read the message. Make sure that messages are formatted properly, including \\n at the end of every message sent (including screen name message).\n", port, port);
		kill(client_process.pid, SIGKILL);
		wait_for_process_exit(&client_process);
		close_stdio(&client_process);
		free(line);
		close(comm_socket_fd);
		close(listen_socket_fd);
		return res;
	}

	line[line_length - 1] = '\0'; // Remove \n for error printing

	if (strcmp(line, "client 1") != 0) {
		printf("Error: Simulated server on port %d, then ran client via './chat-client localhost %d \"client 1\"'. Server accepted connection and called getline() on communication socket. Expected client to immediately send screen name message 'client 1\\n' (verbatim), but server got message '%s\\n'.\n", port, port, line);
		kill(client_process.pid, SIGKILL);
		wait_for_process_exit(&client_process);
		close_stdio(&client_process);
		free(line);
		close(comm_socket_fd);
		close(listen_socket_fd);
		return res;
	}

	kill(client_process.pid, SIGKILL);
	wait_for_process_exit(&client_process);
	close_stdio(&client_process);
	free(line);
	close(comm_socket_fd);
	close(listen_socket_fd);

	res.score = res.max_score;
	return res;
}


DEF_TEST(client_can_send_messages) {
	struct test_result res = {
		.score = 0,
		.max_score = 10
	};

	// Simulate server
	int listen_socket_fd, port;
	int simulate_server_result = simulate_server_n_attempts(3, &listen_socket_fd, &port);
	if (simulate_server_result != 0) {
		puts("Internal error: Failed to simulate server. Please try running tests again.");
		return res;
	}

	char port_str[256];
	sprintf(port_str, "%d", port);

	// Start client, which should attempt to connect (server is listening,
	// so its connection should be added to backlog)
	struct process client_process = start_command("./chat-client", "localhost", port_str, "client 1", NULL);
	write_text_to_stdin(&client_process, "eat more beef, kick less cats\n");

	// Wait a moment for client to connect() and send screen name message
	// and actual message (should enter backlog, and messages should be
	// buffered by server's OS kernel)
	sleep_ms(600);

	// Call accept() (simulated server is non-blocking). Make sure it
	// returns positive fd.
	int comm_socket_fd = accept(listen_socket_fd, NULL, NULL);

	if (comm_socket_fd == -1) {
		printf("Error: Simulated server on port %d, then ran client via './chat-client localhost %d \"client 1\"'. The server's accept() call failed to accept the client, suggesting that the client did not call connect() properly.\n", port, port);
		kill(client_process.pid, SIGKILL);
		wait_for_process_exit(&client_process);
		close_stdio(&client_process);
		close(listen_socket_fd);
		return res;
	}

	// Receive first message via getline()
	
	int flags = fcntl(comm_socket_fd, F_GETFL, 0);
	fcntl(comm_socket_fd, F_SETFL, flags | O_NONBLOCK);
	FILE* comm_socket_read_file = fdopen(comm_socket_fd, "r");
	char* line = NULL;
	size_t n = 0;
	ssize_t line_length = getline(&line, &n, comm_socket_read_file);
	if (line_length == -1) {
		printf("Error: Simulated server on port %d, then ran client via './chat-client localhost %d \"client 1\"', sending 'eat more beef, kick less cats\\n' into its standard input stream. Server accepted connection and called getline() on communication socket. Expected client to immediately send screen name message, but server's getline() call on the socket failed to read the message. Make sure that messages are formatted properly, including \\n at the end of every message sent (including screen name message).\n", port, port);
		kill(client_process.pid, SIGKILL);
		wait_for_process_exit(&client_process);
		close_stdio(&client_process);
		free(line);
		close(comm_socket_fd);
		close(listen_socket_fd);
		return res;
	}

	line[line_length - 1] = '\0';

	// If screen names aren't implemented, first message might be the
	// actual message. Check for that. In that case, award the points.
	if (strcmp(line, "eat more beef, kick less cats") == 0) {
		// Success. Award points.
		kill(client_process.pid, SIGKILL);
		wait_for_process_exit(&client_process);
		close_stdio(&client_process);
		free(line);
		close(comm_socket_fd);
		close(listen_socket_fd);

		res.score = res.max_score;
		return res;
	}

	// Otherwise, read next message. It should be the actual message.
	
	free(line);

	line = NULL;
	n = 0;
	line_length = getline(&line, &n, comm_socket_read_file);
	if (line_length == -1) {
		printf("Error: Simulated server on port %d, then ran client via './chat-client localhost %d \"client 1\"', sending 'eat more beef, kick less cats\\n' into its standard input stream. Server accepted connection and called getline() twice on communication socket. Expected client to send 'eat more beef, kick less cats\\n' message to server after screen name message, but server's second getline() call on the socket failed to read the message. Make sure that messages are formatted properly, including \\n at the end of every message sent.\n", port, port);
		kill(client_process.pid, SIGKILL);
		wait_for_process_exit(&client_process);
		close_stdio(&client_process);
		free(line);
		close(comm_socket_fd);
		close(listen_socket_fd);
		return res;
	}

	line[line_length - 1] = '\0';

	if (strcmp(line, "eat more beef, kick less cats") != 0) {
		printf("Error: Simulated server on port %d, then ran client via './chat-client localhost %d \"client 1\"', sending 'eat more beef, kick less cats\\n' into its standard input stream. Server accepted connection and called getline() twice on communication socket. Expected second getline() call to receive message 'eat more beef, kick less cats\\n', but got '%s\\n'\n", port, port, line);
		kill(client_process.pid, SIGKILL);
		wait_for_process_exit(&client_process);
		close_stdio(&client_process);
		free(line);
		close(comm_socket_fd);
		close(listen_socket_fd);

		res.score = res.max_score;
		return res;
	}

	kill(client_process.pid, SIGKILL);
	wait_for_process_exit(&client_process);
	close_stdio(&client_process);
	free(line);
	close(comm_socket_fd);
	close(listen_socket_fd);

	res.score = res.max_score;
	return res;
}


DEF_TEST(client_can_receive_messages) {
	struct test_result res = {
		.score = 0,
		.max_score = 10
	};

	// Simulate server
	int listen_socket_fd, port;
	int simulate_server_result = simulate_server_n_attempts(3, &listen_socket_fd, &port);
	if (simulate_server_result != 0) {
		puts("Internal error: Failed to simulate server. Please try running tests again.");
		return res;
	}

	char port_str[256];
	sprintf(port_str, "%d", port);

	// Start client, which should attempt to connect (server is listening,
	// so its connection should be added to backlog)
	struct process client_process = start_command("./chat-client", "localhost", port_str, "client 1", NULL);

	// Wait a moment for client to connect() and send screen name message
	// (should enter backlog, and messages should be
	// buffered by server's OS kernel)
	sleep_ms(500);

	// Call accept() (simulated server is non-blocking). Make sure it
	// returns positive fd.
	int comm_socket_fd = accept(listen_socket_fd, NULL, NULL);

	if (comm_socket_fd == -1) {
		printf("Error: Simulated server on port %d, then ran client via './chat-client localhost %d \"client 1\"'. The server's accept() call failed to accept the client, suggesting that the client did not call connect() properly.\n", port, port);
		kill(client_process.pid, SIGKILL);
		wait_for_process_exit(&client_process);
		close_stdio(&client_process);
		close(listen_socket_fd);
		return res;
	}

	// Send message to client
	FILE* comm_socket_write_file = fdopen(comm_socket_fd, "w");
	fprintf(comm_socket_write_file, "client 2: Hi, client 1!\n");
	fflush(comm_socket_write_file);

	// Make sure message appears in client's stdout
	suseconds_t timeout_usec = 1000000; // 1 second
	if (!stdout_contains_regex(&client_process, "client 2: hi, client 1!", true, &timeout_usec)) {
		rewind_stdout(&client_process);
		printf("%p\n", client_process.stdout_buffer.buffer);
		printf("Error: Simulated server on port %d, then ran client via './chat-client localhost %d \"client 1\"'. The server then sent message 'client 2: Hi, client 1!\\n' to the client. Expected the client to print this message (verbatim) to its standard output, but it didn't.\n", port, port);
		kill(client_process.pid, SIGKILL);
		wait_for_process_exit(&client_process);
		close_stdio(&client_process);
		close(comm_socket_fd);
		close(listen_socket_fd);
		return res;
	}

	kill(client_process.pid, SIGKILL);
	wait_for_process_exit(&client_process);
	close_stdio(&client_process);
	close(comm_socket_fd);
	close(listen_socket_fd);

	res.score = res.max_score;
	return res;
}


_Bool grep_client_code(const char* greps[], size_t n) {
	for (size_t i = 0; i < n; ++i) {
		char command[1024];
		sprintf(command, "cat *.c | grep '%s' | wc -l", greps[i]);
		char* wc_stdout = run_system_command_to_completion(command);
		int wc = strtol(wc_stdout, NULL, 10);
		free(wc_stdout);

		if (wc > 0) {
			return true;
		}
	}
	return false;
}


DEF_TEST(check_if_extra_credit_is_potentially_implemented) {
	const int EXTRA_CREDIT_MAX_SCORE = 10;
	struct test_result res = {
		.score = 0,
		.max_score = 0
	};

	mkdir("tests/data", 0755);
	remove("tests/data/valgrind.log");

	const char* multiplexing_io_greps[] = {"select\\s\\?(", "poll\\s\\?(", "epoll_wait\\s\\?("};
	if (!grep_client_code(multiplexing_io_greps, 3)) {
		puts("(Extra credit) Error: No C source files found containing a select(), poll(), or epoll_wait() call");
		return res;
	}


	const char* signal_greps[] = {"sigaction\\s\\?(", "sigprocmask\\s\\?(", "pthread_sigmask\\s\\?("};
	if (!grep_client_code(signal_greps, 3)) {
		puts("(Extra credit) Error: No C source files found containing a sigaction(), sigprocmask(), or pthread_sigmask() call");
		return res;
	}

	const char* pipe_greps[] = {"pipe\\s\\?(", "eventfd\\s\\?("};
	if (!grep_client_code(pipe_greps, 2)) {
		puts("(Extra credit) Error: No C source files found containing a pipe() or eventfd() call");
		return res;
	}

	const char* shutdown_greps[] = {"shutdown\\s\\?("};
	if (!grep_client_code(shutdown_greps, 1)) {
		puts("(Extra credit) Error: No C source files found containing a shutdown() call");
		return res;
	}

	struct process server_process;
	int port = start_server_n_attempts(&server_process, 3, true);
	if (port < 0) {
		puts("Error: Made several attempts to start server on various available ports, but the server did not start, or it did not bind to the port specified via the command-line argument, or it bound to the port but immediately exited.");
		return res;
	}
	
	char port_str[256];
	sprintf(port_str, "%d", port);

	// Start two clients, one in valgrind
	struct process client1_process = start_command("valgrind", "--log-file=tests/data/valgrind.log", "./chat-client", "localhost", port_str, "client 1", NULL);
	struct process client2_process = start_command("./chat-client", "localhost", port_str, "client 1", NULL);

	// Send messages to each of their stdins
	write_text_to_stdin(&client1_process, "hello1\n");
	write_text_to_stdin(&client2_process, "hello2\n");

	// Wait a moment for messages to propagate
	sleep_ms(2000);

	// Send SIGINT to clients
	kill(client1_process.pid, SIGINT);
	kill(client2_process.pid, SIGINT);

	// Wait for clients to terminate
	wait_for_process_exit_with_timeout(&client1_process, 2000);
	wait_for_process_exit_with_timeout(&client2_process, 500);

	// Send SIGTERM to server
	kill(server_process.pid, SIGTERM);

	// Wait for server to terminate
	wait_for_process_exit(&server_process);

	// Clean up processes
	close_stdio(&client1_process);
	close_stdio(&client2_process);
	close_stdio(&server_process);

	// Check for client 1's definite memory leaks
	char* valgrind_log_contents = read_file("tests/data/valgrind.log");
	if (!valgrind_log_contents) {
		puts("Error: Failed to read contents of valgrind log file(s) after executing server and two clients through valgrind, then killing them with SIGINT");
		return res;
	}

	int contains_no_definite_leaks = string_contains_regex(valgrind_log_contents, "definitely lost:\\s*0 bytes in 0 blocks", true, NULL) ||
		string_contains_regex(valgrind_log_contents, "in use at exit:\\s*0 bytes in 0 blocks", true, NULL);

	if (!contains_no_definite_leaks) {
		puts("(Extra credit) Error: Valgrind reported some definitely-lost memory for client program terminated via SIGINT. See below.");
		puts(valgrind_log_contents);
		free(valgrind_log_contents);
		return res;
	}

	free(valgrind_log_contents);

	puts("EXTRA CREDIT POTENTIALLY IMPLEMENTED. Points will be awarded tentatively, but the TA may take them away later if manual inspection reveals that the extra credit was not implemented according to the specifications in the assignment document.");
	res.score = EXTRA_CREDIT_MAX_SCORE;
	return res;
}


DEF_TEST(valgrind_shows_no_memory_related_errors) {
	struct test_result res = {
		.score = -5,
		.max_score = 0
	};
	
	mkdir("tests/data", 0755);
	remove(server_valgrind_log_file);
	remove(client1_valgrind_log_file);
	remove(client2_valgrind_log_file);

	struct process server_process;
	int port = start_server_n_attempts(&server_process, 3, true);
	if (port < 0) {
		puts("Error: Made several attempts to start server on various available ports, but the server did not start, or it did not bind to the port specified via the command-line argument, or it bound to the port but immediately exited.");
		return res;
	}
	
	char port_str[256];
	sprintf(port_str, "%d", port);

	// Start two clients
	char log_file_arg[256];
	sprintf(log_file_arg, "--log-file=%s", client1_valgrind_log_file);
	struct process client1_process = start_command("valgrind", log_file_arg, "./chat-client", "localhost", port_str, "client 1", NULL);
	sprintf(log_file_arg, "--log-file=%s", client2_valgrind_log_file);
	struct process client2_process = start_command("valgrind", log_file_arg, "./chat-client", "localhost", port_str, "client 2", NULL);

	// Send messages to each of their stdins
	write_text_to_stdin(&client1_process, "hello1\n");
	write_text_to_stdin(&client2_process, "hello2\n");

	// Wait a moment for messages to propagate
	sleep_ms(2000);

	// Send SIGTERM to clients
	kill(client1_process.pid, SIGTERM);
	kill(client2_process.pid, SIGTERM);

	// Wait for clients to terminate
	wait_for_process_exit(&client1_process);
	wait_for_process_exit(&client2_process);

	// Send SIGTERM to server
	kill(server_process.pid, SIGTERM);

	// Wait for server to terminate
	wait_for_process_exit(&server_process);

	// Clean up processes
	close_stdio(&client1_process);
	close_stdio(&client2_process);
	close_stdio(&server_process);

	// Check valgrind logs
	const char* filenames[3] = {server_valgrind_log_file, client1_valgrind_log_file, client2_valgrind_log_file};
	for (size_t i = 0; i < 3; ++i) {
		char* valgrind_log_contents = read_file(filenames[i]);
		if (!valgrind_log_contents) {
			puts("Error: Failed to read contents of valgrind log file(s) after executing server and two clients through valgrind, then killing them with SIGTERM");
			return res;
		}

		int contains_error = string_contains_regex(valgrind_log_contents, "invalid read of size \\d+", 1, NULL);
		if (contains_error) {
			puts("Error: Valgrind reported one or more invalid reads for either the server or client.");
			free(valgrind_log_contents);
			return res;
		}

		contains_error = string_contains_regex(valgrind_log_contents, "invalid write of size \\d+", 1, NULL);
		if (contains_error) {
			puts("Error: Valgrind reported one or more invalid writes for either the server or client.");
			free(valgrind_log_contents);
			return res;
		}

		contains_error = string_contains_regex(valgrind_log_contents, "conditional jump or move depends on uninitialised value", 1, NULL);
		if (contains_error) {
			puts("Error: Valgrind reported one or more conditional jumps / moves depending on uninitialised values for either the server or client.");
			free(valgrind_log_contents);
			return res;
		}

		contains_error = string_contains_regex(valgrind_log_contents, "use of uninitialised value of size \\d+", 1, NULL);
		if (contains_error) {
			puts("Error: Valgrind reported one or more uninitialised values for either the server or client.");
			free(valgrind_log_contents);
			return res;
		}

		contains_error = string_contains_regex(valgrind_log_contents, "invalid free()", 1, NULL);
		if (contains_error) {
			puts("Error: Valgrind reported one or more invalid free() calls for either the server or client.");
			free(valgrind_log_contents);
			return res;
		}

		contains_error = string_contains_regex(valgrind_log_contents, "syscall param", 1, NULL);
		if (contains_error) {
			puts("Error: Valgrind reported one or more invalid system call argument values for either the server or client.");
			free(valgrind_log_contents);
			return res;
		}

		contains_error = string_contains_regex(valgrind_log_contents, "invalid realloc()", 1, NULL);
		free(valgrind_log_contents);
		if (contains_error) {
			puts("Error: Valgrind reported one or more invalid realloc() calls for either the server or client.");
			return res;
		}
	}

	res.score = res.max_score;
	return res;
}


#include <signal.h>

void __attribute__((constructor)) seed_rng(void) {
	srand(time(NULL));
}

// Ignore SIGPIPE in case remote peers terminate early, causing socket writes to
// fail
void __attribute__((constructor)) ignore_sigpipe(void) {
	struct sigaction sigpipe_disposition;
	sigpipe_disposition.sa_handler = SIG_IGN;
	sigemptyset(&sigpipe_disposition.sa_mask);
	sigpipe_disposition.sa_flags = 0;
	sigaction(SIGPIPE, &sigpipe_disposition, NULL);
}
