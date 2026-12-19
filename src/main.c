/*
 * main.c
 * Thread Pool ana programı.
 * Yapılandırmayı yükler, tamponları, metrik ve deadlock izleyici modüllerini
 * başlatır; üretici/tüketici iş parçacıklarını yönetir ve temiz kapanış yapar.
 * Sorumlu: Üye 2 (Elif)
 */

#include "buffer.h"
#include "config.h"
#include "consumer.h"
#include "deadlock.h"
#include "logger.h"
#include "metrics.h"
#include "producer.h"
#include "utils.h"

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#define DEFAULT_CONFIG_PATH "configs/ornek.txt"
#define DEFAULT_LOG_PATH    "outputs/son_calisma_log.txt"
#define WAIT_SLICE_MS       50

/* Ctrl+C / SIGTERM sinyali geldiğinde güvenli kapanış için bayrak */
static volatile sig_atomic_t g_signal_stop = 0;

/* Kapatma sinyali yakalayıcısı (yalnızca sig_atomic_t yazar) */
static void handle_stop_signal(int sig) {
    (void)sig;
    g_signal_stop = 1;
}

/* outputs/ klasörü yoksa oluşturur; zaten varsa sessizce devam eder */
static void ensure_outputs_dir(void) {
    if (mkdir("outputs", 0755) != 0 && errno != EEXIST) {
        fprintf(stderr, "Uyari: 'outputs' klasoru olusturulamadi (%s).\n",
                strerror(errno));
    }
}

/* Tampon adına göre ('A' veya 'B') başlatılmış BoundedBuffer işaretçisini döner */
static BoundedBuffer *resolve_buffer(char name,
                                     int has_A, BoundedBuffer *buf_A,
                                     int has_B, BoundedBuffer *buf_B) {
    if (name == 'A' && has_A) {
        return buf_A;
    }
    if (name == 'B' && has_B) {
        return buf_B;
    }
    return NULL;
}

/* Çalışma süresi dolana veya durdurma sinyali gelene kadar parçalı bekler */
static void wait_for_duration(int duration_sec) {
    double start_ms = utils_now_ms();
    double target_ms = (double)duration_sec * 1000.0;

    while (!g_signal_stop) {
        double elapsed_ms = utils_now_ms() - start_ms;
        double remaining_ms = target_ms - elapsed_ms;
        if (remaining_ms <= 0.0) {
            break;
        }
        int slice_ms = (remaining_ms > (double)WAIT_SLICE_MS)
                           ? WAIT_SLICE_MS
                           : (int)remaining_ms;
        if (slice_ms < 1) {
            slice_ms = 1;
        }
        utils_sleep_ms(slice_ms);
    }
}

/* Her thread'in ProducerArgs / ConsumerArgs telemetri özetini yazdırır */
static void print_thread_telemetry(const Config *cfg,
                                   const ProducerArgs *prod_args,
                                   const ConsumerArgs *cons_args,
                                   const int *thread_started) {
    int total_produced = 0;
    int total_consumed = 0;
    int total_forwarded = 0;
    int total_timeouts = 0;

    printf("\n=== Thread Telemetri Ozeti ===\n");
    for (int i = 0; i < cfg->thread_count; i++) {
        if (!thread_started[i]) {
            continue;
        }
        const ThreadConfig *tc = &cfg->threads[i];
        if (tc->type == THREAD_PRODUCER) {
            printf("  %-4s [Uretici ] uretilen: %6d | sure: %8.1f ms\n",
                   tc->id, prod_args[i].produced_count, prod_args[i].elapsed_ms);
            total_produced += prod_args[i].produced_count;
        } else {
            printf("  %-4s [Tuketici] tuketilen: %5d | aktarilan: %5d | zaman_asimi: %3d | sure: %8.1f ms\n",
                   tc->id,
                   cons_args[i].consumed_count,
                   cons_args[i].forwarded_count,
                   cons_args[i].timeout_count,
                   cons_args[i].elapsed_ms);
            total_consumed += cons_args[i].consumed_count;
            total_forwarded += cons_args[i].forwarded_count;
            total_timeouts += cons_args[i].timeout_count;
        }
    }

    printf("------------------------------\n");
    printf("Toplam -> uretilen: %d | tuketilen: %d | aktarilan: %d | zaman_asimi: %d\n",
           total_produced, total_consumed, total_forwarded, total_timeouts);
    printf("==============================\n");
}

