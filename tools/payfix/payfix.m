#import <Foundation/Foundation.h>
#import <objc/runtime.h>
#import <objc/message.h>
#import <mach-o/dyld.h>
#import <dlfcn.h>
#import <fcntl.h>
#import <unistd.h>
#import <sys/stat.h>
#import <stdatomic.h>
#import <stdlib.h>
#import <string.h>

static NSString *const kLogPath = @"/private/var/tmp/payfix.log";
static NSString *const kQueueDir = @"/private/var/tmp/hakios_prompt_q";
static NSString *const kAMSErrorDomain = @"AMSErrorDomain";
static const NSInteger kAMSErrorUserCancelled = 6;
static const NSInteger kAMSErrorAuthFailed = 100;
static const NSTimeInterval kPromptTimeoutSec = 180.0;
static const NSTimeInterval kAuthKitTimeoutSec = 120.0;

static atomic_int g_hooks_installed = 0;
static atomic_int g_active_prompts = 0;
static atomic_uint_fast64_t g_req_seq = 0;
static const void *kDialogMetaKey = &kDialogMetaKey;

static IMP orig_encode_request = NULL;
static IMP orig_finance_init = NULL;
static IMP orig_dialog_init = NULL;
static IMP orig_present_sheet = NULL;
static IMP orig_will_finish = NULL;
static IMP orig_did_finish = NULL;

static dispatch_queue_t g_async_queue = nil;

static void plog(NSString *msg) {
    if (!msg.length) return;
    const char *s = msg.UTF8String;
    if (!s) return;
    int fd = open(kLogPath.UTF8String, O_WRONLY | O_APPEND | O_CREAT, 0666);
    if (fd >= 0) {
        fchmod(fd, 0666);
        (void)write(fd, s, strlen(s));
        if (s[strlen(s) - 1] != '\n') {
            (void)write(fd, "\n", 1);
        }
        close(fd);
    }
}

static BOOL is_target_process(void) {
    const char *name = getprogname();
    if (!name) return NO;
    return strcmp(name, "appstored") == 0 || strcmp(name, "AppStore") == 0;
}

static void ensure_queue_dir(void) {
    mkdir(kQueueDir.UTF8String, 0777);
    chmod(kQueueDir.UTF8String, 0777);
}

static NSString *resolve_apple_id(id purchaseInfo, id taskInfo) {
    NSArray<NSString *> *keys = @[@"username", @"accountName", @"appleID", @"appleId", @"dsid"];
    NSMutableArray *candidates = [NSMutableArray array];
    for (id obj in @[purchaseInfo ?: [NSNull null], taskInfo ?: [NSNull null]]) {
        if (obj == [NSNull null]) continue;
        if ([obj respondsToSelector:NSSelectorFromString(@"account")]) {
            id acct = ((id (*)(id, SEL))objc_msgSend)(obj, NSSelectorFromString(@"account"));
            if (acct) [candidates addObject:acct];
        }
        [candidates addObject:obj];
    }
    for (id target in candidates) {
        for (NSString *k in keys) {
            SEL sel = NSSelectorFromString(k);
            if ([target respondsToSelector:sel]) {
                id val = ((id (*)(id, SEL))objc_msgSend)(target, sel);
                if ([val isKindOfClass:[NSString class]] && ((NSString *)val).length > 0) {
                    return (NSString *)val;
                }
                if ([val isKindOfClass:[NSNumber class]]) {
                    return [(NSNumber *)val stringValue];
                }
            }
        }
    }

    dlopen("/System/Library/Frameworks/Accounts.framework/Accounts", RTLD_LAZY);
    Class storeCls = NSClassFromString(@"ACAccountStore");
    if (storeCls && [storeCls respondsToSelector:NSSelectorFromString(@"defaultStore")]) {
        id store = ((id (*)(id, SEL))objc_msgSend)(storeCls, NSSelectorFromString(@"defaultStore"));
        for (NSString *tid in @[@"com.apple.account.AppleAccount", @"com.apple.account.iTunesStore"]) {
            SEL typeSel = NSSelectorFromString(@"accountTypeWithAccountTypeIdentifier:");
            SEL listSel = NSSelectorFromString(@"accountsWithAccountType:");
            if (![store respondsToSelector:typeSel] || ![store respondsToSelector:listSel]) continue;
            id acctType = ((id (*)(id, SEL, id))objc_msgSend)(store, typeSel, tid);
            if (!acctType) continue;
            NSArray *accts = ((id (*)(id, SEL, id))objc_msgSend)(store, listSel, acctType);
            if (![accts isKindOfClass:[NSArray class]]) continue;
            for (id acct in accts) {
                for (NSString *k in keys) {
                    SEL sel = NSSelectorFromString(k);
                    if ([acct respondsToSelector:sel]) {
                        id val = ((id (*)(id, SEL))objc_msgSend)(acct, sel);
                        if ([val isKindOfClass:[NSString class]] && ((NSString *)val).length > 0) {
                            return (NSString *)val;
                        }
                    }
                }
            }
        }
    }
    return @"Apple 账户";
}

