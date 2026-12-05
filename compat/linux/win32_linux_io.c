#if defined(__linux__)

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <gtk/gtk.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <execinfo.h>
#include <signal.h>
#include <dirent.h>
#include <fnmatch.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "../common/win32_posix_shim.h"

#undef fopen
#undef remove

static void normalize_path_to_posix(const char *src, char *dst, size_t dst_size) {
    if (!src || !dst || dst_size == 0) return;
    size_t i = 0;
    while (src[i] != '\0' && i + 1 < dst_size) {
        dst[i] = (src[i] == '\\') ? '/' : src[i];
        i++;
    }
    dst[i] = '\0';
}

FILE *zp_macos_fopen(const char *path, const char *mode) {
    if (!path || !mode) return NULL;
    char norm[1024];
    normalize_path_to_posix(path, norm, sizeof(norm));
    return fopen(norm, mode);
}

int zp_linux_remove(const char *path) {
    if (!path) return -1;
    char norm[1024];
    normalize_path_to_posix(path, norm, sizeof(norm));
    return remove(norm);
}

DWORD zp_macos_get_file_attributes_a(LPCSTR path) {
    if (!path) return INVALID_FILE_ATTRIBUTES;
    char norm[1024];
    normalize_path_to_posix(path, norm, sizeof(norm));

    struct stat st;
    if (stat(norm, &st) != 0) {
        return INVALID_FILE_ATTRIBUTES;
    }
    if (S_ISDIR(st.st_mode)) {
        return FILE_ATTRIBUTE_DIRECTORY;
    }
    return 0;
}

BOOL zp_macos_create_directory_a(LPCSTR path, void *sa) {
    (void)sa;
    if (!path) return FALSE;
    char norm[1024];
    normalize_path_to_posix(path, norm, sizeof(norm));
    return (mkdir(norm, 0755) == 0 || errno == EEXIST) ? TRUE : FALSE;
}

BOOL zp_macos_delete_file_a(LPCSTR path) {
    if (!path) return FALSE;
    char norm[1024];
    normalize_path_to_posix(path, norm, sizeof(norm));
    return (unlink(norm) == 0) ? TRUE : FALSE;
}

BOOL zp_macos_copy_file_a(LPCSTR src, LPCSTR dst, BOOL fail_if_exists) {
    if (!src || !dst) return FALSE;
    char norm_src[1024], norm_dst[1024];
    normalize_path_to_posix(src, norm_src, sizeof(norm_src));
    normalize_path_to_posix(dst, norm_dst, sizeof(norm_dst));

    struct stat st_src;
    if (stat(norm_src, &st_src) != 0) return FALSE;

    struct stat st_dst;
    bool dst_exists = (stat(norm_dst, &st_dst) == 0);
    if (dst_exists && fail_if_exists) return FALSE;

    if (strcmp(norm_src, norm_dst) == 0) return TRUE;
    if (dst_exists && st_src.st_dev == st_dst.st_dev && st_src.st_ino == st_dst.st_ino && st_src.st_ino != 0) {
        return TRUE;
    }
    char real_src[PATH_MAX], real_dst[PATH_MAX];
    if (realpath(norm_src, real_src) && realpath(norm_dst, real_dst) && strcmp(real_src, real_dst) == 0) {
        return TRUE;
    }

    char tmp_dst[1100];
    snprintf(tmp_dst, sizeof(tmp_dst), "%s.zptmp.%lu", norm_dst, (unsigned long)getpid());

    FILE *f_in = fopen(norm_src, "rb");
    if (!f_in) return FALSE;
    FILE *f_out = fopen(tmp_dst, "wb");
    if (!f_out) {
        fclose(f_in);
        return FALSE;
    }

    char buf[8192];
    size_t n;
    bool write_ok = true;
    while ((n = fread(buf, 1, sizeof(buf), f_in)) > 0) {
        if (fwrite(buf, 1, n, f_out) != n) {
            write_ok = false;
            break;
        }
    }
    if (ferror(f_in) || ferror(f_out)) write_ok = false;
    fclose(f_in);
    if (fclose(f_out) != 0) write_ok = false;

    if (!write_ok) {
        unlink(tmp_dst);
        return FALSE;
    }
    if (rename(tmp_dst, norm_dst) != 0) {
        unlink(tmp_dst);
        return FALSE;
    }
    return TRUE;
}

