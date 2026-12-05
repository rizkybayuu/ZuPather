#ifndef WIN32_TLS12_HTTP_H
#define WIN32_TLS12_HTTP_H

#if defined(_WIN32) && !defined(__APPLE__)
#include <windows.h>
#include <stdbool.h>
#include <stddef.h>

typedef bool (*zp_tls12_url_validator_fn)(const char *url);
typedef void (*zp_tls12_progress_fn)(unsigned long downloaded, unsigned long total, bool has_total, void *ctx);

/* Perform an HTTPS GET using embedded BearSSL (TLS 1.2 + bundled Root CAs) into a caller buffer.
 * Compatible with Windows XP SP3 (uses ws2_32 gethostbyname + advapi32 CryptGenRandom). */
bool zp_tls12_http_get_memory(
    const char *url,
    const char *user_agent,
    const char *accept_hdr,
    zp_tls12_url_validator_fn validator,
    DWORD *out_status,
    char *out_buf,
    size_t out_cap,
    size_t *out_len
);

/* Stream an HTTPS GET download directly to dst_path using embedded BearSSL (TLS 1.2). */
bool zp_tls12_http_download_file(
    const char *url,
    const char *user_agent,
    const char *dst_path,
    zp_tls12_url_validator_fn validator,
    zp_tls12_progress_fn progress_cb,
    void *cb_ctx,
    DWORD *out_status,
    unsigned long *out_downloaded,
    unsigned long *out_expected,
    bool *out_has_expected
);

#endif /* _WIN32 && !__APPLE__ */
#endif /* WIN32_TLS12_HTTP_H */
