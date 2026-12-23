#import <Foundation/Foundation.h>
#import <AVFoundation/AVFoundation.h>
#import <objc/runtime.h>
#include <stdio.h>
#include <stdarg.h>
#include <unistd.h>
#include <string.h>
#include <fcntl.h>

static void camlog(const char *fmt, ...)
{
	char line[512];
	va_list ap; va_start(ap, fmt);
	int n = vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	if (n > 0) {
		size_t len = (size_t)(n < (int)sizeof(line) ? n : (int)sizeof(line) - 1);
		(void)write(2, line, len);
		int fd = open("/private/var/tmp/camavc.log", O_WRONLY | O_CREAT | O_APPEND, 0644);
		if (fd >= 0) { (void)write(fd, line, len); close(fd); }
	}
}

static NSArray *(*orig_avail)(id, SEL);
static NSArray *my_avail(id self, SEL _cmd)
{
	NSArray *a = orig_avail ? orig_avail(self, _cmd) : @[];
	camlog("camera_avc: availableVideoCodecTypes = %s\n", [[a description] UTF8String]);
	if ([a containsObject:AVVideoCodecTypeH264]) {
		NSMutableArray *m = [a mutableCopy];
		[m removeObject:AVVideoCodecTypeH264];
		[m insertObject:AVVideoCodecTypeH264 atIndex:0];
		return m;
	}
	return a;
}

static NSDictionary *force_avc(NSDictionary *settings)
{
	if (!settings) return nil;
	id codec = settings[AVVideoCodecKey];
	if (codec == nil) return settings;
	if ([codec isEqual:AVVideoCodecTypeH264]) return settings;
	NSMutableDictionary *d = [settings mutableCopy];
	d[AVVideoCodecKey] = AVVideoCodecTypeH264;
	if (d[AVVideoProfileLevelKey] != nil)
		d[AVVideoProfileLevelKey] = AVVideoProfileLevelH264HighAutoLevel;
	return d;
}

static void (*orig_setOut)(id, SEL, NSDictionary *, id);
static void my_setOut(id self, SEL _cmd, NSDictionary *settings, id conn)
{
	camlog("camera_avc: setOutputSettings:forConnection: %s\n", [[settings description] UTF8String]);
	NSDictionary *d = force_avc(settings);
	if (orig_setOut) orig_setOut(self, _cmd, d ?: settings, conn);
}

static NSDictionary *(*orig_getOut)(id, SEL, id);
static NSDictionary *my_getOut(id self, SEL _cmd, id conn)
{
	NSDictionary *d = orig_getOut ? orig_getOut(self, _cmd, conn) : nil;
	NSDictionary *r = force_avc(d);
	if (r != d) camlog("camera_avc: outputSettingsForConnection -> forced %s\n", [[r description] UTF8String]);
	return r ?: d;
}

__attribute__((constructor)) static void camera_avc_init(void)
{
	camlog("camera_avc: constructor in pid %d\n", (int)getpid());
	Class cls = objc_getClass("AVCaptureMovieFileOutput");
	if (!cls) { camlog("camera_avc: AVCaptureMovieFileOutput class missing\n"); return; }
	Method m = class_getInstanceMethod(cls, sel_registerName("availableVideoCodecTypes"));
	if (m) { orig_avail = (void *)method_getImplementation(m); method_setImplementation(m, (IMP)my_avail); camlog("camera_avc: hooked availableVideoCodecTypes\n"); }
	else camlog("camera_avc: no availableVideoCodecTypes method\n");
	m = class_getInstanceMethod(cls, sel_registerName("setOutputSettings:forConnection:"));
	if (m) { orig_setOut = (void *)method_getImplementation(m); method_setImplementation(m, (IMP)my_setOut); camlog("camera_avc: hooked setOutputSettings:forConnection:\n"); }
	else camlog("camera_avc: no setOutputSettings:forConnection: method\n");
	m = class_getInstanceMethod(cls, sel_registerName("outputSettingsForConnection:"));
	if (m) { orig_getOut = (void *)method_getImplementation(m); method_setImplementation(m, (IMP)my_getOut); camlog("camera_avc: hooked outputSettingsForConnection:\n"); }
	else camlog("camera_avc: no outputSettingsForConnection: method\n");
}