BOOL zp_macos_move_file_ex_a(LPCSTR src, LPCSTR dst, DWORD flags) {
    (void)flags;
    if (!src || !dst) return FALSE;
    char norm_src[1024], norm_dst[1024];
    normalize_path_to_posix(src, norm_src, sizeof(norm_src));
    normalize_path_to_posix(dst, norm_dst, sizeof(norm_dst));
    return (rename(norm_src, norm_dst) == 0) ? TRUE : FALSE;
}

DWORD GetModuleFileNameA(HMODULE hModule, LPSTR lpFilename, DWORD nSize) {
    (void)hModule;
    if (!lpFilename || nSize == 0) return 0;
    const char *appimage = getenv("APPIMAGE");
    if (appimage && appimage[0]) {
        strncpy(lpFilename, appimage, (size_t)nSize - 1);
        lpFilename[nSize - 1] = '\0';
        return (DWORD)strlen(lpFilename);
    }
    ssize_t len = readlink("/proc/self/exe", lpFilename, (size_t)nSize - 1);
    if (len > 0) {
        lpFilename[len] = '\0';
        return (DWORD)len;
    }
    strncpy(lpFilename, "ZuPather", (size_t)nSize - 1);
    lpFilename[nSize - 1] = '\0';
    return (DWORD)strlen(lpFilename);
}

/* =========================================================================
 * Resource Lookup Engine (loads bundled assets/ relative to executable)
 * ========================================================================= */
typedef struct {
    int         id;
    const char *name;
    void       *data;
    size_t      size;
} ZP_LinuxResourceEntry;

#define ZP_MAX_RES_CACHE 64
static ZP_LinuxResourceEntry g_res_cache[ZP_MAX_RES_CACHE];
static int g_res_cache_count = 0;

HRSRC FindResourceA(HMODULE hModule, LPCSTR lpName, LPCSTR lpType) {
    (void)hModule; (void)lpType;
    int id = ((uintptr_t)lpName <= 0xFFFFu) ? (int)(intptr_t)lpName : 0;

    if (id != 0) {
        for (int i = 0; i < g_res_cache_count; ++i) {
            if (g_res_cache[i].id == id) return (HRSRC)&g_res_cache[i];
        }
    }

    const char *filename = NULL;
    switch (id) {
        case 1:   filename = "ZUpather.ico"; break;
        case 101: filename = "ZuSPLASHscreen.jpg"; break;
        case 102: filename = "github.svg"; break;
        case 103: filename = "AtkinsonHyperlegible-Regular.ttf"; break;
        case 104: filename = "AtkinsonHyperlegible-Bold.ttf"; break;
        case 105: filename = "JetBrainsMono-Regular.ttf"; break;
        case 106: filename = "JetBrainsMono-Bold.ttf"; break;
        case 107: filename = "SMALLFROGonPAD.png"; break;
        case 108: filename = "COIN.png"; break;
        case 109: filename = "SKULL.png"; break;
        case 110: filename = "baBallBlue.png"; break;
        case 111: filename = "baBallYellow.png"; break;
        case 112: filename = "baBallRed.png"; break;
        case 113: filename = "baBallGreen.png"; break;
        case 114: filename = "baBallPurple.png"; break;
        case 115: filename = "baBallWhite.png"; break;
        case 116: filename = "baBallOrange.png"; break;
        case 117: filename = "baBallNavy.png"; break;
        case 118: filename = "baBallCyan.png"; break;
        case 119: filename = "baBallBlack.png"; break;
        case 120: filename = "baBallCream.png"; break;
        case 122: filename = "_baSymbol.jpg"; break;
        default: break;
    }
    if (!filename && ((uintptr_t)lpName > 0xFFFFu)) {
        filename = lpName;
    }
    if (!filename) return NULL;

    char exe_dir[1024] = ".";
    ssize_t elen = readlink("/proc/self/exe", exe_dir, sizeof(exe_dir) - 1);
    if (elen > 0) {
        exe_dir[elen] = '\0';
    } else {
        GetModuleFileNameA(NULL, exe_dir, sizeof(exe_dir));
    }
    char *slash = strrchr(exe_dir, '/');
    if (slash) *slash = '\0';
    else strcpy(exe_dir, ".");

    const char *appdir = getenv("APPDIR");
    char cand[10][1280];
    int n_cand = 0;
    if (appdir && appdir[0]) {
        snprintf(cand[n_cand++], 1280, "%s/usr/share/zupather/assets/media/%s", appdir, filename);
        snprintf(cand[n_cand++], 1280, "%s/usr/share/zupather/assets/fonts/%s", appdir, filename);
        snprintf(cand[n_cand++], 1280, "%s/usr/bin/assets/media/%s", appdir, filename);
        snprintf(cand[n_cand++], 1280, "%s/usr/bin/assets/fonts/%s", appdir, filename);
    }
    snprintf(cand[n_cand++], 1280, "%s/assets/media/%s", exe_dir, filename);
    snprintf(cand[n_cand++], 1280, "%s/assets/fonts/%s", exe_dir, filename);
    snprintf(cand[n_cand++], 1280, "%s/../share/zupather/assets/media/%s", exe_dir, filename);
    snprintf(cand[n_cand++], 1280, "%s/../share/zupather/assets/fonts/%s", exe_dir, filename);
    snprintf(cand[n_cand++], 1280, "assets/media/%s", filename);
    snprintf(cand[n_cand++], 1280, "assets/fonts/%s", filename);

    for (int i = 0; i < n_cand; ++i) {
        FILE *f = fopen(cand[i], "rb");
        if (!f) continue;
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (sz > 0) {
            void *buf = malloc((size_t)sz);
            if (buf && fread(buf, 1, (size_t)sz, f) == (size_t)sz) {
                fclose(f);
                if (g_res_cache_count < ZP_MAX_RES_CACHE) {
                    ZP_LinuxResourceEntry *e = &g_res_cache[g_res_cache_count++];
                    e->id = id;
                    e->name = strdup(filename);
                    e->data = buf;
                    e->size = (size_t)sz;
                    return (HRSRC)e;
                }
                free(buf);
            } else {
                if (buf) free(buf);
                fclose(f);
            }
        } else {
            fclose(f);
        }
    }
    return NULL;
}

