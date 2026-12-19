/*
 * deadlock.c
 * Kilitlenme (deadlock) tespit modülü.
 *
 * Çalışma mantığı:
 *   1) KAYNAK TABLOSU
 *      buffer.c'deki kancalar (on_wait / on_acquire / on_release) her thread'in
 *      hangi kaynağı (A/B tamponu) tuttuğunu ve hangisini beklediğini bu
 *      tabloya yazar. Tablo tek bir mutex ile korunur.
 *
 *   2) BEKLEME GRAFİĞİ (wait-for graph)
 *      Düğümler thread'lerdir. "T1 -> T2" kenarı, T1'in beklediği kaynağı
 *      şu anda T2'nin tuttuğu anlamına gelir. Grafikte döngü varsa
 *      döngüsel bekleme (circular wait), yani kilitlenme vardır.
 *      Döngü, derinlik öncelikli arama (DFS) ile bulunur.
 *
 *   3) İZLEYİCİ (monitor) THREAD
 *      Her MONITOR_PERIOD_MS milisaniyede bir tablonun kopyasını alır ve:
 *        - grafı kurup döngü arar (kilitlenme),
 *        - uzun süredir bekleyen thread'leri raporlar (bloke thread),
 *        - çok sayıda bekleyeni olan kaynakları raporlar (kaynak çekişmesi),
 *        - tüm thread'ler uzun süredir bekliyorsa "sistem ilerlemiyor" der.
 *          (Semafor beklemesinin sahibi olmadığı için grafta kenar oluşmaz;
 *           Deney 5'teki döngüsel bağımlılık bu kuralla yakalanır.)
 *
 *   4) KURTARMA (kurban seçimi)
 *      Kilitlenme bulununca döngüdeki thread'lerden biri "kurban" seçilir
 *      (beklemeye en son başlayan). Kurbana geri çekilme isteği gönderilir;
 *      kurban elindeki kilidi bırakınca döngü kırılır ve diğer thread işini
 *      tamamlar. Sadece tek thread geri çekildiği için sistem ilerlemeye devam
 *      eder. (İki thread aynı anda geri çekilseydi hiçbiri aktarım yapamazdı.)
 *
 * Kilit sırası notu: Tablo mutex'i "yaprak" kilittir; tutulurken başka hiçbir
 * kilit alınmaz ve log yazılmaz. İzleyici önce kopyayı alır, mutex'i bırakır,
 * analiz ve loglamayı kopya üzerinde yapar. Böylece izleyicinin kendisi
 * kilitlenmeye yol açamaz.
 *
 * Sorumlu: Üye 3 (Rümeysa)
 */
#include "deadlock.h"
#include "logger.h"
#include "utils.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>

/* ---------------- Ayarlar ---------------- */

#define DL_MAX_THREADS     64    /* Tabloda tutulabilecek en fazla thread sayısı */
#define DL_ID_LEN          8     /* "P1", "C3" gibi kimliklerin en fazla uzunluğu */
#define DL_RESOURCE_COUNT  2     /* Kaynaklar: 0 = 'A', 1 = 'B' */
#define DL_NONE            (-1)  /* "Yok" anlamına gelen indeks değeri */

#define MONITOR_PERIOD_MS  300   /* İzleyicinin kontrol aralığı (ms) */
#define MONITOR_SLICE_MS   50    /* Durdurma isteğini hızlı fark etmek için uyku dilimi */
#define CONFIRM_MS         200   /* Döngüdeki her thread en az bu kadar beklemiyorsa
                                    döngü geçici sayılır (yanlış alarmı önler) */
#define BLOCKED_LIMIT_MS   1000  /* Bundan uzun bekleyen thread "bloke" raporlanır */
#define CONTENTION_LIMIT   3     /* Bir kaynağı en az bu kadar thread bekliyorsa "çekişme" */
#define STALL_LIMIT_MS     2000  /* Tüm thread'ler bu kadar süredir bekliyorsa "ilerlemiyor" */

