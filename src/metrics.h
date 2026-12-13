/*
 * metrics.h
 * Performans ölçüm modülü arayüzü.
 * Sorumlu: Kişi 3
 */

#ifndef METRICS_H
#define METRICS_H

/* Bir eleman üretildiğinde / tüketildiğinde çağrılır */
void metrics_record_produce(const char *thread_id);
void metrics_record_consume(const char *thread_id);

/* Thread'in bloke kaldığı süreyi (ms) kaydeder */
void metrics_record_block(const char *thread_id, double block_ms);

#endif