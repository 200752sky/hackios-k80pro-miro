#import <UIKit/UIKit.h>
#import <Foundation/Foundation.h>
#import <pthread.h>
#include <unistd.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

static NSString *const kReqPath = @"/private/var/tmp/hakios_prompt_req";
static NSString *const kRespPath = @"/private/var/tmp/hakios_prompt_resp";
static NSString *const kRespTmp = @"/private/var/tmp/hakios_prompt_resp.tmp";
static UIWindow *gWindow = nil;
static UIAlertController *gAlert = nil;
static BOOL gShowing = NO;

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

static void dismiss_prompt(void) {
    if (gAlert) {
        UIAlertController *a = gAlert;
        gAlert = nil;
        [a dismissViewControllerAnimated:YES completion:^{
            if (gWindow) { gWindow.hidden = YES; gWindow = nil; }
            gShowing = NO;
        }];
    } else {
        gShowing = NO;
    }
}

static void present_prompt(NSString *title, NSString *message, NSString *okLabel, NSString *cancelLabel) {
    dispatch_async(dispatch_get_main_queue(), ^{
        if (gShowing) return;
        gShowing = YES;
        UIWindowScene *scene = nil;
        NSUInteger sceneCount = 0;
        for (UIScene *s in UIApplication.sharedApplication.connectedScenes) {
            if (![s isKindOfClass:[UIWindowScene class]]) continue;
            sceneCount++;
            UIWindowScene *ws = (UIWindowScene *)s;
            if (ws.activationState == UISceneActivationStateForegroundActive) { scene = ws; break; }
            if (!scene) scene = ws;
        }
        prompt_log("present prompt scenes=%lu scene=%d\n", (unsigned long)sceneCount, scene != nil);
        UIViewController *host = nil;
        UIWindow *hostWindow = nil;
        if (scene) {
            for (UIWindow *win in scene.windows) {
                if (win.isKeyWindow && win.rootViewController) { hostWindow = win; host = win.rootViewController; break; }
            }
            if (!host) {
                for (UIWindow *win in scene.windows) {
                    if (win.rootViewController) { hostWindow = win; host = win.rootViewController; break; }
                }
            }
        }
        if (!host) {
            UIWindow *w = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
            if (scene) w.windowScene = scene;
            w.windowLevel = UIWindowLevelAlert + 100;
            UIViewController *root = [[UIViewController alloc] init];
            root.view.backgroundColor = [UIColor clearColor];
            w.rootViewController = root;
            [w makeKeyAndVisible];
            gWindow = w;
            hostWindow = w;
            host = root;
        }
        while (host.presentedViewController) host = host.presentedViewController;
        prompt_log("present host=%s window=%d\n", host ? "yes" : "no", hostWindow != nil);
        UIAlertController *alert = [UIAlertController alertControllerWithTitle:title
            message:message preferredStyle:UIAlertControllerStyleAlert];
        [alert addAction:[UIAlertAction actionWithTitle:cancelLabel style:UIAlertActionStyleCancel handler:^(UIAlertAction *a) {
            write_response("cancel");
            dismiss_prompt();
        }]];
        [alert addTextFieldWithConfigurationHandler:^(UITextField *tf) {
            tf.secureTextEntry = YES;
            tf.placeholder = @"Apple ID 密码";
            tf.autocapitalizationType = UITextAutocapitalizationTypeNone;
            tf.autocorrectionType = UITextAutocorrectionTypeNo;
            tf.textContentType = UITextContentTypePassword;
        }];
        [alert addAction:[UIAlertAction actionWithTitle:okLabel style:UIAlertActionStyleDefault handler:^(UIAlertAction *a) {
            NSString *pw = alert.textFields.firstObject.text ?: @"";
            NSString *resp = [@"confirm\n" stringByAppendingString:pw];
            write_response(resp.UTF8String);
            dismiss_prompt();
        }]];
        gAlert = alert;
        [host presentViewController:alert animated:YES completion:^{
            UITextField *tf = alert.textFields.firstObject;
            [tf becomeFirstResponder];
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(250 * NSEC_PER_MSEC)), dispatch_get_main_queue(), ^{
                [tf becomeFirstResponder];
            });
        }];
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
    pthread_t th;
    pthread_create(&th, NULL, prompt_thread, NULL);
}
