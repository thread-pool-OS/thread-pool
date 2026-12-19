/*
 * metrics.c
 * Performans ölçüm modülü.
 *
 * Her thread için üretim, tüketim ve bloke kalma bilgileri bir tabloda
 * tutulur. Bu sayaçlar birden fazla thread tarafından aynı anda
 * güncellendiği için tüm erişimler tek bir mutex ile korunur.
 * Program sonunda metrics_print_summary() özet tabloyu log_event ile yazar;
 * logger hem ekrana hem log dosyasına yazdığı için özet ikisinde de görünür.
 *
 * Sorumlu: Üye 3 (Rümeysa)
 */
#include "metrics.h"
#include "deadlock.h"
#include "logger.h"
#include "utils.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/time.h>

#define MET_MAX_THREADS  64   /* Takip edilebilecek en fazla thread */
#define MET_ID_LEN       8    /* Thread kimliği uzunluğu ("P1", "C3") */

/* Bir thread'in performans sayaçları */
typedef struct {
    char   id[MET_ID_LEN];    /* Thread kimliği */
    long   produced;          /* Ürettiği (tampona eklediği) eleman sayısı */
    long   consumed;          /* Tükettiği (tampondan çıkardığı) eleman sayısı */
    long   wait_events;       /* Toplam bekleme kaydı sayısı (0 ms olanlar dahil) */
    long   blocked_events;    /* Gerçekten bloke kaldığı (> 0 ms) kayıt sayısı */
    double blocked_total_ms;  /* Toplam bloke kalma süresi */
    double blocked_max_ms;    /* En uzun tek bloke kalma süresi */
} ThreadMetrics;

/* ---------------- Paylaşılan durum (met_mutex ile korunur) ---------------- */

static pthread_mutex_t met_mutex = PTHREAD_MUTEX_INITIALIZER;
static ThreadMetrics   met_threads[MET_MAX_THREADS];
static int             met_count = 0;
static int             met_initialized = 0;
static double          met_start_ms = 0.0;      /* Ölçüm başlangıcı (monotonik ms) */
static double          met_cpu_start_s = 0.0;   /* Başlangıçtaki CPU süresi (sn) */

/* ---------------- Yardımcı fonksiyonlar ---------------- */

/* Sürecin şimdiye kadar harcadığı CPU süresi (kullanıcı + sistem), saniye */
static double cpu_seconds(void)
{
    struct rusage ru;
    if (getrusage(RUSAGE_SELF, &ru) != 0)
        return 0.0;
    return (double)ru.ru_utime.tv_sec + ru.ru_utime.tv_usec / 1e6
         + (double)ru.ru_stime.tv_sec + ru.ru_stime.tv_usec / 1e6;
}

/* Sayaçları sıfırlayıp ölçümü başlatır. ÇAĞIRAN met_mutex'i TUTUYOR OLMALI. */
static void reset_locked(void)
{
    memset(met_threads, 0, sizeof(met_threads));
    met_count       = 0;
    met_start_ms    = utils_now_ms();
    met_cpu_start_s = cpu_seconds();
    met_initialized = 1;
}

/*
 * Thread'in sayaç kaydını bulur, yoksa açar. Tablo doluysa NULL döner.
 * ÇAĞIRAN met_mutex'i TUTUYOR OLMALI.
 */
static ThreadMetrics *find_or_add(const char *thread_id)
{
    if (!met_initialized)
        reset_locked();                 /* metrics_init çağrılmadıysa şimdi başlat */

    for (int i = 0; i < met_count; i++)
        if (strncmp(met_threads[i].id, thread_id, MET_ID_LEN) == 0)
            return &met_threads[i];

    if (met_count >= MET_MAX_THREADS)
        return NULL;

    ThreadMetrics *m = &met_threads[met_count++];
    snprintf(m->id, MET_ID_LEN, "%s", thread_id);
    return m;
}

/* Sıralama: önce üreticiler (P), sonra tüketiciler (C); her grupta numaraya göre */
static int compare_threads(const void *a, const void *b)
{
    const ThreadMetrics *x = (const ThreadMetrics *)a;
    const ThreadMetrics *y = (const ThreadMetrics *)b;

    int gx = (x->id[0] == 'P') ? 0 : 1;
    int gy = (y->id[0] == 'P') ? 0 : 1;
    if (gx != gy)
        return gx - gy;

    int nx = atoi(x->id + 1), ny = atoi(y->id + 1);
    if (nx != ny)
        return nx - ny;
    return strcmp(x->id, y->id);
}

/* ---------------- Dışarıya açık fonksiyonlar ---------------- */

void metrics_init(void)
{
    pthread_mutex_lock(&met_mutex);
    reset_locked();
    pthread_mutex_unlock(&met_mutex);
}

void metrics_record_produce(const char *thread_id)
{
    if (thread_id == NULL)
        return;
    pthread_mutex_lock(&met_mutex);
    ThreadMetrics *m = find_or_add(thread_id);
    if (m != NULL)
        m->produced++;
    pthread_mutex_unlock(&met_mutex);
}