HGLOBAL LoadResource(HMODULE hModule, HRSRC hResInfo) {
    (void)hModule;
    return (HGLOBAL)hResInfo;
}

LPVOID LockResource(HGLOBAL hResData) {
    if (!hResData) return NULL;
    return ((ZP_LinuxResourceEntry *)hResData)->data;
}

DWORD SizeofResource(HMODULE hModule, HRSRC hResInfo) {
    (void)hModule;
    if (!hResInfo) return 0;
    return (DWORD)((ZP_LinuxResourceEntry *)hResInfo)->size;
}

/* =========================================================================
 * Image Decoding & Encoding via GdkPixbuf (PNG, JPEG, BMP, GIF, ICO, etc.)
 * Output pixel format: 32-bit Premultiplied BGRA (matches Win32 DIB / Cairo)
 * ========================================================================= */
BOOL zp_macos_decode_image_memory(const void *buf, size_t len, int *out_w, int *out_h, uint32_t **out_bgra) {
    if (!buf || len == 0 || !out_w || !out_h || !out_bgra) return FALSE;

    GdkPixbufLoader *loader = gdk_pixbuf_loader_new();
    if (!loader) return FALSE;

    GError *err = NULL;
    if (!gdk_pixbuf_loader_write(loader, (const guchar *)buf, (gsize)len, &err)) {
        if (err) g_error_free(err);
        gdk_pixbuf_loader_close(loader, NULL);
        g_object_unref(loader);
        return FALSE;
    }
    if (!gdk_pixbuf_loader_close(loader, &err)) {
        if (err) g_error_free(err);
        g_object_unref(loader);
        return FALSE;
    }

    GdkPixbuf *pb = gdk_pixbuf_loader_get_pixbuf(loader);
    if (!pb) {
        g_object_unref(loader);
        return FALSE;
    }
    g_object_ref(pb);
    g_object_unref(loader);

    if (!gdk_pixbuf_get_has_alpha(pb)) {
        GdkPixbuf *with_a = gdk_pixbuf_add_alpha(pb, FALSE, 0, 0, 0);
        g_object_unref(pb);
        pb = with_a;
        if (!pb) return FALSE;
    }

    int w = gdk_pixbuf_get_width(pb);
    int h = gdk_pixbuf_get_height(pb);
    int rs = gdk_pixbuf_get_rowstride(pb);
    int nc = gdk_pixbuf_get_n_channels(pb);
    const guchar *src = gdk_pixbuf_get_pixels(pb);
    if (w <= 0 || h <= 0 || nc < 4 || !src) {
        g_object_unref(pb);
        return FALSE;
    }

    uint32_t *bgra = (uint32_t *)malloc((size_t)w * (size_t)h * 4u);
    if (!bgra) {
        g_object_unref(pb);
        return FALSE;
    }

    for (int y = 0; y < h; ++y) {
        const guchar *row = src + y * rs;
        uint32_t *dst = bgra + (size_t)y * (size_t)w;
        for (int x = 0; x < w; ++x) {
            uint32_t r = row[x * nc + 0];
            uint32_t g = row[x * nc + 1];
            uint32_t b = row[x * nc + 2];
            uint32_t a = row[x * nc + 3];
            if (a == 0) {
                dst[x] = 0u;
            } else if (a < 255) {
                r = (r * a + 127u) / 255u;
                g = (g * a + 127u) / 255u;
                b = (b * a + 127u) / 255u;
                dst[x] = (a << 24) | (r << 16) | (g << 8) | b;
            } else {
                dst[x] = (0xFFu << 24) | (r << 16) | (g << 8) | b;
            }
        }
    }

    g_object_unref(pb);
    *out_w = w;
    *out_h = h;
    *out_bgra = bgra;
    return TRUE;
}

