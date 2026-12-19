/*
 * consumer.h
 * Tüketici (Consumer) ve aktarıcı (Relay) iş parçacığı arayüzü.
 * Tek yönlü tüketicileri (A>C1), ara aktarıcıları (B>C3>A) ve Deney 3
 * kilitlenme modunu (deadlock:1) destekler.
 * Sorumlu: Üye 2 (Elif)
 */

#ifndef CONSUMER_H
#define CONSUMER_H

#include "buffer.h"
#include "config.h"

/* Tüketici thread'e aktarılan çalışma ayarları ve çıkış telemetrisi */
typedef struct {
    const ThreadConfig *cfg;      /* Thread ayarları (id, input, output, interval_ms) */
    BoundedBuffer *input_buffer;  /* Veri okunacak giriş tamponu (A veya B) */
    BoundedBuffer *output_buffer; /* Aktarıcıysa hedef tampon (B>C3>A); değilse NULL */
    volatile int *running;        /* Sistem çalışma bayrağı (1: aktif, 0: durdur) */
    int deadlock_mode;            /* 1 ise Deney 3 zıt sıralı kilitlenme modu */
    int consumed_count;           /* Giriş tamponundan tüketilen toplam eleman */
    int forwarded_count;          /* Çıkış tamponuna aktarılan toplam eleman */
    int timeout_count;            /* Kilitlenme modunda yaşanan zaman aşımı sayısı */
    int idle_count;               /* Kilitlenme modunda boş/dolu nedeniyle pas geçilen adım */
    double elapsed_ms;            /* Thread'in toplam aktif çalışma süresi (ms) */
} ConsumerArgs;

/*
 * Tüketici POSIX thread başlangıç fonksiyonu.
 * arg parametresi olarak ConsumerArgs* bekler.
 */
void *consumer_thread(void *arg);

#endif /* CONSUMER_H */