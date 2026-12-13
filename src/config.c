/*
 * config.c
 * Yapılandırma dosyası ayrıştırıcısı ve doğrulama kontrolleri.
 * Yorum satırlarını temizler, satır kalıplarını çözümler ve tutarlılık denetimi yapar.
 * Sorumlu: Üye 2 (Elif)
 */

#include "config.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Satır içindeki "//" yorum kısmını keser ve baştaki/sondaki boşlukları temizler.
 */
static void trim_and_strip_comment(char *line) {
    char *comment = strstr(line, "//");
    if (comment != NULL) {
        *comment = '\0';
    }

    size_t len = strlen(line);
    while (len > 0 && isspace((unsigned char)line[len - 1])) {
        line[--len] = '\0';
    }

    char *start = line;
    while (*start != '\0' && isspace((unsigned char)*start)) {
        start++;
    }
    if (start != line) {
        memmove(line, start, strlen(start) + 1);
    }
}

/*
 * Verilen kimliğe (id) sahip thread'i dizide arar; yoksa yeni kayıt oluşturur.
 * Kapasite doluysa -1 döner.
 */
static int find_or_create_thread(Config *cfg, const char *id) {
    for (int i = 0; i < cfg->thread_count; i++) {
        if (strcmp(cfg->threads[i].id, id) == 0) {
            return i;
        }
    }

    if (cfg->thread_count >= MAX_THREADS) {
        return -1;
    }

    int idx = cfg->thread_count++;
    memset(&cfg->threads[idx], 0, sizeof(ThreadConfig));
    strncpy(cfg->threads[idx].id, id, sizeof(cfg->threads[idx].id) - 1);
    cfg->threads[idx].interval_ms = -1;
    return idx;
}

/*
 * Yapılandırma dosyasını okur, ayrıştırır ve zorunlu tutarlılık kontrollerini yapar.
 * Başarılı olursa 0, herhangi bir sözdizimi veya mantık hatasında -1 döner.
 */