#define KEY_LEN            512   /* Döngü anahtarı ve mesaj metinleri için tampon boyu */

/* ---------------- Veri yapıları ---------------- */

/* Kaynak tablosunda bir thread'in kaydı */
typedef struct {
    char   id[DL_ID_LEN];               /* Thread kimliği ("C1" gibi) */
    int    holds[DL_RESOURCE_COUNT];    /* holds[r] = 1 ise r kaynağını tutuyor */
    int    waiting_for;                 /* Beklediği kaynağın indeksi, yoksa DL_NONE */
    double wait_start_ms;               /* Beklemeye başladığı an (monotonik ms) */
    int    abort_requested;             /* 1: izleyici bu thread'i kurban seçti */
} ThreadEntry;

/* İzleyicinin üzerinde çalıştığı, tablonun bir anlık kopyası */
typedef struct {
    int         count;                          /* Kayıtlı thread sayısı */
    ThreadEntry threads[DL_MAX_THREADS];        /* Thread kayıtları */
    int         owner[DL_RESOURCE_COUNT];       /* Her kaynağın sahibi (thread indeksi) */
    double      now_ms;                         /* Kopyanın alındığı an */
} Snapshot;

/* DFS sırasında düğüm renkleri */
enum { WHITE = 0, GRAY = 1, BLACK = 2 };

/* ---------------- Paylaşılan durum (table_mutex ile korunur) ---------------- */

static pthread_mutex_t table_mutex = PTHREAD_MUTEX_INITIALIZER;
static ThreadEntry     table_threads[DL_MAX_THREADS];
static int             table_count = 0;
static int             table_owner[DL_RESOURCE_COUNT] = { DL_NONE, DL_NONE };

/* ---------------- Sayaçlar (atomik okunur / yazılır) ---------------- */

static int deadlock_count   = 0;   /* Tespit edilen döngüsel bekleme sayısı */
static int stall_count      = 0;   /* "Sistem ilerlemiyor" durumu sayısı */
static int blocked_count    = 0;   /* Bloke thread raporu sayısı */
static int contention_count = 0;   /* Kaynak çekişmesi raporu sayısı */
static int victim_count     = 0;   /* Kurtarma için seçilen kurban sayısı */

/* ---------------- İzleyici thread durumu ---------------- */

static pthread_t monitor_tid;
static int       monitor_running = 0;   /* 1: çalışıyor, 0: durması istendi */
static int       monitor_started = 0;   /* start çağrıldı mı (yalnızca main thread kullanır) */

/* Aşağıdaki değişkenleri yalnızca izleyici thread'i kullanır (kilit gerekmez) */
static char   last_cycle_key[KEY_LEN];                 /* Son raporlanan döngünün anahtarı */
static double last_blocked_start[DL_MAX_THREADS];      /* Her thread için raporlanan son bekleme */
static int    contention_active[DL_RESOURCE_COUNT];    /* Kaynakta çekişme raporu açık mı */
static int    stall_active = 0;                        /* "İlerlemiyor" raporu açık mı */

/* ---------------- Yardımcı fonksiyonlar ---------------- */

/* 'A' -> 0, 'B' -> 1; tanınmayan kaynak için DL_NONE döner */
static int resource_index(char resource)
{
    if (resource == 'A') return 0;
    if (resource == 'B') return 1;
    return DL_NONE;
}

/* 0 -> 'A', 1 -> 'B' */
static char resource_name(int index)
{
    return (char)('A' + index);
}

/*
 * Thread'i tabloda arar, yoksa yeni kayıt açar. Kaydın indeksini döndürür.
 * Tablo doluysa DL_NONE döner. ÇAĞIRAN table_mutex'i TUTUYOR OLMALI.
 */
