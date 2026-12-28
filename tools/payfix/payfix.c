#include <dispatch/dispatch.h>
typedef unsigned long size_t;
extern int open(const char *path, int flags, ...);
extern long write(int fd, const void *buf, size_t len);
extern int close(int fd);
extern int snprintf(char *buf, size_t n, const char *fmt, ...);
extern unsigned long time(unsigned long *t);
extern int usleep(unsigned int us);
extern void *objc_getClass(const char *name);
extern void *object_getClass(void *obj);
extern const char *class_getName(void *cls);
extern void *class_getInstanceMethod(void *cls, void *sel);
extern void *method_getImplementation(void *m);
extern void *method_setImplementation(void *m, void *imp);
extern void *class_copyMethodList(void *cls, unsigned int *outCount);
extern void *method_getName(void *m);
extern const char *sel_getName(void *sel);
extern const char *method_getTypeEncoding(void *m);
extern void *sel_registerName(const char *name);
extern void *objc_msgSend(void *self, void *op, ...);
extern void free(void *p);
extern char *strstr(const char *haystack, const char *needle);
extern char *strchr(const char *s, int c);
extern int getpid(void);
extern void _dyld_register_func_for_add_image(void (*func)(const void *mh, long vmaddr_slide));
extern int unlink(const char *path);
extern int access(const char *path, int mode);
extern int rename(const char *oldpath, const char *newpath);
extern int chmod(const char *path, int mode);
extern void *dlopen(const char *path, int mode);
extern char *dlerror(void);
extern size_t strlen(const char *s);
extern int strncmp(const char *a, const char *b, size_t n);

static void plog(const char *s) {
    int fd = open("/private/var/tmp/payfix.log", 0x209 /*O_WRONLY|O_APPEND|O_CREAT*/, 0666);
    if (fd >= 0) {
        chmod("/private/var/tmp/payfix.log", 0666);
        long n = 0; while (s && s[n]) n++;
        if (n) write(fd, s, n);
        close(fd);
    }
}

static int sel_ok(void *obj, const char *name) {
    if (!obj) return 0;
    void *sel = sel_registerName(name);
    void *resp = sel_registerName("respondsToSelector:");
    return ((char (*)(void *, void *, void *))objc_msgSend)(obj, resp, sel) ? 1 : 0;
}

static void *make_nsstr(const char *s) {
    if (!s) s = "";
    return ((void *(*)(void *, void *, const char *))objc_msgSend)(objc_getClass("NSString"),
        sel_registerName("stringWithUTF8String:"), s);
}

static void dump_class(const char *name) {
    void *cls = objc_getClass(name);
    char buf[512];
    snprintf(buf, sizeof(buf), "=== CLASS %s %s\n", name, cls ? "FOUND" : "NOTFOUND");
    plog(buf);
    if (!cls) return;
    unsigned int n = 0;
    void **ms = (void **)class_copyMethodList(cls, &n);
    snprintf(buf, sizeof(buf), "methods %u\n", n); plog(buf);
    for (unsigned int i = 0; ms && i < n; i++) {
        const char *sel = sel_getName(method_getName(ms[i]));
        const char *enc = method_getTypeEncoding(ms[i]);
        snprintf(buf, sizeof(buf), "  %s | %s\n", sel ? sel : "(null)", enc ? enc : "");
        plog(buf);
    }
    if (ms) free(ms);
}

static void *orig_encode_request = 0;
static void *orig_finance_init = 0;
static void *orig_present_sheet = 0;
static void *orig_will_finish = 0;
static void *orig_did_finish = 0;
static volatile int g_prompt_active = 0;
static void *g_purchase_info = 0;
static void *g_auth_results = 0;
static volatile int g_auth_done = 0;
static volatile int g_auth_ok = 0;
static int g_auth_err_code = 0;
static char g_auth_err_domain[96] = "";
static char g_auth_err_desc[384] = "";

static char g_cancel[64] = "取消";
static char g_ok[64] = "好";
static char g_title[256] = "使用 Apple 账户登录";
static char g_body[2048] = "";

static void copy_nsstring_raw(void *obj, char *out, size_t n) {
    if (!out || n == 0) return;
    out[0] = 0;
    if (!obj || !sel_ok(obj, "UTF8String")) return;
    const char *s = ((const char *(*)(void *, void *))objc_msgSend)(obj, sel_registerName("UTF8String"));
    if (!s) return;
    size_t i = 0;
    while (s[i] && i + 1 < n) { out[i] = s[i]; i++; }
    out[i] = 0;
}

