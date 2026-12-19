/*
 * metrics.h
 * Performans ölçüm modülü arayüzü.
 *
 * Ölçülenler:
 *   - Verim (throughput)        : saniyede tüketilen eleman sayısı
 *   - Ortalama bekleme süresi   : metrics_record_block ile gelen sürelerin ortalaması
 *   - Thread bloke olma süreleri: her thread'in toplam / en uzun bloke süresi
 *   - Kilitlenme sıklığı        : deadlock modülünün saydığı kilitlenme / süre
 *   - CPU kullanımı             : (kullanıcı + sistem CPU süresi) / gerçek süre
 *
 * Sorumlu: Üye 3 (Rümeysa)
 */

#ifndef METRICS_H
#define METRICS_H

/* Sayaçları sıfırlar ve ölçüm süresini başlatır. main.c en başta çağırır.
 * Çağrılmazsa ilk kayıt anında kendiliğinden başlatılır. */
void metrics_init(void);

/* Bir eleman üretildiğinde / tüketildiğinde çağrılır */
void metrics_record_produce(const char *thread_id);
void metrics_record_consume(const char *thread_id);

/* Thread'in bloke kaldığı süreyi (ms) kaydeder (0 olabilir) */
void metrics_record_block(const char *thread_id, double block_ms);

/* Performans özetini tablo olarak hem ekrana hem log dosyasına yazar.
 * main.c, tüm thread'ler bittikten sonra en sonda çağırır. */
void metrics_print_summary(void);

#endif