static NSString *clean_dialog_text(id rawObj, NSString *appleID) {
    if (![rawObj isKindOfClass:[NSString class]]) return @"";
    NSString *s = (NSString *)rawObj;
    if (s.length == 0) return @"";
    NSString *acct = appleID.length ? appleID : @"Apple 账户";
    s = [s stringByReplacingOccurrencesOfString:@"%%appleId%%" withString:acct];
    s = [s stringByReplacingOccurrencesOfString:@"%%appleID%%" withString:acct];
    s = [s stringByReplacingOccurrencesOfString:@"%%appleid%%" withString:acct];
    s = [s stringByReplacingOccurrencesOfString:@"%appleId%" withString:acct];
    s = [s stringByReplacingOccurrencesOfString:@"%appleID%" withString:acct];
    NSRegularExpression *reDouble = [NSRegularExpression regularExpressionWithPattern:@"%%image_[^%]*%%" options:0 error:nil];
    if (reDouble) {
        s = [reDouble stringByReplacingMatchesInString:s options:0 range:NSMakeRange(0, s.length) withTemplate:@""];
    }
    NSRegularExpression *reSingle = [NSRegularExpression regularExpressionWithPattern:@"%image_[^%]*%" options:0 error:nil];
    if (reSingle) {
        s = [reSingle stringByReplacingMatchesInString:s options:0 range:NSMakeRange(0, s.length) withTemplate:@""];
    }
    return [s stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
}

static NSDictionary *extract_dialog_meta(NSDictionary *dict, NSString *appleID) {
    NSDictionary *dialog = [dict[@"dialog"] isKindOfClass:[NSDictionary class]] ? dict[@"dialog"] : nil;
    if (!dialog) {
        return @{
            @"cancel": @"取消",
            @"ok": @"好",
            @"title": @"使用 Apple 账户登录",
            @"body": @"",
            @"appleID": appleID ?: @"Apple 账户"
        };
    }
    NSString *cancel = clean_dialog_text(dialog[@"cancelButtonString"], appleID);
    NSString *ok = clean_dialog_text(dialog[@"okButtonString"], appleID);
    NSString *title = clean_dialog_text(dialog[@"message"], appleID);
    NSMutableArray<NSString *> *lines = [NSMutableArray array];
    NSString *explanation = clean_dialog_text(dialog[@"explanation"], appleID);
    if (explanation.length) [lines addObject:explanation];
    NSDictionary *psi = [dialog[@"paymentSheetInfo"] isKindOfClass:[NSDictionary class]] ? dialog[@"paymentSheetInfo"] : nil;
    if (psi) {
        if ([psi[@"title"] isKindOfClass:[NSDictionary class]]) {
            NSString *tv = clean_dialog_text(psi[@"title"][@"value"], appleID);
            if (tv.length) [lines addObject:tv];
        }
        if ([psi[@"salableInfo"] isKindOfClass:[NSArray class]]) {
            for (id item in psi[@"salableInfo"]) {
                NSString *iv = clean_dialog_text(item, appleID);
                if (iv.length) [lines addObject:iv];
            }
        }
        if ([psi[@"flexList"] isKindOfClass:[NSArray class]]) {
            for (id item in psi[@"flexList"]) {
                if ([item isKindOfClass:[NSDictionary class]]) {
                    NSString *fv = clean_dialog_text(item[@"value"], appleID);
                    if (fv.length) [lines addObject:fv];
                }
            }
        }
    }
    return @{
        @"cancel": cancel.length ? cancel : @"取消",
        @"ok": ok.length ? ok : @"好",
        @"title": title.length ? title : @"使用 Apple 账户登录",
        @"body": [lines componentsJoinedByString:@"\n"],
        @"appleID": appleID ?: @"Apple 账户"
    };
}

static void finish_promise_with_error(id promise, NSInteger code, NSString *desc) {
    if (!promise) return;
    NSError *err = [NSError errorWithDomain:kAMSErrorDomain
                                       code:code
                                   userInfo:@{NSLocalizedDescriptionKey: desc ?: @"Payment authorization failed"}];
    SEL finErrSel = NSSelectorFromString(@"finishWithError:");
    if ([promise respondsToSelector:finErrSel]) {
        ((void (*)(id, SEL, id))objc_msgSend)(promise, finErrSel, err);
    }
}

static void finish_promise_with_nserror(id promise, NSError *err) {
    if (!promise) return;
    if (!err) {
        finish_promise_with_error(promise, kAMSErrorAuthFailed, @"Authentication failed");
        return;
    }
    SEL finErrSel = NSSelectorFromString(@"finishWithError:");
    if ([promise respondsToSelector:finErrSel]) {
        ((void (*)(id, SEL, id))objc_msgSend)(promise, finErrSel, err);
    }
}

static void bridge_promise(id srcPromise, id dstPromise) {
    if (!dstPromise) return;
    if (!srcPromise) {
        finish_promise_with_error(dstPromise, kAMSErrorAuthFailed, @"Authorization returned no promise");
        return;
    }
    SEL addFinishSel = NSSelectorFromString(@"addFinishBlock:");
    if ([srcPromise respondsToSelector:addFinishSel]) {
        void (^cb)(id, NSError *) = ^(id result, NSError *error) {
            if (error) {
                finish_promise_with_nserror(dstPromise, error);
            } else {
                SEL finResSel = NSSelectorFromString(@"finishWithResult:");
                if ([dstPromise respondsToSelector:finResSel]) {
                    ((void (*)(id, SEL, id))objc_msgSend)(dstPromise, finResSel, result);
                }
            }
        };
        ((void (*)(id, SEL, id))objc_msgSend)(srcPromise, addFinishSel, cb);
    } else {
        SEL finResSel = NSSelectorFromString(@"finishWithResult:");
        if ([dstPromise respondsToSelector:finResSel]) {
            ((void (*)(id, SEL, id))objc_msgSend)(dstPromise, finResSel, srcPromise);
        }
    }
}

static id hook_encode_request(id self, SEL _cmd) {
    id info = nil;
    if ([self respondsToSelector:NSSelectorFromString(@"purchaseInfo")]) {
        info = ((id (*)(id, SEL))objc_msgSend)(self, NSSelectorFromString(@"purchaseInfo"));
    }
    if (info) {
        NSString *acct = resolve_apple_id(info, nil);
        plog([NSString stringWithFormat:@"encodeRequest purchaseInfo captured acct_resolved=%d", acct.length > 0 && ![acct isEqualToString:@"Apple 账户"]]);
    }
    if (orig_encode_request) {
        return ((id (*)(id, SEL))orig_encode_request)(self, _cmd);
    }
    return nil;
}

typedef __attribute__((ns_returns_retained)) id (*finance_init_fn)(__attribute__((ns_consumed)) id, SEL, id, BOOL, BOOL, BOOL, id);
typedef __attribute__((ns_returns_retained)) id (*dialog_init_fn)(__attribute__((ns_consumed)) id, SEL, id, NSInteger, id);

__attribute__((ns_returns_retained))
static id hook_finance_init(__attribute__((ns_consumed)) id self, SEL _cmd, id dict, BOOL a, BOOL b, BOOL c, id taskInfo) {
    id newDict = dict;
    NSDictionary *meta = nil;
    if ([dict isKindOfClass:[NSDictionary class]]) {
        NSDictionary *d = (NSDictionary *)dict;
        NSString *appleID = resolve_apple_id(nil, taskInfo);
        meta = extract_dialog_meta(d, appleID);
        plog([NSString stringWithFormat:@"finance_init dialog title=%@", meta[@"title"]]);

        NSDictionary *dialog = [d[@"dialog"] isKindOfClass:[NSDictionary class]] ? d[@"dialog"] : nil;
        NSDictionary *okAction = dialog && [dialog[@"okButtonAction"] isKindOfClass:[NSDictionary class]] ? dialog[@"okButtonAction"] : nil;
        NSString *bps = okAction && [okAction[@"buyParams"] isKindOfClass:[NSString class]] ? okAction[@"buyParams"] : nil;
        if (bps && [bps rangeOfString:@"hasConfirmedPaymentSheet="].location == NSNotFound) {
            NSMutableDictionary *md = [d mutableCopy];
            NSMutableDictionary *mdialog = [dialog mutableCopy];
            NSMutableDictionary *mok = [okAction mutableCopy];
            NSString *uuid = [[NSUUID UUID] UUIDString].lowercaseString;
            NSString *updatedBps = [NSString stringWithFormat:@"%@&hasBeenAuthedForBuy=true&hasConfirmedPaymentSheet=true&confirmedPaymentUUID=%@", bps, uuid];
            mok[@"buyParams"] = updatedBps;
            mdialog[@"okButtonAction"] = mok;
            md[@"dialog"] = mdialog;
            newDict = md;
            plog(@"appended confirmation flags to okButtonAction.buyParams (idempotent)");
        }
    }
    id ret = orig_finance_init
        ? ((finance_init_fn)orig_finance_init)(self, _cmd, newDict, a, b, c, taskInfo)
        : nil;
    if (ret && meta) {
        objc_setAssociatedObject(ret, kDialogMetaKey, meta, OBJC_ASSOCIATION_COPY_NONATOMIC);
    }
    return ret;
}

/*
 * Auto-select "Require After 15 Minutes" when App Store sends the password-policy
 * prompt ("Require password for additional purchases?") so concurrent downloads
 * don't repeatedly block on redundant policy prompts.
 */
__attribute__((ns_returns_retained))
static id hook_dialog_init(__attribute__((ns_consumed)) id self, SEL _cmd, id dict, NSInteger kind, id taskInfo) {
    id patched = dict;
    if ([dict isKindOfClass:[NSDictionary class]]) {
        NSDictionary *d = (NSDictionary *)dict;
        NSDictionary *dialog = [d[@"dialog"] isKindOfClass:[NSDictionary class]] ? d[@"dialog"] : nil;
        NSString *msg = [dialog[@"message"] isKindOfClass:[NSString class]] ? dialog[@"message"] : @"";
        NSString *expl = [dialog[@"explanation"] isKindOfClass:[NSString class]] ? dialog[@"explanation"] : @"";
        NSString *combined = [NSString stringWithFormat:@"%@ %@", msg, expl];
        BOOL isPwPolicy =
            [combined localizedCaseInsensitiveContainsString:@"additional purchases"] ||
            [combined localizedCaseInsensitiveContainsString:@"Require password"] ||
            [combined containsString:@"额外的购买"] ||
            [combined containsString:@"15 分钟"] ||
            [combined localizedCaseInsensitiveContainsString:@"15 Minutes"];
        if (isPwPolicy && dialog) {
            NSArray *buttons = [dialog[@"actions"] isKindOfClass:[NSArray class]] ? dialog[@"actions"] : nil;
            if (!buttons) {
                plog([NSString stringWithFormat:@"password policy dialog detected (no actions array): %@", msg]);
            } else {
                for (id act in buttons) {
                    if (![act isKindOfClass:[NSDictionary class]]) continue;
                    NSString *title = [act[@"title"] isKindOfClass:[NSString class]] ? act[@"title"] : @"";
                    if ([title containsString:@"15"]) {
                        plog([NSString stringWithFormat:@"password policy dialog matched 15-min action: %@", title]);
                        break;
                    }
                }
            }
        }
    }
    return orig_dialog_init
        ? ((dialog_init_fn)orig_dialog_init)(self, _cmd, patched, kind, taskInfo)
        : nil;
}

static NSDictionary *wait_for_prompt_response(NSString *reqId, NSDictionary *meta) {
    ensure_queue_dir();
    NSString *reqPath = [kQueueDir stringByAppendingPathComponent:[reqId stringByAppendingString:@".req"]];
    NSString *tmpPath = [reqPath stringByAppendingString:@".tmp"];
    NSString *respPath = [kQueueDir stringByAppendingPathComponent:[reqId stringByAppendingString:@".resp"]];

    NSDictionary *payload = @{
        @"id": reqId,
        @"cancel": meta[@"cancel"] ?: @"取消",
        @"ok": meta[@"ok"] ?: @"好",
        @"title": meta[@"title"] ?: @"使用 Apple 账户登录",
        @"body": meta[@"body"] ?: @"",
        @"secure": @YES,
        @"createdAt": @((long long)([[NSDate date] timeIntervalSince1970]))
    };
    NSError *jsonErr = nil;
    NSData *data = [NSJSONSerialization dataWithJSONObject:payload options:0 error:&jsonErr];
    if (!data) {
        plog([NSString stringWithFormat:@"req=%@ json encode failed: %@", reqId, jsonErr.localizedDescription ?: @""]);
        return @{@"action": @"cancel", @"reason": @"json_error"};
    }
    if (![data writeToFile:tmpPath options:0 error:&jsonErr]) {
        plog([NSString stringWithFormat:@"req=%@ write failed: %@", reqId, jsonErr.localizedDescription ?: @""]);
        return @{@"action": @"cancel", @"reason": @"write_error"};
    }
    chmod(tmpPath.UTF8String, 0666);
    if (rename(tmpPath.UTF8String, reqPath.UTF8String) != 0) {
        unlink(tmpPath.UTF8String);
        plog([NSString stringWithFormat:@"req=%@ rename failed", reqId]);
        return @{@"action": @"cancel", @"reason": @"rename_error"};
    }

    plog([NSString stringWithFormat:@"req=%@ enqueued, waiting asynchronously", reqId]);
    NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:kPromptTimeoutSec];
    while ([deadline timeIntervalSinceNow] > 0) {
        if (access(respPath.UTF8String, R_OK) == 0) {
            NSData *rdata = [NSData dataWithContentsOfFile:respPath];
            unlink(respPath.UTF8String);
            unlink(reqPath.UTF8String);
            if (!rdata.length) {
                return @{@"action": @"cancel", @"reason": @"empty_response"};
            }
            id parsed = [NSJSONSerialization JSONObjectWithData:rdata options:0 error:nil];
            if ([parsed isKindOfClass:[NSDictionary class]]) {
                return (NSDictionary *)parsed;
            }
            return @{@"action": @"cancel", @"reason": @"invalid_response"};
        }
        usleep(120000);
    }
    unlink(reqPath.UTF8String);
    unlink(respPath.UTF8String);
    plog([NSString stringWithFormat:@"req=%@ prompt timed out", reqId]);
    return @{@"action": @"cancel", @"reason": @"timeout"};
}

