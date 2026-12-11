#!/bin/bash

server_exe_name="chat-server"
client_exe_name="chat-client"

if [[ ! -d tests ]]
then
	echo "Error: This script must be executed from your project's root directory" >&2
	exit 1
fi

# GNU Make may not be available. Just compile everything from scratch.
echo
echo "-----------------------------"
echo "Building client and server"
echo "-----------------------------"

# Make sure stdout and stderr are initially line-buffered, even if redirected
# to a pipe for unit tests
echo -e "#include <stdio.h>\nvoid __attribute__((constructor)) setlinebuffering(void) {setvbuf(stdout, NULL, _IOLBF, 0); setvbuf(stderr, NULL, _IOLBF, 0);}" > .stdbuffering.c
gcc -g -std=gnu23 -o "$server_exe_name" server*.c net_utils.c .stdbuffering.c
rm -f .stdbuffering.c
if [[ "$?" != 0 ]]
then
	echo
	echo "Error: Failed to build server program via \`gcc -g -lpthread -std=gnu23 -o "$server_exe_name" server*.c\`"
	exit 1
fi

# Make sure stdout and stderr are initially line-buffered, even if redirected
# to a pipe for unit tests
echo -e "#include <stdio.h>\nvoid __attribute__((constructor)) setlinebuffering(void) {setvbuf(stdout, NULL, _IOLBF, 0); setvbuf(stderr, NULL, _IOLBF, 0);}" > .stdbuffering.c
gcc -g -std=gnu23 -o "$client_exe_name" client*.c net_utils.c .stdbuffering.c
rm -f .stdbuffering.c
if [[ "$?" != 0 ]]
then
	echo
	echo "Error: Failed to build client program via \`gcc -g -lpthread -std=gnu23 -o "$client_exe_name" client*.c\`"
	exit 1
fi

# Compile tests similarly
mkdir -p "tests/bin"
echo
echo "--------------"
echo "Building tests"
echo "--------------"
gcc -std=gnu23 ${TESTING_EXPORT_FORMAT_MACRO} -I tests/include -I ./ -o tests/bin/c-tests tests/src/*.c

# Run tests
echo
echo "-------------"
echo "Running tests"
echo "-------------"
# valgrind --show-leak-kinds=all --leak-check=full tests/bin/c-tests
tests/bin/c-tests