int main(int argc, char *argv[]) {
    const char *config_path = (argc > 1) ? argv[1] : DEFAULT_CONFIG_PATH;
    if (argc > 2) {
        fprintf(stderr, "Uyari: Fazladan argumanlar yok sayiliyor. Kullanim: %s [config_dosyasi]\n",
                argv[0]);
    }

    /* Kapatma sinyallerini (Ctrl+C, SIGTERM) güvenli kapanışa yönlendir */
    signal(SIGINT, handle_stop_signal);
    signal(SIGTERM, handle_stop_signal);

    /* 1) Log dosyasının yazılacağı klasörü hazırla ve logger'ı başlat */
    ensure_outputs_dir();
    logger_init(DEFAULT_LOG_PATH);
    log_event("MAIN", "Program baslatiliyor (config: %s)", config_path);

    /* 2) Yapılandırma dosyasını yükle ve doğrula */
    Config cfg;
    memset(&cfg, 0, sizeof(cfg));
    if (config_load(config_path, &cfg) != 0) {
        fprintf(stderr, "Hata: Yapilandirma dosyasi yuklenemedi: %s\n", config_path);
        log_event("MAIN", "HATA: Yapilandirma dosyasi yuklenemedi (%s)", config_path);
        logger_close();
        return 1;
    }
    if (cfg.duration_sec <= 0) {
        fprintf(stderr, "Hata: Calisma suresi (t) pozitif olmali (bulunan: %d).\n",
                cfg.duration_sec);
        log_event("MAIN", "HATA: Gecersiz calisma suresi (%d)", cfg.duration_sec);
        logger_close();
        return 1;
    }
    config_print(&cfg);

    /* 3) Tanımlı tamponları (A ve/veya B) başlat */
    BoundedBuffer buf_A;
    BoundedBuffer buf_B;
    int has_A = 0;
    int has_B = 0;
    int exit_code = 0;

    if (cfg.size_A > 0) {
        if (buffer_init(&buf_A, 'A', cfg.size_A) != 0) {
            fprintf(stderr, "Hata: A tamponu baslatilamadi (boyut: %d).\n", cfg.size_A);
            log_event("MAIN", "HATA: A tamponu baslatilamadi");
            logger_close();
            return 1;
        }
        has_A = 1;
    }

    if (cfg.size_B > 0) {
        if (buffer_init(&buf_B, 'B', cfg.size_B) != 0) {
            fprintf(stderr, "Hata: B tamponu baslatilamadi (boyut: %d).\n", cfg.size_B);
            log_event("MAIN", "HATA: B tamponu baslatilamadi");
            if (has_A) {
                buffer_destroy(&buf_A);
            }
            logger_close();
            return 1;
        }
        has_B = 1;
    }

    /* 4) Metrik ve kilitlenme (deadlock) izleyici modüllerini başlat */
    metrics_init();
    deadlock_monitor_start();

    /* 5) Tüm üretici ve tüketici thread'leri oluştur */
    pthread_t threads[MAX_THREADS];
    ProducerArgs prod_args[MAX_THREADS];
    ConsumerArgs cons_args[MAX_THREADS];
    int thread_started[MAX_THREADS];
    volatile int running = 1;

    memset(threads, 0, sizeof(threads));
    memset(prod_args, 0, sizeof(prod_args));
    memset(cons_args, 0, sizeof(cons_args));
    memset(thread_started, 0, sizeof(thread_started));

    for (int i = 0; i < cfg.thread_count; i++) {
        const ThreadConfig *tc = &cfg.threads[i];
        int rc = 0;

        if (tc->type == THREAD_PRODUCER) {
            BoundedBuffer *out_buf = resolve_buffer(tc->output, has_A, &buf_A, has_B, &buf_B);
            if (out_buf == NULL) {
                fprintf(stderr, "Hata: %s icin hedef tampon (%c) bulunamadi.\n",
                        tc->id, tc->output);
                log_event("MAIN", "HATA: %s hedef tampon (%c) eksik", tc->id, tc->output);
                exit_code = 1;
                break;
            }
            prod_args[i].cfg = tc;
            prod_args[i].target_buffer = out_buf;
            prod_args[i].running = &running;

            rc = pthread_create(&threads[i], NULL, producer_thread, &prod_args[i]);
        } else {
            BoundedBuffer *in_buf = resolve_buffer(tc->input, has_A, &buf_A, has_B, &buf_B);
            BoundedBuffer *out_buf = (tc->output != 0)
                                         ? resolve_buffer(tc->output, has_A, &buf_A, has_B, &buf_B)
                                         : NULL;
            if (in_buf == NULL) {
                fprintf(stderr, "Hata: %s icin giris tamponu (%c) bulunamadi.\n",
                        tc->id, tc->input);
                log_event("MAIN", "HATA: %s giris tamponu (%c) eksik", tc->id, tc->input);
                exit_code = 1;
                break;
            }
            if (tc->output != 0 && out_buf == NULL) {
                fprintf(stderr, "Hata: %s icin cikis tamponu (%c) bulunamadi.\n",
                        tc->id, tc->output);
                log_event("MAIN", "HATA: %s cikis tamponu (%c) eksik", tc->id, tc->output);
                exit_code = 1;
                break;
            }
            cons_args[i].cfg = tc;
            cons_args[i].input_buffer = in_buf;
            cons_args[i].output_buffer = out_buf;
            cons_args[i].running = &running;
            cons_args[i].deadlock_mode = cfg.deadlock_mode;

            rc = pthread_create(&threads[i], NULL, consumer_thread, &cons_args[i]);
        }

        if (rc != 0) {
            fprintf(stderr, "Hata: %s thread'i olusturulamadi (hata kodu: %d).\n",
                    tc->id, rc);
            log_event("MAIN", "HATA: %s thread'i olusturulamadi (rc=%d)", tc->id, rc);
            exit_code = 1;
            break;
        }
        thread_started[i] = 1;
    }

    /* 6) Tüm thread'ler başladıysa yapılandırmadaki süre boyunca çalıştır */
    if (exit_code == 0) {
        log_event("MAIN", "Sistem %d saniye calisacak (deadlock_mode: %d)",
                  cfg.duration_sec, cfg.deadlock_mode);
        wait_for_duration(cfg.duration_sec);
        if (g_signal_stop) {
            log_event("MAIN", "Durdurma sinyali alindi, erken kapanis baslatiliyor");
        } else {
            log_event("MAIN", "Calisma suresi doldu, kapanis baslatiliyor");
        }
    }

    /* 7) Çalışma bayrağını indir ve tamponlarda bekleyen thread'leri uyandır */
    __atomic_store_n(&running, 0, __ATOMIC_SEQ_CST);
    if (has_A) {
        buffer_stop(&buf_A);
    }
    if (has_B) {
        buffer_stop(&buf_B);
    }

    /* 8) Başlatılmış tüm thread'lerin sonlanmasını bekle */
    for (int i = 0; i < cfg.thread_count; i++) {
        if (thread_started[i]) {
            pthread_join(threads[i], NULL);
        }
    }

    /* 9) Önce kilitlenme izleyicisini durdur, ardından metrik özetini yazdır */
    deadlock_monitor_stop();
    metrics_print_summary();
    print_thread_telemetry(&cfg, prod_args, cons_args, thread_started);

    /* 10) Bellek ve senkronizasyon kaynaklarını temizle */
    if (has_A) {
        buffer_destroy(&buf_A);
    }
    if (has_B) {
        buffer_destroy(&buf_B);
    }
    log_event("MAIN", "Program temiz sekilde sonlandi (cikis kodu: %d)", exit_code);
    logger_close();

    return exit_code;
}