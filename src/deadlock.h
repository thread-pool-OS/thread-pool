/*
 * deadlock.h
 * Kilitlenme tespit modülü arayüzü.
 * buffer.c bu kanca fonksiyonlarını çağırır; içlerini Kişi 3 yazar.
 * Sorumlu: Kişi 3
 */
#ifndef DEADLOCK_H
#define DEADLOCK_H

/* Thread bir kaynağı (tampon 'A' veya 'B') beklemeye başladığında çağrılır */
void deadlock_on_wait(const char *thread_id, char resource);

/* Thread kaynağı (kilidi) aldığında çağrılır */
void deadlock_on_acquire(const char *thread_id, char resource);

/* Thread kaynağı bıraktığında çağrılır */
void deadlock_on_release(const char *thread_id, char resource);

#endif