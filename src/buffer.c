/*
 * buffer.c
 * Sınırlı tampon (bounded buffer) gerçekleştirimi.
 *
 * Senkronizasyon tasarımı:
 *   - mutex : tampon üzerindeki işlemlerin (ekleme/çıkarma) aynı anda
 *             yalnızca bir thread tarafından yapılmasını sağlar (karşılıklı dışlama).
 *   - empty : tampondaki BOŞ yer sayısını tutar. Üretici, boş yer yoksa bunda bekler.
 *   - full  : tampondaki DOLU yer sayısını tutar. Tüketici, veri yoksa bunda bekler.
 *
 * Sıra kuralı: ÖNCE semafor beklenir, SONRA mutex alınır.
 *   Tersi yapılırsa (kilit tutulurken semaforda beklenirse) diğer thread'ler
 *   kilidi alamaz ve sistem kilitlenir.
 *
 * Sorumlu: Üye 1 (Rüveyda)
 */
#include "buffer.h"
#include "logger.h"
#include "deadlock.h"
#include "metrics.h"

#include <stdlib.h>
#include <errno.h>
#include <time.h>

/* Semafor beklerken kaç ms'de bir "program kapanıyor mu?" kontrolü yapılacağı */
#define WAIT_STEP_MS 100

/* ---------------- Yardımcı fonksiyonlar ---------------- */

/* Şu anki zamanı milisaniye cinsinden döndürür (süre ölçümü için) */
static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

/* sem_timedwait mutlak bir bitiş zamanı ister: "şu andan ms milisaniye sonrası" */
static void deadline_after_ms(struct timespec *ts, int ms)
{
    clock_gettime(CLOCK_REALTIME, ts);
    ts->tv_nsec += (long)ms * 1000000L;
    ts->tv_sec  += ts->tv_nsec / 1000000000L;
    ts->tv_nsec %= 1000000000L;
}

/* Tamponun hâlâ aktif olup olmadığını thread-safe şekilde okur */
static int is_active(BoundedBuffer *b)
{
    return __atomic_load_n(&b->active, __ATOMIC_SEQ_CST);
}

/*
 * Bir semaforu bekler.
 * - Hemen alınabiliyorsa beklemeden döner.
 * - Alınamıyorsa "bekliyor" loglanır ve WAIT_STEP_MS aralıklarla tekrar denenir;
 *   her denemede programın kapanıp kapanmadığına bakılır.
 * Bekleme süresi *block_ms içine yazılır.
 * Dönüş: 0 = semafor alındı, -1 = program kapanıyor.
 */
static int wait_semaphore(BoundedBuffer *b, sem_t *sem, const char *thread_id,
                          const char *reason, double *block_ms)
{
    double start = now_ms();
    *block_ms = 0.0;

    if (!is_active(b))
        return -1;

    /* Beklemeden almayı dene */
    if (sem_trywait(sem) == 0)
        return 0;

    /* Alınamadı: thread bloke oluyor */
    log_event(thread_id, "%c tamponu %s, bekliyor", b->name, reason);
    deadlock_on_wait(thread_id, b->name);

    while (1) {
        if (!is_active(b)) {
            *block_ms = now_ms() - start;
            return -1;
        }

        struct timespec ts;
        deadline_after_ms(&ts, WAIT_STEP_MS);

        if (sem_timedwait(sem, &ts) == 0)
            break;                          /* Semafor alındı */

        if (errno != ETIMEDOUT && errno != EINTR) {
            log_event(thread_id, "HATA: %c tamponunda semafor beklenemedi", b->name);
            return -1;
        }
        /* Zaman aşımı: döngü başına dön, tekrar dene */
    }

    *block_ms = now_ms() - start;
    log_event(thread_id, "%c tamponunda bekleme bitti (%.1f ms bloke kaldi)",
              b->name, *block_ms);
    return 0;
}

/* ---------------- Dışarıya açık fonksiyonlar ---------------- */