static void get_apple_id(char *out, size_t n) {
    if (!out || n == 0) return;
    out[0] = 0;
    if (!g_purchase_info) return;
    void *targets[2];
    targets[0] = sel_ok(g_purchase_info, "account")
        ? ((void *(*)(void *, void *))objc_msgSend)(g_purchase_info, sel_registerName("account")) : 0;
    targets[1] = g_purchase_info;
    const char *names[] = {"username", "accountName", "appleID", "appleId", "dsid"};
    for (int t = 0; t < 2; t++) {
        if (!targets[t]) continue;
        for (int i = 0; i < 5; i++) {
            if (sel_ok(targets[t], names[i])) {
                void *v = ((void *(*)(void *, void *))objc_msgSend)(targets[t], sel_registerName(names[i]));
                if (v) {
                    copy_nsstring_raw(v, out, n);
                    if (out[0]) return;
                }
            }
        }
    }
    /* Fallback: Accounts framework, appstored holds com.apple.private.accounts.allaccounts */
    dlopen("/System/Library/Frameworks/Accounts.framework/Accounts", 2);
    void *storecls = objc_getClass("ACAccountStore");
    if (storecls) {
        void *store = ((void *(*)(void *, void *))objc_msgSend)(storecls, sel_registerName("defaultStore"));
        const char *typeids[] = {"com.apple.account.AppleAccount", "com.apple.account.iTunesStore"};
        for (int ti = 0; ti < 2 && store; ti++) {
            void *type = ((void *(*)(void *, void *, void *))objc_msgSend)(store,
                sel_registerName("accountTypeWithAccountTypeIdentifier:"), make_nsstr(typeids[ti]));
            if (!type) continue;
            void *accts = ((void *(*)(void *, void *, void *))objc_msgSend)(store,
                sel_registerName("accountsWithAccountType:"), type);
            if (!accts || !sel_ok(accts, "count")) continue;
            unsigned long cnt = ((unsigned long (*)(void *, void *))objc_msgSend)(accts, sel_registerName("count"));
            for (unsigned long i = 0; i < cnt && i < 4; i++) {
                void *acct = ((void *(*)(void *, void *, unsigned long))objc_msgSend)(accts,
                    sel_registerName("objectAtIndex:"), i);
                if (!acct) continue;
                for (int k = 0; k < 5; k++) {
                    if (sel_ok(acct, names[k])) {
                        void *v = ((void *(*)(void *, void *))objc_msgSend)(acct, sel_registerName(names[k]));
                        if (v) {
                            copy_nsstring_raw(v, out, n);
                            if (out[0]) return;
                        }
                    }
                }
            }
        }
    }
}

static int match_at(const char *s, const char *lit) {
    size_t n = strlen(lit);
    return strncmp(s, lit, n) == 0;
}

static void clean_text(const char *in, char *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = 0;
    if (!in) return;
    char appleid[256];
    get_apple_id(appleid, sizeof(appleid));
    if (!appleid[0]) snprintf(appleid, sizeof(appleid), "Apple 账户");
    size_t j = 0;
    for (size_t i = 0; in[i] && j + 1 < cap; ) {
        if (match_at(in + i, "%%appleId%%") || match_at(in + i, "%%appleID%%") || match_at(in + i, "%%appleid%%")) {
            size_t l = 11;
            for (size_t k = 0; k < strlen(appleid) && j + 1 < cap; k++) out[j++] = appleid[k];
            i += l;
        } else if (match_at(in + i, "%%appleId%%")) {
            i += 11;
        } else if (strncmp(in + i, "%%image_", 8) == 0) {
            const char *end = strstr(in + i + 8, "%%");
            if (end) i = (size_t)(end - in) + 2;
            else { out[j++] = in[i++]; }
        } else if (strncmp(in + i, "%image_", 7) == 0) {
            const char *end = strchr(in + i + 7, '%');
            if (end) i = (size_t)(end - in) + 1;
            else { out[j++] = in[i++]; }
        } else if (match_at(in + i, "%appleId%") || match_at(in + i, "%appleID%")) {
            size_t l = 9;
            for (size_t k = 0; k < strlen(appleid) && j + 1 < cap; k++) out[j++] = appleid[k];
            i += l;
        } else {
            out[j++] = in[i++];
        }
    }
    out[j] = 0;
}

