/*
 * inject_fp26_miro.c -- APFS-safe installd FairPlay hook for Redmi K80 Pro (miro).
 *
 * Adapted from GIT-LINCC/nx789j-hakios-ios26 userland/inject_fp26.c (GPL-3.0-or-later),
 * scoped strictly to installd on native APFS /private/var (no HFSX MIFileManager shims):
 *   1. -[MIExecutableBundle validateSinfWithError:] -> allows rewritten Variant B SINF.
 *   2. -[MIInstallableBundle finalizeInstallationWithError:] -> synchronously notifies
 *      redwood_anisetted (POST 127.0.0.1:6969/v1/fairplay/decrypt, fallback atomic req file)
 *      to register the bundle into /dev/hakios_fp before the 80% install spinner completes.
 */
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <mach-o/dyld.h>
#include <netinet/in.h>
#include <objc/message.h>
#include <objc/runtime.h>
#include <poll.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#define RW_FP_APPS_ROOT_PRIV "/private/var/containers/Bundle/Application"
#define RW_FP_APPS_ROOT_VAR  "/var/containers/Bundle/Application"
#define RW_FP_ARMED_MARKER   "/private/var/containers/Bundle/Application/.rw_fpdec_armed"

typedef BOOL (*mi_validate_sinf_fn)(id, SEL, id *);
typedef BOOL (*mi_finalize_fn)(id, SEL, id *);

static mi_validate_sinf_fn g_orig_validate_sinf = NULL;
static mi_finalize_fn g_orig_finalize = NULL;
static int g_validate_hooked = 0;
static int g_finalize_hooked = 0;
static int g_in_add_image_reg = 0;
static uint32_t g_req_seq = 0;
static int g_sinf_bypass_logged = 0;

static void fp26_log(const char *fmt, ...) {
    char body[512];
    va_list ap;
    va_start(ap, fmt);
    int bn = vsnprintf(body, sizeof(body), fmt, ap);
    va_end(ap);
    if (bn <= 0) return;
    char out[600];
    int n = snprintf(out, sizeof(out), "fp26[installd]: %s\n", body);
    if (n > 0) {
        if ((size_t)n >= sizeof(out)) n = (int)sizeof(out) - 1;
        (void)write(STDERR_FILENO, out, (size_t)n);
    }
}

static bool responds_to(id obj, SEL sel) {
    if (obj == nil || sel == NULL) return false;
    return ((BOOL (*)(id, SEL, SEL))objc_msgSend)(obj, sel_registerName("respondsToSelector:"), sel) != NO;
}

static bool has_app_suffix(const char *s, size_t len) {
    if (len < 5) return false;
    const char *e = s + len - 4;
    return e[0] == '.' && (e[1] == 'a' || e[1] == 'A') &&
           (e[2] == 'p' || e[2] == 'P') && (e[3] == 'p' || e[3] == 'P');
}

static bool normalize_app_bundle_path(const char *raw, char *out, size_t cap) {
    if (!raw || !out || cap < 64) return false;
    const char *rel = NULL;
    size_t p1 = strlen(RW_FP_APPS_ROOT_PRIV);
    size_t p2 = strlen(RW_FP_APPS_ROOT_VAR);
    if (strncmp(raw, RW_FP_APPS_ROOT_PRIV, p1) == 0 && raw[p1] == '/') {
        rel = raw + p1 + 1;
    } else if (strncmp(raw, RW_FP_APPS_ROOT_VAR, p2) == 0 && raw[p2] == '/') {
        rel = raw + p2 + 1;
    } else {
        return false;
    }
    const char *slash = strchr(rel, '/');
    if (!slash || slash == rel) return false;
    const char *app = slash + 1;
    size_t alen = strlen(app);
    while (alen > 0 && app[alen - 1] == '/') alen--;
    if (alen < 5 || memchr(app, '/', alen) != NULL || !has_app_suffix(app, alen)) {
        return false;
    }
    size_t uuid_len = (size_t)(slash - rel);
    int n = snprintf(out, cap, "%s/%.*s/%.*s", RW_FP_APPS_ROOT_PRIV, (int)uuid_len, rel, (int)alen, app);
    return n > 0 && (size_t)n < cap;
}