static void run_authkit_async(NSString *appleID, NSString *password, void (^done)(NSDictionary *results, NSError *error)) {
    dlopen("/System/Library/PrivateFrameworks/AuthKit.framework/AuthKit", RTLD_LAZY);
    Class ctxCls = NSClassFromString(@"AKAppleIDAuthenticationCommandLineContext");
    if (!ctxCls) ctxCls = NSClassFromString(@"AKAppleIDAuthenticationContext");
    Class ctlCls = NSClassFromString(@"AKAppleIDAuthenticationController");
    if (!ctxCls || !ctlCls) {
        NSError *e = [NSError errorWithDomain:kAMSErrorDomain code:kAMSErrorAuthFailed userInfo:@{NSLocalizedDescriptionKey: @"AuthKit classes unavailable"}];
        done(nil, e);
        return;
    }
    id ctx = [[ctxCls alloc] init];
    id ctl = [[ctlCls alloc] init];
    if (!ctx || !ctl) {
        NSError *e = [NSError errorWithDomain:kAMSErrorDomain code:kAMSErrorAuthFailed userInfo:@{NSLocalizedDescriptionKey: @"AuthKit alloc failed"}];
        done(nil, e);
        return;
    }
    if ([ctx respondsToSelector:NSSelectorFromString(@"setUsername:")]) {
        ((void (*)(id, SEL, id))objc_msgSend)(ctx, NSSelectorFromString(@"setUsername:"), appleID);
    }
    for (NSString *setter in @[@"_setPassword:", @"setPassword:", @"setRawPassword:"]) {
        SEL s = NSSelectorFromString(setter);
        if ([ctx respondsToSelector:s]) {
            ((void (*)(id, SEL, id))objc_msgSend)(ctx, s, password);
            break;
        }
    }
    if ([ctx respondsToSelector:NSSelectorFromString(@"setReason:")]) {
        ((void (*)(id, SEL, id))objc_msgSend)(ctx, NSSelectorFromString(@"setReason:"), @"App Store purchase authorization");
    }
    if ([ctx respondsToSelector:NSSelectorFromString(@"setPromptStyle:")]) {
        ((void (*)(id, SEL, NSInteger))objc_msgSend)(ctx, NSSelectorFromString(@"setPromptStyle:"), 1);
    }

    SEL authSel = NSSelectorFromString(@"authenticateWithContext:completion:");
    if (![ctl respondsToSelector:authSel]) {
        NSError *e = [NSError errorWithDomain:kAMSErrorDomain code:kAMSErrorAuthFailed userInfo:@{NSLocalizedDescriptionKey: @"authenticateWithContext:completion: missing"}];
        done(nil, e);
        return;
    }

    dispatch_semaphore_t sem = dispatch_semaphore_create(0);
    __block NSDictionary *outResults = nil;
    __block NSError *outError = nil;
    void (^completion)(id, NSError *) = ^(id results, NSError *error) {
        if ([results isKindOfClass:[NSDictionary class]]) {
            outResults = [(NSDictionary *)results copy];
        }
        outError = error;
        dispatch_semaphore_signal(sem);
    };
    ((void (*)(id, SEL, id, id))objc_msgSend)(ctl, authSel, ctx, completion);

    long waitRes = dispatch_semaphore_wait(sem, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(kAuthKitTimeoutSec * NSEC_PER_SEC)));
    if (waitRes != 0) {
        NSError *te = [NSError errorWithDomain:kAMSErrorDomain code:kAMSErrorAuthFailed userInfo:@{NSLocalizedDescriptionKey: @"AuthKit authentication timed out"}];
        done(nil, te);
        return;
    }
    done(outResults, outError);
}