static int find_or_add_thread(const char *thread_id)
{
    for (int i = 0; i < table_count; i++) {
        if (strncmp(table_threads[i].id, thread_id, DL_ID_LEN) == 0)
            return i;
    }

    if (table_count >= DL_MAX_THREADS)
        return DL_NONE;

    /* Yeni kayıt: hiçbir şey tutmuyor, hiçbir şey beklemiyor */
    ThreadEntry *t = &table_threads[table_count];
    memset(t, 0, sizeof(*t));
    snprintf(t->id, DL_ID_LEN, "%s", thread_id);
    t->waiting_for = DL_NONE;
    return table_count++;
}

/* Tablonun tutarlı bir kopyasını alır (mutex yalnızca kopyalama süresince tutulur) */
static void take_snapshot(Snapshot *s)
{
    pthread_mutex_lock(&table_mutex);
    s->count = table_count;
    memcpy(s->threads, table_threads, sizeof(ThreadEntry) * (size_t)table_count);
    for (int r = 0; r < DL_RESOURCE_COUNT; r++)
        s->owner[r] = table_owner[r];
    pthread_mutex_unlock(&table_mutex);

    s->now_ms = utils_now_ms();
}

/* Thread'in şu anki beklemesinin süresi (ms); beklemiyorsa 0 */
static double wait_duration(const Snapshot *s, int i)
{
    if (s->threads[i].waiting_for == DL_NONE)
        return 0.0;
    return s->now_ms - s->threads[i].wait_start_ms;
}

/* ---------------- Kanca fonksiyonları ---------------- */

void deadlock_on_wait(const char *thread_id, char resource)
{
    int r = resource_index(resource);
    if (thread_id == NULL || r == DL_NONE)
        return;

    pthread_mutex_lock(&table_mutex);
    int i = find_or_add_thread(thread_id);
    if (i != DL_NONE) {
        ThreadEntry *t = &table_threads[i];
        /* Aynı kaynağı zaten bekliyorsa (önce semafor, sonra kilit) başlangıç
         * zamanını değiştirme: bekleme kesintisiz devam ediyor sayılır. */
        if (t->waiting_for != r) {
            t->waiting_for   = r;
            t->wait_start_ms = utils_now_ms();
        }
    }
    pthread_mutex_unlock(&table_mutex);
}

void deadlock_on_acquire(const char *thread_id, char resource)
{
    int r = resource_index(resource);
    if (thread_id == NULL || r == DL_NONE)
        return;

    pthread_mutex_lock(&table_mutex);
    int i = find_or_add_thread(thread_id);
    if (i != DL_NONE) {
        table_owner[r] = i;                    /* Kaynağın yeni sahibi bu thread */
        table_threads[i].holds[r] = 1;
        if (table_threads[i].waiting_for == r) { /* Beklemesi sona erdi */
            table_threads[i].waiting_for     = DL_NONE;
            table_threads[i].abort_requested = 0;  /* Kilidi aldı: geri çekilmeye gerek yok */
        }
    }
    pthread_mutex_unlock(&table_mutex);
}

void deadlock_on_release(const char *thread_id, char resource)
{
    int r = resource_index(resource);
    if (thread_id == NULL || r == DL_NONE)
        return;

    pthread_mutex_lock(&table_mutex);
    int i = find_or_add_thread(thread_id);
    if (i != DL_NONE) {
        table_threads[i].holds[r] = 0;
        if (table_owner[r] == i)               /* Kaynak artık kimsede değil */
            table_owner[r] = DL_NONE;
    }
    pthread_mutex_unlock(&table_mutex);
}

void deadlock_on_timeout(const char *thread_id, char resource)
{
    int r = resource_index(resource);
    if (thread_id == NULL || r == DL_NONE)
        return;

    pthread_mutex_lock(&table_mutex);
    int i = find_or_add_thread(thread_id);
    if (i != DL_NONE && table_threads[i].waiting_for == r)
        table_threads[i].waiting_for = DL_NONE;   /* Beklemekten vazgeçti */
    pthread_mutex_unlock(&table_mutex);
}

