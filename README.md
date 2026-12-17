# Programmer's note:
*This project began as an assignment for Operating Systems I, Fall 2026.*
*The requirements for that assignment are below, to explain somewhat why
some choices were made the way they were.*
*Notable are these:*

- The class limited use to the --std=gnu99 standard. It makes sense for an OS I
college course where the most important thing is teaching the foundations of C,
but it did mean some of the newer C standard features were not available. This
will be changed going forward, and the project will be updated to the (beautiful,
heretical, modern) C23
- The assignment allowed for a disregard of graceful termination and error handling
in many paths. This will be corrected somewhat over time.
- The Engineering servers, and Gradescope docker image, disable io_uring for security
hardening. This was obviously a massive rain-on-the-parade moment when I wanted to finally
try my hand at that interface, and realized I couldn't.
- I had rather limited time to work on the assignment, so I made a fair amount of
lazy choices I'm not altogether pleased with: overreliance on the convenience of
dynamic memory in too many places being one. I would like to curb the allocations
somewhat where possible going forward. (e.g. shifting away from the linked list
implementation for the client registry, if a more elegant data structure can be found.

## Directions and ideas (tentative)
- Clean the architecture up, adding in much-needed safety and graceful termination.
- Replace the existing IO with an io_uring implementation.
- Add basic encryption? (farfetched?)
- Add client authentication?
    - Profiles + logins
- Move away from the required text-over-TCP protocol (it had to be able to interoperate
with e.g. netcat, or other students' submissions) and implement a proper protocol.
- Add IPv6 support.
- Add meta commands, sort of like IRC?
    - Who is online command
    - Server CLI
        - IN PROGRESS OF GRACEFUL SHUTDOWN!!!!!! 12/16/26
        - Admin commands (/kick users)
        - Keep logs


- Private chats between online users, or channels of a sort?
- Stored message history? (Server side, or client-side like IRC?)
- ...at this point, it might be cool to look at the IRC specification and see how hard it would
be to transform this into something compliant.


# Assignment: Chat Room (Original Assignment Instructions)

In this assignment, you'll write a live, client/server chat room application
over TCP+IP using BSD sockets.

You will have to write two programs: 1) a chat server, which accepts
and concurrently handles connections from several clients and acts as a
middleman for the chat, and 2) a chat
client, which connects to the server, sends chat messages to the server to be
broadcasted to other clients, and receives chat messages from other clients
broadcasted by the server.

## Memory leaks

Unless you do the extra credit, there are no deductions for memory leaks
or other resource leaks in this assignment. This is because graceful
termination is complicated
in applications involving several threads where one or many of them execute
blocking I/O calls.

## Send only the messages explicitly stated

This document outlines exacty what messages should be sent between the
client and server programs and how those messages should be formatted.
Your programs must obey these message formats, and they must not rely on the
sending / receiving of additional messages beyond that.
If your programs send additional messages beyond what's stated in this
document, the unit tests may not be able to properly communicate with your
client and / or server.

If you do everything correctly, your chat server should theoretically be
able to interface with another student's chat client, and your chat client
should theoretically be able to interface with another student's chat server
(everyone should be implementing the exact same application-layer
protocol, on top of TCP+IP).

## IP version 4

Unfortunately, Gradescope autograders are run within docker containers that
disable IPv6 connections. As such, your server and client must be built
on IPv4 instead of IPv6.

To configure BSD sockets to use IPv4 instead of IPv6, do the following:

1. Use `AF_INET` instead of `AF_INET6` everywhere
2. Use `sockaddr_in` structures instead of `sockaddr_in6` structures
   (e.g., for the structure passed to `bind()` in the server).
   1. They have similar fields, but for `sockaddr_in` structures, the field
      names start with `sin` instead of `sin6`. For example,
      `my_sockaddr_in.sin_family = AF_INET`, as opposed to the IPv6
      counterpart, `my_sockaddr_in6.sin6_family = AF_INET6`
   2. The `sin_addr` field is slightly different from a `sin6_addr` field.
      In the server, to initialize the `sin_addr` field of your `sockaddr_in`
      structure, use
      `my_sockaddr_in.sin_addr.s_addr = INADDR_ANY`, where `my_sockaddr_in`
      is your `sockaddr_in` structure.

## Client Program

