/*
 * deadlock_scenario.c
 * Deney 3 kilitlenme senaryosu gerçekleştirimi.
 *
 * Kilitlenmenin oluşumu:
 *   C1 (A>C1>B) A kilidini alır, kısa süre bekler, B kilidini ister.
 *   C3 (B>C3>A) aynı anda B kilidini alır, kısa süre bekler, A kilidini ister.
 *   C1, C3'ün tuttuğu B'yi; C3, C1'in tuttuğu A'yı bekler -> döngüsel bekleme.
 *   Bekleme grafiği: C1 -> C3 -> C1
 *
 * Kurtarma (programın takılmaması ve ilerlemesi):
 *   İkinci kilit, ABORT_CHECK_MS'lik dilimler halinde pthread_mutex_timedlock
 *   ile istenir. Her dilim sonunda izleyicinin bu thread'i "kurban" seçip
 *   seçmediğine bakılır (deadlock_should_abort):
 *     - Kurban seçildiyse: thread elindeki kilidi bırakır (geri çekilme).
 *       Döngü kırılır, karşı thread kilidi alıp aktarımını tamamlar.
 *     - Toplam SCENARIO_LOCK_TIMEOUT_MS dolarsa: yine geri çekilir
 *       (izleyici çalışmıyorsa bile programın takılmaması için güvenlik ağı).
 *   Geri çekilen thread rastgele kısa bir süre bekler ve sonra tekrar dener.
 *
 * Not: Normal buffer_put/buffer_get önce semafor bekleyip sonra kilit alır.
 * Burada iki kilit birden tutulduğu için semaforlar beklenmez, yalnızca
 * sem_trywait ile denenir; aktarılacak eleman veya boş yer yoksa adım boş geçer.
 *
 * Sorumlu: Üye 3 (Rümeysa)
 */
#include "deadlock_scenario.h"
#include "deadlock.h"
#include "metrics.h"
#include "logger.h"
#include "utils.h"

#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include <time.h>

/* İlk kilidi aldıktan sonra beklenecek süre: iki thread'in aynı anda
 * "birer kilit tutar" duruma düşme ihtimalini artırır */
#define FIRST_LOCK_HOLD_MS   8

/* İkinci kilit beklenirken kurban isteğinin kontrol edilme aralığı (ms) */
#define ABORT_CHECK_MS      50

/* Zaman aşımından sonra tekrar denemeden önceki rastgele bekleme aralığı.
 * Rastgele olması, iki thread'in hep aynı anda deneyip tekrar tekrar
 * kilitlenmesini (livelock) azaltır. */
#define BACKOFF_MIN_MS      50
#define BACKOFF_MAX_MS     300

/* Her thread'in kendi rastgele sayı tohumu (thread'e özel değişken) */
static __thread unsigned int backoff_seed = 0;

/* Tamponun hâlâ aktif olup olmadığını thread-safe okur */
static int scenario_active(BoundedBuffer *b)
{
    return __atomic_load_n(&b->active, __ATOMIC_SEQ_CST);
}

/* "Şu andan ms milisaniye sonrası" mutlak zamanını hesaplar
 * (pthread_mutex_timedlock CLOCK_REALTIME'a göre mutlak zaman ister) */
static void deadline_after(struct timespec *ts, int ms)
{
    clock_gettime(CLOCK_REALTIME, ts);
    ts->tv_nsec += (long)ms * 1000000L;
    ts->tv_sec  += ts->tv_nsec / 1000000000L;
    ts->tv_nsec %= 1000000000L;
}

/*
 * Tamponun kilidini en fazla timeout_ms bekleyerek almaya çalışır.
 * Bekleme ABORT_CHECK_MS'lik dilimlere bölünür; her dilimden sonra izleyicinin
 * bu thread'i kurban seçip seçmediğine ve programın kapanıp kapanmadığına bakılır.
 * Kilitlenme modülünün kancaları buffer_lock'taki gibi çağrılır.
 * Dönüş: 0 = kilit alındı, ECANCELED = kurban seçildi,
 *        ETIMEDOUT = süre doldu ya da program kapanıyor, diğer = hata.
 * Beklenen süre *waited_ms içine yazılır.
 */
static int lock_with_timeout(BoundedBuffer *b, const char *thread_id,
                             int timeout_ms, double *waited_ms)
{
    double start = utils_now_ms();
    int rc;

    (void)deadlock_should_abort(thread_id);        /* Önceki adımdan kalan isteği temizle */
    deadlock_on_wait(thread_id, b->name);          /* Kilidi beklemeye başladı */

    while (1) {
        /* Kalan süreyi hesapla; bittiyse zaman aşımı */
        int remaining = timeout_ms - (int)(utils_now_ms() - start);
        if (remaining <= 0) {
            rc = ETIMEDOUT;
            break;
        }

        /* Bir dilim kadar (ya da kalan süre kadar) bekle */
        struct timespec deadline;
        deadline_after(&deadline, remaining < ABORT_CHECK_MS ? remaining : ABORT_CHECK_MS);
        rc = pthread_mutex_timedlock(&b->mutex, &deadline);
        if (rc != ETIMEDOUT)
            break;                                 /* Kilit alındı (0) ya da hata */

        /* Dilim doldu: kurban seçildik mi, program kapanıyor mu? */
        if (deadlock_should_abort(thread_id)) {
            rc = ECANCELED;
            break;
        }
        if (!scenario_active(b)) {
            rc = ETIMEDOUT;
            break;
        }
    }

    *waited_ms = utils_now_ms() - start;

    if (rc == 0) {
        deadlock_on_acquire(thread_id, b->name);   /* Kilidi aldı */
        log_event(thread_id, "%c kilidini aldi", b->name);
    } else {
        deadlock_on_timeout(thread_id, b->name);   /* Beklemekten vazgeçti */
    }
    return rc;
}

