#import <Foundation/Foundation.h>
#import <objc/runtime.h>
#import <dlfcn.h>
#import <Accounts/Accounts.h>
#include <stdio.h>
#include <stdarg.h>
#include <unistd.h>
@interface NSObject (AKDecl)
- (void)setUsername:(NSString *)u;
- (void)_setPassword:(NSString *)p;
- (void)setPassword:(NSString *)p;
- (void)setReason:(NSString *)r;
- (void)setShouldSkipSettingsPrompt:(BOOL)b;
- (void)authenticateWithContext:(id)ctx completion:(void (^)(NSDictionary *results, NSError *error))completion;
@end

static FILE *lf;
static void lg(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    vfprintf(lf ? lf : stderr, fmt, ap);
    va_end(ap);
    if (lf) fflush(lf);
}
static void dumpClass(const char *name) {
    Class cls = NSClassFromString([NSString stringWithUTF8String:name]);
    lg("== CLASS %s %s\n", name, cls ? "FOUND" : "NOTFOUND");
    if (!cls) return;
    unsigned int n = 0;
    Method *ms = class_copyMethodList(cls, &n);
    lg("methods %u\n", n);
    for (unsigned int i = 0; i < n; i++) {
        lg("  %s | %s\n", sel_getName(method_getName(ms[i])), method_getTypeEncoding(ms[i]));
    }
    free(ms);
}

int main(int argc, char **argv) {
    @autoreleasepool {
        lf = fopen("/private/var/tmp/aktest.log", "w");
        lg("aktest begin pid=%d\n", getpid());
        NSString *user = [NSString stringWithContentsOfFile:@"/private/var/tmp/akuser" encoding:NSUTF8StringEncoding error:nil];
        NSString *pw = [NSString stringWithContentsOfFile:@"/private/var/tmp/akpw" encoding:NSUTF8StringEncoding error:nil];
        user = [user stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
        pw = [pw stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
        if (!user.length) {
            @try {
                ACAccountStore *store = [[ACAccountStore alloc] init];
                NSArray *types = @[@"com.apple.account.AppleAccount", @"com.apple.account.iTunesStore"];
                for (NSString *tid in types) {
                    ACAccountType *type = [store accountTypeWithAccountTypeIdentifier:tid];
                    NSArray *accts = [store accountsWithAccountType:type];
                    lg("account type %s count=%lu\n", tid.UTF8String, (unsigned long)accts.count);
                    for (ACAccount *a in accts) {
                        if (!user.length && a.username.length) user = a.username;
                    }
                }
            } @catch (NSException *e) {
                lg("account lookup exception %s\n", e.reason.UTF8String ?: "");
            }
        }
        lg("user_present=%d pw_present=%d\n", user.length > 0, pw.length > 0);
        if (!dlopen("/System/Library/PrivateFrameworks/AuthKit.framework/AuthKit", RTLD_NOW)) {
            lg("dlopen failed: %s\n", dlerror());
        } else lg("dlopen ok\n");
        dumpClass("AKAppleIDAuthenticationContext");
        dumpClass("AKAppleIDAuthenticationController");
        Class ctxCls = NSClassFromString(@"AKAppleIDAuthenticationContext");
        Class ctlCls = NSClassFromString(@"AKAppleIDAuthenticationController");
        if (!ctxCls || !ctlCls) { lg("missing classes\n"); return 1; }
        id ctx = [[ctxCls alloc] init];
        if ([ctx respondsToSelector:@selector(setUsername:)]) { [ctx setUsername:user]; lg("setUsername ok\n"); }
        if ([ctx respondsToSelector:@selector(_setPassword:)]) { [ctx _setPassword:pw]; lg("_setPassword ok\n"); }
        else if ([ctx respondsToSelector:@selector(setPassword:)]) { [ctx setPassword:pw]; lg("setPassword ok\n"); }
        else lg("no password setter\n");
        if ([ctx respondsToSelector:@selector(setReason:)]) [ctx setReason:@"App Store purchase authorization"];
        if ([ctx respondsToSelector:@selector(setShouldSkipSettingsPrompt:)]) [ctx setShouldSkipSettingsPrompt:YES];
        id ctl = [[ctlCls alloc] init];
        if (!ctl) { lg("ctl alloc failed\n"); return 1; }
        __block BOOL done = NO;
        [ctl authenticateWithContext:ctx completion:^(NSDictionary *results, NSError *error) {
            lg("completion results=%s error=%s\n", results ? "non-nil" : "nil", error ? "non-nil" : "nil");
            if (error) {
                lg("error domain=%s code=%ld desc=%s\n", error.domain.UTF8String ?: "", (long)error.code, error.localizedDescription.UTF8String ?: "");
            }
            if (results) {
                lg("results keys:\n");
                for (id k in results) {
                    id v = results[k];
                    const char *ks = [[k description] UTF8String];
                    const char *vs = [[v description] UTF8String];
                    lg("  %s = %s\n", ks ? ks : "", vs ? vs : "");
                }
            }
            done = YES;
        }];
        NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:90];
        while (!done && [deadline timeIntervalSinceNow] > 0) {
            [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.2]];
        }
        lg("done=%d\n", done);
    }
    return 0;
}