static void copy_nsstring(void *obj, char *out, size_t n) {
    char raw[1536];
    copy_nsstring_raw(obj, raw, sizeof(raw));
    clean_text(raw, out, n);
}

static void append_body(const char *s) {
    if (!s || !*s) return;
    size_t l = 0; while (g_body[l]) l++;
    size_t sl = 0; while (s[sl]) sl++;
    if (l + sl + 2 >= sizeof(g_body)) return;
    if (l) g_body[l++] = '\n';
    for (size_t i = 0; i < sl; i++) g_body[l++] = s[i];
    g_body[l] = 0;
}

static void *hook_finance_init(void *self, void *cmd, void *dict, int a, int b, int c, void *taskInfo) {
    void *newdict = dict;
    if (dict) {
        void *objSel = sel_registerName("objectForKey:");
        void *mcopySel = sel_registerName("mutableCopy");
        void *setSel = sel_registerName("setObject:forKey:");
        void *nscls = objc_getClass("NSString");
        void *dialog = ((void *(*)(void *, void *, void *))objc_msgSend)(dict, objSel, make_nsstr("dialog"));
        if (dialog) {
            char tmp[1024];
            copy_nsstring(((void *(*)(void *, void *, void *))objc_msgSend)(dialog, objSel, make_nsstr("cancelButtonString")), g_cancel, sizeof(g_cancel));
            copy_nsstring(((void *(*)(void *, void *, void *))objc_msgSend)(dialog, objSel, make_nsstr("okButtonString")), g_ok, sizeof(g_ok));
            void *message = ((void *(*)(void *, void *, void *))objc_msgSend)(dialog, objSel, make_nsstr("message"));
            void *explanation = ((void *(*)(void *, void *, void *))objc_msgSend)(dialog, objSel, make_nsstr("explanation"));
            void *psi = ((void *(*)(void *, void *, void *))objc_msgSend)(dialog, objSel, make_nsstr("paymentSheetInfo"));
            g_body[0] = 0;
            if (message) {
                copy_nsstring(message, g_title, sizeof(g_title));
                if (!g_title[0]) snprintf(g_title, sizeof(g_title), "使用 Apple 账户登录");
            }
            if (explanation) { copy_nsstring(explanation, tmp, sizeof(tmp)); append_body(tmp); }
            if (psi) {
                void *ptitle = ((void *(*)(void *, void *, void *))objc_msgSend)(psi, objSel, make_nsstr("title"));
                if (ptitle) {
                    copy_nsstring(((void *(*)(void *, void *, void *))objc_msgSend)(ptitle, objSel, make_nsstr("value")), tmp, sizeof(tmp));
                    append_body(tmp);
                }
                void *salable = ((void *(*)(void *, void *, void *))objc_msgSend)(psi, objSel, make_nsstr("salableInfo"));
                if (salable && sel_ok(salable, "count") && sel_ok(salable, "objectAtIndex:")) {
                    unsigned long cnt = ((unsigned long (*)(void *, void *))objc_msgSend)(salable, sel_registerName("count"));
                    for (unsigned long i = 0; i < cnt && i < 8; i++) {
                        void *it = ((void *(*)(void *, void *, unsigned long))objc_msgSend)(salable, sel_registerName("objectAtIndex:"), i);
                        copy_nsstring(it, tmp, sizeof(tmp)); append_body(tmp);
                    }
                }
                void *flex = ((void *(*)(void *, void *, void *))objc_msgSend)(psi, objSel, make_nsstr("flexList"));
                if (flex && sel_ok(flex, "count") && sel_ok(flex, "objectAtIndex:")) {
                    unsigned long cnt = ((unsigned long (*)(void *, void *))objc_msgSend)(flex, sel_registerName("count"));
                    for (unsigned long i = 0; i < cnt && i < 8; i++) {
                        void *it = ((void *(*)(void *, void *, unsigned long))objc_msgSend)(flex, sel_registerName("objectAtIndex:"), i);
                        if (!it) continue;
                        void *val = ((void *(*)(void *, void *, void *))objc_msgSend)(it, objSel, make_nsstr("value"));
                        copy_nsstring(val, tmp, sizeof(tmp)); append_body(tmp);
                    }
                }
            }
            plog("captured apple dialog title="); plog(g_title); plog("\n");
            plog("apple dialog body="); plog(g_body); plog("\n");
            void *mdict = sel_ok(dict, "mutableCopy") ? ((void *(*)(void *, void *))objc_msgSend)(dict, mcopySel) : 0;
            void *mdialog = (mdict && sel_ok(dialog, "mutableCopy")) ? ((void *(*)(void *, void *))objc_msgSend)(dialog, mcopySel) : 0;
            void *okaction = mdialog ? ((void *(*)(void *, void *, void *))objc_msgSend)(mdialog, objSel, make_nsstr("okButtonAction")) : 0;
            if (okaction) {
                void *mok = sel_ok(okaction, "mutableCopy") ? ((void *(*)(void *, void *))objc_msgSend)(okaction, mcopySel) : 0;
                void *bpstr = mok ? ((void *(*)(void *, void *, void *))objc_msgSend)(mok, objSel, make_nsstr("buyParams")) : 0;
                if (bpstr && sel_ok(bpstr, "UTF8String")) {
                    const char *bps = ((const char *(*)(void *, void *))objc_msgSend)(bpstr, sel_registerName("UTF8String"));
                    if (bps) {
                        char nb[8192];
                        unsigned long t = time(0);
                        snprintf(nb, sizeof(nb), "%s&hasBeenAuthedForBuy=true&hasConfirmedPaymentSheet=true&confirmedPaymentUUID=%08lx-5d01-4bd6-90aa-%012lx",
                                 bps, (t & 0xffffffffUL), ((t * 2654435761UL) & 0xffffffffffffUL));
                        void *ns = make_nsstr(nb);
                        if (ns) {
                            ((void (*)(void *, void *, void *, void *))objc_msgSend)(mok, setSel, ns, make_nsstr("buyParams"));
                            ((void (*)(void *, void *, void *, void *))objc_msgSend)(mdialog, setSel, mok, make_nsstr("okButtonAction"));
                            ((void (*)(void *, void *, void *, void *))objc_msgSend)(mdict, setSel, mdialog, make_nsstr("dialog"));
                            newdict = mdict;
                            plog("appended flags to apple dialog okButtonAction.buyParams\n");
                        }
                    }
                }
            }
        }
    }
    if (orig_finance_init) {
        return ((void *(*)(void *, void *, void *, int, int, int, void *))orig_finance_init)(self, cmd, newdict, a, b, c, taskInfo);
    }
    return 0;
}