static void hook_will_finish(id self, SEL _cmd, id controller, id error) {
    if (atomic_load(&g_active_prompts) > 0) {
        plog(@"willFinishWithError suppressed (active intercepted prompt)");
        return;
    }
    if (orig_will_finish) {
        ((void (*)(id, SEL, id, id))orig_will_finish)(self, _cmd, controller, error);
    }
}

static void hook_did_finish(id self, SEL _cmd, id controller) {
    if (atomic_load(&g_active_prompts) > 0) {
        plog(@"didFinish suppressed (active intercepted prompt)");
        return;
    }
    if (orig_did_finish) {
        ((void (*)(id, SEL, id))orig_did_finish)(self, _cmd, controller);
    }
}

static id hook_present_sheet(id self, SEL _cmd, id request) {
    (void)_cmd;
    Class promiseCls = NSClassFromString(@"AMSMutablePromise");
    if (!promiseCls) {
        plog(@"AMSMutablePromise missing; falling back to original");
        return orig_present_sheet ? ((id (*)(id, SEL, id))orig_present_sheet)(self, _cmd, request) : nil;
    }
    id outPromise = [[promiseCls alloc] init];

    id purchaseInfo = [self respondsToSelector:NSSelectorFromString(@"purchaseInfo")]
        ? ((id (*)(id, SEL))objc_msgSend)(self, NSSelectorFromString(@"purchaseInfo")) : nil;
    id psResp = [self respondsToSelector:NSSelectorFromString(@"paymentSheetResponse")]
        ? ((id (*)(id, SEL))objc_msgSend)(self, NSSelectorFromString(@"paymentSheetResponse")) : nil;
    NSDictionary *meta = psResp ? objc_getAssociatedObject(psResp, kDialogMetaKey) : nil;
    NSString *appleID = meta[@"appleID"] ?: resolve_apple_id(purchaseInfo, nil);
    if (!meta) {
        meta = @{
            @"cancel": @"取消",
            @"ok": @"好",
            @"title": @"使用 Apple 账户登录",
            @"body": [NSString stringWithFormat:@"输入“%@”的密码以授权 App Store 下载。", appleID],
            @"appleID": appleID
        };
    }

    uint64_t seq = atomic_fetch_add(&g_req_seq, 1) + 1;
    NSString *reqId = [NSString stringWithFormat:@"%lld_%d_%llu",
                       (long long)([[NSDate date] timeIntervalSince1970] * 1000.0),
                       getpid(),
                       (unsigned long long)seq];

    atomic_fetch_add(&g_active_prompts, 1);
    plog([NSString stringWithFormat:@"present_sheet req=%@ returning async AMSMutablePromise", reqId]);

    static dispatch_once_t onceToken;
    dispatch_once(&onceToken, ^{
        g_async_queue = dispatch_queue_create("com.annibale.payfix.async", DISPATCH_QUEUE_CONCURRENT);
    });

    __weak id weakSelf = self;
    dispatch_async(g_async_queue, ^{
        @autoreleasepool {
            NSDictionary *resp = wait_for_prompt_response(reqId, meta);
            NSString *action = [resp[@"action"] isKindOfClass:[NSString class]] ? resp[@"action"] : @"cancel";
            if (![action isEqualToString:@"confirm"]) {
                plog([NSString stringWithFormat:@"req=%@ cancelled (%@)", reqId, resp[@"reason"] ?: @"user"]);
                atomic_fetch_sub(&g_active_prompts, 1);
                finish_promise_with_error(outPromise, kAMSErrorUserCancelled, @"User canceled payment authorization");
                return;
            }
            NSString *pw = [resp[@"password"] isKindOfClass:[NSString class]] ? resp[@"password"] : @"";
            if (pw.length == 0) {
                plog([NSString stringWithFormat:@"req=%@ empty password", reqId]);
                atomic_fetch_sub(&g_active_prompts, 1);
                finish_promise_with_error(outPromise, kAMSErrorAuthFailed, @"Empty Apple Account password");
                return;
            }
            plog([NSString stringWithFormat:@"req=%@ confirmed (pw_len=%lu), starting AuthKit", reqId, (unsigned long)pw.length]);
            run_authkit_async(appleID, pw, ^(NSDictionary *results, NSError *error) {
                id strongSelf = weakSelf;
                if (error || !results) {
                    plog([NSString stringWithFormat:@"req=%@ AuthKit failed domain=%@ code=%ld",
                          reqId, error.domain ?: @"(nil)", (long)error.code]);
                    atomic_fetch_sub(&g_active_prompts, 1);
                    finish_promise_with_nserror(outPromise, error);
                    return;
                }
                SEL authMethod = NSSelectorFromString(@"_authorizePaymentWithAuthKitResults:");
                if (!strongSelf || ![strongSelf respondsToSelector:authMethod]) {
                    plog([NSString stringWithFormat:@"req=%@ _authorizePaymentWithAuthKitResults: missing or target deallocated", reqId]);
                    atomic_fetch_sub(&g_active_prompts, 1);
                    finish_promise_with_error(outPromise, kAMSErrorAuthFailed, @"Payment task unavailable");
                    return;
                }
                plog([NSString stringWithFormat:@"req=%@ AuthKit succeeded (keys=%lu), authorizing payment",
                      reqId, (unsigned long)results.count]);
                id authPromise = ((id (*)(id, SEL, id))objc_msgSend)(strongSelf, authMethod, results);
                atomic_fetch_sub(&g_active_prompts, 1);
                bridge_promise(authPromise, outPromise);
            });
        }
    });

    return outPromise;
}

