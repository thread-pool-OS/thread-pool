/*
 * logger.c
 * Thread-safe (iş parçacığı güvenli) loglama modülü.
 * Birden fazla iş parçacığı aynı anda log yazdığında satırların
 * birbirine karışmaması için tüm yazma işlemleri tek bir mutex ile korunur.
 * Her satır, programın başlangıcından itibaren geçen süre (ms) ve
 * olayı oluşturan thread'in kimliği ile yazılır.
 * Sorumlu: Kişi 1
 */
#include "logger.h"

#include <stdio.h>
#include <stdarg.h>
#include <pthread.h>
#include <time.h>

/* Log yazma işlemini koruyan kilit (aynı anda yalnızca bir thread yazabilir) */
static pthread_mutex_t log_mutex = PTHREAD_MUTEX_INITIALIZER;

/* Log dosyası (NULL ise sadece ekrana yazılır) */
static FILE *log_fp = NULL;

/* Programın başlangıç zamanı; zaman damgaları buna göre hesaplanır */
static struct timespec start_time;

/* Başlangıçtan bu yana geçen süreyi milisaniye olarak döndürür */
static long elapsed_ms(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (now.tv_sec - start_time.tv_sec) * 1000L
         + (now.tv_nsec - start_time.tv_nsec) / 1000000L;
}

void logger_init(const char *log_file)
{
    /* Zaman damgaları için başlangıç anını kaydet */
    clock_gettime(CLOCK_MONOTONIC, &start_time);

    if (log_file != NULL) {
        log_fp = fopen(log_file, "w");
        if (log_fp == NULL) {
            fprintf(stderr, "UYARI: Log dosyasi acilamadi (%s), "
                            "sadece ekrana yazilacak.\n", log_file);
        }
    }
}

void log_event(const char *thread_id, const char *format, ...)
{
    va_list args;
    long ms = elapsed_ms();

    /* --- Kritik bölge başlangıcı --- */
    pthread_mutex_lock(&log_mutex);

    /* Ekrana yaz: [   1523 ms] [P1  ] mesaj */
    printf("[%7ld ms] [%-4s] ", ms, thread_id);
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    printf("\n");
    fflush(stdout);   /* Program aniden kapanırsa satır kaybolmasın */

    /* Dosya açıksa aynı satırı dosyaya da yaz */
    if (log_fp != NULL) {
        fprintf(log_fp, "[%7ld ms] [%-4s] ", ms, thread_id);
        va_start(args, format);
        vfprintf(log_fp, format, args);
        va_end(args);
        fprintf(log_fp, "\n");
        fflush(log_fp);
    }

    pthread_mutex_unlock(&log_mutex);
    /* --- Kritik bölge sonu --- */
}

void logger_close(void)
{
    pthread_mutex_lock(&log_mutex);
    if (log_fp != NULL) {
        fclose(log_fp);
        log_fp = NULL;
    }
    pthread_mutex_unlock(&log_mutex);
}