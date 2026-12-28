#import <UIKit/UIKit.h>
#import <Foundation/Foundation.h>
#import <objc/runtime.h>
#import <pthread.h>
#include <unistd.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

@interface NSObject (SBDynamic)
+ (id)sharedInstance;
- (void)activateAlertItem:(id)item;
- (void)activateAlertItem:(id)item animated:(BOOL)animated;
- (void)deactivateAlertItem:(id)item;
- (void)dismiss;
@end

static NSString *const kReqPath = @"/private/var/tmp/hakios_prompt_req";
static NSString *const kRespPath = @"/private/var/tmp/hakios_prompt_resp";
static NSString *const kRespTmp = @"/private/var/tmp/hakios_prompt_resp.tmp";
static BOOL gShowing = NO;
static Class gAlertItemClass = Nil;
static NSString *gAlertTitle = nil;
static NSString *gAlertMessage = nil;
static NSString *gAlertOk = nil;
static NSString *gAlertCancel = nil;
static UIAlertController *gActiveAlert = nil;

static void prompt_log(const char *fmt, ...) {
    int fd = open("/private/var/tmp/hakios_prompt.log", 0x209, 0644);
    if (fd < 0) return;
    char buf[1024];
    va_list ap; va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n > 0) write(fd, buf, (size_t)n);
    close(fd);
}

static void write_response(const char *resp) {
    FILE *f = fopen(kRespTmp.UTF8String, "wb");
    if (f) { fwrite(resp, 1, strlen(resp), f); fclose(f); }
    rename(kRespTmp.UTF8String, kRespPath.UTF8String);
    if (strncmp(resp, "confirm", 7) == 0) prompt_log("prompt response=confirm\n");
    else prompt_log("prompt response=cancel\n");
}

static void dump_class_methods(const char *name) {
    Class cls = NSClassFromString([NSString stringWithUTF8String:name]);
    prompt_log("class %s %s\n", name, cls ? "FOUND" : "MISSING");
    if (!cls) return;
    unsigned int n = 0;
    Method *ms = class_copyMethodList(cls, &n);
    for (unsigned int i = 0; i < n; i++) {
        const char *s = sel_getName(method_getName(ms[i]));
        if (s && (strstr(s, "alert") || strstr(s, "Alert") || strstr(s, "dismiss") || strstr(s, "configure"))) {
            prompt_log("  %s | %s\n", s, method_getTypeEncoding(ms[i]) ? method_getTypeEncoding(ms[i]) : "");
        }
    }
    free(ms);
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
    gActiveAlert = nil;
    gShowing = NO;
}

static UIAlertController *hak_alertController(id self, SEL _cmd) {
    (void)_cmd;
    if (gActiveAlert) { prompt_log("hak_alertController returning cached alert\n"); return gActiveAlert; }
    prompt_log("hak_alertController called\n");
    UIAlertController *alert = [UIAlertController alertControllerWithTitle:gAlertTitle
        message:gAlertMessage preferredStyle:UIAlertControllerStyleAlert];
    [alert addAction:[UIAlertAction actionWithTitle:gAlertCancel style:UIAlertActionStyleCancel handler:^(UIAlertAction *a) {
        write_response("cancel");
        dismiss_prompt_item(self);
    }]];
    [alert addTextFieldWithConfigurationHandler:^(UITextField *tf) {
        tf.secureTextEntry = YES;
        tf.placeholder = @"Apple ID 密码";
        tf.autocapitalizationType = UITextAutocapitalizationTypeNone;
        tf.autocorrectionType = UITextAutocorrectionTypeNo;
        tf.textContentType = UITextContentTypePassword;
    }];
    [alert addAction:[UIAlertAction actionWithTitle:gAlertOk style:UIAlertActionStyleDefault handler:^(UIAlertAction *a) {
        NSString *pw = alert.textFields.firstObject.text ?: @"";
        NSString *resp = [@"confirm\n" stringByAppendingString:pw];
        write_response(resp.UTF8String);
        dismiss_prompt_item(self);
    }]];
    gActiveAlert = alert;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(350 * NSEC_PER_MSEC)), dispatch_get_main_queue(), ^{
        UITextField *tf = alert.textFields.firstObject;
        [tf becomeFirstResponder];
    });
    return alert;
}