static const char *url_fsrep(id url) {
    if (url == nil) return NULL;
    SEL sel_fs = sel_registerName("fileSystemRepresentation");
    if (responds_to(url, sel_fs)) {
        return ((const char *(*)(id, SEL))objc_msgSend)(url, sel_fs);
    }
    SEL sel_path = sel_registerName("path");
    SEL sel_utf8 = sel_registerName("UTF8String");
    if (responds_to(url, sel_path)) {
        id p = ((id (*)(id, SEL))objc_msgSend)(url, sel_path);
        if (p != nil && responds_to(p, sel_utf8)) {
            return ((const char *(*)(id, SEL))objc_msgSend)(p, sel_utf8);
        }
    }
    return NULL;
}

static bool find_app_in_container_dir(const char *container_path, char *out, size_t cap) {
    if (!container_path || container_path[0] != '/') return false;
    int dfd = open(container_path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dfd < 0) return false;
    DIR *d = fdopendir(dfd);
    if (!d) { close(dfd); return false; }
    struct dirent *de;
    bool found = false;
    while ((de = readdir(d)) != NULL) {
        size_t nl = strlen(de->d_name);
        if (de->d_name[0] == '.' || !has_app_suffix(de->d_name, nl)) continue;
        char cand[1024];
        int n = snprintf(cand, sizeof(cand), "%s/%s", container_path, de->d_name);
        if (n > 0 && (size_t)n < sizeof(cand) && normalize_app_bundle_path(cand, out, cap)) {
            found = true;
            break;
        }
    }
    closedir(d);
    return found;
}

static bool resolve_live_bundle_path(id installable, char *out, size_t cap) {
    SEL sel_bc = sel_registerName("bundleContainer");
    SEL sel_bun = sel_registerName("bundle");
    SEL sel_burl = sel_registerName("bundleURL");
    SEL sel_curl = sel_registerName("containerURL");
    SEL sel_je = sel_registerName("journalEntry");

    id bc = responds_to(installable, sel_bc) ? ((id (*)(id, SEL))objc_msgSend)(installable, sel_bc) : nil;
    if (bc != nil && responds_to(bc, sel_bun)) {
        id b = ((id (*)(id, SEL))objc_msgSend)(bc, sel_bun);
        if (b != nil && responds_to(b, sel_burl)) {
            const char *p = url_fsrep(((id (*)(id, SEL))objc_msgSend)(b, sel_burl));
            if (p && normalize_app_bundle_path(p, out, cap)) return true;
        }
    }
    if (responds_to(installable, sel_bun)) {
        id b = ((id (*)(id, SEL))objc_msgSend)(installable, sel_bun);
        if (b != nil && responds_to(b, sel_burl)) {
            const char *p = url_fsrep(((id (*)(id, SEL))objc_msgSend)(b, sel_burl));
            if (p && normalize_app_bundle_path(p, out, cap)) return true;
        }
    }
    if (bc != nil && responds_to(bc, sel_curl)) {
        const char *cp = url_fsrep(((id (*)(id, SEL))objc_msgSend)(bc, sel_curl));
        if (find_app_in_container_dir(cp, out, cap)) return true;
    }
    if (responds_to(installable, sel_je)) {
        id je = ((id (*)(id, SEL))objc_msgSend)(installable, sel_je);
        if (je != nil && responds_to(je, sel_bc)) {
            id jbc = ((id (*)(id, SEL))objc_msgSend)(je, sel_bc);
            if (jbc != nil && responds_to(jbc, sel_curl)) {
                const char *cp = url_fsrep(((id (*)(id, SEL))objc_msgSend)(jbc, sel_curl));
                if (find_app_in_container_dir(cp, out, cap)) return true;
            }
        }
    }
    return false;
}