static void run_authkit_authenticate(const char *appleid, const char *password) {
    g_auth_done = 0;
    g_auth_ok = 0;
    g_auth_results = 0;
    g_auth_err_code = 0;
    g_auth_err_domain[0] = 0;
    g_auth_err_desc[0] = 0;
    void *ak = dlopen("/System/Library/PrivateFrameworks/AuthKit.framework/AuthKit", 2);
    plog(ak ? "authkit dlopen ok\n" : "authkit dlopen failed\n");
    void *ctxcls = objc_getClass("AKAppleIDAuthenticationCommandLineContext");
    const char *ctxname = "AKAppleIDAuthenticationCommandLineContext";
    if (!ctxcls) { ctxcls = objc_getClass("AKAppleIDAuthenticationContext"); ctxname = "AKAppleIDAuthenticationContext"; }
    void *ctlcls = objc_getClass("AKAppleIDAuthenticationController");
    if (!ctxcls || !ctlcls) {
        plog("authkit classes unavailable\n");
        g_auth_done = 1;
        return;
    }
    plog("authkit context class="); plog(ctxname); plog("\n");
    void *ctx = ((void *(*)(void *, void *))objc_msgSend)(
        ((void *(*)(void *, void *))objc_msgSend)(ctxcls, sel_registerName("alloc")),
        sel_registerName("init"));
    void *ctl = ((void *(*)(void *, void *))objc_msgSend)(
        ((void *(*)(void *, void *))objc_msgSend)(ctlcls, sel_registerName("alloc")),
        sel_registerName("init"));
    if (!ctx || !ctl) {
        plog("authkit alloc failed\n");
        g_auth_done = 1;
        return;
    }
    if (sel_ok(ctx, "setUsername:")) {
        ((void (*)(void *, void *, void *))objc_msgSend)(ctx, sel_registerName("setUsername:"), make_nsstr(appleid));
    }
    const char *pwsetters[] = {"_setPassword:", "setPassword:", "setRawPassword:"};
    int pwset = 0;
    for (int i = 0; i < 3; i++) {
        if (sel_ok(ctx, pwsetters[i])) {
            ((void (*)(void *, void *, void *))objc_msgSend)(ctx, sel_registerName(pwsetters[i]), make_nsstr(password));
            plog("authkit password set\n");
            pwset = 1;
            break;
        }
    }
    if (!pwset) plog("authkit no password setter\n");
    if (sel_ok(ctx, "setReason:")) {
        ((void (*)(void *, void *, void *))objc_msgSend)(ctx, sel_registerName("setReason:"), make_nsstr("App Store purchase authorization"));
    }
    if (sel_ok(ctx, "setPromptStyle:")) {
        ((void (*)(void *, void *, long))objc_msgSend)(ctx, sel_registerName("setPromptStyle:"), 1);
        plog("authkit promptStyle set\n");
    }
    if (!sel_ok(ctl, "authenticateWithContext:completion:")) {
        plog("authkit authenticate method missing\n");
        g_auth_done = 1;
        return;
    }
    void (^completion)(void *, void *) = ^(void *results, void *error) {
        if (results) ((void *(*)(void *, void *))objc_msgSend)(results, sel_registerName("retain"));
        if (error) ((void *(*)(void *, void *))objc_msgSend)(error, sel_registerName("retain"));
        g_auth_results = results;
        if (error) {
            if (sel_ok(error, "domain")) {
                void *d = ((void *(*)(void *, void *))objc_msgSend)(error, sel_registerName("domain"));
                copy_nsstring_raw(d, g_auth_err_domain, sizeof(g_auth_err_domain));
            }
            if (sel_ok(error, "code")) {
                g_auth_err_code = (int)((long (*)(void *, void *))objc_msgSend)(error, sel_registerName("code"));
            }
            if (sel_ok(error, "localizedDescription")) {
                void *d = ((void *(*)(void *, void *))objc_msgSend)(error, sel_registerName("localizedDescription"));
                copy_nsstring_raw(d, g_auth_err_desc, sizeof(g_auth_err_desc));
            }
        }
        __atomic_store_n(&g_auth_ok, (results != 0 && error == 0) ? 1 : 0, __ATOMIC_RELEASE);
        __atomic_store_n(&g_auth_done, 1, __ATOMIC_RELEASE);
    };
    void *cbptr = *(void **)&completion;
    ((void (*)(void *, void *, void *, void *))objc_msgSend)(ctl, sel_registerName("authenticateWithContext:completion:"), ctx, cbptr);
    for (int i = 0; i < 1200 && !__atomic_load_n(&g_auth_done, __ATOMIC_ACQUIRE); i++) {
        usleep(100000);
    }
    if (!__atomic_load_n(&g_auth_done, __ATOMIC_ACQUIRE)) {
        plog("authkit timed out\n");
    } else if (__atomic_load_n(&g_auth_ok, __ATOMIC_ACQUIRE)) {
        plog("authkit auth success\n");
    } else {
        char eb[512];
        snprintf(eb, sizeof(eb), "authkit auth failed domain=%s code=%d desc=%s\n", g_auth_err_domain, g_auth_err_code, g_auth_err_desc);
        plog(eb);
    }
}

