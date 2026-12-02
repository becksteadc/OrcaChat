#ifndef TIME_UTIL_H
#define TIME_UTIL_H

static inline int sleep_ms(unsigned long milliseconds) {
    struct timespec req, rem;

    req.tv_sec = milliseconds / 1000;
    req.tv_nsec = (milliseconds % 1000) * 1000000L;

    while (nanosleep(&req, &rem) == -1) {
        if (errno == EINTR) {
            req = rem;
        } else {
            return -1;
        }
    }

    return 0;
}

#endif
