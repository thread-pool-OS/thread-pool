/*
 * producer.h
 * Üretici (Producer) iş parçacığı arayüzü ve telemetri veri yapısı.
 * Yapılandırmada tanımlanan her üretici (P1, P2, ...) bu modülü çalıştırır.
 * Sorumlu: Üye 2 (Elif)
 */

#ifndef PRODUCER_H
#define PRODUCER_H

#include "buffer.h"
#include "config.h"

/* Üretici thread'e aktarılan çalışma ayarları ve çıkış telemetrisi */
typedef struct {
    const ThreadConfig *cfg;      /* Thread ayarları (id, output, interval_ms) */
    BoundedBuffer *target_buffer; /* Veri yazılacak hedef tampon (A veya B) */
    volatile int *running;        /* Sistem çalışma bayrağı (1: aktif, 0: durdur) */
    int produced_count;           /* Thread sonunda üretilen toplam eleman sayısı */
    double elapsed_ms;            /* Thread'in toplam aktif çalışma süresi (ms) */
} ProducerArgs;

/*
 * Üretici POSIX thread başlangıç fonksiyonu.
 * arg parametresi olarak ProducerArgs* bekler.
 */
void *producer_thread(void *arg);

#endif /* PRODUCER_H */