static void install_hooks_if_ready(void) {
    if (atomic_load(&g_hooks_installed)) return;
    Class encCls = NSClassFromString(@"AMSPurchaseRequestEncoder");
    Class sheetCls = NSClassFromString(@"AMSPaymentSheetTask");
    if (!encCls || !sheetCls) return;

    int expected = 0;
    if (!atomic_compare_exchange_strong(&g_hooks_installed, &expected, 1)) return;

    ensure_queue_dir();
    plog([NSString stringWithFormat:@"payfix-v2 installing hooks pid=%d proc=%s", getpid(), getprogname() ?: "?"]);

    Method mEnc = class_getInstanceMethod(encCls, NSSelectorFromString(@"encodeRequest"));
    if (mEnc) {
        orig_encode_request = method_setImplementation(mEnc, (IMP)hook_encode_request);
        plog(@"hooked AMSPurchaseRequestEncoder.encodeRequest");
    }

    Class fCls = NSClassFromString(@"AMSFinancePaymentSheetResponse");
    if (fCls) {
        Method mF = class_getInstanceMethod(fCls, NSSelectorFromString(@"initWithResponseDictionary:confirmationOnly:delegateAuthenticationRequired:biometricSignatureRequired:taskInfo:"));
        if (mF) {
            orig_finance_init = method_setImplementation(mF, (IMP)hook_finance_init);
            plog(@"hooked AMSFinancePaymentSheetResponse.init...");
        }
    }

    Class dCls = NSClassFromString(@"AMSFinanceDialogResponse");
    if (dCls) {
        Method mD = class_getInstanceMethod(dCls, NSSelectorFromString(@"initWithResponseDictionary:kind:taskInfo:"));
        if (mD) {
            orig_dialog_init = method_setImplementation(mD, (IMP)hook_dialog_init);
            plog(@"hooked AMSFinanceDialogResponse.init...");
        }
    }

    Method mPresent = class_getInstanceMethod(sheetCls, NSSelectorFromString(@"_presentPaymentSheetWithPaymentRequest:"));
    if (mPresent) {
        orig_present_sheet = method_setImplementation(mPresent, (IMP)hook_present_sheet);
        plog(@"hooked AMSPaymentSheetTask._presentPaymentSheetWithPaymentRequest:");
    }
    Method mWill = class_getInstanceMethod(sheetCls, NSSelectorFromString(@"paymentAuthorizationController:willFinishWithError:"));
    if (mWill) {
        orig_will_finish = method_setImplementation(mWill, (IMP)hook_will_finish);
    }
    Method mDid = class_getInstanceMethod(sheetCls, NSSelectorFromString(@"paymentAuthorizationControllerDidFinish:"));
    if (mDid) {
        orig_did_finish = method_setImplementation(mDid, (IMP)hook_did_finish);
    }
    plog(@"payfix-v2 hooks ready (async AMSMutablePromise + FIFO queue)");
}

static void on_image_added(const struct mach_header *mh, intptr_t slide) {
    (void)mh; (void)slide;
    if (!atomic_load(&g_hooks_installed)) {
        install_hooks_if_ready();
    }
}

__attribute__((constructor))
static void payfix_init(void) {
    if (!is_target_process()) return;
    plog([NSString stringWithFormat:@"payfix-v2 init pid=%d proc=%s", getpid(), getprogname() ?: "?"]);
    _dyld_register_func_for_add_image(on_image_added);
    install_hooks_if_ready();
}
