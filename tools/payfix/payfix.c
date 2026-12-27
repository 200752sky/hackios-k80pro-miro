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
    if (logfd < 0) logfd = open("/private/var/tmp/payfix.log", 0x601 /*O_WRONLY|O_CREAT|O_TRUNC*/, 0644);
    if (logfd >= 0) { long n = 0; while (s && s[n]) n++; if (n) write(logfd, s, n); }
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
    void *sel_purchaseInfo = sel_registerName("purchaseInfo");
    void *info = ((void *(*)(void *, void *))objc_msgSend)(self, sel_purchaseInfo);
    snprintf(buf, sizeof(buf), "hook self=%s info=%s\n", class_getName(object_getClass(self)), info ? class_getName(object_getClass(info)) : "(nil)");
    plog(buf);
    if (info) {
        void *icls = object_getClass(info);
        static int dumped = 0;
        if (dumped < 2) {
            dumped++;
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
        void *bp = ((void *(*)(void *, void *))objc_msgSend)(info, sel_registerName("buyParams"));
        const char *bpclass = bp ? class_getName(object_getClass(bp)) : "(nil)";
        const char *bps = 0;
        if (bp) bps = ((const char *(*)(void *, void *))objc_msgSend)(bp, sel_registerName("UTF8String"));
        snprintf(buf, sizeof(buf), "buyParams class=%s str=%.1400s\n", bpclass, bps ? bps : "(null)");
        plog(buf);
        int isfree = -1;
        void *sel_isfree = sel_registerName("isFree");
        if (info && ((char (*)(void *, void *, void *))objc_msgSend)(info, sel_registerName("respondsToSelector:"), sel_isfree)) {
            isfree = ((char (*)(void *, void *))objc_msgSend)(info, sel_isfree) ? 1 : 0;
        }
        snprintf(buf, sizeof(buf), "isFree=%d\n", isfree); plog(buf);
        if (bp && bps && isfree == 1) {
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
                void *setter = sel_registerName("setBuyParams:");
                if (ns && ((char (*)(void *, void *, void *))objc_msgSend)(info, sel_registerName("respondsToSelector:"), setter)) {
                    ((void (*)(void *, void *, void *))objc_msgSend)(info, setter, ns);
                    plog("appended auth flags to buyParams\n");
                } else {
                    plog("respondsToSelector setBuyParams: NO\n");
                }
            } else {
                plog("auth flags already present\n");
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
    dump_class("AMSPurchaseInfo");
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