int deadlock_should_abort(const char *thread_id)
{
    if (thread_id == NULL)
        return 0;

    pthread_mutex_lock(&table_mutex);
    int requested = 0;
    int i = find_or_add_thread(thread_id);
    if (i != DL_NONE) {
        requested = table_threads[i].abort_requested;
        table_threads[i].abort_requested = 0;    /* İstek okundu, temizle */
    }
    pthread_mutex_unlock(&table_mutex);
    return requested;
}

/* İzleyicinin seçtiği kurbana geri çekilme isteği bırakır */
static void request_abort(int index)
{
    pthread_mutex_lock(&table_mutex);
    if (index >= 0 && index < table_count)
        table_threads[index].abort_requested = 1;
    pthread_mutex_unlock(&table_mutex);
}

/* ---------------- Bekleme grafiği ve DFS ---------------- */

/*
 * Kopyadan bekleme grafiğini kurar.
 * adj[u][v] = 1  <=>  u'nun beklediği kaynağı şu anda v tutuyor (u -> v kenarı).
 */
static void build_wait_for_graph(const Snapshot *s,
                                 unsigned char adj[DL_MAX_THREADS][DL_MAX_THREADS])
{
    memset(adj, 0, sizeof(unsigned char) * DL_MAX_THREADS * DL_MAX_THREADS);

    for (int u = 0; u < s->count; u++) {
        int r = s->threads[u].waiting_for;
        if (r == DL_NONE)
            continue;                       /* Beklemiyor: kenar yok */
        int v = s->owner[r];
        if (v != DL_NONE && v != u)
            adj[u][v] = 1;                  /* u, v'nin tuttuğu kaynağı bekliyor */
    }
}

/*
 * Özyinelemeli DFS ziyareti.
 * Gri (ziyaret ediliyor) bir düğüme tekrar ulaşılırsa geri kenar bulunmuştur,
 * yani grafikte döngü vardır. Döngünün başı *cyc_start, sonu *cyc_end olur.
 */
static int dfs_visit(int u, int n, unsigned char adj[DL_MAX_THREADS][DL_MAX_THREADS],
                     int color[], int parent[], int *cyc_start, int *cyc_end)
{
    color[u] = GRAY;

    for (int v = 0; v < n; v++) {
        if (!adj[u][v])
            continue;
        if (color[v] == GRAY) {             /* Geri kenar: döngü bulundu */
            *cyc_start = v;
            *cyc_end   = u;
            return 1;
        }
        if (color[v] == WHITE) {
            parent[v] = u;
            if (dfs_visit(v, n, adj, color, parent, cyc_start, cyc_end))
                return 1;
        }
    }

    color[u] = BLACK;                       /* Bu düğümden döngü çıkmıyor */
    return 0;
}

/*
 * Grafikte döngü arar. Bulursa döngüdeki thread indekslerini sırayla
 * cycle[] içine yazar ve uzunluğu döndürür (cycle[0] -> cycle[1] -> ... -> cycle[0]).
 * Döngü yoksa 0 döner.
 */
static int find_cycle(int n, unsigned char adj[DL_MAX_THREADS][DL_MAX_THREADS], int cycle[])
{
    int color[DL_MAX_THREADS]  = { 0 };
    int parent[DL_MAX_THREADS];
    int cyc_start = DL_NONE, cyc_end = DL_NONE;

    for (int i = 0; i < n; i++)
        parent[i] = DL_NONE;

    for (int i = 0; i < n; i++) {
        if (color[i] == WHITE &&
            dfs_visit(i, n, adj, color, parent, &cyc_start, &cyc_end))
            break;
    }
    if (cyc_start == DL_NONE)
        return 0;

    /* Döngüyü sondan başa doğru ebeveyn bağlantılarıyla topla */
    int rev[DL_MAX_THREADS];
    int len = 0;
    for (int x = cyc_end; x != cyc_start && len < DL_MAX_THREADS; x = parent[x])
        rev[len++] = x;
    rev[len++] = cyc_start;

    /* Ters çevirerek doğru yöne getir */
    for (int k = 0; k < len; k++)
        cycle[k] = rev[len - 1 - k];

    /* Aynı döngünün her seferinde aynı yazılması için en küçük indeksli
     * thread'den başlayacak şekilde döndür */
    int min_pos = 0;
    for (int k = 1; k < len; k++)
        if (cycle[k] < cycle[min_pos])
            min_pos = k;
    int rotated[DL_MAX_THREADS];
    for (int k = 0; k < len; k++)
        rotated[k] = cycle[(min_pos + k) % len];
    memcpy(cycle, rotated, sizeof(int) * (size_t)len);

    return len;
}