void metrics_record_consume(const char *thread_id)
{
    if (thread_id == NULL)
        return;
    pthread_mutex_lock(&met_mutex);
    ThreadMetrics *m = find_or_add(thread_id);
    if (m != NULL)
        m->consumed++;
    pthread_mutex_unlock(&met_mutex);
}

void metrics_record_block(const char *thread_id, double block_ms)
{
    if (thread_id == NULL)
        return;
    if (block_ms < 0.0)
        block_ms = 0.0;

    pthread_mutex_lock(&met_mutex);
    ThreadMetrics *m = find_or_add(thread_id);
    if (m != NULL) {
        m->wait_events++;
        if (block_ms > 0.0) {               /* Gerçekten bloke kaldı */
            m->blocked_events++;
            m->blocked_total_ms += block_ms;
            if (block_ms > m->blocked_max_ms)
                m->blocked_max_ms = block_ms;
        }
    }
    pthread_mutex_unlock(&met_mutex);
}

void metrics_print_summary(void)
{
    ThreadMetrics copy[MET_MAX_THREADS];
    int    n;
    double start_ms, cpu_start;

    /* Tablonun kopyasını al; hesaplama ve yazdırma kilit dışında yapılır */
    pthread_mutex_lock(&met_mutex);
    if (!met_initialized)
        reset_locked();
    n = met_count;
    memcpy(copy, met_threads, sizeof(ThreadMetrics) * (size_t)n);
    start_ms  = met_start_ms;
    cpu_start = met_cpu_start_s;
    pthread_mutex_unlock(&met_mutex);

    /* Genel süreler */
    double elapsed_s = (utils_now_ms() - start_ms) / 1000.0;
    if (elapsed_s <= 0.0)
        elapsed_s = 1e-9;                   /* Sıfıra bölmeyi önle */
    double cpu_used_s = cpu_seconds() - cpu_start;

    /* Toplamları hesapla */
    long   total_prod = 0, total_cons = 0, total_events = 0, total_blocked = 0;
    double total_block_ms = 0.0, max_block_ms = 0.0;
    for (int i = 0; i < n; i++) {
        total_prod     += copy[i].produced;
        total_cons     += copy[i].consumed;
        total_events   += copy[i].wait_events;
        total_blocked  += copy[i].blocked_events;
        total_block_ms += copy[i].blocked_total_ms;
        if (copy[i].blocked_max_ms > max_block_ms)
            max_block_ms = copy[i].blocked_max_ms;
    }

    /* Ortalamalar: tüm işlemler üzerinden ve yalnızca bloke kalınanlar üzerinden */
    double avg_wait    = total_events  > 0 ? total_block_ms / total_events  : 0.0;
    double avg_blocked = total_blocked > 0 ? total_block_ms / total_blocked : 0.0;

    int    deadlocks  = deadlock_get_count();
    double dl_per_min = deadlocks / (elapsed_s / 60.0);

    /* ---- Özet tablo ---- */
    log_event("MET", "===== PERFORMANS OZETI =====");
    log_event("MET", "Calisma suresi        : %.1f sn", elapsed_s);
    log_event("MET", "Toplam uretim         : %ld", total_prod);
    log_event("MET", "Toplam tuketim        : %ld", total_cons);
    log_event("MET", "Verim (throughput)    : %.1f oge/sn", total_cons / elapsed_s);
    log_event("MET", "Ortalama bekleme      : %.2f ms (tum %ld islem)", avg_wait, total_events);
    log_event("MET", "Ortalama bloke suresi : %.2f ms (bloke kalinan %ld islem)",
              avg_blocked, total_blocked);
    log_event("MET", "En uzun bloke         : %.1f ms", max_block_ms);
    log_event("MET", "Kilitlenme sayisi     : %d", deadlocks);
    log_event("MET", "Kilitlenme sikligi    : %.2f /dk", dl_per_min);
    log_event("MET", "Sistem ilerlemedi     : %d kez", deadlock_get_stall_count());
    log_event("MET", "Bloke thread raporu   : %d", deadlock_get_blocked_count());
    log_event("MET", "Kaynak cekismesi      : %d kez", deadlock_get_contention_count());
    log_event("MET", "CPU kullanimi         : %%%.1f (CPU %.2f sn / gercek %.1f sn)",
              100.0 * cpu_used_s / elapsed_s, cpu_used_s, elapsed_s);

    /* ---- Thread bazında tablo ---- */
    qsort(copy, (size_t)n, sizeof(ThreadMetrics), compare_threads);
    log_event("MET", "%-7s %7s %8s %8s %14s %10s %10s",
              "Thread", "Uretim", "Tuketim", "Bloke#", "Top.bloke(ms)", "Ort(ms)", "Maks(ms)");
    for (int i = 0; i < n; i++) {
        const ThreadMetrics *m = &copy[i];
        double avg = m->blocked_events > 0 ? m->blocked_total_ms / m->blocked_events : 0.0;
        log_event("MET", "%-7s %7ld %8ld %8ld %14.1f %10.2f %10.1f",
                  m->id, m->produced, m->consumed, m->blocked_events,
                  m->blocked_total_ms, avg, m->blocked_max_ms);
    }
    log_event("MET", "============================");
}
