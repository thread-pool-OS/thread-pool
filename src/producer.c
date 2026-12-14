/*
 * producer.c
 * Üretici (Producer) iş parçacığı gerçekleştirimi.
 * Xorshift32 tabanlı veri üretimi, kaynak etiketleme ve kesilebilir periyot beklemesi uygular.
 * Sorumlu: Üye 2 (Elif)
 */

#include "producer.h"
#include "logger.h"
#include "utils.h"

#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>

#define SLEEP_SLICE_MS 10

/* Sistem çalışma bayrağını atomik olarak okur */
static int is_pipeline_active(const volatile int *running) {
    if (running == NULL) {
        return 1;
    }
    return __atomic_load_n(running, __ATOMIC_SEQ_CST);
}

/* Thread kimliği, mikrosaniye zaman damgası ve thread adresinden 32-bit çekirdek türetir */
static uint32_t build_prng_seed(const char *thread_id) {
    uint64_t now_us = (uint64_t)(utils_now_ms() * 1000.0);
    uint32_t hash = 2166136261u;

    for (const char *p = thread_id; p != NULL && *p != '\0'; p++) {
        hash ^= (uint8_t)(*p);
        hash *= 16777619u;
    }

    uint32_t seed = hash ^ (uint32_t)(now_us & 0xFFFFFFFFu) ^ (uint32_t)(uintptr_t)pthread_self();
    return (seed != 0u) ? seed : 0x9E3779B9u;
}

/* Hızlı ve thread-safe 32-bit Xorshift rastgele sayı üreteci */
static uint32_t next_xorshift32(uint32_t *state) {
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

/* "P1", "P2" gibi kimliklerden kaynak numarasını (1..99) ayıklar */
static int parse_producer_tag(const char *id) {
    if (id == NULL || id[0] != 'P' || id[1] == '\0') {
        return 1;
    }
    int tag = atoi(id + 1);
    if (tag <= 0 || tag > 99) {
        return 1;
    }
    return tag;
}

/* Kaynak etiketi + 3 basamaklı rastgele yükten oluşan izlenebilir tamsayı üretir (örn. P2 -> 2418) */
static int synthesize_packet(int tag, uint32_t *rng_state) {
    int payload = 100 + (int)(next_xorshift32(rng_state) % 900u);
    return tag * 1000 + payload;
}

/* Uzun periyotlarda kapanma sinyalini geciktirmemek için parçalı uyku uygular */
static void wait_next_cycle(int interval_ms, const volatile int *running) {
    int remaining = interval_ms;
    while (remaining > 0 && is_pipeline_active(running)) {
        int slice = (remaining > SLEEP_SLICE_MS) ? SLEEP_SLICE_MS : remaining;
        utils_sleep_ms(slice);
        remaining -= slice;
    }
}

void *producer_thread(void *arg) {
    ProducerArgs *pargs = (ProducerArgs *)arg;
    if (pargs == NULL || pargs->cfg == NULL || pargs->target_buffer == NULL) {
        return NULL;
    }

    const ThreadConfig *cfg = pargs->cfg;
    BoundedBuffer *buf = pargs->target_buffer;

    pargs->produced_count = 0;
    pargs->elapsed_ms = 0.0;

    uint32_t rng_state = build_prng_seed(cfg->id);
    int producer_tag = parse_producer_tag(cfg->id);
    double start_ms = utils_now_ms();

    log_event(cfg->id, "Uretici basladi (hedef: %c, periyot: %d ms, etiket: %dxxx)",
              cfg->output, cfg->interval_ms, producer_tag);

    while (is_pipeline_active(pargs->running)) {
        int packet = synthesize_packet(producer_tag, &rng_state);

        /* Tampon doluysa yer açılana kadar bekler; sistem durdurulursa -1 döner */
        if (buffer_put(buf, packet, cfg->id) != 0) {
            break;
        }

        pargs->produced_count++;
        wait_next_cycle(cfg->interval_ms, pargs->running);
    }

    pargs->elapsed_ms = utils_now_ms() - start_ms;
    log_event(cfg->id, "Uretici sonlandi (uretilen: %d, sure: %.1f ms)",
              pargs->produced_count, pargs->elapsed_ms);

    return NULL;
}