/* ---------------- İzleyici kontrolleri ---------------- */

/* (1) Döngüsel bekleme: grafı kur, döngü ara, yeni kilitlenmeyi bir kez say ve logla */
static void check_circular_wait(const Snapshot *s)
{
    unsigned char adj[DL_MAX_THREADS][DL_MAX_THREADS];
    int cycle[DL_MAX_THREADS];

    build_wait_for_graph(s, adj);
    int len = find_cycle(s->count, adj, cycle);

    /* Döngüdeki herkes yeterince uzun süredir bekliyor mu? Kilit el
     * değiştirirken oluşan anlık kenarlar yanlış alarm üretmesin. */
    int confirmed = (len > 0);
    for (int k = 0; k < len && confirmed; k++)
        if (wait_duration(s, cycle[k]) < CONFIRM_MS)
            confirmed = 0;

    if (!confirmed) {
        /* Daha önce raporlanan kilitlenme artık yoksa çözüldüğünü bildir */
        if (last_cycle_key[0] != '\0') {
            log_event("DLK", "Kilitlenme cozuldu (dongu artik yok)");
            last_cycle_key[0] = '\0';
        }
        return;
    }

    /* Anahtar = döngüdeki thread'ler + bekleme başlangıçları.
     * Aynı kilitlenme sonraki kontrollerde tekrar sayılmaz; thread'ler
     * geri çekilip yeniden kilitlenirse başlangıç zamanları değişir ve
     * yeni bir kilitlenme olarak sayılır. */
    char key[KEY_LEN] = "";
    char path[KEY_LEN] = "";
    size_t kp = 0, pp = 0;
    for (int k = 0; k < len; k++) {
        const ThreadEntry *t = &s->threads[cycle[k]];
        kp += (size_t)snprintf(key + kp, sizeof(key) - kp, "%s@%.1f|",
                               t->id, t->wait_start_ms);
        pp += (size_t)snprintf(path + pp, sizeof(path) - pp, "%s -> ", t->id);
        if (kp >= sizeof(key) || pp >= sizeof(path))
            break;
    }
    if (pp < sizeof(path))
        snprintf(path + pp, sizeof(path) - pp, "%s", s->threads[cycle[0]].id);

    if (strcmp(key, last_cycle_key) == 0)
        return;                             /* Zaten raporlandı */

    snprintf(last_cycle_key, sizeof(last_cycle_key), "%s", key);
    int total = __atomic_add_fetch(&deadlock_count, 1, __ATOMIC_SEQ_CST);

    log_event("DLK", "KILITLENME TESPIT EDILDI: %s (toplam %d)", path, total);

    /* Grafın kenarlarını tek tek açıkla */
    for (int k = 0; k < len; k++) {
        const ThreadEntry *t    = &s->threads[cycle[k]];
        const ThreadEntry *next = &s->threads[cycle[(k + 1) % len]];
        log_event("DLK", "  %s, %c kaynagini %.0f ms'dir bekliyor; %c'nin sahibi %s",
                  t->id, resource_name(t->waiting_for), wait_duration(s, cycle[k]),
                  resource_name(t->waiting_for), next->id);
    }

    /* Kurtarma: beklemeye en son başlayan thread kurban seçilir. En az süredir
     * bekleyen o olduğu için geri çekilmesi en az kayıplı olandır. */
    int victim = cycle[0];
    for (int k = 1; k < len; k++)
        if (s->threads[cycle[k]].wait_start_ms > s->threads[victim].wait_start_ms)
            victim = cycle[k];

    char held[DL_RESOURCE_COUNT * 2 + 1] = "";
    size_t hp = 0;
    for (int r = 0; r < DL_RESOURCE_COUNT; r++)
        if (s->threads[victim].holds[r] && hp + 1 < sizeof(held))
            held[hp++] = resource_name(r);
    held[hp] = '\0';

    request_abort(victim);
    __atomic_add_fetch(&victim_count, 1, __ATOMIC_SEQ_CST);
    log_event("DLK", "KURTARMA: kurban %s secildi, elindeki kilidi (%s) birakmasi istendi",
              s->threads[victim].id, hp > 0 ? held : "-");
}

