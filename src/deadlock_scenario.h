/*
 * deadlock_scenario.h
 * Deney 3 kilitlenme senaryosu arayüzü.
 *
 * Deney 3'te (config'te "deadlock:1") aktarıcı tüketiciler iki tamponun
 * kilidini birlikte alır:
 *     A>C1>B tipi:  ÖNCE A kilidi, SONRA B kilidi
 *     B>C3>A tipi:  ÖNCE B kilidi, SONRA A kilidi
 * Her iki tipte de "önce okunan (giriş) tampon, sonra yazılan (çıkış) tampon"
 * kilitlendiği için kilitler zıt sırada alınmış olur ve döngüsel bekleme
 * (kilitlenme) oluşabilir.
 *
 * Sorumlu: Üye 3 (Rümeysa)
 */
#ifndef DEADLOCK_SCENARIO_H
#define DEADLOCK_SCENARIO_H

#include "buffer.h"

/* deadlock_scenario_step dönüş değerleri */
#define SCENARIO_STOPPED    (-1)  /* Program kapanıyor: thread döngüden çıkmalı */
#define SCENARIO_IDLE         0   /* İki kilit alındı ama aktarılacak eleman / boş yer yoktu */
#define SCENARIO_MOVED        1   /* Bir eleman girişten çıkışa aktarıldı */
#define SCENARIO_TIMEOUT      2   /* Kilitlenme yaşandı ve thread geri çekildi
                                     (kilidini bıraktı): izleyici onu kurban seçti
                                     ya da ikinci kilit zaman aşımına uğradı */

/* İkinci kilit için beklenecek en uzun süre (ms). Normalde izleyici kilitlenmeyi
 * bu süreden çok önce görüp bir kurban seçer; bu süre yalnızca güvenlik ağıdır. */
#define SCENARIO_LOCK_TIMEOUT_MS  2000

/*
 * Bir aktarım adımı yapar:
 *   1) ilk (giriş) tamponun kilidini beklemeden almayı dener (doluysa adım boş geçer),
 *   2) kilitlenme ihtimalini artırmak için kısa süre bekler,
 *   3) ikinci (çıkış) tamponun kilidini zaman aşımlı ister,
 *   4) ikisi de alınırsa girişten bir elemanı çıkışa aktarır,
 *   5) izleyici kurban seçerse ya da süre dolarsa elindeki kilidi bırakıp
 *      rastgele kısa süre bekler (geri çekilme).
 *
 * ilk     : elemanın okunacağı tampon (A>C1>B için A, B>C3>A için B)
 * ikinci  : elemanın yazılacağı tampon (A>C1>B için B, B>C3>A için A)
 * Dönüş   : SCENARIO_* değerlerinden biri.
 *
 * Kullanım (consumer içinde, deadlock_mode açıkken):
 *     while (deadlock_scenario_step(giris, cikis, id) != SCENARIO_STOPPED)
 *         periyot kadar bekle;
 */
int deadlock_scenario_step(BoundedBuffer *ilk, BoundedBuffer *ikinci, const char *thread_id);

#endif
