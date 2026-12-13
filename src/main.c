/*
 * main.c
 * GEÇİCİ DOSYA: buffer modülünü test etmek için.
 * 2 üretici + 2 tüketici, A[5] tamponu, 2 saniye çalışır.
 * Asıl main fonksiyonunu Kişi 2 yazacak.
 */
#include <stdio.h>
#include <pthread.h>
#include <unistd.h>
#include "buffer.h"
#include "logger.h"

static BoundedBuffer A;
static int produced = 0, consumed = 0;
static pthread_mutex_t counter_mutex = PTHREAD_MUTEX_INITIALIZER;

static void *producer(void *arg)
{
    const char *id = (const char *)arg;
    int value = 0;
    while (buffer_put(&A, value++, id) == 0) {
        pthread_mutex_lock(&counter_mutex);
        produced++;
        pthread_mutex_unlock(&counter_mutex);
        usleep(5000);    /* 5 ms */
    }
    return NULL;
}

static void *consumer(void *arg)
{
    const char *id = (const char *)arg;
    int item;
    while (buffer_get(&A, &item, id) == 0) {
        pthread_mutex_lock(&counter_mutex);
        consumed++;
        pthread_mutex_unlock(&counter_mutex);
        usleep(10000);   /* 10 ms */
    }
    return NULL;
}

int main(void)
{
    logger_init("/tmp/buffer_test.txt");
    buffer_init(&A, 'A', 5);

    pthread_t t[4];
    pthread_create(&t[0], NULL, producer, "P1");
    pthread_create(&t[1], NULL, producer, "P2");
    pthread_create(&t[2], NULL, consumer, "C1");
    pthread_create(&t[3], NULL, consumer, "C2");

    sleep(2);                 /* 2 saniye çalış */
    buffer_stop(&A);          /* Thread'lere dur sinyali ver */

    for (int i = 0; i < 4; i++)
        pthread_join(t[i], NULL);

    printf("\nUretilen: %d, Tuketilen: %d, Tamponda kalan: %d\n",
           produced, consumed, A.count);
    printf("%s\n", (produced == consumed + A.count) ? "TEST BASARILI" : "TEST BASARISIZ");

    buffer_destroy(&A);
    logger_close();
    return 0;
}