/* (2) Bloke thread: BLOCKED_LIMIT_MS'den uzun bekleyenleri her bekleme için bir kez raporla */
static void check_blocked_threads(const Snapshot *s)
{
    for (int i = 0; i < s->count; i++) {
        const ThreadEntry *t = &s->threads[i];
        if (t->waiting_for == DL_NONE)
            continue;

        double d = wait_duration(s, i);
        if (d < BLOCKED_LIMIT_MS || last_blocked_start[i] == t->wait_start_ms)
            continue;

        last_blocked_start[i] = t->wait_start_ms;   /* Bu bekleme raporlandı */
        __atomic_add_fetch(&blocked_count, 1, __ATOMIC_SEQ_CST);

        int owner = s->owner[t->waiting_for];
        if (owner != DL_NONE && owner != i)
            log_event("DLK", "BLOKE THREAD: %s, %c kaynagini %.0f ms'dir bekliyor (kilit sahibi %s)",
                      t->id, resource_name(t->waiting_for), d, s->threads[owner].id);
        else
            log_event("DLK", "BLOKE THREAD: %s, %c tamponunu %.0f ms'dir bekliyor (tampon dolu/bos)",
                      t->id, resource_name(t->waiting_for), d);
    }
}

/* (3) Kaynak çekişmesi: bir kaynağı bekleyen thread sayısı eşiği aşınca raporla */
static void check_contention(const Snapshot *s)
{
    for (int r = 0; r < DL_RESOURCE_COUNT; r++) {
        int  waiters = 0;
        char names[KEY_LEN] = "";
        size_t np = 0;

        /* Bu kaynağı bekleyenleri say ve isimlerini topla */
        for (int i = 0; i < s->count; i++) {
            if (s->threads[i].waiting_for != r)
                continue;
            waiters++;
            if (np < sizeof(names))
                np += (size_t)snprintf(names + np, sizeof(names) - np, " %s",
                                       s->threads[i].id);
        }

        if (waiters >= CONTENTION_LIMIT && !contention_active[r]) {
            contention_active[r] = 1;
            __atomic_add_fetch(&contention_count, 1, __ATOMIC_SEQ_CST);
            int owner = s->owner[r];
            log_event("DLK", "KAYNAK CEKISMESI: %c -> sahibi %s, bekleyen %d thread:%s",
                      resource_name(r),
                      owner != DL_NONE ? s->threads[owner].id : "yok",
                      waiters, names);
        } else if (waiters < CONTENTION_LIMIT && contention_active[r]) {
            contention_active[r] = 0;
            log_event("DLK", "%c kaynagindaki cekisme azaldi (bekleyen %d)",
                      resource_name(r), waiters);
        }
    }
}