BOOL zp_macos_decode_image_file(const char *path, int *out_w, int *out_h, uint32_t **out_bgra) {
    if (!path || !out_w || !out_h || !out_bgra) return FALSE;
    FILE *f = zp_macos_fopen(path, "rb");
    if (!f) return FALSE;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0) {
        fclose(f);
        return FALSE;
    }
    void *buf = malloc((size_t)sz);
    if (!buf) {
        fclose(f);
        return FALSE;
    }
    size_t rd = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    BOOL ok = (rd == (size_t)sz) ? zp_macos_decode_image_memory(buf, rd, out_w, out_h, out_bgra) : FALSE;
    free(buf);
    return ok;
}

static BOOL write_bmp_32(const char *norm_path, int w, int h, const guchar *rgba) {
    FILE *f = fopen(norm_path, "wb");
    if (!f) return FALSE;
    uint32_t pixel_bytes = (uint32_t)w * (uint32_t)h * 4u;
    uint32_t file_size = 54u + pixel_bytes;
    uint8_t hdr[54] = {0};
    hdr[0] = 'B'; hdr[1] = 'M';
    memcpy(hdr + 2, &file_size, 4);
    uint32_t off = 54u;
    memcpy(hdr + 10, &off, 4);
    uint32_t biSize = 40u;
    memcpy(hdr + 14, &biSize, 4);
    int32_t biW = w, biH = h;
    memcpy(hdr + 18, &biW, 4);
    memcpy(hdr + 22, &biH, 4);
    uint16_t planes = 1, bpp = 32;
    memcpy(hdr + 26, &planes, 2);
    memcpy(hdr + 28, &bpp, 2);
    memcpy(hdr + 34, &pixel_bytes, 4);
    fwrite(hdr, 1, 54, f);
    uint8_t *row_buf = (uint8_t *)malloc((size_t)w * 4u);
    if (!row_buf) { fclose(f); return FALSE; }
    for (int y = h - 1; y >= 0; --y) {
        const guchar *src = rgba + (size_t)y * (size_t)w * 4u;
        for (int x = 0; x < w; ++x) {
            row_buf[x * 4 + 0] = src[x * 4 + 2];
            row_buf[x * 4 + 1] = src[x * 4 + 1];
            row_buf[x * 4 + 2] = src[x * 4 + 0];
            row_buf[x * 4 + 3] = src[x * 4 + 3];
        }
        fwrite(row_buf, 1, (size_t)w * 4u, f);
    }
    free(row_buf);
    fclose(f);
    return TRUE;
}

