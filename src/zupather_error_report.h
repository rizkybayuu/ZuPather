#ifndef ZUPATHER_ERROR_REPORT_H
#define ZUPATHER_ERROR_REPORT_H

#include <stdbool.h>

void zupather_show_crash_report_ui(
    const char *title,
    const char *summary,
    const char *module_loc,
    const char *log_path,
    const char *report_text
);

bool zupather_show_crash_report_from_file(const char *log_path);

#if defined(_WIN32) && !defined(__APPLE__)
void zupather_install_windows_crash_handler(void);
#endif

#endif /* ZUPATHER_ERROR_REPORT_H */