The client program, `chat-client`, must accept three command-line arguments,
in the following order: 1) the node / hostname of the server that will be
passed to `getaddrinfo()` to retrieve the chat server's address information; 2)
the client's remote TCP port number (i.e., the server's local TCP port
number---the port number that the chat server's listening socket is bound to);
and 3) the desired screen name of the user running the client program (which
will be displayed as a prefix to all messages sent to the chat room by this
user).

For example, consider this shell command:

`./chat-client localhost 51627 cool-person`

In this case, the client expects the server to be hosted on `localhost` (the
same machine as the client), TCP port 51627, and the user's chosen screen name
is `cool-person`.

When the program is executed, it should do the following:

1. Create a socket

2. Use `getaddrinfo()`, passing the program's first two command-line arguments
   as the node (hostname) and service (port  number)

3. Check for errors. If `getaddrinfo()` fails, print
   `Failed to get server address information` to <ins>standard error</ins>,
   and exit the
   process with exit status 1. Otherwise, continue.

4. Iterate through the address information structures in the linked list
   produced by `getaddrinfo()`, passing each one to `connect()` to try to
   connect to the server until either a) one of the `connect()` calls succeeds,
   or b) all addresses in the linked list have been attempted, and none
   succeeded. In case b), print `Failed to connect to server` to
   <ins>standard error</ins>, and exit the process with exit status 1.
   Otherwise, continue.

5. Use `write()` or `send()` (or similar) to send the server an array of
   characters with the following format:

   `<screen-name>\n`

   That is, send the server the user's screen name, as specified by the
   client program's third command-line argument, followed immediately by a
   newline character sequence. <ins>Do not</ins> include a null terminator at
   the end of this message (null terminators are used to terminate C strings in
   memory in a C program, <ins>not</ins> to terminate arbitrary messages sent
   through sockets,
   stored in files, etc). The end of the message is already denoted by the
   `\n` character, so a null terminator would be redundant.

   > **NOTE:** If the server
     wants to store the message as a C string,
     then it's responsible for adding its own null terminator(s) itself, rather
     than expecting a null terminator to be sent by the client.

6. Create a secondary thread. One of your two threads, the **sending thread**,
   will be responsible for
   getting messages from the user (from the terminal) and sending them to
   the server to be broadcasted to other clients. The other thread, the
   **receiving thread**, will be
   responsible for receiving messages from the server (sent by other clients)
   and printing them to the terminal. It's up to you to decide which thread
   (the main vs secondary thread) is the sending thread, and which is the
   receiving thread.

7. Each of these two threads will then enter their own infinite loops
   (`while (1) {...}`). Inside these loops:

   - In your sending thread's loop: 1) use
     `getline(stdin, ...)` to get a message
     from the user / terminal; then 2) send the user's entered message to the
     server as-is (e.g., using
     `write()` or `send()` on the socket FD). The bytes of
     the message sent to the server
     should include the newline character sequence retrieved by `getline()`,
     but not the
     null terminator (i.e., just like the initial screen name message, it should
     just have some content followed immediately by a newline character
     sequence).

   - In your receiving thread's loop: read a message from the server (e.g.,
     using `read()` on the socket FD) and print it to the
     terminal via standard output as-is. Each message received
     from the server will be a message that was sent by another client (and
     broadcasted to all other clients by the server), but with their screen
     name and a colon prepended to it (e.g., `some-other-user: hello\n`), so
     you can expect each
     message received from the server to end in a single newline character
     sequence. When the message is printed to the terminal, that newline
     character sequence should, indeed, be printed.

