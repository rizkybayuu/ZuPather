#if defined(_WIN32) && !defined(__APPLE__)
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0501
#endif
#ifndef WINVER
#define WINVER 0x0501
#endif
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>

#include "bearssl.h"
#include "win32_tls12_trust_anchors.h"
#include "win32_tls12_http.h"

static bool zp_tls_parse_https_url(
    const char *url,
    char *out_host, size_t host_cap,
    unsigned short *out_port,
    char *out_path, size_t path_cap
) {
    if (!url || !out_host || !out_port || !out_path) return false;
    if (_strnicmp(url, "https://", 8) != 0) return false;
    for (const unsigned char *s = (const unsigned char *)url; *s; ++s) {
        if (*s < 0x21 || *s >= 0x7F || *s == '\\') return false;
    }

    const char *p = url + 8;
    const char *host_start = p;
    while (*p && *p != ':' && *p != '/' && *p != '?' && *p != '#') {
        if (*p == '@') return false; /* Block userinfo spoofing */
        p++;
    }
    size_t hlen = (size_t)(p - host_start);
    if (hlen == 0 || hlen >= host_cap) return false;
    memcpy(out_host, host_start, hlen);
    out_host[hlen] = '\0';

    unsigned short port = 443;
    if (*p == ':') {
        p++;
        if (*p < '0' || *p > '9') return false;
        unsigned long pv = 0;
        while (*p >= '0' && *p <= '9') {
            pv = pv * 10 + (unsigned long)(*p - '0');
            if (pv > 65535UL) return false;
            p++;
        }
        if (pv == 0) return false;
        port = (unsigned short)pv;
        if (*p && *p != '/' && *p != '?' && *p != '#') return false;
    }
    *out_port = port;

    /* Strip URL fragment '#' if any */
    const char *frag = strchr(p, '#');
    size_t plen = frag ? (size_t)(frag - p) : strlen(p);
    if (plen == 0) {
        if (path_cap < 2) return false;
        strcpy(out_path, "/");
    } else if (*p == '?') {
        if (plen + 2 > path_cap) return false;
        out_path[0] = '/';
        memcpy(out_path + 1, p, plen);
        out_path[1 + plen] = '\0';
    } else {
        if (plen + 1 > path_cap) return false;
        memcpy(out_path, p, plen);
        out_path[plen] = '\0';
    }
    return true;
}

static SOCKET zp_tls_connect_tcp(const char *host, unsigned short port) {
    if (!host || !host[0]) return INVALID_SOCKET;

    unsigned long addrs[16];
    int addr_count = 0;

    unsigned long ip_num = inet_addr(host);
    if (ip_num != INADDR_NONE) {
        addrs[addr_count++] = ip_num;
    } else {
        struct hostent *he = gethostbyname(host);
        if (!he || he->h_addrtype != AF_INET || !he->h_addr_list) {
            return INVALID_SOCKET;
        }
        for (int i = 0; he->h_addr_list[i] != NULL && addr_count < 16; ++i) {
            unsigned long a = 0;
            memcpy(&a, he->h_addr_list[i], 4);
            addrs[addr_count++] = a;
        }
    }

    for (int i = 0; i < addr_count; ++i) {
        SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (sock == INVALID_SOCKET) continue;

        u_long nonblock = 1;
        ioctlsocket(sock, FIONBIO, &nonblock);

        struct sockaddr_in sa;
        memset(&sa, 0, sizeof(sa));
        sa.sin_family = AF_INET;
        sa.sin_port = htons(port);
        sa.sin_addr.s_addr = addrs[i];

        int rc = connect(sock, (struct sockaddr *)&sa, sizeof(sa));
        bool connected = false;
        if (rc == 0) {
            connected = true;
        } else if (WSAGetLastError() == WSAEWOULDBLOCK) {
            fd_set wset, eset;
            FD_ZERO(&wset);
            FD_ZERO(&eset);
            FD_SET(sock, &wset);
            FD_SET(sock, &eset);
            struct timeval tv;
            tv.tv_sec = 15;
            tv.tv_usec = 0;
            int sel = select(0, NULL, &wset, &eset, &tv);
            if (sel > 0 && FD_ISSET(sock, &wset) && !FD_ISSET(sock, &eset)) {
                int so_err = 0;
                int optlen = sizeof(so_err);
                if (getsockopt(sock, SOL_SOCKET, SO_ERROR, (char *)&so_err, &optlen) == 0 && so_err == 0) {
                    connected = true;
                }
            }
        }

        if (!connected) {
            closesocket(sock);
            continue;
        }

        u_long blocking = 0;
        ioctlsocket(sock, FIONBIO, &blocking);
        DWORD snd_tmo = 15000;
        DWORD rcv_tmo = 20000;
        setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, (const char *)&snd_tmo, sizeof(snd_tmo));
        setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, (const char *)&rcv_tmo, sizeof(rcv_tmo));
        return sock;
    }

    return INVALID_SOCKET;
}

