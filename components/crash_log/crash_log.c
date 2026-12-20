#include "crash_log.h"

#include <esp_attr.h>
#include <esp_debug_helpers.h>
#include <esp_log.h>
#include <esp_private/panic_internal.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <stdio.h>
#include <string.h>
#include <esp_cpu_utils.h>
#include <xtensa_context.h>

#include "settings.h"

#define MAGIC 0x74726331  // "trc1"
#define DEPTH 10

static RTC_NOINIT_ATTR struct {
    uint32_t magic;
    uint32_t uptime_s;
    char reason[48];
    char hung[40];  // tasks that stopped answering the watchdog
    char task[16];
    uint32_t pc[DEPTH];
} rec;
static char text[256];  // stored as a blob of this size

static void add_task(void *opaque, const char *msg) {
    if (msg[0] == 'T') return;  // the caption
    strlcat(rec.hung, msg, sizeof(rec.hung));
}

void esp_task_wdt_isr_user_handler(void) {
    rec.hung[0] = 0;
    esp_task_wdt_print_triggered_tasks(add_task, NULL, NULL);
}

void __real_esp_panic_handler(panic_info_t *info);
void __wrap_esp_panic_handler(panic_info_t *info) {
    rec.uptime_s = (uint32_t)(esp_timer_get_time() / 1000000);
    strlcpy(rec.reason, info->reason ? info->reason : "unknown", sizeof(rec.reason));
    const TaskHandle_t t = xTaskGetCurrentTaskHandleForCore(info->core);
    strlcpy(rec.task, t ? pcTaskGetName(t) : "-", sizeof(rec.task));
    memset(rec.pc, 0, sizeof(rec.pc));
    if (info->frame) {
        const XtExcFrame *f = info->frame;
        esp_backtrace_frame_t b = {.pc = f->pc, .sp = f->a1, .next_pc = f->a0, .exc_frame = f};
        for (int i = 0; i < DEPTH; ++i) {
            rec.pc[i] = esp_cpu_process_stack_pc(b.pc);
            if (!b.next_pc || !esp_backtrace_get_next_frame(&b)) break;
        }
    }
    rec.magic = MAGIC;
    __real_esp_panic_handler(info);
}

void crash_log_init(void) {
    if (rec.magic == MAGIC) {
        rec.reason[sizeof(rec.reason) - 1] = rec.hung[sizeof(rec.hung) - 1] = rec.task[sizeof(rec.task) - 1] = 0;
        memset(text, 0, sizeof(text));
        int n = snprintf(text, sizeof(text), "%s after %lu min, task %s%s%s,", rec.hung[0] ? "Hang" : rec.reason,
                         (unsigned long)(rec.uptime_s / 60), rec.task, rec.hung[0] ? ", hung:" : "", rec.hung);
        for (int i = 0; i < DEPTH && rec.pc[i] && n < (int)sizeof(text) - 12; ++i)
            n += snprintf(text + n, sizeof(text) - n, " %08lx", (unsigned long)rec.pc[i]);
        for (char *c = text; *c; ++c)
            if (*c < ' ') *c = ' ';
        settings_save_blob("crash", text, sizeof(text));
    } else {
        const esp_reset_reason_t r = esp_reset_reason();
        if (r == ESP_RST_BROWNOUT || r == ESP_RST_INT_WDT || r == ESP_RST_WDT) {
            snprintf(text, sizeof(text), "%s", r == ESP_RST_BROWNOUT ? "supply voltage too low" : "hardware watchdog");
            settings_save_blob("crash", text, sizeof(text));
        } else if (settings_load_blob("crash", text, sizeof(text)) != ESP_OK) text[0] = 0;
    }
    text[sizeof(text) - 1] = 0;
    memset(&rec, 0, sizeof(rec));
    if (text[0]) ESP_LOGW("crash", "last crash: %s", text);
}

void crash_log_clear(void) {
    memset(text, 0, sizeof(text));
    settings_save_blob("crash", text, sizeof(text));
}

const char *crash_log_last(void) { return text; }