Notice that neither thread ever ends. Or, rather, they'll run until terminated
abruptly by a signal (e.g., `SIGINT`, sent via `CTRL+C` in the terminal).
There are no requirements for graceful termination of this program, unless
you opt to do [the extra credit](#extra-credit).

You may assume that the server will outlive all clients. That is, the
server will not be terminated while still servicing active connections
with clients (or, rather, if it is, and your clients crash as a result,
that's okay).

## Server Program

The server program, `chat-server`, must accept a single command-line argument,
specifying the TCP port number that the server's listening socket should
bind to (i.e., the server's local TCP port number).

For example, consider this shell command:

`./chat-server 57219`

In this case, the server's listening socket should bind to port `57219`.

When the program is executed, it should do the following:

1. Create a (listening) TCP socket

2. Bind the listening socket to any / all network interfaces (use
   `my_sockaddr_in.sin_addr.s_addr = INADDR_ANY` when initializing the
   bind address structure), on the TCP port specified
   by the program's command-line
   argument. If `bind()` fails, print `Failed to bind` to standard error,
   and exit the process with exit status 1. Otherwise, continue.

3. Configure the socket to listen (`listen()`) with a backlog of `SOMAXCONN`.
   If `listen()` fails, print `Failed to listen` to standard error, and exit
   the process with exit status 1. Otherwise, continue.

4. Repeatedly, in an infinite loop:

   1. Accept a new incoming connection via `accept()`

   2. Create a new thread dedicated to servicing this connection (this thread
      will need the connection's communication socket file descriptor).

      Detach this new thread via `pthread_detach()`.
      
      In this thread's start routine:

      1. Read the client's screen name
         (this is the first message that the client will send) and strip the
         newline character sequence from it.

      2. Repeatedly read messages from the client until `read()` or `recv()`
         returns 0, indicating the client's socket has been closed (e.g., due
         to the client being killed by a signal). For each message it receives
         from the client, it should then broadcast a message
         to all <ins>other</ins> currently connected
         clients with the format `<screen-name>: <message>`, replacing
         `<screen-name>` with the screen name of the client
         that sent the message
         (the one associated with this thread's connection), and replacing
         `<message>` with the message itself that the client sent,
         including the
         newline character sequence at the end of it.
         There should <ins>not</ins>
         be a newline character
         sequence between the screen name and the message, and there should only
         be a <ins>single</ins> newline character
         sequence at the end of the entire
         broadcasted message.

         For example, if the client's first message is `cool-user\n`, then
         their screen name is `cool-user`. If their second message is then
         `hello\n`, the thread should broadcast the following message to all
         other clients: `cool-user: hello\n`. In all other clients, assuming
         your client program is implemented properly, the message
         `cool-user: hello\n` should be printed to their respective terminals.
      
      3. Eventually, the client will be killed (e.g., by a signal), at which
         point its socket will be forcefully closed by its OS kernel. This
         will cause the server's `read()` / `recv()` call to return 0. At
         this point, this thread's start routine should close its own
         communication socket file descriptor and terminate. Moreover, the
         server should take whatever steps are necessary to make sure that
         subsequent messages aren't broadcasted to this (now closed) socket
         (depending on your program design, this may or may not require
         removing the socket FD from some sort of central list).

You may assume that a client will not be killed suddenly at
the very moment that the server happens to be broadcasting a message.
(That would raise `SIGPIPE`; you can handle this error if you'd like, but it's
not required). In other words,
clients will only ever be killed during periods where the server is idly
waiting for messages to arrive.

You may also assume that a client will not suddenly be killed
(e.g., by a signal) before it gets
a chance to send its initial screen name message to the server. That would
be unlikely, anyways, given that the first thing the client should do once
connected to the server is immediately send the screen name message.

The server should be designed to be capable of handling an arbitrary number
of concurrent clients. Note: when you create structures to cast their addresses
to void
pointers and provide them to the various threads' start routines,
do <ins>not</ins> store
all these structures *directly* in a single, growing dynamic array. This
wouldn't work because `realloc()` can move the array to another place on the
heap, invaliding all existing pointers that point into it (including those that
have
already been passed into existing per-client threads). One simple solution is
to just allocate each individual thread input structure on the heap directly
(e.g., `struct thread_input* new_inputs = malloc(...)`), pass its address
to the thread's start routine, and have the thread *itself* free the structure
at the end of its start routine (i.e., have each thread take "ownership" of
its own input structure, freeing it when it's done with it).

## Synchronization and access control in the server

In the server program, given that many threads, handling connections
from many clients, can
receive messages that then need to be broadcasted to
<ins>all other clients</ins>, depending on your program design, you may 
run into a situation where several
threads all concurrently write to the same socket file descriptor(s).
For example, if three clients A, B, and C are connected to the server, and
clients A and B send messages at the same time, both of those messages, received
concurrently by two separate threads, will simultaneously be sent to client
C (and the message from A will also be sent to B, and the message from B will
also be sent to A). Hence, two threads may concurrently try to write to
client C's communication socket file descriptor.

This can result in race conditions if you don't properly synchronize /
control write access to these socket file descriptors. Basically, you must
ensure that two threads do not simultaneously try to <ins>write</ins> to the
same socket file descriptor at the same time, under any condition.
Note that it's okay if one thread tries to read from
a socket file descriptor while another thread concurrently tries to write to
it. This is because socket file descriptors are full-duplex, so you can
imagine a single socket
as if it were a pair of two pipes, wherein reading calls only interact
with the reading pipe, and writing calls only interact with the writing
pipe (hence, a reading call and writing call to the same socket do not
really interact with the same shared underlying resources).

A simple solution is to give each socket file descriptor a mutex. Lock this
mutex just before any and all attempts to write into it, and unlock this
mutex just after any and all attempts to write into it.

An arguably better solution is to have all writes / broadcasts within the
server be conducted by a
single, dedicated "broadcasting thread". The per-client reading threads just
read messages from clients and put them in a queue, and the broadcasting
thread pulls them from the queue and broadcasts them to all other clients.
However, this strategy still requires a mutex (or similar) to control access
to the shared message queue.

## Notes on `fdopen()`

It is possible to pass a socket's file descriptor to `fdopen()`. You could
then use `getline()` and `fprintf()` directly to read from / write to the
socket. This is very handy since all messages are terminated with newline
character sequences in this
assignment, making `getline()` quite powerful. However, if you do this,
it must be done carefully.

Sockets are readable-writable,
and a single `FILE` stream gets only a single internal stdio buffer.
As such, the C standard
requires the buffer to be flushed whenever switching between reading and
writing. This is mostly impossible if using a *single* `FILE` stream for a
socket in this assignment, given that your programs will be
reading from and writing to a given socket concurrently from multiple threads.

Moreover, a `FILE` stream created by calling `fdopen()` on a socket
file descriptor is not line-buffered by default. Rather, it's **full-buffered**,
meaning there are no automatic flushes. Any time you want an output buffer to be
flushed (e.g., after calling `fprintf()` on the `FILE` stream), you must
manually flush the `FILE` stream via `fflush()`, even if the message ends in
a newline character sequence.

> [!NOTE]
  Alternatively, it's possible to change the buffering mode of a `FILE` stream
  by using `setvbuf()`. You can even make it line-buffered if you want. Do
  your research, first.

Knowing the above issues, if you'd like to use `FILE` streams instead of raw
file descriptors for socket communication,
the standard solution is to use `dup()` to duplicate the socket's file
descriptor,
then create two separate `FILE` streams by calling `fdopen()` on each
of the two descriptors. One of these streams should be a writing stream
(pass `"w"` for the mode), and the other should be a reading stream
(pass `"r"`). The sending thread uses the writing stream, and the receiving
thread uses the reading stream. Hence, each stream gets its own stdio buffer,
so you don't have to worry about conflicts if reading and writing operations
aren't separated by a call to `fflush()`. Note: Both streams should eventually
be closed via `fclose()` (and, in that case, do not directly call `close()`
on their underlying raw file descriptors). That said, resource leaks are not
evaluated in this assignment unless you opt to do the extra credit.

Finally, if each of your socket file descriptors has a mutex to control
writing access, make sure that your `fflush()` calls (or other buffer flushing
strategies) are done within your critical section(s), before the mutex unlock.

## Additional technical requirements

Your chat server C program must successfully build on the OS1 server via
the shell command `gcc -std=gnu99 -o chat-server server*.c`. This command
will compile all files starting with `server` and ending in `.c`.

Similarly, your chat client C program must successfully build on the OS1 server
via the shell command `gcc -std=gnu99 -o chat-client client*.c`.

You may use any and all functions, types, etc from the C standard
library, POSIX C API, and standard Linux C API. Basically, anything that
can be included off the shelf via `#include` on the OS1 server is fair
game. However, you may **not** download and use third-party libraries.

Both the chat client and server must never encounter
any memory-related errors as reported
by Valgrind (e.g., invalid reads / writes / frees, conditional jumps / moves
depending on uninitialized values, etc). Note that the unit tests can only
verify the absence of memory-related errors if your server starts up
properly. It must at least bind to the specified port on localhost and then
block (e.g., on an `accept()` call).

There are no official requirements to avoid memory leaks in this assignment.
This is
because the client and server will each have threads that hang on blocking
read calls. Forcing those threads to consistently wake up and terminate upon
receipt of `SIGINT`
is possible, but it's complicated, so instead, unless you do the extra credit,
your programs will just run
inside infinite loops, terminateable only abruptly by signals (e.g., `SIGINT`).

That said, you *should* avoid memory leaks that would otherwise build up over
time within your
loops (e.g., you should free all lines allocated by `getline()`, etc), else
your programs could eventually crash due to out-of-memory errors.

## Testing

The starter code ships with a test script to check whether your
programs work as specified in this document. You can run this test
script by executing the following Linux shell command from your root
project directory:

`./tests/run.sh`

A very similar (or possibly identical) test script is used to by the
TAs to assist with grading
your submission(s). If you're unsure how to interpret the
outputs of the test scripts, don't hesitate to contact the instructor
or a TA.

## Rubric

This assignment is graded via a grading script very similar to the test script.
Run the grading script to see its corresponding rubric / grade breakdown.
The names of the unit tests reflect the features that they test. The presence
of one or more memory-related errors results in a -5pt penalty.

## (10 pts) Extra credit

You may optionally complete <ins>all of the following</ins> for 10 points of
extra credit.

Instead of running your client threads each within an infinite loop,
killed only abruptly by signals, implement graceful termination.
Specifically, within your client program:

1. Near the beginning of `main()`, create two pipes. One of these will
   be used by the sending thread
   (the thread that gets messages from
   the terminal and sends them to the server), and the other will be used 
   by the receiving thread (the thread that gets messages from the server and
   displays them in the terminal). These pipes' file descriptors must be
   stored in <ins>global variables</ins> (they will need to be used from
   within a signal handler as well).

2. Everywhere in your program where you previously had blocking read calls
   (`read()`, `recv()`, `getline()`, etc), instead use `select()`, `poll()`,
   and / or `epoll_wait()` to wait for data to be available. Only read data
   data when it's known to be available. Since all inputs end in newline
   character sequences, you may assume that, so long as `poll()` or similar
   says that an input FD is ready, it will very soon contain a full line
   of text, so it's safe to simply call `getline()` on it. (Note: in an 
   alternative application lacking consistent message
   termination, the standard solution
   would be to configure all reading file descriptors to be nonblocking via
   `fcntl()`, then repeatedly call `read()` until it returns -1 and sets
   `errno` to `EAGAIN` or `EWOULDBLOCK`).

3. In the file descriptor sets provided to your multiplexing I/O
   mechanisms (i.e., the `fds` set provided to `select()` or `poll()`, or the
   interest list registered via `epoll_ctl()`), include the regular data FD
   as you normally would (the socket file descriptor in the case of
   reading from a socket, or 0 in the case of reading from standard input),
   but additionally include the reading FD of the given thread's
   pipe. i.e., for multiplexing I/O within the sending
   thread, include the sending thread's pipe's reading file descriptor in
   the FD set, and for multiplexing I/O within the receiving
   thread, include the receiving thread's pipe's reading file descriptor in
   the FD set.

4. In the main thread, immediately after creating the two pipes, register
   a signal handler for `SIGINT`, including `SA_RESETHAND` in the `sa_flags`
   field of its `sigaction` structure (this will make the signal disposition
   reset to `SIG_DFL` after handling one `SIGINT` signal).
   In the signal handler, "notify" the sending and receiving threads to wake
   up from their multiplexing I/O (`select()` / `poll()` / `epoll_wait()`) via
   their respective pipes. One way to do this is to
   simply write a single byte into each of their pipes' respective writing FDs
   (hence, a single byte will then be present and ready to be read; if using
   `poll()` in the sending and receiving threads, the `revents` field will
   contain the `POLLIN` bit for the pipe reading FDs). Another
   solution is for the signal handler to simply `close()` the <ins>writing</ins>
   ends of the pipes
   (assuming the writing FDs haven't been duplicated, this will destroy the
   pipes' writing <ins>descriptions</ins>; if using `poll()` in the sending
   and receiving threads, the `revents`
   field will contain the `POLLHUP` bit for the pipe reading FDs).

   The goal, here, is to get the `select()` / `poll()` / `epoll_wait()` calls in
   the sending and receiving threads to recognize that `SIGINT` has been
   received and handled.

   > **NOTE:**
     `write()` and `close()` are both reentrant / async-safe.

5. In the sending and receiving threads, when
   `select()` / `poll()` / `epoll_wait()` detects that the thread's pipe
   is ready, the <ins>whole client program</ins>
   should gracefully terminate with no
   resource leaks
   (no open file descriptors, no open sockets / connections, no active
   secondary threads, and no
   <ins>definitely-lost</ins> memory reported by Valgrind
   (still-reachable memory, etc, is fine)). There are several requirements here:
   1) let the secondary thread terminate; 2) let the main thread
   join the secondary thread, cleaning it up; 3) initiate and conduct
   the standard graceful connection termination procedure with the server
   (call `shutdown()` with `SHUT_WR`, call `read()` on the socket FD
   until it returns 0,
   optionally call `shutdown()` with `SHUT_RD`, then close the socket FD); 4)
   free any lingering dynamic memory, if any, and close any remaining open
   file descriptors (e.g., the FDs of the pipes), if any.