static int zp_br_sock_read(void *ctx, unsigned char *buf, size_t len) {
    SOCKET sock = *(SOCKET *)ctx;
    int chunk = (len > 32768) ? 32768 : (int)len;
    for (;;) {
        int r = recv(sock, (char *)buf, chunk, 0);
        if (r > 0) return r;
        if (r == 0) return -1;
        if (WSAGetLastError() == WSAEINTR) continue;
        return -1;
    }
}

static int zp_br_sock_write(void *ctx, const unsigned char *buf, size_t len) {
    SOCKET sock = *(SOCKET *)ctx;
    int chunk = (len > 32768) ? 32768 : (int)len;
    for (;;) {
        int w = send(sock, (const char *)buf, chunk, 0);
        if (w > 0) return w;
        if (w == 0) return -1;
        if (WSAGetLastError() == WSAEINTR) continue;
        return -1;
    }
}

static bool zp_ci_starts_with(const char *line, const char *prefix) {
    size_t n = strlen(prefix);
    return _strnicmp(line, prefix, n) == 0;
}

static bool zp_ci_contains(const char *hay, const char *needle) {
    size_t nlen = strlen(needle);
    if (nlen == 0) return true;
    for (const char *p = hay; *p; ++p) {
        if (_strnicmp(p, needle, nlen) == 0) return true;
    }
    return false;
}

static void zp_trim_ascii(char *s) {
    if (!s) return;
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r' || s[len - 1] == '\n')) {
        s[--len] = '\0';
    }
    size_t lead = 0;
    while (s[lead] == ' ' || s[lead] == '\t') lead++;
    if (lead > 0) memmove(s, s + lead, len - lead + 1);
}

