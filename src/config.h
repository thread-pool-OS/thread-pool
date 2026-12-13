/*
 * config.h
 * Yapılandırma (config) dosyası veri yapıları ve ayrıştırıcı fonksiyon bildirimi.
 * Tampon boyutları, çalışma süresi ve thread tanımlarını tutar.
 * Sorumlu: Üye 2 (Elif)
 */

#ifndef CONFIG_H
#define CONFIG_H

/* Sistemde tanımlanabilecek en fazla (thread) sayısı */
#define MAX_THREADS 64

/* İş parçacığının rolünü belirleyen tür tanımı */
typedef enum {
    THREAD_PRODUCER, /* Sadece veri üreten thread*/
    THREAD_CONSUMER  /* Veri tüketen veya aktaran thread*/
} ThreadType;

/* Tek bir üretici veya tüketici thread'in yapılandırma bilgileri */
typedef struct {
    char id[8];          /* Thread kimliği: "P1", "C3" gibi */
    ThreadType type;     /* Üretici mi tüketici mi */
    char input;          /* Okuma yaptığı tampon: 'A', 'B' ya da 0 (yok) */
    char output;         /* Yazma yaptığı tampon: 'A', 'B' ya da 0 (yok) */
    int  interval_ms;    /* Çalışma periyodu (milisaniye) */
    int  has_route;      /* Yönlendirme satırının (P1>A gibi) okunup okunmadığı */
    int  has_interval;   /* Süre satırının (P1:2 gibi) okunup okunmadığı */
} ThreadConfig;

/* Tüm sistemin yapılandırma ayarlarını tutan ana yapı */
typedef struct {
    int size_A;                        /* A tamponu kapasitesi (0 ise A tamponu yok) */
    int size_B;                        /* B tamponu kapasitesi (0 ise B tamponu yok) */
    int duration_sec;                  /* Toplam çalışma süresi (saniye) */
    int deadlock_mode;                 /* Deney 3 kilitlenme modu (1: açık, 0: kapalı) */
    int thread_count;                  /* Tanımlanan toplam thread sayısı */
    ThreadConfig threads[MAX_THREADS]; /* Thread yapılandırma dizisi */
} Config;

/*
 * Verilen dosya yolundaki yapılandırma dosyasını okur ve cfg yapısını doldurur.
 * Başarılı olursa 0, dosya veya biçim hatası varsa -1 döner.
 */
int config_load(const char *path, Config *cfg);

/*
 * Yüklenen yapılandırma ayarlarını kontrol amaçlı standart çıktıya yazdırır.
 */
void config_print(const Config *cfg);

#endif /* CONFIG_H */