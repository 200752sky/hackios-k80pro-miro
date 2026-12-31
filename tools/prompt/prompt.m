#import <UIKit/UIKit.h>
#import <Foundation/Foundation.h>
#import <objc/runtime.h>
#import <pthread.h>
#import <stdatomic.h>
#include <unistd.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <fcntl.h>
#include <sys/stat.h>

@interface NSObject (SBDynamic)
+ (id)sharedInstance;
- (void)activateAlertItem:(id)item;
- (void)activateAlertItem:(id)item animated:(BOOL)animated;
- (void)deactivateAlertItem:(id)item;
- (void)dismiss;
- (UIAlertController *)alertController;
@end

static NSString *const kQueueDir = @"/private/var/tmp/hakios_prompt_q";
static NSString *const kLogPath = @"/private/var/tmp/hakios_prompt.log";
static const NSTimeInterval kStaleReqAgeSec = 180.0;
static const NSTimeInterval kWatchdogSec = 190.0;

static atomic_int gShowing = 0;
static BOOL gConfigured = NO;
static NSString *gActiveReqId = nil;
static NSDictionary *gActivePayload = nil;
static NSDate *gActiveStart = nil;
static Class gAlertItemClass = Nil;

static void prompt_log(const char *fmt, ...) {
    char body[960];
    va_list ap;
    va_start(ap, fmt);
    int bn = vsnprintf(body, sizeof(body), fmt, ap);
    va_end(ap);
    if (bn <= 0) return;

    char buf[1024];
    int n = snprintf(buf, sizeof(buf), "prompt-v3[SpringBoard]: %s", body);
    if (n <= 0) return;
    if ((size_t)n >= sizeof(buf)) n = (int)sizeof(buf) - 1;

    (void)write(STDERR_FILENO, buf, (size_t)n);
    int fd = open(kLogPath.UTF8String, O_WRONLY | O_APPEND | O_CREAT, 0666);
    if (fd >= 0) {
        fchmod(fd, 0666);
        (void)write(fd, buf, (size_t)n);
        close(fd);
    }
}

static void ensure_queue_dir(void) {
    mkdir(kQueueDir.UTF8String, 0777);
    chmod(kQueueDir.UTF8String, 0777);
}

static void write_json_response(NSString *reqId, NSString *action, NSString *password, NSString *reason) {
    if (!reqId.length) return;
    ensure_queue_dir();
    NSString *respPath = [kQueueDir stringByAppendingPathComponent:[reqId stringByAppendingString:@".resp"]];
    NSString *tmpPath = [respPath stringByAppendingString:@".tmp"];
    NSMutableDictionary *dict = [NSMutableDictionary dictionaryWithObject:(action ?: @"cancel") forKey:@"action"];
    if (password.length) dict[@"password"] = password;
    if (reason.length) dict[@"reason"] = reason;
    NSData *data = [NSJSONSerialization dataWithJSONObject:dict options:0 error:nil];
    if (!data) return;
    if ([data writeToFile:tmpPath options:0 error:nil]) {
        chmod(tmpPath.UTF8String, 0666);
        rename(tmpPath.UTF8String, respPath.UTF8String);
    }
    prompt_log("req=%s response=%s (%s)\n",
               reqId.UTF8String,
               (action ?: @"cancel").UTF8String,
               (reason ?: @"ok").UTF8String);
}

static void reset_active_state(void) {
    gConfigured = NO;
    gActiveReqId = nil;
    gActivePayload = nil;
    gActiveStart = nil;
    atomic_store(&gShowing, 0);
}

static void dismiss_prompt_item(id item) {
    @try {
        id ctl = [(id)NSClassFromString(@"SBAlertItemsController") sharedInstance];
        if (ctl && [ctl respondsToSelector:NSSelectorFromString(@"deactivateAlertItem:")]) {
            [ctl deactivateAlertItem:item];
        } else if (item && [item respondsToSelector:NSSelectorFromString(@"dismiss")]) {
            [item dismiss];
        }
    } @catch (NSException *e) {
        prompt_log("dismiss exception %s\n", e.reason.UTF8String ?: "");
    }
    reset_active_state();
}

static BOOL hak_yes(id self, SEL _cmd) { (void)self; (void)_cmd; return YES; }
static BOOL hak_no(id self, SEL _cmd) { (void)self; (void)_cmd; return NO; }

