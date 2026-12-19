/*
 * deadlock.h
 * Kilitlenme (deadlock) tespit modülü arayüzü.
 *
 * buffer.c, thread'ler kilit beklerken / alırken / bırakırken aşağıdaki
 * kanca (hook) fonksiyonlarını çağırır. Modül bu bilgilerle bir kaynak
 * tablosu tutar; ayrı bir izleyici (monitor) thread'i bu tablodan bekleme
 * grafiği (wait-for graph) kurup döngüsel beklemeyi, bloke thread'leri ve
 * kaynak çekişmesini tespit eder.
 *
 * Sorumlu: Üye 3 (Rümeysa)
 */
#ifndef DEADLOCK_H
#define DEADLOCK_H

/* ---------------- buffer.c'nin çağırdığı kancalar ---------------- */

/* Thread bir kaynağı (tampon 'A' veya 'B') beklemeye başladığında çağrılır */
void deadlock_on_wait(const char *thread_id, char resource);

/* Thread kaynağı (kilidi) aldığında çağrılır */
void deadlock_on_acquire(const char *thread_id, char resource);

/* Thread kaynağı bıraktığında çağrılır */
void deadlock_on_release(const char *thread_id, char resource);

/* Thread bir kaynağı beklemekten vazgeçtiğinde (zaman aşımı) çağrılır.
 * Deney 3'teki zaman aşımlı kilit alma (deadlock_scenario.c) bunu kullanır. */
void deadlock_on_timeout(const char *thread_id, char resource);

/* İzleyici bu thread'i kilitlenmeyi çözmek için "kurban" seçtiyse 1 döner
 * (ve isteği temizler). Kurban, elindeki kilidi bırakıp geri çekilmelidir.
 * Deney 3'teki kilit bekleme döngüsü (deadlock_scenario.c) bunu kullanır. */
int deadlock_should_abort(const char *thread_id);

/* ---------------- main.c'nin çağıracağı fonksiyonlar ---------------- */

/* İzleyici thread'ini başlatır. main.c, thread'ler oluşturulmadan önce çağırır. */
void deadlock_monitor_start(void);

/* İzleyici thread'ini durdurur ve bitmesini bekler.
 * main.c, tüm thread'ler join edildikten sonra çağırır. */
void deadlock_monitor_stop(void);

/* ---------------- Sonuç sorgulama (metrics.c kullanır) ---------------- */

/* Tespit edilen döngüsel bekleme (kilitlenme) sayısı */
int deadlock_get_count(void);

/* "Sistem ilerlemiyor" (tüm thread'ler uzun süredir bekliyor) durumu sayısı.
 * Deney 5'teki semafor kaynaklı döngüsel bağımlılık bu şekilde yakalanır. */
int deadlock_get_stall_count(void);

/* Raporlanan bloke thread olayı sayısı */
int deadlock_get_blocked_count(void);

/* Raporlanan kaynak çekişmesi olayı sayısı */
int deadlock_get_contention_count(void);

#endif