BOOL zp_macos_encode_image_file(const char *path, int w, int h, const uint32_t *bgra, int format_type) {
    if (!path || w <= 0 || h <= 0 || !bgra) return FALSE;
    char norm[1024];
    normalize_path_to_posix(path, norm, sizeof(norm));

    guchar *rgba = (guchar *)malloc((size_t)w * (size_t)h * 4u);
    if (!rgba) return FALSE;

    for (size_t i = 0; i < (size_t)w * (size_t)h; ++i) {
        uint32_t p = bgra[i];
        uint32_t a = (p >> 24) & 0xFFu;
        uint32_t r = (p >> 16) & 0xFFu;
        uint32_t g = (p >> 8) & 0xFFu;
        uint32_t b = p & 0xFFu;
        if (a > 0 && a < 255) {
            r = (r * 255u) / a; if (r > 255u) r = 255u;
            g = (g * 255u) / a; if (g > 255u) g = 255u;
            b = (b * 255u) / a; if (b > 255u) b = 255u;
        }
        rgba[i * 4 + 0] = (guchar)r;
        rgba[i * 4 + 1] = (guchar)g;
        rgba[i * 4 + 2] = (guchar)b;
        rgba[i * 4 + 3] = (guchar)a;
    }

    if (format_type == 2) {
        BOOL ok_bmp = write_bmp_32(norm, w, h, rgba);
        free(rgba);
        return ok_bmp;
    }

    GdkPixbuf *pb = gdk_pixbuf_new_from_data(rgba, GDK_COLORSPACE_RGB, TRUE, 8, w, h, w * 4, NULL, NULL);
    if (!pb) {
        free(rgba);
        return FALSE;
    }

    const char *fmt = "png";
    if (format_type == 1) fmt = "jpeg";
    GError *err = NULL;
    gboolean ok = FALSE;
    if (format_type == 1) {
        ok = gdk_pixbuf_save(pb, norm, "jpeg", &err, "quality", "95", NULL);
    } else {
        ok = gdk_pixbuf_save(pb, norm, fmt, &err, NULL);
    }
    if (err) g_error_free(err);
    g_object_unref(pb);
    free(rgba);
    return ok ? TRUE : FALSE;
}

BOOL zp_macos_pick_folder(HWND hwndParent, char *out_path, size_t max_len) {
    (void)hwndParent;
    if (!out_path || max_len == 0) return FALSE;
    if (!gtk_init_check(NULL, NULL)) return FALSE;

    GtkWidget *dlg = gtk_file_chooser_dialog_new(
        "Select Directory",
        NULL,
        GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER,
        "_Cancel", GTK_RESPONSE_CANCEL,
        "_Select", GTK_RESPONSE_ACCEPT,
        NULL
    );
    BOOL picked = FALSE;
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        char *folder = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        if (folder) {
            strncpy(out_path, folder, max_len - 1);
            out_path[max_len - 1] = '\0';
            g_free(folder);
            picked = TRUE;
        }
    }
    gtk_widget_destroy(dlg);
    while (gtk_events_pending()) gtk_main_iteration();
    return picked;
}

static void linux_resolve_crash_log_path(char *out_path, size_t cap) {
    const char *appimage = getenv("APPIMAGE");
    if (appimage && appimage[0]) {
        snprintf(out_path, cap, "%s", appimage);
        char *sl = strrchr(out_path, '/');
        if (sl) {
            snprintf(sl + 1, cap - (size_t)(sl + 1 - out_path), "error.txt");
            if (access(out_path, F_OK) == 0 ? access(out_path, W_OK) == 0 : true) {
                FILE *probe = fopen(out_path, "a");
                if (probe) { fclose(probe); return; }
            }
        }
    }
    char cwd[512] = {0};
    if (getcwd(cwd, sizeof(cwd) - 16)) {
        snprintf(out_path, cap, "%s/error.txt", cwd);
        FILE *probe = fopen(out_path, "a");
        if (probe) { fclose(probe); return; }
    }
    snprintf(out_path, cap, "/tmp/zupather_error.txt");
}