static bool try_http_decrypt(const char *bundle_path) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return false;
    (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0) (void)fcntl(fd, F_SETFL, fl | O_NONBLOCK);

    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(6969);
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    int rc = connect(fd, (struct sockaddr *)&sa, sizeof(sa));
    if (rc < 0 && errno != EINPROGRESS) { close(fd); return false; }
    if (rc < 0) {
        struct pollfd pfd = { fd, POLLOUT, 0 };
        int pr = poll(&pfd, 1, 1500);
        int soerr = 0;
        socklen_t slen = sizeof(soerr);
        if (pr <= 0 || getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &slen) != 0 || soerr != 0) {
            close(fd);
            return false;
        }
    }
    if (fl >= 0) (void)fcntl(fd, F_SETFL, fl & ~O_NONBLOCK);
    struct timeval stv = { 5, 0 }, rtv = { 45, 0 };
    (void)setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &stv, sizeof(stv));
    (void)setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &rtv, sizeof(rtv));

    size_t blen = strlen(bundle_path);
    char req[1408];
    int rlen = snprintf(req, sizeof(req),
        "POST /v1/fairplay/decrypt HTTP/1.1\r\n"
        "Host: 127.0.0.1:6969\r\n"
        "Content-Type: text/plain\r\n"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n\r\n%s",
        blen, bundle_path);
    if (rlen <= 0 || (size_t)rlen >= sizeof(req)) { close(fd); return false; }

    size_t off = 0;
    while (off < (size_t)rlen) {
        ssize_t nw = send(fd, req + off, (size_t)rlen - off, 0);
        if (nw < 0 && errno == EINTR) continue;
        if (nw <= 0) { close(fd); return false; }
        off += (size_t)nw;
    }

    char resp[512];
    size_t got = 0;
    for (;;) {
        ssize_t nr = recv(fd, resp + got, sizeof(resp) - 1 - got, 0);
        if (nr < 0 && errno == EINTR) continue;
        if (nr <= 0) break;
        got += (size_t)nr;
        if (got >= sizeof(resp) - 1) {
            char drain[256];
            while (recv(fd, drain, sizeof(drain), 0) > 0) {}
            break;
        }
    }
    close(fd);
    resp[got] = '\0';
    return got >= 12 && strncmp(resp, "HTTP/1.", 7) == 0 && strstr(resp, " 200 ") != NULL;
}

static void sync_decrypt_bundle(const char *bundle_path) {
    if (!bundle_path || !bundle_path[0]) return;
    if (try_http_decrypt(bundle_path)) {
        fp26_log("HTTP /v1/fairplay/decrypt OK for %s", bundle_path);
        return;
    }
    char tmp_path[192], req_path[192];
    uint32_t seq = __atomic_fetch_add(&g_req_seq, 1u, __ATOMIC_RELAXED) + 1u;
    int tn = snprintf(tmp_path, sizeof(tmp_path), "%s/.rw_fpdec_tmp_%d_%u", RW_FP_APPS_ROOT_PRIV, (int)getpid(), seq);
    int rn = snprintf(req_path, sizeof(req_path), "%s/.rw_fpdec_req_%d_%u", RW_FP_APPS_ROOT_PRIV, (int)getpid(), seq);
    if (tn <= 0 || (size_t)tn >= sizeof(tmp_path) || rn <= 0 || (size_t)rn >= sizeof(req_path)) return;

    int fd = open(tmp_path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0) return;
    size_t blen = strlen(bundle_path);
    bool ok = (write(fd, bundle_path, blen) == (ssize_t)blen) && (write(fd, "\n", 1) == 1);
    (void)fchmod(fd, 0644);
    if (close(fd) != 0) ok = false;
    if (!ok || rename(tmp_path, req_path) != 0) {
        (void)unlink(tmp_path);
        return;
    }
    fp26_log("queued req file for %s", bundle_path);
    for (unsigned step = 0; step < 900; step++) {
        if (access(req_path, F_OK) != 0) {
            fp26_log("req file completed for %s", bundle_path);
            return;
        }
        (void)usleep(50000);
    }
    (void)unlink(req_path);
    fp26_log("req file timed out for %s", bundle_path);
}

static BOOL hook_validate_sinf(id self, SEL _cmd, id *err) {
    mi_validate_sinf_fn orig = __atomic_load_n(&g_orig_validate_sinf, __ATOMIC_ACQUIRE);
    if (!orig) return YES;
    id localErr = nil;
    BOOL ok = orig(self, _cmd, err ? err : &localErr);
    if (ok) return YES;
    if (err) *err = nil;
    if (__atomic_fetch_add(&g_sinf_bypass_logged, 1, __ATOMIC_RELAXED) < 10) {
        fp26_log("validateSinfWithError: bypassed failure -> YES");
    }
    return YES;
}