/*
 * Tamponun kilidini beklemeden almayı dener (pthread_mutex_trylock).
 * Alınırsa kanca ve log buffer_lock'taki gibi yapılır.
 * Dönüş: 0 = kilit alındı, 0 dışı = kilit başka thread'de.
 */
static int try_lock_first(BoundedBuffer *b, const char *thread_id)
{
    if (pthread_mutex_trylock(&b->mutex) != 0)
        return -1;
    deadlock_on_acquire(thread_id, b->name);   /* Kilidi aldı */
    log_event(thread_id, "%c kilidini aldi", b->name);
    return 0;
}

/*
 * İki kilit de tutulurken girişten bir elemanı çıkışa taşır.
 * Dönüş: 1 = aktarıldı, 0 = girişte eleman ya da çıkışta yer yoktu.
 */
static int transfer_one(BoundedBuffer *in, BoundedBuffer *out, const char *thread_id)
{
    /* Girişte eleman var mı? (beklemeden dene) */
    if (sem_trywait(&in->full) != 0)
        return 0;

    /* Çıkışta boş yer var mı? Yoksa girişten aldığımız hakkı geri ver */
    if (sem_trywait(&out->empty) != 0) {
        sem_post(&in->full);
        return 0;
    }

    /* Girişten çıkar (dairesel tampon) */
    int item = in->data[in->head];
    in->head = (in->head + 1) % in->capacity;
    in->count--;
    log_event(thread_id, "%c tamponundan %d tuketti (doluluk %d/%d)",
              in->name, item, in->count, in->capacity);

    /* Çıkışa ekle (dairesel tampon) */
    out->data[out->tail] = item;
    out->tail = (out->tail + 1) % out->capacity;
    out->count++;
    log_event(thread_id, "%c tamponuna %d uretti (doluluk %d/%d)",
              out->name, item, out->count, out->capacity);

    /* Semaforları güncelle: girişte bir boş yer, çıkışta bir dolu yer açıldı */
    sem_post(&in->empty);
    sem_post(&out->full);
    return 1;
}

int deadlock_scenario_step(BoundedBuffer *ilk, BoundedBuffer *ikinci, const char *thread_id)
{
    if (ilk == NULL || ikinci == NULL || thread_id == NULL)
        return SCENARIO_STOPPED;
    if (!scenario_active(ilk) || !scenario_active(ikinci))
        return SCENARIO_STOPPED;

    /* Thread'e özel rastgele tohumu ilk kullanımda oluştur */
    if (backoff_seed == 0) {
        backoff_seed = (unsigned int)(utils_now_ms() * 1000.0);
        for (const char *p = thread_id; *p; p++)
            backoff_seed = backoff_seed * 31u + (unsigned char)*p;
        if (backoff_seed == 0)
            backoff_seed = 1;
    }

    /* 1) İlk (giriş) kilidi beklemeden almayı dene. Kilit doluysa bu adım
     *    boş geçilir. İlk kilitte beklenseydi, geri çekilen thread'in bıraktığı
     *    kilidi aynı tipteki başka bir thread kapıp hemen yeni bir kilitlenme
     *    kurardı ve sistem hiç ilerleyemezdi (canlı kilitlenme / livelock).
     *    Böylece kilidi bırakılan kaynağı, onu ikinci kilit olarak bekleyen
     *    karşı thread alabilir ve aktarımını tamamlayabilir. */
    if (try_lock_first(ilk, thread_id) != 0)
        return SCENARIO_IDLE;
    double first_wait = 0.0;

    /* 2) Kilidi tutarken kısa süre bekle: kilitlenme ihtimali artar */
    utils_sleep_ms(FIRST_LOCK_HOLD_MS);

    /* 3) İkinci (çıkış) kilidi zaman aşımlı iste */
    log_event(thread_id, "%c kilidini tutuyor, %c kilidini istiyor", ilk->name, ikinci->name);
    double second_wait = 0.0;
    int rc = lock_with_timeout(ikinci, thread_id, SCENARIO_LOCK_TIMEOUT_MS, &second_wait);

    /* Toplam kilit bekleme süresini metriklere bildir */
    metrics_record_block(thread_id, first_wait + second_wait);

    if (rc != 0) {
        /* 5) Kurban seçildi ya da zaman aşımı: kilitlenme yaşandı. Elindeki kilidi bırakarak
         *    döngüyü kır (geri çekilme), sonra rastgele süre bekle. */
        if (rc == ECANCELED)
            log_event(thread_id, "Izleyici kurban secti (%.0f ms bekledi) -> GERI CEKILME, %c birakiliyor",
                      second_wait, ilk->name);
        else
            log_event(thread_id, "%c kilidi %.0f ms icinde alinamadi -> GERI CEKILME, %c birakiliyor",
                      ikinci->name, second_wait, ilk->name);
        buffer_unlock(ilk, thread_id);
        utils_sleep_ms(utils_rand_int(&backoff_seed, BACKOFF_MIN_MS, BACKOFF_MAX_MS));
        return SCENARIO_TIMEOUT;
    }

    /* 4) İki kilit de alındı: aktarımı yap */
    int moved = transfer_one(ilk, ikinci, thread_id);

    /* Kilitleri alınış sırasının tersiyle bırak */
    buffer_unlock(ikinci, thread_id);
    buffer_unlock(ilk, thread_id);

    if (moved) {
        metrics_record_consume(thread_id);   /* Girişten bir eleman tüketildi */
        metrics_record_produce(thread_id);   /* Çıkışa bir eleman üretildi */
        return SCENARIO_MOVED;
    }
    return SCENARIO_IDLE;
}