static void linux_crash_handler(int sig) {
    char log_path[1024] = {0};
    linux_resolve_crash_log_path(log_path, sizeof(log_path));

    FILE *f = fopen(log_path, "w");
    if (f) {
        time_t t = time(NULL);
        struct tm tm_val;
        localtime_r(&t, &tm_val);
        fprintf(f, "=======================================================\n");
        fprintf(f, " ZuPather Linux Crash Diagnostic Log\n");
        fprintf(f, " Session Crashed : %04d-%02d-%02d %02d:%02d:%02d\n",
                tm_val.tm_year + 1900, tm_val.tm_mon + 1, tm_val.tm_mday,
                tm_val.tm_hour, tm_val.tm_min, tm_val.tm_sec);
        fprintf(f, " Signal          : %d (%s)\n", sig, strsignal(sig));
        fprintf(f, "=======================================================\n\n");
        void *callstack[64];
        int frames = backtrace(callstack, 64);
        char **strs = backtrace_symbols(callstack, frames);
        if (strs) {
            fprintf(f, "Stack Backtrace (%d frames):\n", frames);
            for (int i = 0; i < frames; ++i) fprintf(f, "  [%02d] %s\n", i, strs[i]);
            free(strs);
        }
        fflush(f);
        fclose(f);
    }

    const char *appimage = getenv("APPIMAGE");
    const char *exec_bin = (appimage && appimage[0]) ? appimage : "/proc/self/exe";
    pid_t pid = fork();
    if (pid == 0) {
        char *argv_ui[4];
        argv_ui[0] = (char *)"ZuPather";
        argv_ui[1] = (char *)"--crash-report";
        argv_ui[2] = log_path;
        argv_ui[3] = NULL;
        execv(exec_bin, argv_ui);
        execv("/proc/self/exe", argv_ui);
        _exit(127);
    }
    _exit(128 + sig);
}

void zp_macos_install_crash_handler(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = linux_crash_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESETHAND;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    sigaction(SIGABRT, &sa, NULL);
    sigaction(SIGFPE, &sa, NULL);
}

/* =========================================================================
 * Directory Search & Shell File Operations
 * ========================================================================= */
typedef struct {
    DIR *dir;
    char dir_path[1024];
    char pattern[256];
} ZP_FIND_HANDLE;

static BOOL fill_find_data(const char *dir_path, const char *entry_name, LPWIN32_FIND_DATAA lpFindFileData) {
    if (!dir_path || !entry_name || !lpFindFileData) return FALSE;
    memset(lpFindFileData, 0, sizeof(WIN32_FIND_DATAA));
    strncpy(lpFindFileData->cFileName, entry_name, sizeof(lpFindFileData->cFileName) - 1);

    char full_path[1280];
    snprintf(full_path, sizeof(full_path), "%s/%s", dir_path, entry_name);
    struct stat st;
    if (stat(full_path, &st) == 0) {
        if (S_ISDIR(st.st_mode)) lpFindFileData->dwFileAttributes |= FILE_ATTRIBUTE_DIRECTORY;
        lpFindFileData->nFileSizeLow = (DWORD)(st.st_size & 0xFFFFFFFFu);
        lpFindFileData->nFileSizeHigh = (DWORD)(((uint64_t)st.st_size >> 32) & 0xFFFFFFFFu);
    }
    return TRUE;
}

HANDLE FindFirstFileA(LPCSTR lpFileName, LPWIN32_FIND_DATAA lpFindFileData) {
    if (!lpFileName || !lpFindFileData) return INVALID_HANDLE_VALUE;
    char norm[1024];
    normalize_path_to_posix(lpFileName, norm, sizeof(norm));

    char dir_path[1024], pattern[256];
    const char *last_slash = strrchr(norm, '/');
    if (last_slash) {
        size_t dlen = (size_t)(last_slash - norm);
        if (dlen >= sizeof(dir_path)) dlen = sizeof(dir_path) - 1;
        memcpy(dir_path, norm, dlen);
        dir_path[dlen] = '\0';
        strncpy(pattern, last_slash + 1, sizeof(pattern) - 1);
    } else {
        strcpy(dir_path, ".");
        strncpy(pattern, norm, sizeof(pattern) - 1);
    }
    pattern[sizeof(pattern) - 1] = '\0';

    DIR *d = opendir(dir_path[0] ? dir_path : ".");
    if (!d) return INVALID_HANDLE_VALUE;

    ZP_FIND_HANDLE *h = (ZP_FIND_HANDLE *)calloc(1, sizeof(ZP_FIND_HANDLE));
    if (!h) { closedir(d); return INVALID_HANDLE_VALUE; }
    h->dir = d;
    strncpy(h->dir_path, dir_path[0] ? dir_path : ".", sizeof(h->dir_path) - 1);
    strncpy(h->pattern, pattern, sizeof(h->pattern) - 1);

    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        if (strcmp(pattern, "*.*") == 0 || strcmp(pattern, "*") == 0 || fnmatch(pattern, ent->d_name, FNM_CASEFOLD) == 0) {
            fill_find_data(h->dir_path, ent->d_name, lpFindFileData);
            return (HANDLE)h;
        }
    }
    closedir(d);
    free(h);
    return INVALID_HANDLE_VALUE;
}

