/*
 * consumer.c
 * Tüketici (Consumer) iş parçacığı gerçekleştirimi.
 * Tek yönlü tüketim, taşma korumalı aktarım etiketleme (hop tracking),
 * kesilebilir periyot beklemesi ve Deney 3 kilitlenme senaryosunu uygular.
 * Sorumlu: Üye 2 (Elif)
 */

#include "consumer.h"
#include "deadlock_scenario.h"
#include "logger.h"
#include "utils.h"

#include <stdlib.h>

#define SLEEP_SLICE_MS 10

/* Sistem çalışma bayrağını atomik olarak okur */
static int is_pipeline_active(const volatile int *running) {
    if (running == NULL) {
        return 1;
    }
    return __atomic_load_n(running, __ATOMIC_SEQ_CST);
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

/* "C1", "C3" gibi kimliklerden tüketici numarasını (1..99) ayıklar */
static int parse_consumer_tag(const char *id) {
    if (id == NULL || id[0] != 'C' || id[1] == '\0') {
        return 1;
    }
    int tag = atoi(id + 1);
    if (tag <= 0 || tag > 99) {
        return 1;
    }
    return tag;
}

/*
 * Ara aktarıcı tüketici için kaynak üretici etiketini koruyarak aktarım
 * sayacını (0..99) günceller. Döngüsel ağlarda (Deney 5) tamsayı taşmasını önler.
 * Örn: P2'den gelen 2418 verisi C3'ten geçince 102421 olur (1 aktarım, P2, 421).
 */
static int transform_packet(int raw_value, int consumer_tag) {
    int safe_val = (raw_value < 0) ? 0 : raw_value;
    int base_packet = safe_val % 100000;
    int hop_count = ((safe_val / 100000) + 1) % 100;
    int origin = base_packet / 1000;
    int payload = ((base_packet % 1000) + consumer_tag) % 1000;
    return (hop_count * 100000) + (origin * 1000) + payload;
}

void *consumer_thread(void *arg) {
    ConsumerArgs *cargs = (ConsumerArgs *)arg;
    if (cargs == NULL || cargs->cfg == NULL || cargs->input_buffer == NULL) {
        return NULL;
    }

    const ThreadConfig *cfg = cargs->cfg;
    BoundedBuffer *in_buf = cargs->input_buffer;
    BoundedBuffer *out_buf = cargs->output_buffer;

    /* Zıt sıralı kilitlenme senaryosu yalnızca çift tamponlu aktarıcılarda çalışır */
    int use_deadlock_mode = (cargs->deadlock_mode != 0 && out_buf != NULL);
    int consumer_tag = parse_consumer_tag(cfg->id);

    cargs->consumed_count = 0;
    cargs->forwarded_count = 0;
    cargs->timeout_count = 0;
    cargs->idle_count = 0;
    cargs->elapsed_ms = 0.0;

    double start_ms = utils_now_ms();

    if (out_buf != NULL) {
        log_event(cfg->id,
                  "Tuketici/Aktarici basladi (giris: %c, cikis: %c, periyot: %d ms, deadlock_modu: %d)",
                  cfg->input, cfg->output, cfg->interval_ms, use_deadlock_mode);
    } else {
        log_event(cfg->id, "Tuketici basladi (giris: %c, periyot: %d ms)",
                  cfg->input, cfg->interval_ms);
    }

    while (is_pipeline_active(cargs->running)) {
        /* Deney 3: Rümeysa'nın zaman aşımlı çift kilit aktarım adımı */
        if (use_deadlock_mode) {
            int step_result = deadlock_scenario_step(in_buf, out_buf, cfg->id);
            if (step_result == SCENARIO_STOPPED) {
                break;
            } else if (step_result == SCENARIO_MOVED) {
                cargs->consumed_count++;
                cargs->forwarded_count++;
            } else if (step_result == SCENARIO_TIMEOUT) {
                cargs->timeout_count++;
            } else if (step_result == SCENARIO_IDLE) {
                cargs->idle_count++;
            }
            wait_next_cycle(cfg->interval_ms, cargs->running);
            continue;
        }

        /* Normal mod: giriş tamponundan eleman al; sistem kapanıyorsa çık */
        int item = 0;
        if (buffer_get(in_buf, &item, cfg->id) != 0) {
            break;
        }
        cargs->consumed_count++;

        /* Hesaplama/işleme süresini simüle eder */
        wait_next_cycle(cfg->interval_ms, cargs->running);

        /* Aktarıcıysa (örn. B>C3>A) veriyi güncelleyip çıkış tamponuna iletir */
        if (out_buf != NULL) {
            if (!is_pipeline_active(cargs->running)) {
                break;
            }
            int transformed = transform_packet(item, consumer_tag);
            if (buffer_put(out_buf, transformed, cfg->id) != 0) {
                break;
            }
            cargs->forwarded_count++;
        }
    }

    cargs->elapsed_ms = utils_now_ms() - start_ms;

    if (use_deadlock_mode) {
        log_event(cfg->id,
                  "Tuketici sonlandi (aktarilan: %d, zaman_asimi: %d, bos_adim: %d, sure: %.1f ms)",
                  cargs->forwarded_count, cargs->timeout_count, cargs->idle_count,
                  cargs->elapsed_ms);
    } else if (out_buf != NULL) {
        log_event(cfg->id,
                  "Tuketici/Aktarici sonlandi (tuketilen: %d, aktarilan: %d, sure: %.1f ms)",
                  cargs->consumed_count, cargs->forwarded_count, cargs->elapsed_ms);
    } else {
        log_event(cfg->id, "Tuketici sonlandi (tuketilen: %d, sure: %.1f ms)",
                  cargs->consumed_count, cargs->elapsed_ms);
    }

    return NULL;
}