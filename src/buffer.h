/*
 * buffer.h
 * Sınırlı tampon (bounded buffer) arayüzü.
 * Üretici ve tüketici iş parçacıkları veriyi bu tampon üzerinden paylaşır.
 * Sorumlu: Üye 1 (Rüveyda)
 */

#ifndef BUFFER_H
#define BUFFER_H

#include <pthread.h>
#include <semaphore.h>

typedef struct {
    char name;              /* Tamponun adı: 'A' veya 'B' */
    int *data;              /* Elemanların tutulduğu dizi */
    int capacity;           /* Tampon boyutu (config'teki A[22] gibi) */
    int head;               /* Bir sonraki çıkarılacak elemanın indeksi */
    int tail;               /* Bir sonraki eklenecek yerin indeksi */
    int count;              /* Tampondaki mevcut eleman sayısı */
    int active;             /* 1: çalışıyor, 0: program kapanıyor */
    pthread_mutex_t mutex;  /* Kritik bölgeyi koruyan kilit */
    sem_t empty;            /* Boş yer sayısı (üretici bunu bekler) */
    sem_t full;             /* Dolu yer sayısı (tüketici bunu bekler) */
} BoundedBuffer;

/* Tamponu verilen boyutla başlatır. Başarılıysa 0, hata varsa -1 döner. */
int  buffer_init(BoundedBuffer *b, char name, int capacity);

/* Tamponun bellek ve senkronizasyon nesnelerini serbest bırakır. */
void buffer_destroy(BoundedBuffer *b);

/* Tampona eleman ekler. Tampon doluysa yer açılana kadar bekler.
 * Başarılıysa 0, program kapanıyorsa -1 döner. */
int  buffer_put(BoundedBuffer *b, int item, const char *thread_id);

/* Tampondan eleman çıkarır ve *item içine yazar. Tampon boşsa bekler.
 * Başarılıysa 0, program kapanıyorsa -1 döner. */
int  buffer_get(BoundedBuffer *b, int *item, const char *thread_id);

/* Tampon dolu mu / boş mu kontrolü (1: evet, 0: hayır) */
int  buffer_is_full(BoundedBuffer *b);
int  buffer_is_empty(BoundedBuffer *b);

/* Çalışma süresi (t) dolunca çağrılır; bekleyen thread'lerin çıkmasını sağlar. */
void buffer_stop(BoundedBuffer *b);

/* Tamponun kilidini alır / bırakır (loglama ve deadlock kancalarıyla birlikte).
 * buffer_put/get bunları kullanır; Deney 3'te kilitler elle alınırken de kullanılır. */
void buffer_lock(BoundedBuffer *b, const char *thread_id);
void buffer_unlock(BoundedBuffer *b, const char *thread_id);

#endif