static BOOL hook_finalize_install(id self, SEL _cmd, id *err) {
    mi_finalize_fn orig = __atomic_load_n(&g_orig_finalize, __ATOMIC_ACQUIRE);
    if (!orig) return NO;
    BOOL ok = orig(self, _cmd, err);
    if (!ok || self == nil) return ok;

    SEL sel_ph = sel_registerName("isPlaceholderInstall");
    if (responds_to(self, sel_ph) && ((BOOL (*)(id, SEL))objc_msgSend)(self, sel_ph) != NO) {
        return YES;
    }
    if (access(RW_FP_ARMED_MARKER, F_OK) != 0) {
        return YES;
    }
    char bundle_path[1024];
    if (!resolve_live_bundle_path(self, bundle_path, sizeof(bundle_path))) {
        return YES;
    }
    char sc_dir[1056];
    int sn = snprintf(sc_dir, sizeof(sc_dir), "%s/SC_Info", bundle_path);
    struct stat scst;
    if (sn <= 0 || (size_t)sn >= sizeof(sc_dir) || stat(sc_dir, &scst) != 0 || !S_ISDIR(scst.st_mode)) {
        return YES;
    }
    sync_decrypt_bundle(bundle_path);
    return YES;
}

static bool try_install_hooks(void) {
    if (__atomic_load_n(&g_validate_hooked, __ATOMIC_ACQUIRE) == 0) {
        Class eb = objc_getClass("MIExecutableBundle");
        Method m = eb ? class_getInstanceMethod(eb, sel_registerName("validateSinfWithError:")) : NULL;
        if (m) {
            int expect = 0;
            if (__atomic_compare_exchange_n(&g_validate_hooked, &expect, 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                __atomic_store_n(&g_orig_validate_sinf, (mi_validate_sinf_fn)method_getImplementation(m), __ATOMIC_RELEASE);
                (void)method_setImplementation(m, (IMP)hook_validate_sinf);
                fp26_log("hooked MIExecutableBundle.validateSinfWithError:");
            }
        }
    }
    if (__atomic_load_n(&g_finalize_hooked, __ATOMIC_ACQUIRE) == 0) {
        Class ib = objc_getClass("MIInstallableBundle");
        Method m = ib ? class_getInstanceMethod(ib, sel_registerName("finalizeInstallationWithError:")) : NULL;
        if (m) {
            int expect = 0;
            if (__atomic_compare_exchange_n(&g_finalize_hooked, &expect, 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                __atomic_store_n(&g_orig_finalize, (mi_finalize_fn)method_getImplementation(m), __ATOMIC_RELEASE);
                (void)method_setImplementation(m, (IMP)hook_finalize_install);
                fp26_log("hooked MIInstallableBundle.finalizeInstallationWithError:");
            }
        }
    }
    return __atomic_load_n(&g_validate_hooked, __ATOMIC_ACQUIRE) != 0 &&
           __atomic_load_n(&g_finalize_hooked, __ATOMIC_ACQUIRE) != 0;
}

static void on_image_added(const struct mach_header *mh, intptr_t slide) {
    (void)mh; (void)slide;
    if (__atomic_load_n(&g_in_add_image_reg, __ATOMIC_ACQUIRE)) return;
    if (__atomic_load_n(&g_validate_hooked, __ATOMIC_ACQUIRE) &&
        __atomic_load_n(&g_finalize_hooked, __ATOMIC_ACQUIRE)) return;
    (void)try_install_hooks();
}

__attribute__((constructor))
static void fp26_miro_init(void) {
    const char *prog = getprogname();
    if (!prog || strcmp(prog, "installd") != 0) return;
    fp26_log("init pid=%d (APFS-safe FairPlay SINF + finalize hook)", getpid());
    if (try_install_hooks()) return;
    __atomic_store_n(&g_in_add_image_reg, 1, __ATOMIC_RELEASE);
    _dyld_register_func_for_add_image(on_image_added);
    __atomic_store_n(&g_in_add_image_reg, 0, __ATOMIC_RELEASE);
    (void)try_install_hooks();
}