static bool zp_tls12_request_internal(
    const char *initial_url,
    const char *user_agent,
    const char *accept_hdr,
    const char *dst_path,
    zp_tls12_url_validator_fn validator,
    zp_tls12_progress_fn progress_cb,
    void *cb_ctx,
    DWORD *out_status,
    char *out_buf,
    size_t out_cap,
    size_t *out_len,
    unsigned long *out_expected,
    bool *out_has_expected
) {
    if (out_status) *out_status = 0;
    if (out_len) *out_len = 0;
    if (out_expected) *out_expected = 0;
    if (out_has_expected) *out_has_expected = false;
    if (!initial_url || !initial_url[0]) return false;
    if (validator && !validator(initial_url)) return false;

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;

    char cur_url[2048];
    snprintf(cur_url, sizeof(cur_url), "%s", initial_url);

    bool overall_ok = false;

    for (int redir = 0; redir < 7; ++redir) {
        if (validator && !validator(cur_url)) break;

        char host[256] = {0};
        char path[1792] = {0};
        unsigned short port = 443;
        if (!zp_tls_parse_https_url(cur_url, host, sizeof(host), &port, path, sizeof(path))) {
            break;
        }

        SOCKET sock = zp_tls_connect_tcp(host, port);
        if (sock == INVALID_SOCKET) break;

        br_ssl_client_context *sc = (br_ssl_client_context *)malloc(sizeof(*sc));
        br_x509_minimal_context *xc = (br_x509_minimal_context *)malloc(sizeof(*xc));
        unsigned char *iobuf = (unsigned char *)malloc(BR_SSL_BUFSIZE_BIDI);
        char *hdr_buf = (char *)malloc(32768);
        if (!sc || !xc || !iobuf || !hdr_buf) {
            if (hdr_buf) free(hdr_buf);
            if (iobuf) free(iobuf);
            if (xc) free(xc);
            if (sc) free(sc);
            closesocket(sock);
            break;
        }

        br_ssl_client_init_full(sc, xc, TAs, TAs_NUM);

        /* Provide explicit UTC time from Win32 FILETIME so certificate validity works cleanly */
        FILETIME ft;
        GetSystemTimeAsFileTime(&ft);
        uint64_t secs = ((((uint64_t)ft.dwHighDateTime << 32) | (uint64_t)ft.dwLowDateTime) / 10000000ULL);
        br_x509_minimal_set_time(xc, (uint32_t)(secs / 86400ULL) + 584754U, (uint32_t)(secs % 86400ULL));

        br_ssl_engine_set_buffer(&sc->eng, iobuf, BR_SSL_BUFSIZE_BIDI, 1);
        br_ssl_client_reset(sc, host, 0);

        br_sslio_context ioc;
        br_sslio_init(&ioc, &sc->eng, zp_br_sock_read, &sock, zp_br_sock_write, &sock);

        char req[2560];
        const char *ua = (user_agent && user_agent[0]) ? user_agent : "ZuPather-Updater";
        const char *acc = (accept_hdr && accept_hdr[0]) ? accept_hdr : "*/*";
        int req_len;
        if (port == 443) {
            req_len = snprintf(req, sizeof(req),
                               "GET %s HTTP/1.1\r\n"
                               "Host: %s\r\n"
                               "User-Agent: %s\r\n"
                               "Accept: %s\r\n"
                               "Accept-Encoding: identity\r\n"
                               "Connection: close\r\n\r\n",
                               path, host, ua, acc);
        } else {
            req_len = snprintf(req, sizeof(req),
                               "GET %s HTTP/1.1\r\n"
                               "Host: %s:%u\r\n"
                               "User-Agent: %s\r\n"
                               "Accept: %s\r\n"
                               "Accept-Encoding: identity\r\n"
                               "Connection: close\r\n\r\n",
                               path, host, (unsigned)port, ua, acc);
        }

        bool io_ok = (req_len > 0 && req_len < (int)sizeof(req) &&
                      br_sslio_write_all(&ioc, req, (size_t)req_len) == 0 &&
                      br_sslio_flush(&ioc) == 0);

        size_t hdr_len = 0;
        size_t body_pre_len = 0;
        const char *body_pre = NULL;

        if (io_ok) {
            while (hdr_len + 1 < 32768) {
                int r = br_sslio_read(&ioc, hdr_buf + hdr_len, 32767 - hdr_len);
                if (r <= 0) break;
                hdr_len += (size_t)r;
                hdr_buf[hdr_len] = '\0';
                char *end_hdr = strstr(hdr_buf, "\r\n\r\n");
                if (end_hdr) {
                    size_t hdr_only = (size_t)(end_hdr - hdr_buf) + 4;
                    body_pre = hdr_buf + hdr_only;
                    body_pre_len = hdr_len - hdr_only;
                    *end_hdr = '\0';
                    break;
                }
            }
        }

        DWORD status_code = 0;
        bool is_chunked = false;
        bool has_cl = false;
        unsigned long content_len = 0;
        char location[2048] = {0};

        if (io_ok && body_pre != NULL) {
            char *line_start = hdr_buf;
            bool first_line = true;
            while (line_start && *line_start) {
                char *crlf = strstr(line_start, "\r\n");
                if (crlf) *crlf = '\0';

                if (first_line) {
                    first_line = false;
                    if (_strnicmp(line_start, "HTTP/", 5) == 0) {
                        const char *sp = strchr(line_start, ' ');
                        if (sp) status_code = (DWORD)strtoul(sp + 1, NULL, 10);
                    }
                } else {
                    if (zp_ci_starts_with(line_start, "Content-Length:")) {
                        const char *v = line_start + 15;
                        content_len = strtoul(v, NULL, 10);
                        has_cl = true;
                    } else if (zp_ci_starts_with(line_start, "Transfer-Encoding:")) {
                        if (zp_ci_contains(line_start + 18, "chunked")) {
                            is_chunked = true;
                        }
                    } else if (zp_ci_starts_with(line_start, "Location:")) {
                        snprintf(location, sizeof(location), "%s", line_start + 9);
                        zp_trim_ascii(location);
                    }
                }

                line_start = crlf ? (crlf + 2) : NULL;
            }
        }

        /* Handle HTTP redirects cleanly */
        if ((status_code == 301 || status_code == 302 || status_code == 303 ||
             status_code == 307 || status_code == 308) && location[0]) {
            char next_url[2048] = {0};
            if (_strnicmp(location, "https://", 8) == 0) {
                snprintf(next_url, sizeof(next_url), "%s", location);
            } else if (location[0] == '/') {
                if (port == 443) {
                    snprintf(next_url, sizeof(next_url), "https://%s%s", host, location);
                } else {
                    snprintf(next_url, sizeof(next_url), "https://%s:%u%s", host, (unsigned)port, location);
                }
            }
            free(hdr_buf);
            free(iobuf);
            free(xc);
            free(sc);
            closesocket(sock);
            if (!next_url[0]) break;
            snprintf(cur_url, sizeof(cur_url), "%s", next_url);
            continue;
        }

        if (out_status) *out_status = status_code;
        if (out_expected) *out_expected = content_len;
        if (out_has_expected) *out_has_expected = (!is_chunked && has_cl && content_len > 0);

        if (status_code == 0) {
            free(hdr_buf);
            free(iobuf);
            free(xc);
            free(sc);
            closesocket(sock);
            break;
        }

        FILE *fp = NULL;
        if (dst_path && dst_path[0]) {
            fp = fopen(dst_path, "wb");
            if (!fp) {
                free(hdr_buf);
                free(iobuf);
                free(xc);
                free(sc);
                closesocket(sock);
                break;
            }
        }

        size_t mem_written = 0;
        unsigned long total_body = 0;
        bool body_ok = true;

        /* Chunked transfer-encoding state machine */
        int ch_state = 0; /* 0=hex_size, 1=skip_line_to_lf, 2=data, 3=data_cr, 4=data_lf, 5=done */
        unsigned long ch_rem = 0;
        bool ch_done = false;
        unsigned char io_tmp[16384];

        size_t pre_off = 0;
        for (;;) {
            const unsigned char *src_ptr = NULL;
            size_t src_len = 0;
            if (pre_off < body_pre_len) {
                src_ptr = (const unsigned char *)(body_pre + pre_off);
                src_len = body_pre_len - pre_off;
                pre_off = body_pre_len;
            } else {
                if ((has_cl && !is_chunked && total_body >= content_len) || (is_chunked && ch_done)) {
                    break;
                }
                int r = br_sslio_read(&ioc, io_tmp, sizeof(io_tmp));
                if (r <= 0) break;
                src_ptr = io_tmp;
                src_len = (size_t)r;
            }

            if (!is_chunked) {
                size_t take = src_len;
                if (has_cl && total_body + take > content_len) {
                    take = (size_t)(content_len - total_body);
                }
                if (take > 0) {
                    if (fp) {
                        if (fwrite(src_ptr, 1, take, fp) != take) {
                            body_ok = false;
                            break;
                        }
                    } else if (out_buf && out_cap > 0) {
                        size_t avail = (out_cap - 1 > mem_written) ? (out_cap - 1 - mem_written) : 0;
                        size_t cp = (take < avail) ? take : avail;
                        if (cp > 0) {
                            memcpy(out_buf + mem_written, src_ptr, cp);
                            mem_written += cp;
                        }
                    }
                    total_body += (unsigned long)take;
                    if (progress_cb) {
                        progress_cb(total_body, content_len, has_cl && content_len > 0, cb_ctx);
                    }
                }
            } else {
                size_t idx = 0;
                while (idx < src_len && !ch_done && body_ok) {
                    unsigned char c = src_ptr[idx];
                    if (ch_state == 0) {
                        if (c == '\r' || c == ';') {
                            ch_state = 1;
                            idx++;
                        } else if (c == '\n') {
                            if (ch_rem == 0) { ch_done = true; ch_state = 5; }
                            else { ch_state = 2; }
                            idx++;
                        } else if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')) {
                            unsigned long d = (c <= '9') ? (unsigned long)(c - '0') :
                                              (c <= 'F') ? (unsigned long)(c - 'A' + 10) : (unsigned long)(c - 'a' + 10);
                            ch_rem = (ch_rem << 4) | d;
                            idx++;
                        } else {
                            body_ok = false;
                        }
                    } else if (ch_state == 1) {
                        idx++;
                        if (c == '\n') {
                            if (ch_rem == 0) { ch_done = true; ch_state = 5; }
                            else { ch_state = 2; }
                        }
                    } else if (ch_state == 2) {
                        size_t avail_in = src_len - idx;
                        size_t take = (avail_in < ch_rem) ? avail_in : (size_t)ch_rem;
                        if (take > 0) {
                            if (fp) {
                                if (fwrite(src_ptr + idx, 1, take, fp) != take) {
                                    body_ok = false;
                                    break;
                                }
                            } else if (out_buf && out_cap > 0) {
                                size_t m_avail = (out_cap - 1 > mem_written) ? (out_cap - 1 - mem_written) : 0;
                                size_t cp = (take < m_avail) ? take : m_avail;
                                if (cp > 0) {
                                    memcpy(out_buf + mem_written, src_ptr + idx, cp);
                                    mem_written += cp;
                                }
                            }
                            total_body += (unsigned long)take;
                            ch_rem -= (unsigned long)take;
                            idx += take;
                            if (progress_cb) {
                                progress_cb(total_body, content_len, false, cb_ctx);
                            }
                        }
                        if (ch_rem == 0) ch_state = 3;
                    } else if (ch_state == 3) {
                        idx++;
                        if (c == '\r') ch_state = 4;
                        else if (c == '\n') { ch_rem = 0; ch_state = 0; }
                        else body_ok = false;
                    } else if (ch_state == 4) {
                        idx++;
                        if (c == '\n') { ch_rem = 0; ch_state = 0; }
                        else body_ok = false;
                    }
                }
            }
            if (!body_ok) break;
        }

        if (fp) fclose(fp);

        int ssl_err = br_ssl_engine_last_error(&sc->eng);
        bool complete = false;
        if (body_ok) {
            if (is_chunked) {
                complete = ch_done;
            } else if (has_cl) {
                complete = (total_body == content_len);
            } else {
                complete = (ssl_err == BR_ERR_OK && total_body > 0);
            }
        }

        if (out_buf && out_cap > 0) {
            out_buf[mem_written] = '\0';
        }
        if (out_len) {
            *out_len = fp ? (size_t)total_body : mem_written;
        }

        if (!complete && dst_path && dst_path[0]) {
            DeleteFileA(dst_path);
        }

        free(hdr_buf);
        free(iobuf);
        free(xc);
        free(sc);
        closesocket(sock);
        overall_ok = complete;
        break;
    }

    WSACleanup();
    return overall_ok;
}

bool zp_tls12_http_get_memory(
    const char *url,
    const char *user_agent,
    const char *accept_hdr,
    zp_tls12_url_validator_fn validator,
    DWORD *out_status,
    char *out_buf,
    size_t out_cap,
    size_t *out_len
) {
    if (!out_buf || out_cap < 2) return false;
    return zp_tls12_request_internal(
        url, user_agent, accept_hdr, NULL, validator, NULL, NULL,
        out_status, out_buf, out_cap, out_len, NULL, NULL
    );
}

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
) {
    if (!dst_path || !dst_path[0]) return false;
    size_t dlen = 0;
    bool ok = zp_tls12_request_internal(
        url, user_agent, "*/*", dst_path, validator, progress_cb, cb_ctx,
        out_status, NULL, 0, &dlen, out_expected, out_has_expected
    );
    if (out_downloaded) *out_downloaded = (unsigned long)dlen;
    return ok;
}

#endif /* _WIN32 && !__APPLE__ */