/* (4) Sistem ilerlemiyor: kayıtlı tüm thread'ler STALL_LIMIT_MS'den uzun süredir bekliyor */
static void check_stall(const Snapshot *s)
{
    int all_waiting = (s->count >= 2);
    for (int i = 0; i < s->count && all_waiting; i++)
        if (wait_duration(s, i) < STALL_LIMIT_MS)
            all_waiting = 0;

    if (all_waiting && !stall_active) {
        stall_active = 1;
        int total = __atomic_add_fetch(&stall_count, 1, __ATOMIC_SEQ_CST);
        log_event("DLK", "SISTEM ILERLEMIYOR: %d thread'in hepsi en az %d ms'dir bekliyor "
                         "-> olasi kilitlenme (dongusel bagimlilik, toplam %d)",
                  s->count, STALL_LIMIT_MS, total);
        for (int i = 0; i < s->count; i++)
            log_event("DLK", "  %s -> %c bekliyor (%.0f ms)", s->threads[i].id,
                      resource_name(s->threads[i].waiting_for), wait_duration(s, i));
    } else if (!all_waiting && stall_active) {
        stall_active = 0;
        log_event("DLK", "Sistem yeniden ilerliyor");
    }
}

/* İzleyici thread'inin ana döngüsü */
static void *monitor_main(void *arg)
{
    (void)arg;
    Snapshot snap;   /* Statik değil: yalnızca bu thread kullanır */

    while (__atomic_load_n(&monitor_running, __ATOMIC_SEQ_CST)) {
        /* Durdurma isteğini geciktirmemek için kısa dilimlerle uyu */
        for (int slept = 0; slept < MONITOR_PERIOD_MS &&
             __atomic_load_n(&monitor_running, __ATOMIC_SEQ_CST); slept += MONITOR_SLICE_MS)
            utils_sleep_ms(MONITOR_SLICE_MS);

        if (!__atomic_load_n(&monitor_running, __ATOMIC_SEQ_CST))
            break;

        take_snapshot(&snap);
        check_circular_wait(&snap);
        check_blocked_threads(&snap);
        check_contention(&snap);
        check_stall(&snap);
    }
    return NULL;
}

/* ---------------- Dışarıya açık fonksiyonlar ---------------- */

void deadlock_monitor_start(void)
{
    if (monitor_started)
        return;                             /* İki kez başlatılmasın */

    /* İzleyicinin kendi durumunu sıfırla */
    last_cycle_key[0] = '\0';
    stall_active = 0;
    for (int i = 0; i < DL_MAX_THREADS; i++)
        last_blocked_start[i] = -1.0;
    for (int r = 0; r < DL_RESOURCE_COUNT; r++)
        contention_active[r] = 0;

    __atomic_store_n(&monitor_running, 1, __ATOMIC_SEQ_CST);
    if (pthread_create(&monitor_tid, NULL, monitor_main, NULL) != 0) {
        __atomic_store_n(&monitor_running, 0, __ATOMIC_SEQ_CST);
        log_event("DLK", "HATA: kilitlenme izleyicisi baslatilamadi");
        return;
    }
    monitor_started = 1;
    log_event("DLK", "Kilitlenme izleyicisi basladi (kontrol araligi %d ms)",
              MONITOR_PERIOD_MS);
}

void deadlock_monitor_stop(void)
{
    if (!monitor_started)
        return;

    __atomic_store_n(&monitor_running, 0, __ATOMIC_SEQ_CST);
    pthread_join(monitor_tid, NULL);       /* İzleyicinin bitmesini bekle */
    monitor_started = 0;

    log_event("DLK", "Kilitlenme izleyicisi durdu (kilitlenme: %d, kurban: %d, ilerlememe: %d, "
                     "bloke raporu: %d, cekisme raporu: %d)",
              deadlock_get_count(), __atomic_load_n(&victim_count, __ATOMIC_SEQ_CST),
              deadlock_get_stall_count(), deadlock_get_blocked_count(),
              deadlock_get_contention_count());
}

int deadlock_get_count(void)
{
    return __atomic_load_n(&deadlock_count, __ATOMIC_SEQ_CST);
}

int deadlock_get_stall_count(void)
{
    return __atomic_load_n(&stall_count, __ATOMIC_SEQ_CST);
}

int deadlock_get_blocked_count(void)
{
    return __atomic_load_n(&blocked_count, __ATOMIC_SEQ_CST);
}

int deadlock_get_contention_count(void)
{
    return __atomic_load_n(&contention_count, __ATOMIC_SEQ_CST);
}