static void hook_will_finish(void *self, void *cmd, void *controller, void *error) {
    plog("willFinishWithError intercepted active="); plog(g_prompt_active ? "1\n" : "0\n");
    if (g_prompt_active) { plog("suppressed presentation failure\n"); return; }
    if (orig_will_finish) ((void (*)(void *, void *, void *, void *))orig_will_finish)(self, cmd, controller, error);
}

static void hook_did_finish(void *self, void *cmd, void *controller) {
    plog("didFinish intercepted active="); plog(g_prompt_active ? "1\n" : "0\n");
    if (g_prompt_active) { plog("suppressed didFinish\n"); return; }
    if (orig_did_finish) ((void (*)(void *, void *, void *))orig_did_finish)(self, cmd, controller);
}

static void *hook_present_sheet(void *self, void *cmd, void *request) {
    plog("present sheet intercepted; running original setup then prompt\n");
    void *orig_ret = 0;
    g_prompt_active = 1;
    if (orig_present_sheet) {
        orig_ret = ((void *(*)(void *, void *, void *))orig_present_sheet)(self, cmd, request);
        plog("original present returned\n");
        if (orig_ret) {
            plog("orig present ret class="); plog(class_getName(object_getClass(orig_ret))); plog("\n");
        }
    }
    char req[4096];
    snprintf(req, sizeof(req), "%s\n%s\n%s\n%s\n", g_cancel, g_ok, g_title, g_body);
    int rf = open("/private/var/tmp/hakios_prompt_req.tmp", 0x241, 0644);
    if (rf >= 0) {
        size_t rn = 0; while (req[rn]) rn++;
        write(rf, req, rn); close(rf);
        rename("/private/var/tmp/hakios_prompt_req.tmp", "/private/var/tmp/hakios_prompt_req");
        unlink("/private/var/tmp/hakios_prompt_resp");
        plog("prompt waiting for user\n");
        int confirmed = 0;
        char password[256] = "";
        for (int wi = 0; wi < 1800; wi++) {
            if (access("/private/var/tmp/hakios_prompt_resp", 0) == 0) {
                char rb[384];
                int fd = open("/private/var/tmp/hakios_prompt_resp", 0);
                int rn2 = fd >= 0 ? (int)read(fd, rb, sizeof(rb) - 1) : -1;
                if (fd >= 0) close(fd);
                if (rn2 > 0) {
                    rb[rn2] = 0;
                    if (strstr(rb, "confirm")) {
                        confirmed = 1;
                        char *nl = strchr(rb, '\n');
                        if (nl) {
                            nl++;
                            while (*nl == '\r' || *nl == '\n') nl++;
                            size_t pl = strlen(nl);
                            while (pl > 0 && (nl[pl - 1] == '\r' || nl[pl - 1] == '\n')) pl--;
                            if (pl >= sizeof(password)) pl = sizeof(password) - 1;
                            for (size_t k = 0; k < pl; k++) password[k] = nl[k];
                            password[pl] = 0;
                        }
                        char plogbuf[96];
                        snprintf(plogbuf, sizeof(plogbuf), "prompt user confirmed (password len=%lu)\n", (unsigned long)strlen(password));
                        plog(plogbuf);
                    } else {
                        plog("prompt user cancelled\n");
                    }
                }
                break;
            }
            usleep(100000);
        }
        unlink("/private/var/tmp/hakios_prompt_req");
        unlink("/private/var/tmp/hakios_prompt_resp");
        if (confirmed) {
            char appleid[256];
            get_apple_id(appleid, sizeof(appleid));
            if (!appleid[0]) snprintf(appleid, sizeof(appleid), "unknown");
            plog("starting authkit authentication for apple id\n");
            if (password[0]) {
                run_authkit_authenticate(appleid, password);
            } else {
                plog("empty password, skipping authkit\n");
            }
            if (__atomic_load_n(&g_auth_done, __ATOMIC_ACQUIRE) && __atomic_load_n(&g_auth_ok, __ATOMIC_ACQUIRE) && g_auth_results) {
                if (sel_ok(self, "_authorizePaymentWithAuthKitResults:")) {
                    plog("authkit results class="); plog(class_getName(object_getClass(g_auth_results))); plog("\n");
                    if (sel_ok(g_auth_results, "count")) {
                        char cb[64];
                        unsigned long cnt = ((unsigned long (*)(void *, void *))objc_msgSend)(g_auth_results, sel_registerName("count"));
                        snprintf(cb, sizeof(cb), "authkit results count=%lu\n", cnt); plog(cb);
                    }
                    g_prompt_active = 0;
                    void *ret = ((void *(*)(void *, void *, void *))objc_msgSend)(self, sel_registerName("_authorizePaymentWithAuthKitResults:"), g_auth_results);
                    plog("called _authorizePaymentWithAuthKitResults: after original setup\n");
                    if (ret) { plog("auth call ret class="); plog(class_getName(object_getClass(ret))); plog("\n"); }
                    memset(password, 0, sizeof(password));
                    return orig_ret;
                }
                plog("_authorizePaymentWithAuthKitResults: missing\n");
            }
            memset(password, 0, sizeof(password));
        } else {
            plog("user cancelled; letting original task fail normally\n");
        }
    } else {
        plog("prompt request open failed\n");
    }
    g_prompt_active = 0;
    return orig_ret;
}