static Class get_alert_item_class(void) {
    if (gAlertItemClass) return gAlertItemClass;
    Class base = NSClassFromString(@"SBAlertItem");
    if (!base) { prompt_log("SBAlertItem missing\n"); return Nil; }
    Class cls = objc_allocateClassPair(base, "HakiosPromptAlertItem", 0);
    if (!cls) { prompt_log("objc_allocateClassPair failed\n"); return Nil; }
    class_addMethod(cls, sel_registerName("alertController"), (IMP)hak_alertController, "@@:");
    objc_registerClassPair(cls);
    gAlertItemClass = cls;
    return cls;
}

static void present_prompt(NSString *title, NSString *message, NSString *okLabel, NSString *cancelLabel) {
    dispatch_async(dispatch_get_main_queue(), ^{
        if (gShowing) return;
        gShowing = YES;
        gAlertTitle = title;
        gAlertMessage = message;
        gAlertOk = okLabel;
        gAlertCancel = cancelLabel;
        Class itemCls = get_alert_item_class();
        id ctl = nil;
        @try {
            ctl = [(id)NSClassFromString(@"SBAlertItemsController") sharedInstance];
        } @catch (NSException *e) {
            prompt_log("controller exception %s\n", e.reason.UTF8String ?: "");
        }
        prompt_log("present alert item class=%d controller=%d\n", itemCls != Nil, ctl != nil);
        if (!itemCls || !ctl) {
            gShowing = NO;
            return;
        }
        id item = [[(id)itemCls alloc] init];
        @try {
            if ([ctl respondsToSelector:NSSelectorFromString(@"activateAlertItem:")]) {
                [ctl activateAlertItem:item];
                prompt_log("activated via activateAlertItem:\n");
            } else if ([ctl respondsToSelector:NSSelectorFromString(@"activateAlertItem:animated:")]) {
                [ctl activateAlertItem:item animated:YES];
                prompt_log("activated via activateAlertItem:animated:\n");
            } else {
                prompt_log("no activate selector on controller\n");
                gShowing = NO;
            }
        } @catch (NSException *e) {
            prompt_log("activate exception %s\n", e.reason.UTF8String ?: "");
            gShowing = NO;
        }
    });
}

static void *prompt_thread(void *arg) {
    (void)arg;
    NSString *last = nil;
    for (;;) {
        usleep(150000);
        if (![[NSFileManager defaultManager] fileExistsAtPath:kReqPath]) { last = nil; continue; }
        if ([[NSFileManager defaultManager] fileExistsAtPath:kRespPath]) continue;
        NSString *req = [NSString stringWithContentsOfFile:kReqPath encoding:NSUTF8StringEncoding error:nil];
        if (req.length == 0) continue;
        if ([req isEqualToString:last]) continue;
        last = req;
        NSArray<NSString *> *parts = [req componentsSeparatedByString:@"\n"];
        NSString *cancelLabel = parts.count > 0 && parts[0].length ? parts[0] : @"取消";
        NSString *okLabel = parts.count > 1 && parts[1].length ? parts[1] : @"好";
        NSString *title = parts.count > 2 && parts[2].length ? parts[2] : @"App Store";
        NSString *message = parts.count > 3 ? [[parts subarrayWithRange:NSMakeRange(3, parts.count - 3)] componentsJoinedByString:@"\n"] : @"";
        if (message.length > 1800) message = [[message substringToIndex:1800] stringByAppendingString:@"\n..."];
        present_prompt(title, message, okLabel, cancelLabel);
    }
    return NULL;
}

__attribute__((constructor)) static void prompt_init(void) {
    prompt_log("prompt init pid=%d\n", getpid());
    dispatch_async(dispatch_get_main_queue(), ^{
        dump_class_methods("SBAlertItem");
        dump_class_methods("SBAlertItemsController");
    });
    pthread_t th;
    pthread_create(&th, NULL, prompt_thread, NULL);
}
