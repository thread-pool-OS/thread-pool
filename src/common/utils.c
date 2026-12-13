/*
 * utils.c
 * İş parçacığı güvenli (thread-safe) zamanlama ve rastgele sayı fonksiyonları.
 * Sorumlu: Üye 2 (Elif)
 */

#define _POSIX_C_SOURCE 200809L

#include "utils.h"
#include <stdlib.h>
#include <time.h>

double utils_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
}

void utils_sleep_ms(int ms) {
    if (ms <= 0) {
        return;
    }

    struct timespec req;
    req.tv_sec = ms / 1000;
    req.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&req, NULL);
}

int utils_rand_int(unsigned int *seed, int min, int max) {
    if (max <= min) {
        return min;
    }
    return min + (int)(rand_r(seed) % (unsigned int)(max - min + 1));
}