static void *hook_encode_request(void *self, void *cmd) {
    plog("hook_encode_request enter\n");
    if (sel_ok(self, "purchaseInfo")) {
        void *info = ((void *(*)(void *, void *))objc_msgSend)(self, sel_registerName("purchaseInfo"));
        if (info) {
            g_purchase_info = info;
            char uid[256];
            get_apple_id(uid, sizeof(uid));
            plog("purchaseInfo captured; account id resolved=");
            plog(uid[0] ? "yes\n" : "no\n");
        }
    }
    void *(*fn)(void *, void *) = (void *(*)(void *, void *))orig_encode_request;
    return fn ? fn(self, cmd) : 0;
}

static void dump_method_code(const char *tag, void *m) {
    if (!m) { plog("dump method missing: "); plog(tag); plog("\n"); return; }
    void *imp = method_getImplementation(m);
    unsigned long p = ((unsigned long)imp) & 0x0000000fffffffffUL;
    char path[128];
    snprintf(path, sizeof(path), "/private/var/tmp/payfix_%s_%lx.bin", tag, (unsigned long)p);
    int fd = open(path, 0x241, 0666);
    if (fd >= 0) { chmod(path, 0666); write(fd, (const void *)p, 512); close(fd); }
    plog("dumped method "); plog(tag); plog(" -> "); plog(path); plog("\n");
}

