/*
 * logger.h
 * Thread-safe (iş parçacığı güvenli) loglama arayüzü.
 * Her satır zaman damgası ve thread kimliği ile yazılır.
 * Sorumlu: Üye 1 (Rüveyda)
 */

#ifndef LOGGER_H
#define LOGGER_H

/* Logger'ı başlatır. log_file NULL ise sadece ekrana yazar. */
void logger_init(const char *log_file);

/* Bir olay loglar. Kullanımı printf gibidir:
 * log_event("P1", "A'ya %d üretti", deger); */
void log_event(const char *thread_id, const char *format, ...);

/* Log dosyasını kapatır. */
void logger_close(void);

#endif