BOOL FindNextFileA(HANDLE hFindFile, LPWIN32_FIND_DATAA lpFindFileData) {
    if (!hFindFile || hFindFile == INVALID_HANDLE_VALUE || !lpFindFileData) return FALSE;
    ZP_FIND_HANDLE *h = (ZP_FIND_HANDLE *)hFindFile;
    struct dirent *ent;
    while ((ent = readdir(h->dir)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        if (strcmp(h->pattern, "*.*") == 0 || strcmp(h->pattern, "*") == 0 || fnmatch(h->pattern, ent->d_name, FNM_CASEFOLD) == 0) {
            return fill_find_data(h->dir_path, ent->d_name, lpFindFileData);
        }
    }
    return FALSE;
}

BOOL FindClose(HANDLE hFindFile) {
    if (!hFindFile || hFindFile == INVALID_HANDLE_VALUE) return FALSE;
    ZP_FIND_HANDLE *h = (ZP_FIND_HANDLE *)hFindFile;
    if (h->dir) closedir(h->dir);
    free(h);
    return TRUE;
}

static void rm_rf_posix(const char *path) {
    struct stat st;
    if (lstat(path, &st) != 0) return;
    if (S_ISDIR(st.st_mode)) {
        DIR *d = opendir(path);
        if (d) {
            struct dirent *ent;
            while ((ent = readdir(d)) != NULL) {
                if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
                char child[1280];
                snprintf(child, sizeof(child), "%s/%s", path, ent->d_name);
                rm_rf_posix(child);
            }
            closedir(d);
        }
        rmdir(path);
    } else {
        unlink(path);
    }
}

int SHFileOperationA(LPSHFILEOPSTRUCTA lpFileOp) {
    if (!lpFileOp || !lpFileOp->pFrom) return -1;
    if (lpFileOp->wFunc == FO_DELETE) {
        const char *p = lpFileOp->pFrom;
        while (*p) {
            char norm[1024];
            normalize_path_to_posix(p, norm, sizeof(norm));
            rm_rf_posix(norm);
            p += strlen(p) + 1;
        }
    }
    return 0;
}

PIDLIST_ABSOLUTE SHBrowseForFolderA(LPBROWSEINFOA lpbi) {
    (void)lpbi;
    return NULL;
}

BOOL SHGetPathFromIDListA(PIDLIST_ABSOLUTE pidl, LPSTR pszPath) {
    (void)pidl; (void)pszPath;
    return FALSE;
}

void CoTaskMemFree(LPVOID pv) {
    if (pv) free(pv);
}

LPVOID GlobalLock(HGLOBAL hMem) {
    return (LPVOID)hMem;
}

BOOL GlobalUnlock(HGLOBAL hMem) {
    (void)hMem;
    return TRUE;
}

BOOL MessageBeep(UINT uType) {
    (void)uType;
    return TRUE;
}

DWORD GetPrivateProfileStringA(LPCSTR lpAppName, LPCSTR lpKeyName, LPCSTR lpDefault, LPSTR lpReturnedString, DWORD nSize, LPCSTR lpFileName) {
    if (!lpReturnedString || nSize == 0) return 0;
    if (lpDefault) {
        strncpy(lpReturnedString, lpDefault, nSize - 1);
        lpReturnedString[nSize - 1] = '\0';
    } else {
        lpReturnedString[0] = '\0';
    }
    if (!lpFileName || !lpAppName || !lpKeyName) return (DWORD)strlen(lpReturnedString);

    FILE *f = zp_macos_fopen(lpFileName, "r");
    if (!f) return (DWORD)strlen(lpReturnedString);

    char line[1024];
    bool in_section = false;
    char target_section[256];
    snprintf(target_section, sizeof(target_section), "[%s]", lpAppName);

    while (fgets(line, sizeof(line), f)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '[') {
            char *end = strchr(p, ']');
            if (end) {
                size_t len = (size_t)(end - p + 1);
                in_section = (len == strlen(target_section) && strncasecmp(p, target_section, len) == 0);
            } else {
                in_section = false;
            }
            continue;
        }
        if (in_section) {
            char *eq = strchr(p, '=');
            if (eq) {
                *eq = '\0';
                char *k = p;
                char *v = eq + 1;
                while (*k == ' ' || *k == '\t') k++;
                char *kend = k + strlen(k) - 1;
                while (kend >= k && (*kend == ' ' || *kend == '\t' || *kend == '\r' || *kend == '\n')) *kend-- = '\0';
                if (strcasecmp(k, lpKeyName) == 0) {
                    while (*v == ' ' || *v == '\t') v++;
                    char *vend = v + strlen(v) - 1;
                    while (vend >= v && (*vend == '\r' || *vend == '\n' || *vend == ' ' || *vend == '\t')) *vend-- = '\0';
                    strncpy(lpReturnedString, v, nSize - 1);
                    lpReturnedString[nSize - 1] = '\0';
                    fclose(f);
                    return (DWORD)strlen(lpReturnedString);
                }
            }
        }
    }
    fclose(f);
    return (DWORD)strlen(lpReturnedString);
}