> [!NOTE]
  Instead of using pipes, you may alternatively use file descriptors created
  by `eventfd()` (these are designed specifically for this
  purpose---notifications of events via file descriptors). However, `eventfd()`
  was not covered in lecture, so you'd have to read
  [the man pages](https://man7.org/linux/man-pages/man2/eventfd.2.html).

While, technically, it's *possible* to achieve a graceful connection termination
without using `shutdown()` due to the fact that you can assume that the
server will always outlive all clients, if you want these 10 points of extra
credit, you <ins>must</ins> conduct a proper,
robust, graceful connection termination
procedure. That is, the client <ins>must</ins> at least use `shutdown()`
with `SHUT_WR`,
then read from the socket until it returns 0 (due to the server closing its
socket), then close the socket FD (you may also call `shutdown()` with `SHUT_RD`
just before the socket FD is closed, but that's technically redundant so long
as the socket's FD hasn't been duplicated anywhere).

## Extra credit rubric

The autograder will award *tentative* points for completed extra credit, based
on some superficial tests.
However, a TA will later check your code manually to verify that you actually
completed the extra credit correctly; if not, they will take away the extra
credit points that were tentatively awarded by the autograder.

If the tentative points are awarded, the unit tests will print
`EXTRA CREDIT POTENTIALLY IMPLEMENTED`. If this message is not printed, then
the TAs will <ins>not</ins>
bother checking whether you implemented the extra credit, and you will
<ins>not</ins> earn the points (even if you believe you did implement the
extra credit properly).

In order to ensure that these tests properly detect your implementation of
the extra credit, just make sure that each of the following functions is called
at least once within one or more of your C source code (`*.c`) files. The unit
tests detect these calls via simple text pattern matching,
so please don't do anything too clever / confusing that might generate false
negatives.

1. `select()`, `poll()`, or `epoll_wait()` (you do not need to call all three of
   these; just one would suffice)
2. `sigaction()`, `sigprocmask()`, or `pthread_sigmask()` (the latter two
   could be used in combination with a dedicated thread for synchronous
   signal-handling, instead of async signal-handling; that would be fine as
   well)
3. `pipe()` or `eventfd()`
4. `shutdown()`

If you do not intend to implement the extra credit, please do not call all of
these functions in your source code (you may call some of them, but please don't
call <ins>all</ins> of them). Otherwise, the unit tests will generate a false
alarm, and the TA will have to inspect
your work manually, only to find that you didn't actually implement the extra
credit to begin with.

<ins>The unit tests will also verify that no definitely-lost memory is reported
by Valgrind when a client instance terminates following `SIGINT`, and that
the client does not die directly due to the signal having disposition
`SIG_DFL`</ins> (rather, the signal should be
caught, and the client should terminate gracefully). In theory,
there should also be no possibly-lost memory or indirectly-lost memory
(just still-reachable memory from `getaddrinfo()`'s underlying dynamic memory
that it never frees), but the unit tests only check for definitely-lost
memory.

## Submitting

To submit your work:

1. Stage, commit, and push all your changes back to this GitHub repository.
2. Run `git status` just to verify there are no remaining modified files
(uncommited changes).
3. Upload your repository to Gradescope. Wait for the autograder to give you
   a grade.
   - If there are rubric components requiring manual grading, a TA will
     grade them later.
