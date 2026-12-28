typedef unsigned long size_t;
extern int open(const char *path, int flags, ...);
extern long write(int fd, const void *buf, size_t len);
extern int close(int fd);
extern int snprintf(char *buf, size_t n, const char *fmt, ...);
extern unsigned long time(unsigned long *t);
extern int usleep(unsigned int us);
extern int pthread_create(unsigned long *th, const void *attr, void *(*fn)(void *), void *arg);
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

static void *hook_encode_request(void *self, void *cmd) {
    char buf[2048];
    plog("hook_encode_request enter\n");
    void *info = 0;
    if (sel_ok(self, "purchaseInfo")) {
        info = ((void *(*)(void *, void *))objc_msgSend)(self, sel_registerName("purchaseInfo"));
    }
    snprintf(buf, sizeof(buf), "hook self=%s info=%s\n",
             class_getName(object_getClass(self)), info ? class_getName(object_getClass(info)) : "(nil)");
    plog(buf);
    if (info) {
        /* First try Apple's own purchaseInfo flags (AMSPurchaseInfo has both setters). */
        static int logged_setters = 0;
        if (!logged_setters) {
            logged_setters = 1;
            plog("info flags: hasBeenAuthedForBuy="); plog(sel_ok(info, "hasBeenAuthedForBuy") ? "YES\n" : "NO\n");
            plog("info flags: didShowPaymentSheet="); plog(sel_ok(info, "didShowPaymentSheet") ? "YES\n" : "NO\n");
            plog("info flags: setHasBeenAuthedForBuy="); plog(sel_ok(info, "setHasBeenAuthedForBuy:") ? "YES\n" : "NO\n");
            plog("info flags: setDidShowPaymentSheet="); plog(sel_ok(info, "setDidShowPaymentSheet:") ? "YES\n" : "NO\n");
        }
        if (sel_ok(info, "setHasBeenAuthedForBuy:")) {
            ((void (*)(void *, void *, char))objc_msgSend)(info, sel_registerName("setHasBeenAuthedForBuy:"), 1);
        }
        if (sel_ok(info, "setDidShowPaymentSheet:")) {
            ((void (*)(void *, void *, char))objc_msgSend)(info, sel_registerName("setDidShowPaymentSheet:"), 1);
        }
        int isfree = -1;
        if (sel_ok(info, "isFree")) {
            isfree = ((char (*)(void *, void *))objc_msgSend)(info, sel_registerName("isFree")) ? 1 : 0;
        }
        void *bp = sel_ok(info, "buyParams") ? ((void *(*)(void *, void *))objc_msgSend)(info, sel_registerName("buyParams")) : 0;
        const char *bpclass = bp ? class_getName(object_getClass(bp)) : "(nil)";
        plog("buyParams class="); plog(bpclass); plog("\n");
        const char *descstr = "(null)";
        void *descobj = 0;
        if (bp && sel_ok(bp, "description")) {
            descobj = ((void *(*)(void *, void *))objc_msgSend)(bp, sel_registerName("description"));
            if (descobj && sel_ok(descobj, "UTF8String")) {
                descstr = ((const char *(*)(void *, void *))objc_msgSend)(descobj, sel_registerName("UTF8String"));
            }
        }
        snprintf(buf, sizeof(buf), "buyParams desc=%.1700s isFree=%d\n", descstr ? descstr : "(null)", isfree);
        plog(buf);
        static int dumped_info = 0;
        if (dumped_info < 2) {
            dumped_info++;
            void *icls = object_getClass(info);
            unsigned int n = 0;
            void **ms = (void **)class_copyMethodList(icls, &n);
            snprintf(buf, sizeof(buf), "info methods %u\n", n); plog(buf);
            for (unsigned int i = 0; ms && i < n; i++) {
                const char *sel = sel_getName(method_getName(ms[i]));
                const char *enc = method_getTypeEncoding(ms[i]);
                snprintf(buf, sizeof(buf), "  INFO %s | %s\n", sel ? sel : "(null)", enc ? enc : "");
                plog(buf);
            }
            if (ms) free(ms);
        }
        if (bp && isfree == 1) {
            unsigned long t = time(0);
            char uuid[80];
            snprintf(uuid, sizeof(uuid), "%08lx-5d01-4bd6-90aa-%012lx", (t & 0xffffffffUL), ((t * 2654435761UL) & 0xffffffffffffUL));
            void *nscls = objc_getClass("NSString");
            void *nstrue = ((void *(*)(void *, void *, const char *))objc_msgSend)(nscls, sel_registerName("stringWithUTF8String:"), "true");
            void *nsuuid = ((void *(*)(void *, void *, const char *))objc_msgSend)(nscls, sel_registerName("stringWithUTF8String:"), uuid);
            void *k1 = ((void *(*)(void *, void *, const char *))objc_msgSend)(nscls, sel_registerName("stringWithUTF8String:"), "hasBeenAuthedForBuy");
            void *k2 = ((void *(*)(void *, void *, const char *))objc_msgSend)(nscls, sel_registerName("stringWithUTF8String:"), "hasConfirmedPaymentSheet");
            void *k3 = ((void *(*)(void *, void *, const char *))objc_msgSend)(nscls, sel_registerName("stringWithUTF8String:"), "confirmedPaymentUUID");
            int added = 0;
            const char *setters[3] = {"setObject:forKey:", "setObject:forKeyedSubscript:", "setValue:forKey:"};
            for (int si = 0; si < 3 && !added; si++) {
                if (sel_ok(bp, setters[si])) {
                    void *ssel = sel_registerName(setters[si]);
                    ((void (*)(void *, void *, void *, void *))objc_msgSend)(bp, ssel, nstrue, k1);
                    ((void (*)(void *, void *, void *, void *))objc_msgSend)(bp, ssel, nstrue, k2);
                    ((void (*)(void *, void *, void *, void *))objc_msgSend)(bp, ssel, nsuuid, k3);
                    plog("set auth flags on AMSBuyParams via "); plog(setters[si]); plog("\n");
                    added = 1;
                }
            }
            if (!added) {
                const char *bps = 0;
                if (sel_ok(bp, "URLEncodedString")) {
                    void *so = ((void *(*)(void *, void *))objc_msgSend)(bp, sel_registerName("URLEncodedString"));
                    if (so && sel_ok(so, "UTF8String")) bps = ((const char *(*)(void *, void *))objc_msgSend)(so, sel_registerName("UTF8String"));
                }
                if (!bps && sel_ok(bp, "stringValue")) {
                    void *so = ((void *(*)(void *, void *))objc_msgSend)(bp, sel_registerName("stringValue"));
                    if (so && sel_ok(so, "UTF8String")) bps = ((const char *(*)(void *, void *))objc_msgSend)(so, sel_registerName("UTF8String"));
                }
                if (bps) {
                    char nb[4096];
                    snprintf(nb, sizeof(nb), "%s&hasBeenAuthedForBuy=true&hasConfirmedPaymentSheet=true&confirmedPaymentUUID=%s", bps, uuid);
                    void *ns = ((void *(*)(void *, void *, const char *))objc_msgSend)(nscls, sel_registerName("stringWithUTF8String:"), nb);
                    void *nbp = 0;
                    void *bcls = objc_getClass("AMSBuyParams");
                    if (bcls) nbp = ((void *(*)(void *, void *, void *))objc_msgSend)(bcls, sel_registerName("buyParamsWithString:"), ns);
                    if (!nbp && bcls) nbp = ((void *(*)(void *, void *, void *))objc_msgSend)(bcls, sel_registerName("buyParamsWithURLEncodedString:"), ns);
                    if (nbp && sel_ok(info, "setBuyParams:")) {
                        ((void (*)(void *, void *, void *))objc_msgSend)(info, sel_registerName("setBuyParams:"), nbp);
                        plog("rebuilt AMSBuyParams with auth flags string\n");
                        added = 1;
                    } else {
                        plog("AMSBuyParams rebuild unavailable\n");
                    }
                } else {
                    plog("AMSBuyParams has no setters/stringValue\n");
                }
            }
            if (added && sel_ok(bp, "description")) {
                void *d = ((void *(*)(void *, void *))objc_msgSend)(bp, sel_registerName("description"));
                if (d && sel_ok(d, "UTF8String")) {
                    const char *ds = ((const char *(*)(void *, void *))objc_msgSend)(d, sel_registerName("UTF8String"));
                    snprintf(buf, sizeof(buf), "buyParams after flags hasBeen=%d confirmed=%d\n",
                             ds && strstr(ds, "hasBeenAuthedForBuy") != 0, ds && strstr(ds, "hasConfirmedPaymentSheet") != 0);
                    plog(buf);
                }
            }
        }
    }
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