static void hak_configure(id self, SEL _cmd, BOOL locked, BOOL requirePasscode) {
    (void)_cmd; (void)locked; (void)requirePasscode;
    if (gConfigured) return;
    UIAlertController *alert = nil;
    @try {
        alert = [self alertController];
    } @catch (NSException *e) {
        prompt_log("alertController exception %s\n", e.reason.UTF8String ?: "");
    }
    if (!alert) {
        prompt_log("req=%s alertController nil, failing safe\n", gActiveReqId.UTF8String ?: "?");
        NSString *rid = gActiveReqId;
        write_json_response(rid, @"cancel", nil, @"nil_alert_controller");
        dismiss_prompt_item(self);
        return;
    }
    gConfigured = YES;
    NSString *reqId = gActiveReqId;
    NSDictionary *payload = gActivePayload;
    NSString *title = [payload[@"title"] isKindOfClass:[NSString class]] ? payload[@"title"] : @"App Store";
    NSString *body = [payload[@"body"] isKindOfClass:[NSString class]] ? payload[@"body"] : @"";
    if (body.length > 1800) body = [[body substringToIndex:1800] stringByAppendingString:@"\n..."];
    NSString *okLabel = [payload[@"ok"] isKindOfClass:[NSString class]] && ((NSString *)payload[@"ok"]).length ? payload[@"ok"] : @"好";
    NSString *cancelLabel = [payload[@"cancel"] isKindOfClass:[NSString class]] && ((NSString *)payload[@"cancel"]).length ? payload[@"cancel"] : @"取消";
    BOOL secure = [payload[@"secure"] boolValue];

    alert.title = title;
    alert.message = body;

    __weak id weakSelf = self;
    [alert addAction:[UIAlertAction actionWithTitle:cancelLabel style:UIAlertActionStyleCancel handler:^(UIAlertAction *a) {
        (void)a;
        write_json_response(reqId, @"cancel", nil, @"user");
        dismiss_prompt_item(weakSelf);
    }]];

    [alert addTextFieldWithConfigurationHandler:^(UITextField *tf) {
        tf.secureTextEntry = secure;
        tf.placeholder = @"Apple ID 密码";
        tf.autocapitalizationType = UITextAutocapitalizationTypeNone;
        tf.autocorrectionType = UITextAutocorrectionTypeNo;
        tf.textContentType = UITextContentTypePassword;
    }];

    __weak UIAlertController *weakAlert = alert;
    [alert addAction:[UIAlertAction actionWithTitle:okLabel style:UIAlertActionStyleDefault handler:^(UIAlertAction *a) {
        (void)a;
        UIAlertController *sa = weakAlert;
        NSString *pw = sa.textFields.firstObject.text ?: @"";
        write_json_response(reqId, @"confirm", pw, @"user");
        dismiss_prompt_item(weakSelf);
    }]];

    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(350 * NSEC_PER_MSEC)), dispatch_get_main_queue(), ^{
        UIAlertController *sa = weakAlert;
        UITextField *tf = sa.textFields.firstObject;
        if (tf) [tf becomeFirstResponder];
    });
}

static Class get_alert_item_class(void) {
    if (gAlertItemClass) return gAlertItemClass;
    Class base = NSClassFromString(@"SBAlertItem");
    if (!base) {
        prompt_log("SBAlertItem missing\n");
        return Nil;
    }
    Class existing = NSClassFromString(@"HakiosPromptAlertItem");
    if (existing) {
        gAlertItemClass = existing;
        return existing;
    }
    Class cls = objc_allocateClassPair(base, "HakiosPromptAlertItem", 0);
    if (!cls) {
        prompt_log("objc_allocateClassPair failed\n");
        return Nil;
    }
    class_addMethod(cls, sel_registerName("configure:requirePasscodeForActions:"), (IMP)hak_configure, "v@:BB");
    class_addMethod(cls, sel_registerName("shouldShowInLockScreen"), (IMP)hak_yes, "B@:");
    class_addMethod(cls, sel_registerName("forcesModalAlertAppearance"), (IMP)hak_yes, "B@:");
    class_addMethod(cls, sel_registerName("dismissOnLock"), (IMP)hak_no, "B@:");
    objc_registerClassPair(cls);
    gAlertItemClass = cls;
    return cls;
}

