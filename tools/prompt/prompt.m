#import <UIKit/UIKit.h>
#import <Foundation/Foundation.h>
#import <objc/runtime.h>
#import <pthread.h>
#include <unistd.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <sys/stat.h>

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
static UIViewController *gActiveController = nil;

static void prompt_log(const char *fmt, ...) {
    int fd = open("/private/var/tmp/hakios_prompt.log", 0x209, 0644);
    if (fd < 0) return;
    chmod("/private/var/tmp/hakios_prompt.log", 0666);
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
    gActiveController = nil;
    gShowing = NO;
}

@interface HakiosPromptViewController : UIViewController <UITextFieldDelegate>
@property (nonatomic, copy) NSString *promptTitle;
@property (nonatomic, copy) NSString *promptMessage;
@property (nonatomic, copy) NSString *okLabel;
@property (nonatomic, copy) NSString *cancelLabel;
@property (nonatomic, copy) void (^onDone)(NSString *response);
@property (nonatomic, strong) UITextField *passwordField;
@property (nonatomic, strong) UIView *card;
@end

@implementation HakiosPromptViewController
- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor = [UIColor colorWithWhite:0.0 alpha:0.55];
    self.view.userInteractionEnabled = YES;
    UIView *card = [[UIView alloc] init];
    card.translatesAutoresizingMaskIntoConstraints = NO;
    card.backgroundColor = [UIColor secondarySystemBackgroundColor];
    card.layer.cornerRadius = 16;
    card.layer.masksToBounds = YES;
    [self.view addSubview:card];
    self.card = card;

    UIStackView *stack = [[UIStackView alloc] init];
    stack.axis = UILayoutConstraintAxisVertical;
    stack.spacing = 12;
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    [card addSubview:stack];

    UILabel *title = [[UILabel alloc] init];
    title.text = self.promptTitle;
    title.font = [UIFont boldSystemFontOfSize:18];
    title.textAlignment = NSTextAlignmentCenter;
    title.numberOfLines = 0;
    title.textColor = [UIColor labelColor];
    [stack addArrangedSubview:title];

    UILabel *msg = [[UILabel alloc] init];
    msg.text = self.promptMessage;
    msg.font = [UIFont systemFontOfSize:14];
    msg.textAlignment = NSTextAlignmentCenter;
    msg.numberOfLines = 0;
    msg.textColor = [UIColor secondaryLabelColor];
    [stack addArrangedSubview:msg];

    UITextField *tf = [[UITextField alloc] init];
    tf.placeholder = @"Apple ID 密码";
    tf.secureTextEntry = YES;
    tf.autocapitalizationType = UITextAutocapitalizationTypeNone;
    tf.autocorrectionType = UITextAutocorrectionTypeNo;
    tf.textContentType = UITextContentTypePassword;
    tf.borderStyle = UITextBorderStyleRoundedRect;
    tf.font = [UIFont systemFontOfSize:16];
    tf.delegate = self;
    tf.returnKeyType = UIReturnKeyDone;
    tf.clearButtonMode = UITextFieldViewModeWhileEditing;
    [tf.heightAnchor constraintEqualToConstant:38].active = YES;
    [stack addArrangedSubview:tf];
    self.passwordField = tf;

    UIStackView *buttons = [[UIStackView alloc] init];
    buttons.axis = UILayoutConstraintAxisHorizontal;
    buttons.spacing = 12;
    buttons.distribution = UIStackViewDistributionFillEqually;
    UIButton *cancel = [UIButton buttonWithType:UIButtonTypeSystem];
    [cancel setTitle:self.cancelLabel forState:UIControlStateNormal];
    [cancel addTarget:self action:@selector(tapCancel) forControlEvents:UIControlEventTouchUpInside];
    UIButton *ok = [UIButton buttonWithType:UIButtonTypeSystem];
    [ok setTitle:self.okLabel forState:UIControlStateNormal];
    ok.titleLabel.font = [UIFont boldSystemFontOfSize:17];
    [ok addTarget:self action:@selector(tapOK) forControlEvents:UIControlEventTouchUpInside];
    [buttons addArrangedSubview:cancel];
    [buttons addArrangedSubview:ok];
    [buttons.heightAnchor constraintEqualToConstant:40].active = YES;
    [stack addArrangedSubview:buttons];

    [NSLayoutConstraint activateConstraints:@[
        [card.centerXAnchor constraintEqualToAnchor:self.view.centerXAnchor],
        [card.centerYAnchor constraintEqualToAnchor:self.view.centerYAnchor],
        [card.widthAnchor constraintEqualToConstant:320],
        [card.leadingAnchor constraintGreaterThanOrEqualToAnchor:self.view.leadingAnchor constant:24],
        [card.trailingAnchor constraintLessThanOrEqualToAnchor:self.view.trailingAnchor constant:-24],
        [stack.topAnchor constraintEqualToAnchor:card.topAnchor constant:20],
        [stack.bottomAnchor constraintEqualToAnchor:card.bottomAnchor constant:-20],
        [stack.leadingAnchor constraintEqualToAnchor:card.leadingAnchor constant:20],
        [stack.trailingAnchor constraintEqualToAnchor:card.trailingAnchor constant:-20],
    ]];
    prompt_log("custom prompt vc loaded title len=%lu msg len=%lu\n",
               (unsigned long)self.promptTitle.length, (unsigned long)self.promptMessage.length);
}

- (void)viewDidAppear:(BOOL)animated {
    [super viewDidAppear:animated];
    prompt_log("custom prompt viewDidAppear main=%d\n", [NSThread isMainThread]);
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(250 * NSEC_PER_MSEC)), dispatch_get_main_queue(), ^{
        [self.passwordField becomeFirstResponder];
    });
}

- (void)tapCancel {
    prompt_log("custom prompt cancel tapped\n");
    write_response("cancel");
    if (self.onDone) self.onDone(@"cancel");
}

- (void)tapOK {
    NSString *pw = self.passwordField.text ?: @"";
    prompt_log("custom prompt ok tapped pwlen=%lu\n", (unsigned long)pw.length);
    NSString *resp = [@"confirm\n" stringByAppendingString:pw];
    write_response(resp.UTF8String);
    if (self.onDone) self.onDone(@"confirm");
}

- (BOOL)textFieldShouldReturn:(UITextField *)textField {
    [self tapOK];
    return YES;
}
@end

static UIViewController *hak_alertController(id self, SEL _cmd) {
    (void)_cmd;
    if (gActiveController) {
        prompt_log("hak_alertController returning cached vc\n");
        return gActiveController;
    }
    prompt_log("hak_alertController building custom vc main=%d\n", [NSThread isMainThread]);
    __block UIViewController *vc = nil;
    void (^build)(void) = ^{
        HakiosPromptViewController *c = [[HakiosPromptViewController alloc] init];
        c.promptTitle = gAlertTitle;
        c.promptMessage = gAlertMessage;
        c.okLabel = gAlertOk;
        c.cancelLabel = gAlertCancel;
        c.onDone = ^(NSString *response) {
            (void)response;
            dismiss_prompt_item(self);
        };
        gActiveController = c;
        vc = c;
    };
    if ([NSThread isMainThread]) build();
    else dispatch_sync(dispatch_get_main_queue(), build);
    prompt_log("custom vc created %d\n", vc != nil);
    return vc;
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
        gActiveController = nil;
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
        prompt_log("present custom alert item class=%d controller=%d\n", itemCls != Nil, ctl != nil);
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
    pthread_t th;
    pthread_create(&th, NULL, prompt_thread, NULL);
}