int buffer_init(BoundedBuffer *b, char name, int capacity)
{
    if (b == NULL || capacity <= 0)
        return -1;

    b->data = malloc(sizeof(int) * capacity);
    if (b->data == NULL)
        return -1;

    b->name     = name;
    b->capacity = capacity;
    b->head     = 0;
    b->tail     = 0;
    b->count    = 0;
    b->active   = 1;

    pthread_mutex_init(&b->mutex, NULL);
    sem_init(&b->empty, 0, capacity);   /* Başlangıçta tüm yerler boş */
    sem_init(&b->full,  0, 0);          /* Başlangıçta hiç veri yok   */

    log_event("SYS", "%c tamponu olusturuldu (boyut %d)", name, capacity);
    return 0;
}

void buffer_destroy(BoundedBuffer *b)
{
    if (b == NULL)
        return;
    sem_destroy(&b->empty);
    sem_destroy(&b->full);
    pthread_mutex_destroy(&b->mutex);
    free(b->data);
    b->data = NULL;
}

void buffer_lock(BoundedBuffer *b, const char *thread_id)
{
    deadlock_on_wait(thread_id, b->name);       /* Kilidi beklemeye başladı */
    pthread_mutex_lock(&b->mutex);
    deadlock_on_acquire(thread_id, b->name);    /* Kilidi aldı */
    log_event(thread_id, "%c kilidini aldi", b->name);
}

void buffer_unlock(BoundedBuffer *b, const char *thread_id)
{
    log_event(thread_id, "%c kilidini birakti", b->name);
    deadlock_on_release(thread_id, b->name);
    pthread_mutex_unlock(&b->mutex);
}

int buffer_put(BoundedBuffer *b, int item, const char *thread_id)
{
    double block_ms;

    /* 1) Boş yer olmasını bekle (tampon doluysa burada bloke olunur) */
        if (wait_semaphore(b, &b->empty, thread_id, "dolu", &block_ms) != 0) {
        /* Program kapanırken beklerken çıkıldı: bu bekleme süresi de
         * metriklere yazılmalı, yoksa uzun bloke süreleri kaybolur. */
        metrics_record_block(thread_id, block_ms);
        return -1;
    }
    metrics_record_block(thread_id, block_ms);

    /* 2) Kritik bölge: elemanı ekle */
    buffer_lock(b, thread_id);
    b->data[b->tail] = item;
    b->tail = (b->tail + 1) % b->capacity;     /* Dairesel ilerleme */
    b->count++;
    log_event(thread_id, "%c tamponuna %d uretti (doluluk %d/%d)",
              b->name, item, b->count, b->capacity);
    buffer_unlock(b, thread_id);

    /* 3) Tüketicilere "yeni veri var" sinyali */
    sem_post(&b->full);
    metrics_record_produce(thread_id);
    return 0;
}

int buffer_get(BoundedBuffer *b, int *item, const char *thread_id)
{
    double block_ms;

    /* 1) Veri olmasını bekle (tampon boşsa burada bloke olunur) */
        if (wait_semaphore(b, &b->full, thread_id, "bos", &block_ms) != 0) {
        /* Program kapanırken beklerken çıkıldı: bu bekleme süresi de
         * metriklere yazılmalı, yoksa uzun bloke süreleri kaybolur. */
        metrics_record_block(thread_id, block_ms);
        return -1;
    }
    metrics_record_block(thread_id, block_ms);

    /* 2) Kritik bölge: elemanı çıkar (tampondan silinir) */
    buffer_lock(b, thread_id);
    *item = b->data[b->head];
    b->head = (b->head + 1) % b->capacity;     /* Dairesel ilerleme */
    b->count--;
    log_event(thread_id, "%c tamponundan %d tuketti (doluluk %d/%d)",
              b->name, *item, b->count, b->capacity);
    buffer_unlock(b, thread_id);

    /* 3) Üreticilere "boş yer açıldı" sinyali */
    sem_post(&b->empty);
    metrics_record_consume(thread_id);
    return 0;
}

int buffer_is_full(BoundedBuffer *b)
{
    pthread_mutex_lock(&b->mutex);
    int full = (b->count == b->capacity);
    pthread_mutex_unlock(&b->mutex);
    return full;
}

int buffer_is_empty(BoundedBuffer *b)
{
    pthread_mutex_lock(&b->mutex);
    int empty = (b->count == 0);
    pthread_mutex_unlock(&b->mutex);
    return empty;
}

void buffer_stop(BoundedBuffer *b)
{
    __atomic_store_n(&b->active, 0, __ATOMIC_SEQ_CST);
    log_event("SYS", "%c tamponu durduruluyor", b->name);
}