static void present_request(NSString *reqId, NSDictionary *payload) {
    dispatch_async(dispatch_get_main_queue(), ^{
        int expected = 0;
        if (!atomic_compare_exchange_strong(&gShowing, &expected, 1)) return;
        gConfigured = NO;
        gActiveReqId = [reqId copy];
        gActivePayload = [payload copy];
        gActiveStart = [NSDate date];

        Class itemCls = get_alert_item_class();
        id ctl = nil;
        @try {
            ctl = [(id)NSClassFromString(@"SBAlertItemsController") sharedInstance];
        } @catch (NSException *e) {}
        if (!itemCls || !ctl) {
            prompt_log("req=%s controller_missing itemCls=%d ctl=%d\n", reqId.UTF8String, itemCls != Nil, ctl != nil);
            write_json_response(reqId, @"cancel", nil, @"controller_missing");
            reset_active_state();
            return;
        }
        id item = [[(id)itemCls alloc] init];
        @try {
            if ([ctl respondsToSelector:NSSelectorFromString(@"activateAlertItem:")]) {
                [ctl activateAlertItem:item];
            } else if ([ctl respondsToSelector:NSSelectorFromString(@"activateAlertItem:animated:")]) {
                [ctl activateAlertItem:item animated:YES];
            } else {
                write_json_response(reqId, @"cancel", nil, @"no_activate_sel");
                reset_active_state();
                return;
            }
            prompt_log("req=%s alert activated\n", reqId.UTF8String);
        } @catch (NSException *e) {
            prompt_log("req=%s activate exception %s\n", reqId.UTF8String, e.reason.UTF8String ?: "");
            write_json_response(reqId, @"cancel", nil, @"activate_exception");
            reset_active_state();
        }
    });
}

static void *prompt_thread(void *arg) {
    (void)arg;
    ensure_queue_dir();
    NSFileManager *fm = [NSFileManager defaultManager];
    for (;;) {
        usleep(150000);
        @autoreleasepool {
            if (atomic_load(&gShowing)) {
                dispatch_async(dispatch_get_main_queue(), ^{
                    if (atomic_load(&gShowing) && gActiveStart &&
                        [[NSDate date] timeIntervalSinceDate:gActiveStart] > kWatchdogSec) {
                        NSString *rid = gActiveReqId;
                        prompt_log("req=%s watchdog triggered, resetting\n", rid.UTF8String ?: "?");
                        write_json_response(rid, @"cancel", nil, @"watchdog");
                        reset_active_state();
                    }
                });
                continue;
            }
            NSArray<NSString *> *files = [fm contentsOfDirectoryAtPath:kQueueDir error:nil];
            if (!files.count) continue;
            NSMutableArray<NSString *> *reqs = [NSMutableArray array];
            for (NSString *fn in files) {
                if ([fn hasSuffix:@".req"]) [reqs addObject:fn];
            }
            if (!reqs.count) continue;
            [reqs sortUsingSelector:@selector(compare:)];

            NSString *fn = reqs.firstObject;
            NSString *reqId = [fn stringByDeletingPathExtension];
            NSString *reqPath = [kQueueDir stringByAppendingPathComponent:fn];
            NSData *data = [NSData dataWithContentsOfFile:reqPath];
            unlink(reqPath.UTF8String);
            if (!data.length) {
                write_json_response(reqId, @"cancel", nil, @"empty_req");
                continue;
            }
            id obj = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
            if (![obj isKindOfClass:[NSDictionary class]]) {
                write_json_response(reqId, @"cancel", nil, @"bad_json");
                continue;
            }
            NSDictionary *payload = (NSDictionary *)obj;
            double createdAt = [payload[@"createdAt"] doubleValue];
            double now = [[NSDate date] timeIntervalSince1970];
            if (createdAt > 0 && (now - createdAt) > kStaleReqAgeSec) {
                write_json_response(reqId, @"cancel", nil, @"stale_req");
                continue;
            }
            present_request(reqId, payload);
        }
    }
    return NULL;
}

__attribute__((constructor))
static void prompt_init(void) {
    ensure_queue_dir();
    prompt_log("init pid=%d (FIFO queue + atomic state + watchdog)\n", getpid());
    pthread_t th;
    pthread_create(&th, NULL, prompt_thread, NULL);
}
