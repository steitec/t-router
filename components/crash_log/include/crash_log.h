// Remembers why t-router restarted by itself, so that a crash without a PC attached can be explained.
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
void crash_log_init(void);          // after settings_init(): stores what the crash left in RTC memory
const char *crash_log_last(void);   // "" = none; reason, uptime, task and addresses for addr2line
void crash_log_clear(void);
#ifdef __cplusplus
}
#endif
