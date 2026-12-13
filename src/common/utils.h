/*
 * utils.h
 * Zaman ölçümü, milisaniye hassasiyetinde uyku ve thread-safe rastgele sayı yardımcıları.
 * Sorumlu: Üye 2 (Elif)
 */

#ifndef UTILS_H
#define UTILS_H

/* Monotonik saati kullanarak anlık zamanı milisaniye (ms) cinsinden döndürür. */
double utils_now_ms(void);

/* Bulunulan thread'i belirtilen milisaniye (ms) kadar uyutur. */
void utils_sleep_ms(int ms);

/* Her thread'in kendi seed değişkeni ile [min, max] aralığında rastgele tam sayı üretir. */
int utils_rand_int(unsigned int *seed, int min, int max);

#endif /* UTILS_H */