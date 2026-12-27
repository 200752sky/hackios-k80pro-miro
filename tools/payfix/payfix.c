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
        if (bp && sel_ok(bp, "UTF8String") && isfree == 1) {
            const char *bps = ((const char *(*)(void *, void *))objc_msgSend)(bp, sel_registerName("UTF8String"));
            if (bps) {
                int has1 = 0, has2 = 0;
                for (const char *p = bps; *p; p++) {
                    if (p[0]=='h' && p[1]=='a' && p[2]=='s' && p[3]=='C' && p[4]=='o' && p[5]=='n' && p[6]=='f' && p[7]=='i' && p[8]=='r' && p[9]=='m' && p[10]=='e' && p[11]=='d' && p[12]=='P' && p[13]=='a' && p[14]=='y' && p[15]=='m' && p[16]=='e' && p[17]=='n' && p[18]=='t' && p[19]=='S' && p[20]=='h' && p[21]=='e' && p[22]=='e' && p[23]=='t') has1 = 1;
                    if (p[0]=='h' && p[1]=='a' && p[2]=='s' && p[3]=='B' && p[4]=='e' && p[5]=='e' && p[6]=='n' && p[7]=='A' && p[8]=='u' && p[9]=='t' && p[10]=='h' && p[11]=='e' && p[12]=='d' && p[13]=='F' && p[14]=='o' && p[15]=='r' && p[16]=='B' && p[17]=='u' && p[18]=='y') has2 = 1;
                }
                if (!has1 || !has2) {
                    char nb[4096];
                    unsigned long t = time(0);
                    snprintf(nb, sizeof(nb), "%s&hasBeenAuthedForBuy=true&hasConfirmedPaymentSheet=true&confirmedPaymentUUID=%08lx-5d01-4bd6-90aa-%012lx",
                             bps, (t & 0xffffffffUL), ((t * 2654435761UL) & 0xffffffffffffUL));
                    void *ns = ((void *(*)(void *, void *, const char *))objc_msgSend)(objc_getClass("NSString"), sel_registerName("stringWithUTF8String:"), nb);
                    if (ns && sel_ok(info, "setBuyParams:")) {
                        ((void (*)(void *, void *, void *))objc_msgSend)(info, sel_registerName("setBuyParams:"), ns);
                        plog("appended auth flags to buyParams string\n");
                    } else {
                        plog("setBuyParams: unavailable\n");
                    }
                } else {
                    plog("auth flags already present in buyParams\n");
                }
            }
        }
    }
    void *(*fn)(void *, void *) = (void *(*)(void *, void *))orig_encode_request;
    return fn ? fn(self, cmd) : 0;
}

static void *payfix_worker(void *arg) {
    (void)arg;
    for (int i = 0; i < 600; i++) {
        if (objc_getClass("AMSPurchaseRequestEncoder")) break;
        usleep(100000);
    }
    plog("payfix worker installing\n");
    dump_class("AMSPurchaseRequestEncoder");
    dump_class("AMSPaymentSheetTask");
    dump_class("AMSFinancePaymentSheetResponse");
    void *cls = objc_getClass("AMSPurchaseRequestEncoder");
    if (cls) {
        void *m = class_getInstanceMethod(cls, sel_registerName("encodeRequest"));
        if (m) {
            orig_encode_request = method_getImplementation(m);
            method_setImplementation(m, (void *)hook_encode_request);
            plog("installed encodeRequest hook\n");
        } else plog("encodeRequest method not found\n");
    } else plog("AMSPurchaseRequestEncoder never appeared\n");
    return 0;
}

__attribute__((constructor)) static void payfix_init(void) {
    plog("payfix init\n");
    unsigned long th = 0;
    pthread_create(&th, 0, payfix_worker, 0);
}
