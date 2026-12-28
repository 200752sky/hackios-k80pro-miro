typedef unsigned long size_t;
extern int open(const char *path, int flags, ...);
extern long write(int fd, const void *buf, size_t len);
extern int close(int fd);
extern int read(int fd, void *buf, size_t n);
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
extern int getpid(void);
extern void _dyld_register_func_for_add_image(void (*func)(const void *mh, long vmaddr_slide));
extern int unlink(const char *path);
extern int access(const char *path, int mode);
extern int rename(const char *oldpath, const char *newpath);

static int logfd = -1;
static void plog(const char *s) {
    if (logfd < 0) logfd = open("/private/var/tmp/payfix.log", 0x209 /*O_WRONLY|O_APPEND|O_CREAT*/, 0644);
    if (logfd >= 0) { long n = 0; while (s && s[n]) n++; if (n) write(logfd, s, n); }
}

static int sel_ok(void *obj, const char *name) {
    if (!obj) return 0;
    void *sel = sel_registerName(name);
    void *resp = sel_registerName("respondsToSelector:");
    return ((char (*)(void *, void *, void *))objc_msgSend)(obj, resp, sel) ? 1 : 0;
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

static char g_cancel[64] = "取消";
static char g_ok[64] = "好";
static char g_title[256] = "App Store";
static char g_body[2048] = "";

static void copy_nsstring(void *obj, char *out, size_t n) {
    if (!out || n == 0) return;
    out[0] = 0;
    if (!obj || !sel_ok(obj, "UTF8String")) return;
    const char *s = ((const char *(*)(void *, void *))objc_msgSend)(obj, sel_registerName("UTF8String"));
    if (!s) return;
    size_t i = 0;
    while (s[i] && i + 1 < n) { out[i] = s[i]; i++; }
    out[i] = 0;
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
        void *strSel = sel_registerName("stringWithUTF8String:");
        void *nscls = objc_getClass("NSString");
        void *dialog = ((void *(*)(void *, void *, void *))objc_msgSend)(dict, objSel,
            ((void *(*)(void *, void *, const char *))objc_msgSend)(nscls, strSel, "dialog"));
        if (dialog) {
            char tmp[1024];
            copy_nsstring(((void *(*)(void *, void *, void *))objc_msgSend)(dialog, objSel,
                ((void *(*)(void *, void *, const char *))objc_msgSend)(nscls, strSel, "cancelButtonString")), g_cancel, sizeof(g_cancel));
            copy_nsstring(((void *(*)(void *, void *, void *))objc_msgSend)(dialog, objSel,
                ((void *(*)(void *, void *, const char *))objc_msgSend)(nscls, strSel, "okButtonString")), g_ok, sizeof(g_ok));
            void *message = ((void *(*)(void *, void *, void *))objc_msgSend)(dialog, objSel,
                ((void *(*)(void *, void *, const char *))objc_msgSend)(nscls, strSel, "message"));
            void *explanation = ((void *(*)(void *, void *, void *))objc_msgSend)(dialog, objSel,
                ((void *(*)(void *, void *, const char *))objc_msgSend)(nscls, strSel, "explanation"));
            void *psi = ((void *(*)(void *, void *, void *))objc_msgSend)(dialog, objSel,
                ((void *(*)(void *, void *, const char *))objc_msgSend)(nscls, strSel, "paymentSheetInfo"));
            g_body[0] = 0;
            copy_nsstring(message, tmp, sizeof(tmp)); append_body(tmp);
            copy_nsstring(explanation, tmp, sizeof(tmp)); append_body(tmp);
            if (psi) {
                void *ptitle = ((void *(*)(void *, void *, void *))objc_msgSend)(psi, objSel,
                    ((void *(*)(void *, void *, const char *))objc_msgSend)(nscls, strSel, "title"));
                if (ptitle) {
                    copy_nsstring(((void *(*)(void *, void *, void *))objc_msgSend)(ptitle, objSel,
                        ((void *(*)(void *, void *, const char *))objc_msgSend)(nscls, strSel, "value")), g_title, sizeof(g_title));
                }
                void *salable = ((void *(*)(void *, void *, void *))objc_msgSend)(psi, objSel,
                    ((void *(*)(void *, void *, const char *))objc_msgSend)(nscls, strSel, "salableInfo"));
                if (salable && sel_ok(salable, "count") && sel_ok(salable, "objectAtIndex:")) {
                    unsigned long cnt = ((unsigned long (*)(void *, void *))objc_msgSend)(salable, sel_registerName("count"));
                    for (unsigned long i = 0; i < cnt && i < 8; i++) {
                        void *it = ((void *(*)(void *, void *, unsigned long))objc_msgSend)(salable, sel_registerName("objectAtIndex:"), i);
                        copy_nsstring(it, tmp, sizeof(tmp)); append_body(tmp);
                    }
                }
                void *flex = ((void *(*)(void *, void *, void *))objc_msgSend)(psi, objSel,
                    ((void *(*)(void *, void *, const char *))objc_msgSend)(nscls, strSel, "flexList"));
                if (flex && sel_ok(flex, "count") && sel_ok(flex, "objectAtIndex:")) {
                    unsigned long cnt = ((unsigned long (*)(void *, void *))objc_msgSend)(flex, sel_registerName("count"));
                    for (unsigned long i = 0; i < cnt && i < 8; i++) {
                        void *it = ((void *(*)(void *, void *, unsigned long))objc_msgSend)(flex, sel_registerName("objectAtIndex:"), i);
                        if (!it) continue;
                        void *val = ((void *(*)(void *, void *, void *))objc_msgSend)(it, objSel,
                            ((void *(*)(void *, void *, const char *))objc_msgSend)(nscls, strSel, "value"));
                        copy_nsstring(val, tmp, sizeof(tmp)); append_body(tmp);
                    }
                }
            }
            plog("captured apple dialog: title="); plog(g_title); plog(" ok="); plog(g_ok); plog(" cancel="); plog(g_cancel); plog("\n");
            plog("apple dialog body="); plog(g_body); plog("\n");
            void *mdict = sel_ok(dict, "mutableCopy") ? ((void *(*)(void *, void *))objc_msgSend)(dict, mcopySel) : 0;
            void *mdialog = (mdict && sel_ok(dialog, "mutableCopy")) ? ((void *(*)(void *, void *))objc_msgSend)(dialog, mcopySel) : 0;
            void *okaction = mdialog ? ((void *(*)(void *, void *, void *))objc_msgSend)(mdialog, objSel,
                ((void *(*)(void *, void *, const char *))objc_msgSend)(nscls, strSel, "okButtonAction")) : 0;
            if (okaction) {
                void *mok = sel_ok(okaction, "mutableCopy") ? ((void *(*)(void *, void *))objc_msgSend)(okaction, mcopySel) : 0;
                void *bpstr = mok ? ((void *(*)(void *, void *, void *))objc_msgSend)(mok, objSel,
                    ((void *(*)(void *, void *, const char *))objc_msgSend)(nscls, strSel, "buyParams")) : 0;
                if (bpstr && sel_ok(bpstr, "UTF8String")) {
                    const char *bps = ((const char *(*)(void *, void *))objc_msgSend)(bpstr, sel_registerName("UTF8String"));
                    if (bps && !strstr(bps, "hasBeenAuthedForBuy")) {
                        char nb[8192];
                        unsigned long t = time(0);
                        snprintf(nb, sizeof(nb), "%s&hasBeenAuthedForBuy=true&hasConfirmedPaymentSheet=true&confirmedPaymentUUID=%08lx-5d01-4bd6-90aa-%012lx",
                                 bps, (t & 0xffffffffUL), ((t * 2654435761UL) & 0xffffffffffffUL));
                        void *ns = ((void *(*)(void *, void *, const char *))objc_msgSend)(nscls, strSel, nb);
                        void *kbp = ((void *(*)(void *, void *, const char *))objc_msgSend)(nscls, strSel, "buyParams");
                        void *kok = ((void *(*)(void *, void *, const char *))objc_msgSend)(nscls, strSel, "okButtonAction");
                        void *kdg = ((void *(*)(void *, void *, const char *))objc_msgSend)(nscls, strSel, "dialog");
                        if (ns) {
                            ((void (*)(void *, void *, void *, void *))objc_msgSend)(mok, setSel, ns, kbp);
                            ((void (*)(void *, void *, void *, void *))objc_msgSend)(mdialog, setSel, mok, kok);
                            ((void (*)(void *, void *, void *, void *))objc_msgSend)(mdict, setSel, mdialog, kdg);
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

static void hook_present_sheet(void *self, void *cmd, void *request) {
    plog("present sheet intercepted; showing apple dialog to user\n");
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
        for (int wi = 0; wi < 1200; wi++) {
            if (access("/private/var/tmp/hakios_prompt_resp", 0) == 0) {
                char rb[32];
                int fd = open("/private/var/tmp/hakios_prompt_resp", 0);
                int rn2 = fd >= 0 ? (int)read(fd, rb, sizeof(rb) - 1) : -1;
                if (fd >= 0) close(fd);
                if (rn2 > 0) {
                    rb[rn2] = 0;
                    confirmed = strstr(rb, "confirm") != 0;
                    plog(confirmed ? "prompt user confirmed\n" : "prompt user cancelled\n");
                }
                break;
            }
            usleep(100000);
        }
        unlink("/private/var/tmp/hakios_prompt_req");
        unlink("/private/var/tmp/hakios_prompt_resp");
        if (confirmed) {
            if (sel_ok(self, "_authorizePaymentWithAuthKitResults:")) {
                void *empty = ((void *(*)(void *, void *))objc_msgSend)(objc_getClass("NSDictionary"), sel_registerName("dictionary"));
                ((void (*)(void *, void *, void *))objc_msgSend)(self, sel_registerName("_authorizePaymentWithAuthKitResults:"), empty);
                plog("called _authorizePaymentWithAuthKitResults:\n");
                return;
            }
            plog("_authorizePaymentWithAuthKitResults: missing\n");
        } else {
            if (sel_ok(self, "cancel")) {
                ((char (*)(void *, void *))objc_msgSend)(self, sel_registerName("cancel"));
                plog("called cancel\n");
                return;
            }
        }
    } else {
        plog("prompt request open failed\n");
    }
    if (orig_present_sheet) {
        ((void (*)(void *, void *, void *))orig_present_sheet)(self, cmd, request);
    }
}

static void *hook_encode_request(void *self, void *cmd) {
    plog("hook_encode_request enter (no silent flags)\n");
    void *(*fn)(void *, void *) = (void *(*)(void *, void *))orig_encode_request;
    return fn ? fn(self, cmd) : 0;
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
        void *pm = class_getInstanceMethod(pcls, sel_registerName("_presentPaymentSheetWithPaymentRequest:"));
        if (pm) {
            orig_present_sheet = method_getImplementation(pm);
            method_setImplementation(pm, (void *)hook_present_sheet);
            plog("installed AMSPaymentSheetTask present hook\n");
        } else plog("present method not found\n");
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
