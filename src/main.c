/*
 * main.c
 * GEÇİCİ DOSYA: logger modülünü test etmek için.
 * Asıl main fonksiyonunu Kişi 2 yazacak.
 */
#include <stdio.h>
#include <pthread.h>
#include <unistd.h>
#include "logger.h"

/* Her test thread'i 5 kez log yazar */
static void *test_thread(void *arg)
{
    const char *id = (const char *)arg;
    for (int i = 0; i < 5; i++) {
        log_event(id, "test mesaji %d", i);
        usleep(10000);   /* 10 ms bekle */
    }
    return NULL;
}

int main(void)
{
    logger_init("/tmp/logger_test.txt");

    pthread_t threads[3];
    const char *ids[3] = { "P1", "P2", "C1" };

    for (int i = 0; i < 3; i++)
        pthread_create(&threads[i], NULL, test_thread, (void *)ids[i]);
    for (int i = 0; i < 3; i++)
        pthread_join(threads[i], NULL);

    logger_close();
    return 0;
}