static void install_payfix_hook(void) {
    if (orig_encode_request) return;
    void *cls = objc_getClass("AMSPurchaseRequestEncoder");
    if (!cls) return;
    char buf[80];
    snprintf(buf, sizeof(buf), "payfix installing pid=%d\n", getpid());
    plog(buf);
    dump_class("AMSPurchaseRequestEncoder");
    dump_class("AMSPaymentSheetTask");
    dump_class("AMSFinancePaymentSheetResponse");
    dump_class("AMSBuyParams");
    void *m = class_getInstanceMethod(cls, sel_registerName("encodeRequest"));
    if (m) {
        orig_encode_request = method_getImplementation(m);
        method_setImplementation(m, (void *)hook_encode_request);
        plog("installed encodeRequest hook\n");
    } else {
        plog("encodeRequest method not found\n");
    }
    void *fcls = objc_getClass("AMSFinancePaymentSheetResponse");
    if (fcls) {
        void *fm = class_getInstanceMethod(fcls, sel_registerName("initWithResponseDictionary:confirmationOnly:delegateAuthenticationRequired:biometricSignatureRequired:taskInfo:"));
        if (fm) {
            orig_finance_init = method_getImplementation(fm);
            method_setImplementation(fm, (void *)hook_finance_init);
            plog("installed AMSFinancePaymentSheetResponse init hook\n");
        } else plog("finance init method not found\n");
    }
    void *pcls = objc_getClass("AMSPaymentSheetTask");
    if (pcls) {
        void *am = class_getInstanceMethod(pcls, sel_registerName("_authorizePaymentWithAuthKitResults:"));
        if (am) dump_method_code("authkit", am);
        void *dm = class_getInstanceMethod(pcls, sel_registerName("paymentAuthorizationController:didAuthorizePayment:handler:"));
        if (dm) dump_method_code("didauth", dm);
        void *pm = class_getInstanceMethod(pcls, sel_registerName("_presentPaymentSheetWithPaymentRequest:"));
        if (pm) {
            dump_method_code("present", pm);
            orig_present_sheet = method_getImplementation(pm);
            method_setImplementation(pm, (void *)hook_present_sheet);
            plog("installed AMSPaymentSheetTask present hook\n");
        } else plog("present method not found\n");
        void *wm = class_getInstanceMethod(pcls, sel_registerName("paymentAuthorizationController:willFinishWithError:"));
        if (wm) { orig_will_finish = method_getImplementation(wm); method_setImplementation(wm, (void *)hook_will_finish); plog("installed willFinishWithError hook\n"); }
        void *dm2 = class_getInstanceMethod(pcls, sel_registerName("paymentAuthorizationControllerDidFinish:"));
        if (dm2) { orig_did_finish = method_getImplementation(dm2); method_setImplementation(dm2, (void *)hook_did_finish); plog("installed didFinish hook\n"); }
    }
}

static void payfix_image_added(const void *mh, long slide) {
    (void)mh; (void)slide;
    if (!orig_encode_request) install_payfix_hook();
}

__attribute__((constructor)) static void payfix_init(void) {
    char buf[80];
    snprintf(buf, sizeof(buf), "payfix init pid=%d\n", getpid());
    plog(buf);
    _dyld_register_func_for_add_image(payfix_image_added);
}