UINT GetPrivateProfileIntA(LPCSTR lpAppName, LPCSTR lpKeyName, INT nDefault, LPCSTR lpFileName) {
    char buf[64];
    GetPrivateProfileStringA(lpAppName, lpKeyName, "", buf, sizeof(buf), lpFileName);
    if (buf[0] == '\0') return (UINT)nDefault;
    return (UINT)atoi(buf);
}

BOOL WritePrivateProfileStringA(LPCSTR lpAppName, LPCSTR lpKeyName, LPCSTR lpString, LPCSTR lpFileName) {
    if (!lpFileName || !lpAppName) return FALSE;
    FILE *f = zp_macos_fopen(lpFileName, "r");
    char **lines = NULL;
    int line_count = 0;
    int section_idx = -1;
    int key_idx = -1;

    char target_section[256];
    snprintf(target_section, sizeof(target_section), "[%s]", lpAppName);

    if (f) {
        char buf[1024];
        bool in_sec = false;
        while (fgets(buf, sizeof(buf), f)) {
            lines = (char **)realloc(lines, sizeof(char *) * (size_t)(line_count + 1));
            lines[line_count] = strdup(buf);
            char *p = buf;
            while (*p == ' ' || *p == '\t') p++;
            if (*p == '[') {
                char *end = strchr(p, ']');
                size_t sec_len = end ? (size_t)(end - p + 1) : 0;
                if (end && sec_len == strlen(target_section) && strncasecmp(p, target_section, sec_len) == 0) {
                    in_sec = true;
                    section_idx = line_count;
                } else {
                    in_sec = false;
                }
            } else if (in_sec && lpKeyName) {
                char *eq = strchr(p, '=');
                if (eq) {
                    char kbuf[256];
                    size_t klen = (size_t)(eq - p);
                    if (klen >= sizeof(kbuf)) klen = sizeof(kbuf) - 1;
                    memcpy(kbuf, p, klen);
                    kbuf[klen] = '\0';
                    char *k = kbuf;
                    while (*k == ' ' || *k == '\t') k++;
                    char *kend = k + strlen(k) - 1;
                    while (kend >= k && (*kend == ' ' || *kend == '\t')) *kend-- = '\0';
                    if (strcasecmp(k, lpKeyName) == 0) key_idx = line_count;
                }
            }
            line_count++;
        }
        fclose(f);
    }

    FILE *out = zp_macos_fopen(lpFileName, "w");
    if (!out) {
        for (int i = 0; i < line_count; ++i) free(lines[i]);
        free(lines);
        return FALSE;
    }

    if (section_idx < 0) {
        for (int i = 0; i < line_count; ++i) fputs(lines[i], out);
        if (line_count > 0 && lines[line_count - 1][strlen(lines[line_count - 1]) - 1] != '\n') fputc('\n', out);
        fprintf(out, "[%s]\n", lpAppName);
        if (lpKeyName && lpString) fprintf(out, "%s=%s\n", lpKeyName, lpString);
    } else if (key_idx >= 0) {
        for (int i = 0; i < line_count; ++i) {
            if (i == key_idx) {
                if (lpString) fprintf(out, "%s=%s\n", lpKeyName, lpString);
            } else {
                fputs(lines[i], out);
            }
        }
    } else {
        for (int i = 0; i <= section_idx; ++i) fputs(lines[i], out);
        if (lpKeyName && lpString) fprintf(out, "%s=%s\n", lpKeyName, lpString);
        for (int i = section_idx + 1; i < line_count; ++i) fputs(lines[i], out);
    }

    fclose(out);
    for (int i = 0; i < line_count; ++i) free(lines[i]);
    free(lines);
    return TRUE;
}

#endif /* __linux__ */