int config_load(const char *path, Config *cfg) {
    if (path == NULL || cfg == NULL) {
        fprintf(stderr, "Hata: Geçersiz config dosya yolu veya yapısı.\n");
        return -1;
    }

    FILE *fp = fopen(path, "r");
    if (fp == NULL) {
        fprintf(stderr, "Hata: '%s' yapılandırma dosyası açılamadı.\n", path);
        return -1;
    }

    memset(cfg, 0, sizeof(Config));

    char line[256];
    int line_no = 0;

    while (fgets(line, sizeof(line), fp) != NULL) {
        line_no++;
        trim_and_strip_comment(line);

        if (line[0] == '\0') {
            continue;
        }

        char buf1 = 0, buf2 = 0, extra = 0;
        char id[8] = {0};
        int val = 0;

        /* 1. Tampon boyutu tanımı: A[22] veya B[12] */
        if (sscanf(line, "%c[%d]%c", &buf1, &val, &extra) == 2) {
            if ((buf1 != 'A' && buf1 != 'B') || val <= 0) {
                fprintf(stderr, "Hata (Satır %d): Geçersiz tampon tanımı -> '%s'\n", line_no, line);
                fclose(fp);
                return -1;
            }
            if (buf1 == 'A') {
                if (cfg->size_A > 0) {
                    fprintf(stderr, "Hata (Satır %d): A tamponu birden fazla kez tanımlanmış.\n", line_no);
                    fclose(fp);
                    return -1;
                }
                cfg->size_A = val;
            } else {
                if (cfg->size_B > 0) {
                    fprintf(stderr, "Hata (Satır %d): B tamponu birden fazla kez tanımlanmış.\n", line_no);
                    fclose(fp);
                    return -1;
                }
                cfg->size_B = val;
            }
        }
        /* 2. Program çalışma süresi tanımı: t:20 */
        else if (sscanf(line, "t:%d%c", &val, &extra) == 1) {
            if (val <= 0) {
                fprintf(stderr, "Hata (Satır %d): Çalışma süresi pozitif olmalıdır -> '%s'\n", line_no, line);
                fclose(fp);
                return -1;
            }
            cfg->duration_sec = val;
        }
        /* 3. Deney 3 kilitlenme modu tanımı: deadlock:1 */
        else if (sscanf(line, "deadlock:%d%c", &val, &extra) == 1) {
            if (val != 0 && val != 1) {
                fprintf(stderr, "Hata (Satır %d): deadlock değeri 0 veya 1 olmalıdır -> '%s'\n", line_no, line);
                fclose(fp);
                return -1;
            }
            cfg->deadlock_mode = val;
        }
        /* 4. Ara aktarıcı tüketici yönlendirmesi: B>C3>A */
        else if (sscanf(line, "%c>%7[^>:]>%c%c", &buf1, id, &buf2, &extra) == 3) {
            if ((buf1 != 'A' && buf1 != 'B') || (buf2 != 'A' && buf2 != 'B') || id[0] != 'C') {
                fprintf(stderr, "Hata (Satır %d): Geçersiz aktarıcı tüketici tanımı -> '%s'\n", line_no, line);
                fclose(fp);
                return -1;
            }
            int idx = find_or_create_thread(cfg, id);
            if (idx < 0 || cfg->threads[idx].has_route) {
                fprintf(stderr, "Hata (Satır %d): '%s' thread'i birden fazla kez tanımlanmış veya sınır aşıldı.\n", line_no, id);
                fclose(fp);
                return -1;
            }
            cfg->threads[idx].type = THREAD_CONSUMER;
            cfg->threads[idx].input = buf1;
            cfg->threads[idx].output = buf2;
            cfg->threads[idx].has_route = 1;
        }
        /* 5. Üretici yönlendirmesi: P1>A */
        else if (sscanf(line, "%7[^>:]>%c%c", id, &buf2, &extra) == 2 && id[0] == 'P') {
            if (buf2 != 'A' && buf2 != 'B') {
                fprintf(stderr, "Hata (Satır %d): Geçersiz üretici tamponu -> '%s'\n", line_no, line);
                fclose(fp);
                return -1;
            }
            int idx = find_or_create_thread(cfg, id);
            if (idx < 0 || cfg->threads[idx].has_route) {
                fprintf(stderr, "Hata (Satır %d): '%s' üreticisi birden fazla kez tanımlanmış veya sınır aşıldı.\n", line_no, id);
                fclose(fp);
                return -1;
            }
            cfg->threads[idx].type = THREAD_PRODUCER;
            cfg->threads[idx].input = 0;
            cfg->threads[idx].output = buf2;
            cfg->threads[idx].has_route = 1;
        }
        /* 6. Tek yönlü tüketici yönlendirmesi: A>C1 */
        else if (sscanf(line, "%c>%7[^>:]%c", &buf1, id, &extra) == 2 && id[0] == 'C') {
            if (buf1 != 'A' && buf1 != 'B') {
                fprintf(stderr, "Hata (Satır %d): Geçersiz tüketici tamponu -> '%s'\n", line_no, line);
                fclose(fp);
                return -1;
            }
            int idx = find_or_create_thread(cfg, id);
            if (idx < 0 || cfg->threads[idx].has_route) {
                fprintf(stderr, "Hata (Satır %d): '%s' tüketicisi birden fazla kez tanımlanmış veya sınır aşıldı.\n", line_no, id);
                fclose(fp);
                return -1;
            }
            cfg->threads[idx].type = THREAD_CONSUMER;
            cfg->threads[idx].input = buf1;
            cfg->threads[idx].output = 0;
            cfg->threads[idx].has_route = 1;
        }
        /* 7. Thread çalışma periyodu tanımı: P1:2 veya C1:2 */
        else if (sscanf(line, "%7[^:>]:%d%c", id, &val, &extra) == 2) {
            if ((id[0] != 'P' && id[0] != 'C') || val <= 0) {
                fprintf(stderr, "Hata (Satır %d): Geçersiz thread periyodu -> '%s'\n", line_no, line);
                fclose(fp);
                return -1;
            }
            int idx = find_or_create_thread(cfg, id);
            if (idx < 0 || cfg->threads[idx].has_interval) {
                fprintf(stderr, "Hata (Satır %d): '%s' için süre birden fazla kez tanımlanmış veya sınır aşıldı.\n", line_no, id);
                fclose(fp);
                return -1;
            }
            cfg->threads[idx].interval_ms = val;
            cfg->threads[idx].has_interval = 1;
        }
        /* Tanınmayan satır biçimi */
        else {
            fprintf(stderr, "Hata (Satır %d): Satır anlaşılamadı -> '%s'\n", line_no, line);
            fclose(fp);
            return -1;
        }
    }

    fclose(fp);

    /* Dosya okuma sonrası bütünsel tutarlılık kontrolleri */
    if (cfg->duration_sec <= 0) {
        fprintf(stderr, "Hata: Çalışma süresi (t:...) tanımlanmamış.\n");
        return -1;
    }

    if (cfg->thread_count < 3) {
        fprintf(stderr, "Hata: En az 3 thread tanımlanmalıdır (mevcut: %d).\n", cfg->thread_count);
        return -1;
    }

    for (int i = 0; i < cfg->thread_count; i++) {
        ThreadConfig *t = &cfg->threads[i];

        if (!t->has_route) {
            fprintf(stderr, "Hata: '%s' thread'inin yönlendirmesi (örn. P1>A) tanımlanmamış.\n", t->id);
            return -1;
        }
        if (!t->has_interval || t->interval_ms <= 0) {
            fprintf(stderr, "Hata: '%s' thread'inin çalışma periyodu (örn. %s:10) tanımlanmamış.\n", t->id, t->id);
            return -1;
        }
        if ((t->input == 'A' || t->output == 'A') && cfg->size_A <= 0) {
            fprintf(stderr, "Hata: '%s' thread'i tanımlanmamış A tamponunu kullanıyor.\n", t->id);
            return -1;
        }
        if ((t->input == 'B' || t->output == 'B') && cfg->size_B <= 0) {
            fprintf(stderr, "Hata: '%s' thread'i tanımlanmamış B tamponunu kullanıyor.\n", t->id);
            return -1;
        }
    }

    return 0;
}

/*
 * Yüklenen yapılandırma bilgilerini özet halinde standart çıktıya yazdırır.
 */
void config_print(const Config *cfg) {
    if (cfg == NULL) {
        return;
    }

    printf("=== Yapılandırma Özeti ===\n");
    printf("Tampon A Boyutu : %d\n", cfg->size_A);
    printf("Tampon B Boyutu : %d\n", cfg->size_B);
    printf("Çalışma Süresi  : %d sn\n", cfg->duration_sec);
    printf("Deadlock Modu   : %s\n", cfg->deadlock_mode ? "AÇIK" : "KAPALI");
    printf("Toplam Thread   : %d\n", cfg->thread_count);

    for (int i = 0; i < cfg->thread_count; i++) {
        const ThreadConfig *t = &cfg->threads[i];
        printf("  - %-4s | Tip: %-8s | Giriş: %c | Çıkış: %c | Periyot: %d ms\n",
               t->id,
               t->type == THREAD_PRODUCER ? "Üretici" : "Tüketici",
               t->input ? t->input : '-',
               t->output ? t->output : '-',
               t->interval_ms);
    }
    printf("==========================\n");
}