/*
 * libannibale-media.dylib: code of ours inside mediaserverd and cameracaptured (see inject.c).
 *
 * On iOS 16.5, mediaserverd hosts both the audio server and CMCapture's capture stack. On iOS 26,
 * the capture stack runs inside cameracaptured (with mediaserverd also loading CMCapture pieces).
 *
 * The flashlight (only where the kernel has one: torch=3, /dev/annibale-torch): Control Center's
 * button and AVFlashlight reach FigFlashlight in here, which asks the capture stack's device vendor
 * (+[BWFigCaptureDeviceVendor sharedCaptureDeviceVendor]) for the camera device and its back
 * camera's stream, and sets the stream's "TorchLevel" (0 to 1).
 *
 * The camera (where the kernel has /dev/annibale-camera): the vendor is initialized with the create
 * function of our capture device (camera_device.c, annibale_camera_device_create) in place of
 * H10ISP/H16ISP.mediacapture; the capture graph is built around it and its frames reach Camera.app's
 * preview.
 */
#include <CoreFoundation/CoreFoundation.h>
#include <CoreMedia/CoreMedia.h>
#include <CoreVideo/CoreVideo.h>
#include <dlfcn.h>
#include <execinfo.h>
#include <fcntl.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <mach/mach_time.h>
#include <objc/message.h>
#include <objc/runtime.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>
#include <unistd.h>
#if __has_feature(ptrauth_calls)
#include <ptrauth.h>
#define STRIP_FN(p) ((uintptr_t)ptrauth_strip((void *)(p), ptrauth_key_function_pointer))
#else
#define STRIP_FN(p) ((uintptr_t)(p))
#endif

extern uint32_t IOSurfaceGetID(IOSurfaceRef buffer);
extern int IOSurfaceLock(IOSurfaceRef buffer, uint32_t options, uint32_t *seed);
extern void *IOSurfaceGetBaseAddress(IOSurfaceRef buffer);
extern void *IOSurfaceGetBaseAddressOfPlane(IOSurfaceRef buffer, size_t plane);
extern size_t IOSurfaceGetWidth(IOSurfaceRef buffer);
extern size_t IOSurfaceGetHeight(IOSurfaceRef buffer);
extern size_t IOSurfaceGetAllocSize(IOSurfaceRef buffer);

/* ---- CPU reads of an IOSurface wait for pending GPU writes ---------------------------------------
 *
 * A processor lock or base-address lookup on a surface must stand on the far side of the GPU
 * commit that last wrote it; on unified memory that ordering is the driver's contract. The still
 * pipeline's encoder reads the fusion output surface on the CPU, and when the still commits queue
 * behind cold-start work the read landed before the write (first photo black; see
 * kernel-12377-say16-ubo12). libAnnibaleMetal records, per surface, the newest commit touching it
 * and exports annibale_surface_writes_wait; processes without the driver resolve nothing and run
 * unchanged. */

static void say(const char *format, ...);
static void (*pending_writes_wait)(uint32_t sid);
static unsigned pwrite_log_count;

/* Name the frame that called the interposed function: first frame outside this dylib. */
static const char *
pwrite_caller(void)
{
	static char name[160];
	void *pcs[8];
	int n = backtrace(pcs, 8);

	if (n <= 0) {
		return "?";
	}
	const void *self = NULL;
	{
		Dl_info info;
		if (dladdr((const void *)&pwrite_log_count, &info)) {
			self = info.dli_fbase;
		}
	}
	for (int i = 1; i < n; i++) {
		Dl_info info;
		if (!dladdr(pcs[i], &info) || info.dli_fbase == self) {
			continue;
		}
		if (info.dli_sname != NULL) {
			snprintf(name, sizeof(name), "%s", info.dli_sname);
		} else if (info.dli_fname != NULL) {
			snprintf(name, sizeof(name), "%s+%#lx", info.dli_fname,
			    (uintptr_t)pcs[i] - (uintptr_t)info.dli_fbase);
		}
		return name;
	}
	return "?";
}

static void
wait_pending_writes(IOSurfaceRef sf, const char *how)
{
	if (sf == NULL) {
		return;
	}
	uint32_t sid = IOSurfaceGetID(sf);
	BOOL is_emit = how != NULL && how[0] == 'e';
	if (is_emit || pwrite_log_count < 32) {
		pwrite_log_count++;
		say("annibale: media: pwrite call %s surf=%u by %s\n", how, sid, pwrite_caller());
	}
	if (pending_writes_wait == NULL) {
		/* The driver may load after the first lock; retry until it answers. */
		pending_writes_wait = dlsym(RTLD_DEFAULT, "annibale_surface_writes_wait");
		if (pending_writes_wait == NULL) {
			return;
		}
	}
	uint64_t start = mach_absolute_time();
	pending_writes_wait(sid);
	uint64_t waited = mach_absolute_time() - start;
	if (waited > 0) {
		static mach_timebase_info_data_t tb;
		if (tb.denom == 0) {
			mach_timebase_info(&tb);
		}
		unsigned us = (unsigned)(waited * tb.numer / tb.denom / 1000);
		if (us > 100) {
			say("annibale: media: pwrite surf=%u wait=%uus\n", sid, us);
		}
	}
}

static void
fourcc_text(uint32_t value, char text[5])
{
	if (value == 0) {
		memcpy(text, "----", 5);
		return;
	}
	for (unsigned i = 0; i < 4; i++) {
		unsigned char c = (unsigned char)(value >> (24 - i * 8));
		text[i] = c >= 0x20 && c <= 0x7e ? (char)c : '?';
	}
	text[4] = '\0';
}

static CVReturn
watched_CVPixelBufferLockBaseAddress(CVPixelBufferRef pixelBuffer, CVOptionFlags lockFlags)
{
	wait_pending_writes(CVPixelBufferGetIOSurface(pixelBuffer), "cvpb-lock");
	return CVPixelBufferLockBaseAddress(pixelBuffer, lockFlags);
}

static void *
watched_CVPixelBufferGetBaseAddress(CVPixelBufferRef pixelBuffer)
{
	wait_pending_writes(CVPixelBufferGetIOSurface(pixelBuffer), "cvpb-base");
	return CVPixelBufferGetBaseAddress(pixelBuffer);
}

static void *
watched_CVPixelBufferGetBaseAddressOfPlane(CVPixelBufferRef pixelBuffer, size_t planeIndex)
{
	wait_pending_writes(CVPixelBufferGetIOSurface(pixelBuffer), "cvpb-plane");
	return CVPixelBufferGetBaseAddressOfPlane(pixelBuffer, planeIndex);
}

static int
watched_IOSurfaceLock(IOSurfaceRef buffer, uint32_t options, uint32_t *seed)
{
	wait_pending_writes(buffer, "surf-lock");
	return IOSurfaceLock(buffer, options, seed);
}

static void *
watched_IOSurfaceGetBaseAddress(IOSurfaceRef buffer)
{
	wait_pending_writes(buffer, "surf-base");
	return IOSurfaceGetBaseAddress(buffer);
}

static void *
watched_IOSurfaceGetBaseAddressOfPlane(IOSurfaceRef buffer, size_t plane)
{
	wait_pending_writes(buffer, "surf-plane");
	return IOSurfaceGetBaseAddressOfPlane(buffer, plane);
}

#include <VideoToolbox/VideoToolbox.h>
static OSStatus ann_vt_create(CFAllocatorRef, CMVideoCodecType, int32_t, int32_t, CFDictionaryRef, CFDictionaryRef, CFAllocatorRef, VTCompressionOutputCallback, void *, VTCompressionSessionRef *);
static OSStatus ann_vt_encode(VTCompressionSessionRef, CVImageBufferRef, CMTime, CMTime, CFDictionaryRef, void *, VTEncodeInfoFlags *);
static OSStatus ann_vt_complete(VTCompressionSessionRef, CMTime);
static void ann_vt_invalidate(VTCompressionSessionRef);
__attribute__((used)) static const struct {
	const void *ours, *theirs;
} lock_interpose[] __attribute__((section("__DATA,__interpose"))) = {
	{ watched_CVPixelBufferLockBaseAddress, CVPixelBufferLockBaseAddress },
	{ watched_CVPixelBufferGetBaseAddress, CVPixelBufferGetBaseAddress },
	{ watched_CVPixelBufferGetBaseAddressOfPlane, CVPixelBufferGetBaseAddressOfPlane },
	{ watched_IOSurfaceLock, IOSurfaceLock },
	{ watched_IOSurfaceGetBaseAddress, IOSurfaceGetBaseAddress },
	{ watched_IOSurfaceGetBaseAddressOfPlane, IOSurfaceGetBaseAddressOfPlane },
	{ ann_vt_create, VTCompressionSessionCreate },
	{ ann_vt_encode, VTCompressionSessionEncodeFrame },
	{ ann_vt_complete, VTCompressionSessionCompleteFrames },
	{ ann_vt_invalidate, VTCompressionSessionInvalidate },
};

static void
say(const char *format, ...)
{
	char line[256];
	va_list ap;
	int n;

	va_start(ap, format);
	n = vsnprintf(line, sizeof(line), format, ap);
	va_end(ap);
	if (n > (int)sizeof(line) - 1) {
		n = sizeof(line) - 1;
	}
	write(2, line, (size_t)n);
}

extern const void *_dyld_get_shared_cache_range(size_t *length);

#define CACHE_BASE 0x180000000UL                /* where the cache was built to be, before the slide */

static uintptr_t slide;

#include "inject_media_mg.inc"

/* +[BWCoreImageFilterRenderer prewarmPortraitFilterVersion:semanticStyleFilters:] */
static void
prewarm_portrait_filter(__unused id self, __unused SEL selector, __unused int version, __unused BOOL styles)
{
}

/* ---- the flashlight & camera vendor --------------------------------------------------------------- */

static int torch = -1;                  /* /dev/annibale-torch */
static bool camera;                     /* /dev/annibale-camera is there */
extern int annibale_camera_device_create(const void *allocator, const void *options, void **out);
static Class vendor_class, device_class, stream_class;
static IMP original_shared_vendor;
static IMP original_shared_vendor_with_func;
static unsigned torch_said;

/*
 * FigFlashlight's functions that ask for the vendor, unslid (20F66): flashlight_IsAvailable,
 * _NotifyForCurrentState and _setupDevice lie together, _teardownDevice apart.
 */
static const struct { uintptr_t from, to; } flashlight_code[] = {
	{ 0x1a1fb0830UL, 0x1a1fb0c5cUL }, { 0x1a1eee5c0UL, 0x1a1eee6e8UL },
};

/* +[BWFigCaptureDeviceVendor sharedCaptureDeviceVendorWithDefaultDeviceCreateFunction:] (iOS 26) */
static id
shared_vendor_with_func(id self, SEL selector, void *func)
{
	if (!camera && access("/dev/annibale-camera", F_OK) == 0) {
		camera = true;
		say("annibale: media: the kernel has a camera (/dev/annibale-camera)\n");
	}
	if (func == NULL && camera) {
		func = (void *)annibale_camera_device_create;
		say("annibale: media: supplying annibale_camera_device_create to sharedCaptureDeviceVendor\n");
	}
	return ((id (*)(id, SEL, void *))original_shared_vendor_with_func)(self, selector, func);
}

/* +[BWFigCaptureDeviceVendor sharedCaptureDeviceVendor] */
static id
shared_vendor(id self, SEL selector)
{
	uintptr_t caller = STRIP_FN(__builtin_return_address(0)) - slide;
	static id ours, camera_vendor;
	static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

	if (!camera && access("/dev/annibale-camera", F_OK) == 0) {
		camera = true;          /* (should the kernel have made it after the daemon started) */
		say("annibale: media: the kernel has a camera (/dev/annibale-camera)\n");
	}
	if (camera && original_shared_vendor_with_func != NULL) {
		return shared_vendor_with_func(self,
		    sel_registerName("sharedCaptureDeviceVendorWithDefaultDeviceCreateFunction:"),
		    (void *)annibale_camera_device_create);
	}

	id vendor = ((id (*)(id, SEL))original_shared_vendor)(self, selector);
	if (vendor != NULL) {
		return vendor;
	}
	if (camera) {
		pthread_mutex_lock(&lock);
		if (camera_vendor == NULL) {
			Class vcls = objc_getClass("BWFigCaptureDeviceVendor");
			id made = ((id (*)(Class, SEL))objc_msgSend)(vcls, sel_registerName("alloc"));

			if (class_getInstanceMethod(vcls, sel_registerName("initWithDeviceCreateFunction:")) != NULL) {
				camera_vendor = ((id (*)(id, SEL, void *))objc_msgSend)(made,
				    sel_registerName("initWithDeviceCreateFunction:"),
				    (void *)annibale_camera_device_create);
			} else if (class_getInstanceMethod(vcls,
			    sel_registerName("initWithDefaultDeviceCreateFunction:cmioExtensionDeviceCreateFunction:")) != NULL) {
				camera_vendor = ((id (*)(id, SEL, void *, void *))objc_msgSend)(made,
				    sel_registerName("initWithDefaultDeviceCreateFunction:cmioExtensionDeviceCreateFunction:"),
				    (void *)annibale_camera_device_create, NULL);
			}
			say("annibale: media: the camera's device vendor %s\n", camera_vendor ? "made (camera_device.c)" :
			    "CANNOT BE MADE");
		}
		pthread_mutex_unlock(&lock);
		return camera_vendor;
	}
	for (size_t i = 0; torch >= 0 && i < sizeof(flashlight_code) / sizeof(flashlight_code[0]); i++) {
		if (caller >= flashlight_code[i].from && caller < flashlight_code[i].to) {
			if (ours == NULL) {
				ours = class_createInstance(vendor_class, 0);
				say("annibale: media: no camera, so no device vendor: FigFlashlight gets the flashlight's own\n");
			}
			return ours;
		}
	}
	return NULL;
}

static void
flashlight_set(uint32_t level)
{
	ssize_t written = write(torch, &level, sizeof(level));

	if (written != (ssize_t)sizeof(level) || torch_said < 40) {
		torch_said++;
		say("annibale: mediaserverd: the flashlight at %u of 1000%s\n", level, written == (ssize_t)sizeof(level) ? "" :
		    " (NOT TAKEN by /dev/annibale-torch)");
	}
}

/* the vendor's: one client, one device, always available to it */
static int
flashlight_register(__unused id self, __unused SEL selector, __unused int pid, __unused id description, __unused int priority,
    __unused BOOL steal, __unused BOOL share, __unused id handler)
{
	return 1;
}

static id
flashlight_copy_device(__unused id self, __unused SEL selector, __unused int client, __unused BOOL inform, int *error)
{
	if (error != NULL) {
		*error = 0;
	}
	return class_createInstance(device_class, 0);
}

static id
flashlight_copy_stream(__unused id self, __unused SEL selector, __unused int position, __unused int type, id device)
{
	return device != NULL && object_getClass(device) == device_class ? class_createInstance(stream_class, 0) : NULL;
}

static void
flashlight_take_back(__unused id self, __unused SEL selector, __unused id device, __unused int client, __unused BOOL inform)
{
	flashlight_set(0);
}

static BOOL
flashlight_active_equals(__unused id self, __unused SEL selector, id device)
{
	return device == NULL || object_getClass(device) == device_class;
}

/* the stream's -supportedProperties: none that FigFlashlight looks for ("HighCurrentTorchEnabled") */
static id
flashlight_stream_properties(__unused id self, __unused SEL selector)
{
	static CFDictionaryRef none;

	if (none == NULL) {
		none = CFDictionaryCreate(NULL, NULL, NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
	}
	return (id)none;
}

/* the stream's -setProperty:value: -- "TorchLevel", 0 to 1, as thousandths to the kernel */
static int
flashlight_stream_set(__unused id self, __unused SEL selector, id key, id value)
{
	float level = 0;

	if (key != NULL && CFEqual((CFTypeRef)key, CFSTR("TorchLevel"))) {
		if (value != NULL && CFGetTypeID((CFTypeRef)value) == CFNumberGetTypeID()) {
			CFNumberGetValue((CFNumberRef)value, kCFNumberFloatType, &level);
		}
		level = level < 0 ? 0 : level > 1 ? 1 : level;
		flashlight_set((uint32_t)(level * 1000 + 0.5f));
	}
	return 0;
}

/*
 * Video stabilization, of which this hardware has none: 0 means kFigCaptureVideoStabilizationType_None,
 * so the capture graph is built without a VIS pipeline.
 */
static int
video_stabilization_method(id self, SEL selector)
{
	(void)self;
	(void)selector;
	return 0;
}

static int
video_stabilization_type(id self, SEL selector)
{
	(void)self;
	(void)selector;
	return 0;                       /* kFigCaptureVideoStabilizationType_None */
}

/*
 * The microphone, when the capture audio HAL plug-in is absent ('nope'): swallow that error so the
 * camera preview and photo graph continue running.
 */
#define ERROR_NO_SUCH_THING     1852797029      /* 'nope' */

static IMP original_audio_source_start;

static BOOL
audio_source_start(id self, SEL selector, id *error)
{
	BOOL started = ((BOOL (*)(id, SEL, id *))original_audio_source_start)(self, selector, error);
	id made = error != NULL ? *error : NULL;
	static bool said;

	if (started || made == NULL || ((long (*)(id, SEL))objc_msgSend)(made, sel_registerName("code")) != ERROR_NO_SUCH_THING) {
		return started;
	}
	*error = NULL;                  /* (autoreleased by the capture stack: not ours to give back) */
	if (!said) {
		said = true;
		say("annibale: mediaserverd: there is no capture audio on this phone: the session's audio source gives nothing, "
		    "and the camera runs without it\n");
	}
	return true;
}

/*
 * A photograph's quality prioritization, "speed" at the most (one frame, no SIS bracket).
 */
static IMP original_quality_prioritization;

static int
quality_prioritization(id self, SEL selector)
{
	int asked = ((int (*)(id, SEL))original_quality_prioritization)(self, selector);
	static bool said;

	if (asked > 1 && !said) {
		said = true;
		say("annibale: mediaserverd: a photograph's quality prioritization %d taken as 1 (speed): one frame, no SIS bracket\n",
		    asked);
	}
	return asked > 1 ? 1 : asked;
}

/*
 * A photograph's noise reduction (BWGNRNode): pass the sample buffer straight to the node's output.
 */
static void
gnr_render(id self, SEL selector, void *sample_buffer, id input)
{
	id output = ((id (*)(id, SEL))objc_msgSend)(self, sel_registerName("output"));
	static bool said;

	(void)selector, (void)input;
	if (!said) {
		said = true;
		say("annibale: mediaserverd: a photograph goes past the noise reduction, which has nothing to do it with here\n");
	}
	if (output != nil) {
		((void (*)(id, SEL, void *))objc_msgSend)(output, sel_registerName("emitSampleBuffer:"), sample_buffer);
	}
}

static bool
is_node(id node, const char *name)
{
	return node != nil && strcmp(object_getClassName(node), name) == 0;
}

static void
emit_image_format(id node, CVImageBufferRef img, unsigned surf, unsigned seq)
{
	uint32_t fmt = 0;
	char fmt_text[5] = "----";
	size_t pc = 0, shown = 0, w[3] = { 0 }, h[3] = { 0 }, stride[3] = { 0 };
	size_t ep_left = 0, ep_right = 0, ep_top = 0, ep_bottom = 0;
	size_t sw = 0, sh = 0, alloc = 0;

	if (img != NULL) {
		fmt = CVPixelBufferGetPixelFormatType(img);
		pc = CVPixelBufferGetPlaneCount(img);
		shown = pc == 0 ? 1 : pc;
		if (shown > 3) {
			shown = 3;
		}
		for (size_t i = 0; i < shown; i++) {
			if (pc == 0) {
				w[i] = CVPixelBufferGetWidth(img);
				h[i] = CVPixelBufferGetHeight(img);
				stride[i] = CVPixelBufferGetBytesPerRow(img);
			} else {
				w[i] = CVPixelBufferGetWidthOfPlane(img, i);
				h[i] = CVPixelBufferGetHeightOfPlane(img, i);
				stride[i] = CVPixelBufferGetBytesPerRowOfPlane(img, i);
			}
		}
		CVPixelBufferGetExtendedPixels(img, &ep_left, &ep_right, &ep_top, &ep_bottom);
		IOSurfaceRef sf = CVPixelBufferGetIOSurface(img);
		if (sf != NULL) {
			sw = IOSurfaceGetWidth(sf);
			sh = IOSurfaceGetHeight(sf);
			alloc = IOSurfaceGetAllocSize(sf);
		}
		fourcc_text(fmt, fmt_text);
	}
	say("annibale: media: emitfmt %s img=%p fmt=%s/%08x pc=%zu p0=%zux%zur%zu p1=%zux%zur%zu p2=%zux%zur%zu more=%zu surf=%u sw=%zu sh=%zu alloc=%zu ep=%zu,%zu,%zu,%zu seq=%u\n",
	    object_getClassName(node), img, fmt_text, fmt, pc,
	    w[0], h[0], stride[0], w[1], h[1], stride[1], w[2], h[2], stride[2],
	    pc > shown ? pc - shown : 0, surf, sw, sh, alloc, ep_left, ep_right, ep_top, ep_bottom, seq);
}

/*
 * How long a photograph's encoding took, from the picture handed to the photo encoder node to the one
 * it hands on (HEVC in software, see register_hevc_encoder below: the slowest step of a photograph).
 */
static void
time_photo_encoder(id output, CMSampleBufferRef sample_buffer)
{
	CVImageBufferRef image = CMSampleBufferGetImageBuffer(sample_buffer);
	CMBlockBufferRef block = CMSampleBufferGetDataBuffer(sample_buffer);
	id node = ((id (*)(id, SEL))objc_msgSend)(output, sel_registerName("node"));
	static uint64_t began;
	static mach_timebase_info_data_t timebase;
	id connection, input;

	if (is_node(node, "BWPhotoEncoderNode")) {
		if (began != 0) {
			if (timebase.denom == 0) {
				mach_timebase_info(&timebase);
			}
			size_t blk_len = block != NULL ? CMBlockBufferGetDataLength(block) : 0;
			size_t w = image != NULL ? CVPixelBufferGetWidth(image) : 0;
			size_t h = image != NULL ? CVPixelBufferGetHeight(image) : 0;
			say("annibale: mediaserverd: a photograph (%zux%zu, block=%zu B) encoded in %.0f ms\n",
			    w, h, blk_len,
			    (double)(mach_absolute_time() - began) * timebase.numer / timebase.denom / 1e6);
		}
		began = 0;
		return;
	}
	if (image == NULL || CVPixelBufferGetWidth(image) < 2000) {
		return;                 /* not a photograph */
	}
	connection = ((id (*)(id, SEL))objc_msgSend)(output, sel_registerName("connection"));
	input = connection != nil ? ((id (*)(id, SEL))objc_msgSend)(connection, sel_registerName("input")) : nil;
	if (input != nil && is_node(((id (*)(id, SEL))objc_msgSend)(input, sel_registerName("node")), "BWPhotoEncoderNode")) {
		began = mach_absolute_time();
	}
}

/*
 * A node's output given no sample buffer at all: drop NULL sample buffers before they reach downstream nodes.
 */
static IMP original_emit_sample_buffer;
static volatile unsigned long long g_comp_emit, g_comp_in, g_comp_in_pts;
static IMP g_comp_orig;
struct emitent { char name[64]; unsigned long long n, last; };
static struct emitent g_emit_tab[32];
static int g_emit_n;
static volatile unsigned long long g_stat_until;
struct foutent { uintptr_t out; unsigned long long n, last; };
static struct foutent g_fout[8]; static int g_fout_n;
struct finent { uintptr_t in; unsigned long long n, first, last; };
static struct finent g_fin[8]; static int g_fin_n;
static volatile uintptr_t g_rec_out, g_rec_in;
static volatile unsigned long long g_rec_emits, g_rec_emits_pts, g_rec_switches;
static IMP g_fan_orig;
static volatile uintptr_t g_rec_fan, g_up_node, g_up_out;
static volatile unsigned long long g_recf_in, g_recf_first, g_recf_last, g_up_emits, g_up_first, g_up_last;
static volatile int g_recf_probed;
static volatile unsigned long long g_uo_vide, g_uo_other, g_uo_first, g_uo_last;
static volatile unsigned long long g_uo_pts[24]; static volatile int g_uo_npts;
static volatile unsigned long long g_fi_pts[24]; static volatile int g_fi_npts;
static volatile unsigned long long g_uo_img, g_uo_data, g_uo_none;
static volatile uintptr_t g_rec_conn, g_rec_fan_in;
static volatile unsigned long long g_conn_n, g_inp_n;
static IMP g_conn_orig, g_inp_orig;
static volatile unsigned long long g_conn_exits, g_conn_dur_last, g_conn_dur_max, g_conn_dropped;
static IMP g_sh_orig, g_send_orig;
static volatile unsigned long long g_sh_n, g_sh_yes, g_sh_no, g_send_n;
static volatile int g_send_hooked;
static unsigned long long ann_now_ms(void);
static IMP original_emit_node_error;
static IMP original_photo_encoder_render;
static IMP original_ms_configure;
static IMP original_ms_allocate_pools;
static IMP original_ms_prepare;
static IMP original_ms_start;

/* The encoder input is downstream of every still-chain emit; a separate entry line shows whether
 * the frame reached BWPhotoEncoderNode before the first node error. */
static void
photo_encoder_render(id self, SEL selector, CMSampleBufferRef sample_buffer, id input)
{
	static unsigned encinput_count;
	CVImageBufferRef img = sample_buffer != NULL ? CMSampleBufferGetImageBuffer(sample_buffer) : NULL;
	CMBlockBufferRef block = sample_buffer != NULL ? CMSampleBufferGetDataBuffer(sample_buffer) : NULL;
	uint32_t fmt = img != NULL ? CVPixelBufferGetPixelFormatType(img) : 0;
	char fmt_text[5] = "----";
	unsigned surf = 0;

	if (encinput_count < 32) {
		encinput_count++;
		if (img != NULL) {
			IOSurfaceRef sf = CVPixelBufferGetIOSurface(img);
			if (sf != NULL) {
				surf = IOSurfaceGetID(sf);
			}
			fourcc_text(fmt, fmt_text);
		}
		say("annibale: media: encinput node=%p input=%p sbuf=%p img=%zux%zu@%p fmt=%s/%08x surf=%u blk=%zu seq=%u\n",
		    self, input, sample_buffer,
		    img != NULL ? CVPixelBufferGetWidth(img) : 0,
		    img != NULL ? CVPixelBufferGetHeight(img) : 0, img,
		    fmt_text, fmt, surf, block != NULL ? CMBlockBufferGetDataLength(block) : 0, encinput_count);
	}
	if (original_photo_encoder_render != NULL) {
		((void (*)(id, SEL, CMSampleBufferRef, id))original_photo_encoder_render)(self, selector, sample_buffer, input);
	}
}

static int
ms_configure(id self, SEL selector, id *error)
{
	int err = ((int (*)(id, SEL, id *))original_ms_configure)(self, selector, error);
	say("annibale: media: -[BWMultiStreamCameraSourceNode configure:] -> %d\n", err);
	return err;
}

static int
ms_allocate_pools(id self, SEL selector, id node)
{
	int err = ((int (*)(id, SEL, id))original_ms_allocate_pools)(self, selector, node);
	say("annibale: media: -[BWMultiStreamCameraSourceNode allocateOrReuseBufferPoolsFromSourceNode:] -> %d\n", err);
	return err;
}

static void
ms_prepare(id self, SEL selector)
{
	say("annibale: media: -[BWMultiStreamCameraSourceNode prepareForCurrentConfigurationToBecomeLive] begin\n");
	((void (*)(id, SEL))original_ms_prepare)(self, selector);
	say("annibale: media: -[BWMultiStreamCameraSourceNode prepareForCurrentConfigurationToBecomeLive] done\n");
}

static BOOL
ms_start(id self, SEL selector, id *error)
{
	BOOL ok = ((BOOL (*)(id, SEL, id *))original_ms_start)(self, selector, error);
	say("annibale: media: -[BWMultiStreamCameraSourceNode start:] -> %d\n", (int)ok);
	return ok;
}

static void
emit_sample_buffer(id self, SEL selector, CMSampleBufferRef sample_buffer)
{
	static bool said;
	static unsigned emit_trace_count;

	if (sample_buffer == NULL) {
		if (!said) {
			said = true;
			say("annibale: mediaserverd: a node's output was given no sample buffer (the silent audio source's): not passed on\n");
		}
		return;
	}
	id node = ((id (*)(id, SEL))objc_msgSend)(self, sel_registerName("node"));
	if (node != NULL) {
		const char *ec = object_getClassName(node);
		if (ec != NULL) {
			int ei;
			for (ei = 0; ei < g_emit_n; ei++) if (strcmp(g_emit_tab[ei].name, ec) == 0) break;
			if (ei == g_emit_n && g_emit_n < 32) { strncpy(g_emit_tab[ei].name, ec, 63); g_emit_tab[ei].name[63] = 0; g_emit_tab[ei].n = 0; g_emit_tab[ei].last = 0; g_emit_n++; }
			if (ei < 32) {
				CMTime et = CMSampleBufferGetPresentationTimeStamp(sample_buffer);
				g_emit_tab[ei].n++;
				if (et.timescale > 0 && et.value > 0) g_emit_tab[ei].last = (unsigned long long)((double)et.value * 1e9 / (double)et.timescale);
			}
			if (strstr(ec, "Compressor") != NULL) g_comp_emit++;
		}
	}
	if (g_up_node != 0 && (uintptr_t)node == g_up_node) {
		CMTime ut = CMSampleBufferGetPresentationTimeStamp(sample_buffer);
		g_up_emits++;
		if (ut.timescale > 0 && ut.value > 0) {
			unsigned long long uns = (unsigned long long)((double)ut.value * 1e9 / (double)ut.timescale);
			if (!g_up_first) g_up_first = uns;
			g_up_last = uns;
		}
	}
	if (g_up_out != 0 && (uintptr_t)self == g_up_out) {
		CMFormatDescriptionRef ufd = CMSampleBufferGetFormatDescription(sample_buffer);
		FourCharCode umt = ufd != NULL ? CMFormatDescriptionGetMediaType(ufd) : 0;
		if (umt == 0x76696465u) {
			CMTime ut2 = CMSampleBufferGetPresentationTimeStamp(sample_buffer);
			unsigned long long uns2 = (ut2.timescale > 0 && ut2.value > 0) ? (unsigned long long)((double)ut2.value * 1e9 / (double)ut2.timescale) : 0;
			g_uo_vide++;
			if (!g_uo_first) g_uo_first = uns2;
			g_uo_last = uns2;
			if (g_uo_npts < 24) { g_uo_pts[g_uo_npts] = uns2; g_uo_npts++; }
			if (CMSampleBufferGetImageBuffer(sample_buffer) != NULL) g_uo_img++;
			if (CMSampleBufferGetDataBuffer(sample_buffer) != NULL) g_uo_data++;
			if (CMSampleBufferGetImageBuffer(sample_buffer) == NULL && CMSampleBufferGetDataBuffer(sample_buffer) == NULL) g_uo_none++;
		} else g_uo_other++;
	}
	if (node != NULL && strcmp(object_getClassName(node), "BWFanOutNode") == 0) {
		int fi;
		CMTime ft = CMSampleBufferGetPresentationTimeStamp(sample_buffer);
		for (fi = 0; fi < g_fout_n; fi++) if (g_fout[fi].out == (uintptr_t)self) break;
		if (fi == g_fout_n && g_fout_n < 8) { g_fout[fi].out = (uintptr_t)self; g_fout[fi].n = 0; g_fout[fi].last = 0; g_fout_n++; }
		if (fi < 8) { g_fout[fi].n++; if (ft.timescale > 0 && ft.value > 0) g_fout[fi].last = (unsigned long long)((double)ft.value * 1e9 / (double)ft.timescale); }
		if ((uintptr_t)self == g_rec_out) { g_rec_emits++; if (ft.timescale > 0 && ft.value > 0) g_rec_emits_pts = (unsigned long long)((double)ft.value * 1e9 / (double)ft.timescale); }
	}
	BOOL still = is_node(node, "BWStillImageCoordinatorNode") ||
	    is_node(node, "BWPhotonicEngineNode") || is_node(node, "BWStillImageFilterNode") ||
	    is_node(node, "BWStillImageTurnstileNode") || is_node(node, "BWStillImageScalerNode") ||
	    is_node(node, "BWPhotoEncoderNode");
	CVImageBufferRef img = CMSampleBufferGetImageBuffer(sample_buffer);
	/* The still graph's own contract: a node emits a buffer whose contents are complete.
	 * On our driver the engine's GPU write can still be in flight here (first shot dark),
	 * so wait for that surface's pending write before the handoff. */
	if (still && img != NULL) {
		wait_pending_writes(CVPixelBufferGetIOSurface(img), "emit");
	}
	if (emit_trace_count < 32) {
		if (still) {
			emit_trace_count++;
			CMBlockBufferRef bb = CMSampleBufferGetDataBuffer(sample_buffer);
			/* Still-capture triage: every tap delivers an auxiliary (RedEyeAuxiliaryImage
			 * in the metadata attachment) plus the photo; the first capture of each
			 * session saves dark. The flag on each emit shows which frame went where. */
			int redeye = -1;
			CFDictionaryRef atts = img != NULL ?
			    CVBufferCopyAttachments(img, kCVAttachmentMode_ShouldPropagate) : NULL;
			if (atts != NULL) {
				redeye = 0;
				CFIndex count = CFDictionaryGetCount(atts);
				const void **vals = count > 0 ? malloc((size_t)count * sizeof(void *)) : NULL;
				if (vals != NULL) {
					CFDictionaryGetKeysAndValues(atts, NULL, vals);
					for (CFIndex i = 0; i < count; i++) {
						if (vals[i] == NULL || CFGetTypeID(vals[i]) != CFDictionaryGetTypeID()) {
							continue;
						}
						if (CFDictionaryGetValue((CFDictionaryRef)vals[i],
						        CFSTR("RedEyeAuxiliaryImage")) != NULL) {
							redeye = 1;
							break;
						}
					}
					free(vals);
				}
				CFRelease(atts);
			}
			/* CPU-readable probe of the image's centre: stills arrive as Y~10 (aux) or
			 * Y~150 (photo). A dark emit here splits coordinator/engine/encoder. */
			unsigned surf = 0;
			IOSurfaceRef sf = img != NULL ? CVPixelBufferGetIOSurface(img) : NULL;
			if (sf != NULL) {
				surf = IOSurfaceGetID(sf);
			}
			unsigned lum = 0;
			int lum_ok = -1;
			if (img != NULL && CVPixelBufferLockBaseAddress(img, kCVPixelBufferLock_ReadOnly) == kCVReturnSuccess) {
				size_t w = CVPixelBufferGetWidth(img), h = CVPixelBufferGetHeight(img);
				size_t stride = CVPixelBufferGetBytesPerRow(img);
				const uint8_t *base = (const uint8_t *)CVPixelBufferGetBaseAddress(img);
				uint32_t fmt = CVPixelBufferGetPixelFormatType(img);
				if (base != NULL && stride > 0) {
					size_t y0 = h / 4, x0 = w / 4;
					const uint8_t *px = base + y0 * stride + x0;
					if (fmt == kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange ||
					    fmt == kCVPixelFormatType_420YpCbCr8BiPlanarFullRange) {
						for (unsigned i = 0; i < 64; i++)
							lum += px[(i % 8) * 97 + (i / 8) * stride];
						lum /= 64;
						lum_ok = 1;
					} else {  /* treat as 4 bytes per pixel (BGRA-ish) */
						for (unsigned i = 0; i < 64; i++)
							lum += px[((i % 8) * 97 + (i / 8) * stride) * 4 + 1];
						lum /= 64;
						lum_ok = 2;
					}
				}
				CVPixelBufferUnlockBaseAddress(img, kCVPixelBufferLock_ReadOnly);
			}
			say("annibale: media: emit %s img=%zux%zu@%p blk=%zu redeye=%d lum=%d:%u surf=%u seq=%u\n",
			    object_getClassName(node),
			    img != NULL ? CVPixelBufferGetWidth(img) : 0,
			    img != NULL ? CVPixelBufferGetHeight(img) : 0, img,
			    bb != NULL ? CMBlockBufferGetDataLength(bb) : 0,
			    redeye, lum_ok, lum, surf, emit_trace_count);
			emit_image_format(node, img, surf, emit_trace_count);
		}
	}
	time_photo_encoder(self, sample_buffer);
	((void (*)(id, SEL, CMSampleBufferRef))original_emit_sample_buffer)(self, selector, sample_buffer);
}

static void
emit_node_error(id self, __unused SEL selector, id nodeError)
{
	id node = ((id (*)(id, SEL))objc_msgSend)(self, sel_registerName("node"));
	id connection = ((id (*)(id, SEL))objc_msgSend)(self, sel_registerName("connection"));
	id input = connection != nil ? ((id (*)(id, SEL))objc_msgSend)(connection, sel_registerName("input")) : nil;
	SEL output_sel = sel_registerName("output");
	BOOL has_output = connection != nil && ((BOOL (*)(id, SEL, SEL))objc_msgSend)(connection,
	    sel_registerName("respondsToSelector:"), output_sel);
	id output_end = has_output ? ((id (*)(id, SEL))objc_msgSend)(connection, output_sel) : self;
	id out_node = output_end != nil ? ((id (*)(id, SEL))objc_msgSend)(output_end, sel_registerName("node")) : node;
	id in_node = input != nil ? ((id (*)(id, SEL))objc_msgSend)(input, sel_registerName("node")) : nil;
	int code = 0;

	if (out_node == nil) {
		out_node = node;
	}
	if (nodeError != nil &&
	    ((BOOL (*)(id, SEL, SEL))objc_msgSend)(nodeError, sel_registerName("respondsToSelector:"),
	        sel_registerName("errorCode"))) {
		code = ((int (*)(id, SEL))objc_msgSend)(nodeError, sel_registerName("errorCode"));
	}
	say("annibale: media: emitNodeError node=%s err=%p code=%d dir=%s@%p->%s@%p out=%p conn=%p in=%p\n",
	    node != nil ? object_getClassName(node) : "nil", nodeError, code,
	    out_node != nil ? object_getClassName(out_node) : "nil", out_node,
	    in_node != nil ? object_getClassName(in_node) : "nil", in_node, self, connection, input);
	if (original_emit_node_error != NULL) {
		((void (*)(id, SEL, id))original_emit_node_error)(self, selector, nodeError);
	}
}

/*
 * Register Apple's software HEVC encoder in VCPHEVC.videocodec with VideoToolbox so CMPhoto can encode HEIC.
 */
static void
register_hevc_encoder(void)
{
	void *codec = dlopen("/System/Library/VideoCodecs/VCPHEVC.videocodec", RTLD_NOW | RTLD_LOCAL);
	void *vt = dlopen("/System/Library/Frameworks/VideoToolbox.framework/VideoToolbox", RTLD_NOW | RTLD_GLOBAL);
	void *create = codec != NULL ? dlsym(codec, "HEVCVideoEncoder_CreateInstance") : NULL;
	int (*register_encoder)(uint32_t, CFDictionaryRef, void *) = vt != NULL ? dlsym(vt, "VTRegisterVideoEncoderWithInfo") : NULL;
	CFStringRef *id_key = vt != NULL ? dlsym(vt, "kVTVideoEncoderList_EncoderID") : NULL;
	CFStringRef *name_key = vt != NULL ? dlsym(vt, "kVTVideoEncoderList_EncoderName") : NULL;
	CFStringRef *hardware_key = vt != NULL ? dlsym(vt, "kVTVideoEncoderList_IsHardwareAccelerated") : NULL;
	int status;

	if (create == NULL || register_encoder == NULL || id_key == NULL || name_key == NULL || hardware_key == NULL) {
		say("annibale: mediaserverd: no software HEVC encoder to register (%s)\n", codec == NULL ? "no VCPHEVC.videocodec" :
		    create == NULL ? "no HEVCVideoEncoder_CreateInstance" : "VideoToolbox without VTRegisterVideoEncoderWithInfo");
		return;
	}
	const void *keys[] = { *id_key, *name_key, *hardware_key };
	const void *values[] = { CFSTR("com.apple.videotoolbox.videoencoder.hevc.vcp"), CFSTR("HEVC (VCPHEVC, software)"),
		kCFBooleanFalse };
	CFDictionaryRef info = CFDictionaryCreate(NULL, keys, values, 3, &kCFTypeDictionaryKeyCallBacks,
	    &kCFTypeDictionaryValueCallBacks);

	status = register_encoder('hvc1', info, create);
	CFRelease(info);
	say("annibale: mediaserverd: the software HEVC encoder of VCPHEVC.videocodec registered for 'hvc1' (%d)\n", status);
}

struct method_spec {
	const char *selector, *types;
	IMP imp;
};

static Class
make_class(const char *name, const struct method_spec *methods, size_t count)
{
	Class cls = objc_allocateClassPair(objc_getClass("NSObject"), name, 0);

	for (size_t i = 0; i < count; i++) {
		class_addMethod(cls, sel_registerName(methods[i].selector), methods[i].imp, methods[i].types);
	}
	objc_registerClassPair(cls);
	return cls;
}

static void
flashlight_classes(void)
{
	static const struct method_spec vendor[] = {
		{ "registerClientWithPID:clientDescription:clientPriority:canStealFromClientsWithSamePriority:"
		  "deviceSharingWithOtherClientsAllowed:deviceAvailabilityChangedHandler:", "i@:i@iBB@", (IMP)flashlight_register },
		{ "copyDeviceForClient:informClientWhenDeviceAvailableAgain:error:", "@@:iB^i", (IMP)flashlight_copy_device },
		{ "copyStreamForFlashlightWithPosition:deviceType:forDevice:", "@@:ii@", (IMP)flashlight_copy_stream },
		{ "takeBackDevice:forClient:informClientWhenDeviceAvailableAgain:", "v@:@iB", (IMP)flashlight_take_back },
		{ "activeDeviceEquals:", "B@:@", (IMP)flashlight_active_equals },
	}, stream[] = {
		{ "supportedProperties", "@@:", (IMP)flashlight_stream_properties },
		{ "setProperty:value:", "i@:@@", (IMP)flashlight_stream_set },
	};

	vendor_class = make_class("AnnibaleFlashlightVendor", vendor, sizeof(vendor) / sizeof(vendor[0]));
	device_class = make_class("AnnibaleFlashlightDevice", NULL, 0);
	stream_class = make_class("AnnibaleFlashlightStream", stream, sizeof(stream) / sizeof(stream[0]));
}

/*
 * The class methods replaced, each as soon as its class exists. `expected` is the unslid address
 * of the code in iOS 16.5 (20F66); on iOS 26 (arm64e), methods are matched by selector via the
 * Objective-C runtime without requiring the iOS 16.5 unslid address.
 */
static void audio_remix_noop(id self, SEL _cmd);
static void viewfinder_noop(id self, SEL _cmd, id a, id b) {
	static bool said; (void)self; (void)_cmd; (void)a; (void)b;
	if (!__atomic_exchange_n(&said, true, __ATOMIC_RELAXED)) say("annibale: media: remote CameraViewfinderServer session notifications suppressed\n");
}
static IMP original_movie_prepare;
static OSStatus movie_prepare_noop(id self, SEL _cmd) {
	static bool said;
	if (!__atomic_exchange_n(&said, true, __ATOMIC_RELAXED)) say("annibale: media: BWQuickTimeMovieFileSinkNode prepare reached -> original\n");
	if (original_movie_prepare) return ((OSStatus(*)(id,SEL))original_movie_prepare)(self,_cmd);
	return 0;
}
static volatile unsigned long long g_movie_rx, g_movie_drop, g_movie_rx_pts, g_movie_drop_pts, g_movie_drop_reason;
static volatile unsigned long long g_sink_v, g_sink_a, g_sink_o, g_sink_v_pts, g_sink_a_pts, g_sink_o_pts;
static volatile long g_movie_drop_reason_l;
struct mtent { unsigned mt, st; unsigned long long n, first, last; };
static struct mtent g_mt[16];
static int g_mt_n;

static unsigned long long
movie_ns_of(id sb)
{
	CMTime t;
	if (sb == nil) return 0;
	t = CMSampleBufferGetPresentationTimeStamp((CMSampleBufferRef)sb);
	if (t.timescale <= 0 || t.value <= 0) return 0;
	return (unsigned long long)((double)t.value * 1e9 / (double)t.timescale);
}
static IMP original_movie_render;
static void movie_render_probe(id self, SEL _cmd, id sb, id input) {
	static unsigned n;
	g_movie_rx++;
	g_stat_until = ann_now_ms() + 30000ULL;
	{
		CMFormatDescriptionRef fd = (sb != nil) ? CMSampleBufferGetFormatDescription((CMSampleBufferRef)sb) : NULL;
		FourCharCode mt = fd != NULL ? CMFormatDescriptionGetMediaType(fd) : 0;
		FourCharCode st = fd != NULL ? CMFormatDescriptionGetMediaSubType(fd) : 0;
		unsigned long long ns = movie_ns_of(sb);
		int mi;
		for (mi = 0; mi < g_mt_n; mi++) if (g_mt[mi].mt == (unsigned)mt && g_mt[mi].st == (unsigned)st) break;
		if (mi == g_mt_n && g_mt_n < 16) { g_mt[mi].mt = (unsigned)mt; g_mt[mi].st = (unsigned)st; g_mt[mi].n = 0; g_mt[mi].first = 0; g_mt_n++; }
		if (mi < 16) { g_mt[mi].n++; if (!g_mt[mi].first && ns) g_mt[mi].first = ns; if (ns) g_mt[mi].last = ns; }
		if (mt == 0x76696465u) {
			g_sink_v++; if (ns) g_sink_v_pts = ns;
			if (g_sink_v <= 3) say("annibale: media: VINFO #%llu st %08x fd %d img %d data %d input %p in %s pts %llu ms\n", g_sink_v, (unsigned)st, fd != NULL, CMSampleBufferGetImageBuffer((CMSampleBufferRef)sb) != NULL, CMSampleBufferGetDataBuffer((CMSampleBufferRef)sb) != NULL, input, input ? object_getClassName(input) : "-", ns / 1000000ULL);
		} else if (mt == 0x736f756eu) {
			g_sink_a++; if (ns) g_sink_a_pts = ns;
		} else {
			g_sink_o++; if (ns) g_sink_o_pts = ns;
			if (g_sink_o <= 4) say("annibale: media: OINFO #%llu mt %08x st %08x fd %d img %d data %d input %p in %s pts %llu ms\n", g_sink_o, (unsigned)mt, (unsigned)st, fd != NULL, CMSampleBufferGetImageBuffer((CMSampleBufferRef)sb) != NULL, CMSampleBufferGetDataBuffer((CMSampleBufferRef)sb) != NULL, input, input ? object_getClassName(input) : "-", ns / 1000000ULL);
		}
	}
	if (n < 3) { n++; say("annibale: media: MOVIE render sample buffer %u reached\n", n); }
	if (original_movie_render) ((void(*)(id,SEL,id,id))original_movie_render)(self,_cmd,sb,input);
}
static IMP original_movie_init;
static id movie_init_probe(id self, SEL _cmd, unsigned long nv, unsigned long na, unsigned long nau, unsigned long nm, id info, unsigned long pi, id sid) {
	static bool said;
	if (!__atomic_exchange_n(&said, true, __ATOMIC_RELAXED)) say("annibale: media: MOVIE init probe reached -> original init\n");
	if (original_movie_init) return ((id(*)(id,SEL,unsigned long,unsigned long,unsigned long,unsigned long,id,unsigned long,id))original_movie_init)(self,_cmd,nv,na,nau,nm,info,pi,sid);
	return nil;
}
static IMP original_movie_config;
static OSStatus movie_config_probe(id self, SEL _cmd, long cid, id fmt, id input) {
	static bool said;
	if (!__atomic_exchange_n(&said, true, __ATOMIC_RELAXED)) say("annibale: media: MOVIE config live probe reached -> original\n");
	if (original_movie_config) return ((OSStatus(*)(id,SEL,long,id,id))original_movie_config)(self,_cmd,cid,fmt,input);
	return 0;
}
static IMP original_movie_end;
static void movie_end_probe(id self, SEL _cmd, long cid, id input) {
	static bool said;
	if (!__atomic_exchange_n(&said, true, __ATOMIC_RELAXED)) say("annibale: media: MOVIE didReachEndOfDataForConfigurationID reached (cid %ld)\n", cid);
	if (original_movie_end) ((void(*)(id,SEL,long,id))original_movie_end)(self,_cmd,cid,input);
}
static IMP original_movie_drop;
static void movie_drop_probe(id self, SEL _cmd, id sb, id input) {
	static unsigned n;
	n++;
	g_movie_drop++;
	if (n <= 24) {
		const char *scn = sb ? object_getClassName(sb) : "-";
		const char *icn = input ? object_getClassName(input) : "-";
		long reason = -1; int hr = 0; long long ptval = -1; int ptden = 0;
		if (sb != nil && ((BOOL(*)(id,SEL,SEL))objc_msgSend)(sb, sel_registerName("respondsToSelector:"), sel_registerName("reason"))) {
			reason = (long)((long(*)(id,SEL))objc_msgSend)(sb, sel_registerName("reason")); hr = 1;
		}
		if (sb != nil && ((BOOL(*)(id,SEL,SEL))objc_msgSend)(sb, sel_registerName("respondsToSelector:"), sel_registerName("pts"))) {
			struct { long long v; int s; unsigned f; long long e; } t = {0,0,0,0};
			t = ((typeof(t)(*)(id,SEL))objc_msgSend)(sb, sel_registerName("pts"));
			ptval = t.v; ptden = t.s;
		}
		say("annibale: media: MOVIE dropped %u sample %s input %s reason %ld(%d) pts %lld/%d\n", n, scn, icn, reason, hr, ptval, ptden);
		if (ptden > 0 && ptval > 0) g_movie_drop_pts = (unsigned long long)((double)ptval * 1e9 / (double)ptden);
		g_movie_drop_reason_l = reason;
	}
	if (original_movie_drop) ((void(*)(id,SEL,id,id))original_movie_drop)(self,_cmd,sb,input);
}
static struct replacement {
	const char *class_name, *selector;
	uintptr_t expected;
	IMP replacement, *original;
	bool instance;                  /* an instance method, not a class method */
	bool done;
} replacements[] = {
	{ "BWCoreImageFilterRenderer", "prewarmPortraitFilterVersion:semanticStyleFilters:", 0x1a2115c0cUL,
	  (IMP)prewarm_portrait_filter, NULL, false, false },
	{ "BWFigCaptureDeviceVendor", "sharedCaptureDeviceVendorWithDefaultDeviceCreateFunction:", 0UL,
	  (IMP)shared_vendor_with_func, &original_shared_vendor_with_func, false, false },
	{ "BWFigCaptureDeviceVendor", "sharedCaptureDeviceVendor", 0x1a1ef0d04UL,
	  (IMP)shared_vendor, &original_shared_vendor, false, false },
	{ "BWAudioSourceNode", "start:", 0x1a1eefa18UL, (IMP)audio_source_start, &original_audio_source_start, true, false },
	{ "FigVideoCaptureConnectionConfiguration", "videoStabilizationMethod", 0x1a1e99ef8UL,
	  (IMP)video_stabilization_method, NULL, true, false },
	{ "FigVideoCaptureConnectionConfiguration", "videoStabilizationType", 0x1a20d8f48UL,
	  (IMP)video_stabilization_type, NULL, true, false },
	{ "FigCaptureStillImageSettings", "qualityPrioritization", 0x1a1f533dcUL,
	  (IMP)quality_prioritization, &original_quality_prioritization, true, false },
	{ "BWGNRNode", "renderSampleBuffer:forInput:", 0x1a1ec83b8UL, (IMP)gnr_render, NULL, true, false },
	{ "BWNodeOutput", "emitSampleBuffer:", 0x1a1ea37e0UL, (IMP)emit_sample_buffer, &original_emit_sample_buffer, true, false },
	{ "BWNodeOutput", "emitNodeError:", 0UL, (IMP)emit_node_error, &original_emit_node_error, true, false },
	{ "BWPhotoEncoderNode", "renderSampleBuffer:forInput:", 0UL, (IMP)photo_encoder_render,
	  &original_photo_encoder_render, true, false },
	{ "BWMultiStreamCameraSourceNode", "configure:", 0UL, (IMP)ms_configure, &original_ms_configure, true, false },
	{ "BWMultiStreamCameraSourceNode", "allocateOrReuseBufferPoolsFromSourceNode:", 0UL, (IMP)ms_allocate_pools,
	  &original_ms_allocate_pools, true, false },
	{ "BWMultiStreamCameraSourceNode", "prepareForCurrentConfigurationToBecomeLive", 0UL, (IMP)ms_prepare, &original_ms_prepare, true, false },
	{ "BWMultiStreamCameraSourceNode", "start:", 0UL, (IMP)ms_start, &original_ms_start, true, false },
	{ "FigCameraViewfinderServer", "cameraViewfinder:viewfinderSessionDidBegin:", 0UL, (IMP)viewfinder_noop, NULL, true, false },
	{ "FigCameraViewfinderServer", "cameraViewfinder:viewfinderSessionDidEnd:", 0UL, (IMP)viewfinder_noop, NULL, true, false },
	{ "BWQuickTimeMovieFileSinkNode", "prepareForCurrentConfigurationToBecomeLive", 0UL, (IMP)movie_prepare_noop, &original_movie_prepare, true, false },
	{ "BWQuickTimeMovieFileSinkNode", "initWithNumberOfVideoInputs:numberOfAuxiliaryPictureInputs:numberOfAudioInputs:numberOfMetadataInputs:cameraInfoByPortType:pipelineIndex:sinkID:", 0UL, (IMP)movie_init_probe, &original_movie_init, true, false },
	{ "BWQuickTimeMovieFileSinkNode", "configurationWithID:updatedFormat:didBecomeLiveForInput:", 0UL, (IMP)movie_config_probe, &original_movie_config, true, false },
	{ "BWQuickTimeMovieFileSinkNode", "renderSampleBuffer:forInput:", 0UL, (IMP)movie_render_probe, &original_movie_render, true, false },
	{ "BWQuickTimeMovieFileSinkNode", "didReachEndOfDataForConfigurationID:input:", 0UL, (IMP)movie_end_probe, &original_movie_end, true, false },
	{ "BWQuickTimeMovieFileSinkNode", "handleDroppedSample:forInput:", 0UL, (IMP)movie_drop_probe, &original_movie_drop, true, false },
	{ "AudioRemixSubscriber", "activate", 0UL, (IMP)audio_remix_noop, NULL, true, false },
};

static void audio_remix_noop(id self, SEL _cmd) {
	static bool said;
	(void)self; (void)_cmd;
	if (!__atomic_exchange_n(&said, true, __ATOMIC_RELAXED)) {
		say("annibale: media: AudioRemixSubscriber activate suppressed (Video mode audio analysis)\n");
	}
}

/* ---- the Metal device leaves this process on iOS 16.5 when cvadepth-iOS.metallib is absent -------- */

#define MTL_DEVICE_ARRAY        0x1e1efe9a0UL   /* Metal's static NSMutableArray *_deviceArray (20F66) */

extern id objc_retain(id object);

static bool metal_left_alone;                   /* boot-arg mediamtl=1, or iOS 26 */

static bool
boot_arg(const char *what)
{
	char arguments[1024] = "";
	size_t size = sizeof(arguments) - 1;

	return sysctlbyname("kern.bootargs", arguments, &size, NULL, 0) == 0 &&
	    strstr(arguments, what) != NULL;
}

static void
keep_metal_from_the_capture_stack(void)
{
	static bool done;
	unsigned long (*ask)(id, SEL) = (unsigned long (*)(id, SEL))objc_msgSend;
	void (*tell)(id, SEL) = (void (*)(id, SEL))objc_msgSend;
	id *slot = (id *)(MTL_DEVICE_ARRAY + slide);
	id (*create)(void);
	id device, array;
	unsigned long held;

	if (done || metal_left_alone) {
		return;
	}
	if ((create = (id (*)(void))dlsym(RTLD_DEFAULT, "MTLCreateSystemDefaultDevice")) == NULL) {
		return;
	}
	done = true;
	if ((device = create()) == NULL) {
		say("annibale: mediaserverd: no Metal device in this process, so the capture stack's shader "
		    "preload has nothing to ask\n");
		return;
	}
	if ((array = *slot) == NULL) {
		say("annibale: mediaserverd: a device, but nothing at %#lx; the device list is NOT emptied\n",
		    MTL_DEVICE_ARRAY);
		return;
	}
	if (!((BOOL (*)(id, SEL, Class))objc_msgSend)(array, sel_registerName("isKindOfClass:"),
	    objc_getClass("NSMutableArray"))) {
		say("annibale: mediaserverd: %#lx holds a %s, not Metal's device array; left alone\n",
		    MTL_DEVICE_ARRAY, object_getClassName(array));
		return;
	}
	held = ask(array, sel_registerName("count"));
	objc_retain(device);
	tell(array, sel_registerName("removeAllObjects"));
	say("annibale: mediaserverd: %s taken out of the capture stack (%lu in the list, %lu now); "
	    "MTLCreateSystemDefaultDevice() = %s\n", object_getClassName(device), held,
	    ask(array, sel_registerName("count")), create() != NULL ? "A DEVICE STILL" : "nil");
}

static void
image_added(__unused const struct mach_header *header, __unused intptr_t image_slide)
{
	bool is_ios26 = false;
#if __has_feature(ptrauth_calls)
	is_ios26 = true;
#else
	if (objc_getClass("BWFigCaptureDevice") != NULL) {
		is_ios26 = true;
	}
#endif
	if (!is_ios26) {
		keep_metal_from_the_capture_stack();
	}
	for (size_t i = 0; i < sizeof(replacements) / sizeof(replacements[0]); i++) {
		struct replacement *r = &replacements[i];
		Class cls;
		Method method;
		IMP original;

		if (r->done || (cls = objc_getClass(r->class_name)) == NULL) {
			continue;
		}
		method = r->instance ? class_getInstanceMethod(cls, sel_registerName(r->selector)) :
		    class_getClassMethod(cls, sel_registerName(r->selector));
		original = method ? method_getImplementation(method) : NULL;
		if (original == NULL || (!is_ios26 && r->expected != 0 && STRIP_FN(original) != r->expected + slide)) {
			if (r->expected != 0) {
				r->done = true;
				say("annibale: %c[%s %s]: found %#lx, expected %#lx; left alone\n", r->instance ? '-' : '+',
				    r->class_name, r->selector, original ? STRIP_FN(original) - slide : 0, r->expected);
			}
			continue;
		}
		r->done = true;
		if (r->original != NULL) {
			*r->original = original;
		}
		method_setImplementation(method, r->replacement);
		say("annibale: media: %c[%s %s] replaced\n", r->instance ? '-' : '+', r->class_name, r->selector);
	}
}

/*
 * CoreVideo registers Apple universal/HTPC compressed pixel formats only when the
 * hardware DeviceTree advertises buffer-compression, whereas CMCapture hardcodes
 * FigCapturePlatformSupports*Compression() to 1 for the V57 platform ID. When
 * CoreVideo has no compressed pixel format descriptions, align CMCapture's
 * platform capability flags to 0 so BWPixelBufferPool negotiates uncompressed
 * formats instead of failing with kCVReturnInvalidPixelFormat (-6680).
 */
static int
clear_cmcapture_compression_flag(const char *sym)
{
	typedef uint8_t (*cap_fn_t)(void);
	void *raw = dlsym(RTLD_DEFAULT, sym);
	if (raw == NULL) {
		return -1;
	}
	cap_fn_t fn = (cap_fn_t)raw;
	if (fn() == 0) {
		return 0;
	}
	uintptr_t pc = STRIP_FN(raw) + 0x10u;
	const uint32_t *insns = (const uint32_t *)pc;
	uint32_t i_adrp = insns[0];
	uint32_t i_ldrb = insns[1];
	uint32_t i_ret = insns[2];
	if ((i_adrp & 0x9f00001fu) != 0x90000008u ||
	    (i_ldrb & 0xffc003ffu) != 0x39400100u ||
	    i_ret != 0xd65f03c0u) {
		return -2;
	}
	int64_t imm21 = (int64_t)(((i_adrp >> 5) & 0x7ffffu) << 2 | ((i_adrp >> 29) & 0x3u));
	imm21 = (imm21 << 43) >> 43;
	uint32_t imm12 = (i_ldrb >> 10) & 0xfffu;
	uintptr_t addr = (pc & ~(uintptr_t)0xfffu) + (uintptr_t)((uint64_t)imm21 << 12) + imm12;
	*(volatile uint8_t *)addr = 0;
	return fn() == 0 ? 1 : -3;
}

static void
align_cmcapture_compression_caps(void)
{
	CFDictionaryRef d10 = CVPixelFormatDescriptionCreateWithPixelFormatType(
	    kCFAllocatorDefault, 0x26786632u /* '&xf2' */);
	if (d10 != NULL) {
		CFRelease(d10);
		return;
	}
	int r_univ = clear_cmcapture_compression_flag("FigCapturePlatformSupportsUniversalCompression");
	int r_lossy = clear_cmcapture_compression_flag("FigCapturePlatformSupportsUniversalLossyCompression");
	int r_h16 = clear_cmcapture_compression_flag("FigCapturePlatformSupportsHTPC16x8Compression");
	int r_h32 = clear_cmcapture_compression_flag("FigCapturePlatformSupportsHTPC32x4Compression");
	say("annibale: media: aligned CMCapture compression caps (univ=%d lossy=%d htpc16=%d htpc32=%d)\n",
	    r_univ, r_lossy, r_h16, r_h32);
}

#include <VideoToolbox/VideoToolbox.h>
#define DYLD_INTERPOSE(_replacement,_replacee) \
	__attribute__((used)) static struct { const void *replacement; const void *replacee; } \
	_interpose_##_replacee __attribute__((section("__DATA,__interpose"))) = \
	{ (const void *)(unsigned long)&_replacement, (const void *)(unsigned long)&_replacee };

static volatile unsigned long long g_enc_in, g_enc_err, g_enc_out, g_enc_drop, g_enc_out_pts, g_enc_in_pts, g_enc_session;
static volatile unsigned long long g_enc_complete, g_enc_invalidate;
static volatile long g_enc_last_err;
typedef void (*ann_vt_out_cb_t)(void *, void *, OSStatus, VTEncodeInfoFlags, CMSampleBufferRef);
static ann_vt_out_cb_t g_orig_out_cb;
static void *g_orig_out_refcon;

static unsigned long long
ann_now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (unsigned long long)ts.tv_sec * 1000ULL + (unsigned long long)ts.tv_nsec / 1000000ULL;
}

static void
ann_out_cb(void *refcon, void *srcf, OSStatus status, VTEncodeInfoFlags flags, CMSampleBufferRef sb)
{
	if (status == noErr && sb != NULL) {
		CMTime t = CMSampleBufferGetPresentationTimeStamp(sb);
		g_enc_out++;
		if (t.timescale > 0 && t.value > 0) g_enc_out_pts = (unsigned long long)((double)t.value * 1e9 / (double)t.timescale);
		if (flags & kVTEncodeInfo_FrameDropped) g_enc_drop++;
	} else {
		g_enc_err++;
		g_enc_last_err = status;
	}
	if (g_orig_out_cb != NULL) g_orig_out_cb(refcon, srcf, status, flags, sb);
}

static OSStatus
ann_vt_create(CFAllocatorRef a, CMVideoCodecType ct, int32_t w, int32_t h, CFDictionaryRef es, CFDictionaryRef sa,
    CFAllocatorRef ca, VTCompressionOutputCallback cb, void *rc, VTCompressionSessionRef *out)
{
	OSStatus st;
	g_orig_out_cb = cb;
	g_orig_out_refcon = rc;
	st = VTCompressionSessionCreate(a, ct, w, h, es, sa, ca, ann_out_cb, rc, out);
	if (st == noErr && out != NULL) g_enc_session = (unsigned long long)(uintptr_t)*out;
	say("annibale: media: ENC create codec %u %dx%d st %d session %p at %llu ms\n", (unsigned)ct, w, h, (int)st, out ? (void *)*out : NULL, ann_now_ms());
	return st;
}

static OSStatus
ann_vt_encode(VTCompressionSessionRef sess, CVImageBufferRef ib, CMTime pts, CMTime dur, CFDictionaryRef props, void *srcf, VTEncodeInfoFlags *outFlags)
{
	OSStatus st;
	g_enc_in++;
	g_enc_session = (unsigned long long)(uintptr_t)sess;
	if (pts.timescale > 0 && pts.value > 0) g_enc_in_pts = (unsigned long long)((double)pts.value * 1e9 / (double)pts.timescale);
	st = VTCompressionSessionEncodeFrame(sess, ib, pts, dur, props, srcf, outFlags);
	if (st != noErr) { g_enc_err++; g_enc_last_err = st; }
	return st;
}

static OSStatus
ann_vt_complete(VTCompressionSessionRef sess, CMTime until)
{
	g_enc_complete++;
	say("annibale: media: ENC CompleteFrames called at %llu ms (in %llu out %llu)\n", ann_now_ms(), g_enc_in, g_enc_out);
	return VTCompressionSessionCompleteFrames(sess, until);
}

static void
ann_vt_invalidate(VTCompressionSessionRef sess)
{
	g_enc_invalidate++;
	say("annibale: media: ENC Invalidate called at %llu ms (in %llu out %llu)\n", ann_now_ms(), g_enc_in, g_enc_out);
	VTCompressionSessionInvalidate(sess);
}

static void
compressor_render_probe(id self, SEL _cmd, id sb, id input)
{
	static unsigned n;
	g_comp_in++;
	g_stat_until = ann_now_ms() + 30000ULL;
	{
		id conn = NULL, outp = NULL, upnode = NULL;
		if (input != NULL && ((BOOL(*)(id,SEL,SEL))objc_msgSend)(input, sel_registerName("respondsToSelector:"), sel_registerName("connection")))
			conn = ((id(*)(id,SEL))objc_msgSend)(input, sel_registerName("connection"));
		if (conn != NULL && ((BOOL(*)(id,SEL,SEL))objc_msgSend)(conn, sel_registerName("respondsToSelector:"), sel_registerName("output")))
			outp = ((id(*)(id,SEL))objc_msgSend)(conn, sel_registerName("output"));
		if (outp != NULL && ((BOOL(*)(id,SEL,SEL))objc_msgSend)(outp, sel_registerName("respondsToSelector:"), sel_registerName("node")))
			upnode = ((id(*)(id,SEL))objc_msgSend)(outp, sel_registerName("node"));
		if ((uintptr_t)outp != g_rec_out || (uintptr_t)input != g_rec_in) {
			g_rec_out = (uintptr_t)outp; g_rec_in = (uintptr_t)input;
			g_rec_emits = 0; g_rec_emits_pts = 0; g_rec_switches++;
			if (upnode != NULL) g_rec_fan = (uintptr_t)upnode;
			say("annibale: media: RECCONN #%llu input %p outp %p up %s (upnode %p)\n", g_rec_switches, (void *)g_rec_in, (void *)g_rec_out, upnode ? object_getClassName(upnode) : "-", upnode);
		}
	}
	{ CMTime t = sb != NULL ? CMSampleBufferGetPresentationTimeStamp((CMSampleBufferRef)sb) : kCMTimeZero;
	  if (t.timescale > 0 && t.value > 0) g_comp_in_pts = (unsigned long long)((double)t.value * 1e9 / (double)t.timescale); }
	if (n < 4) {
		n++;
		say("annibale: media: COMP render %u self %s input %p %s pts %llu ms\n", n, self ? object_getClassName(self) : "-", input, input ? object_getClassName(input) : "-", g_comp_in_pts / 1000000ULL);
	}
	if (g_comp_orig != NULL) ((void(*)(id,SEL,id,id))g_comp_orig)(self, _cmd, sb, input);
}

static unsigned long long
ann_msg_pts(id msg)
{
	id sb = nil;
	if (msg == nil) return 0;
	if (CFGetTypeID((CFTypeRef)msg) == CMSampleBufferGetTypeID()) sb = msg;
	else if (((BOOL(*)(id,SEL,SEL))objc_msgSend)(msg, sel_registerName("respondsToSelector:"), sel_registerName("sampleBuffer")))
		sb = ((id(*)(id,SEL))objc_msgSend)(msg, sel_registerName("sampleBuffer"));
	if (sb != nil) {
		CMTime t = CMSampleBufferGetPresentationTimeStamp((CMSampleBufferRef)sb);
		if (t.timescale > 0 && t.value > 0) return (unsigned long long)((double)t.value * 1e9 / (double)t.timescale);
	}
	return 0;
}

static void conn_send_msg_probe(id self, SEL _cmd, id msg, id input);
static BOOL conn_should_consume_probe(id self, SEL _cmd, id msg);
static void
conn_consume_probe(id self, SEL _cmd, id msg, id fromOutput)
{
	if ((uintptr_t)self == g_rec_conn && (uintptr_t)fromOutput == g_up_out) {
		static unsigned n;
		unsigned long long t0 = ann_now_ms();
		unsigned long long inpn0 = g_inp_n;
		const char *mc = msg != NULL ? object_getClassName(msg) : "-";
		int dropped = (mc != NULL && strstr(mc, "Dropped") != NULL);
		unsigned long long idx = ++g_conn_n;
		if (dropped) g_conn_dropped++;
		if (n < 60) { n++; say("annibale: media: CONNIO #%llu %s enter %llu\n", idx, mc, t0); }
		if (g_conn_orig != NULL) ((void(*)(id,SEL,id,id))g_conn_orig)(self, _cmd, msg, fromOutput);
		else return;
		{
			unsigned long long t1 = ann_now_ms();
			unsigned long long dur = t1 - t0;
			g_conn_exits++;
			{
				unsigned char *cb = (unsigned char *)(void *)self;
				unsigned b38 = cb[0x38], b41 = cb[0x41], b43 = cb[0x43], b44 = cb[0x44];
				id arr = *(id *)(void *)(cb + 0x48);
				unsigned long cnt = 0;
				if (arr != NULL && ((BOOL(*)(id,SEL,SEL))objc_msgSend)(arr, sel_registerName("respondsToSelector:"), sel_registerName("count"))) cnt = (unsigned long)((unsigned long(*)(id,SEL))objc_msgSend)(arr, sel_registerName("count"));
				id disp = *(id *)(void *)(cb + 0x20);
				if (disp != NULL && !g_send_hooked) {
					Class dc = object_getClass(disp);
					Method sm = class_getInstanceMethod(dc, sel_registerName("sendMessage:toInput:"));
					say("annibale: media: DISPOBJ class %s method sendMessage:toInput: %s types %s\n", class_getName(dc), sm ? "yes" : "no", sm ? method_getTypeEncoding(sm) : "-");
					if (sm != NULL) { g_send_orig = method_getImplementation(sm); method_setImplementation(sm, (IMP)conn_send_msg_probe); g_send_hooked = 1; }
				}
				if (idx <= 40) say("annibale: media: CONNBR #%llu %s b38 %u b41 %u b43 %u b44 %u cache %lu disp %p\n", idx, mc, b38, b41, b43, b44, cnt, disp);
			}
			g_conn_dur_last = dur;
			if (dur > g_conn_dur_max) g_conn_dur_max = dur;
			if (n <= 60) say("annibale: media: CONNIO #%llu exit %llu dur %llu inpdiff %llu\n", idx, t1, dur, g_inp_n - inpn0);
			if (dropped && n <= 60) {
				long reason = -1; long long pval = -1; int pden = 0;
				id ds = NULL;
				if (((BOOL(*)(id,SEL,SEL))objc_msgSend)(msg, sel_registerName("respondsToSelector:"), sel_registerName("droppedSample")))
					ds = ((id(*)(id,SEL))objc_msgSend)(msg, sel_registerName("droppedSample"));
				if (ds != NULL) {
					if (((BOOL(*)(id,SEL,SEL))objc_msgSend)(ds, sel_registerName("respondsToSelector:"), sel_registerName("reason"))) reason = (long)((long(*)(id,SEL))objc_msgSend)(ds, sel_registerName("reason"));
					if (((BOOL(*)(id,SEL,SEL))objc_msgSend)(ds, sel_registerName("respondsToSelector:"), sel_registerName("pts"))) { struct { long long v; int s; unsigned f; long long e; } tt = {0,0,0,0}; tt = ((typeof(tt)(*)(id,SEL))objc_msgSend)(ds, sel_registerName("pts")); pval = tt.v; pden = tt.s; }
					say("annibale: media: CONNDROP #%llu droppedSample %s reason %ld pts %lld/%d\n", idx, object_getClassName(ds), reason, pval, pden);
				} else say("annibale: media: CONNDROP #%llu msg %s (no droppedSample sel)\n", idx, mc);
			}
		}
		return;
	}
	if (g_conn_orig != NULL) ((void(*)(id,SEL,id,id))g_conn_orig)(self, _cmd, msg, fromOutput);
}

static BOOL
conn_should_consume_probe(id self, SEL _cmd, id msg)
{
	BOOL r = NO;
	if ((uintptr_t)self == g_rec_conn) {
		unsigned long long pts = ann_msg_pts(msg);
		if (g_sh_orig != NULL) r = ((BOOL(*)(id,SEL,id))g_sh_orig)(self, _cmd, msg);
		g_sh_n++; if (r) g_sh_yes++; else g_sh_no++;
		if (g_sh_n <= 40) say("annibale: media: SHOULD #%llu %s pts %llu ms ret %d\n", g_sh_n, msg ? object_getClassName(msg) : "-", pts / 1000000ULL, (int)r);
		return r;
	}
	if (g_sh_orig != NULL) return ((BOOL(*)(id,SEL,id))g_sh_orig)(self, _cmd, msg);
	return NO;
}

static void
conn_send_msg_probe(id self, SEL _cmd, id msg, id input)
{
	if ((uintptr_t)input == g_rec_fan_in) {
		unsigned long long pts = ann_msg_pts(msg);
		g_send_n++;
		if (g_send_n <= 40) say("annibale: media: SENDMSG #%llu %s pts %llu ms self %s\n", g_send_n, msg ? object_getClassName(msg) : "-", pts / 1000000ULL, self ? object_getClassName(self) : "-");
	}
	if (g_send_orig != NULL) ((void(*)(id,SEL,id,id))g_send_orig)(self, _cmd, msg, input);
}

static void
nodeinp_handle_probe(id self, SEL _cmd, id msg)
{
	if ((uintptr_t)self == g_rec_fan_in) {
		static unsigned n;
		unsigned long long pts = ann_msg_pts(msg);
		g_inp_n++;
		if (n < 40) { n++; say("annibale: media: INPMSG #%u %s pts %llu ms\n", n, msg ? object_getClassName(msg) : "-", pts / 1000000ULL); }
	}
	if (g_inp_orig != NULL) ((void(*)(id,SEL,id))g_inp_orig)(self, _cmd, msg);
}

static void
fanout_render_probe(id self, SEL _cmd, id sb, id input)
{
	int fi;
	CMTime ft;
	for (fi = 0; fi < g_fin_n; fi++) if (g_fin[fi].in == (uintptr_t)input) break;
	if (fi == g_fin_n && g_fin_n < 8) { g_fin[fi].in = (uintptr_t)input; g_fin[fi].n = 0; g_fin[fi].last = 0; g_fin_n++; }
	ft = sb != NULL ? CMSampleBufferGetPresentationTimeStamp((CMSampleBufferRef)sb) : kCMTimeZero;
	if (fi < 8) {
		g_fin[fi].n++;
		if (ft.timescale > 0 && ft.value > 0) {
			unsigned long long fns = (unsigned long long)((double)ft.value * 1e9 / (double)ft.timescale);
			if (!g_fin[fi].first) g_fin[fi].first = fns;
			g_fin[fi].last = fns;
		}
	}
	if ((uintptr_t)self == g_rec_fan) {
		g_recf_in++;
		if (g_fi_npts < 24) { g_fi_pts[g_fi_npts] = ft.timescale > 0 && ft.value > 0 ? (unsigned long long)((double)ft.value * 1e9 / (double)ft.timescale) : 0; g_fi_npts++; }
		if (ft.timescale > 0 && ft.value > 0) {
			unsigned long long fns = (unsigned long long)((double)ft.value * 1e9 / (double)ft.timescale);
			if (!g_recf_first) g_recf_first = fns;
			g_recf_last = fns;
		}
		if (!g_recf_probed) {
			id conn = NULL, outp = NULL, upnode = NULL;
			g_recf_probed = 1;
			if (input != NULL && ((BOOL(*)(id,SEL,SEL))objc_msgSend)(input, sel_registerName("respondsToSelector:"), sel_registerName("connection")))
				conn = ((id(*)(id,SEL))objc_msgSend)(input, sel_registerName("connection"));
			if (conn != NULL && ((BOOL(*)(id,SEL,SEL))objc_msgSend)(conn, sel_registerName("respondsToSelector:"), sel_registerName("output")))
				outp = ((id(*)(id,SEL))objc_msgSend)(conn, sel_registerName("output"));
			if (outp != NULL && ((BOOL(*)(id,SEL,SEL))objc_msgSend)(outp, sel_registerName("respondsToSelector:"), sel_registerName("node")))
				upnode = ((id(*)(id,SEL))objc_msgSend)(outp, sel_registerName("node"));
			g_up_node = (uintptr_t)upnode; g_up_out = (uintptr_t)outp;
			g_rec_conn = (uintptr_t)conn; g_rec_fan_in = (uintptr_t)input;
			say("annibale: media: RECUP fan %p input %p -> conn %p output %p upnode %p %s\n", self, input, conn, outp, upnode, upnode ? object_getClassName(upnode) : "-");
			if (((BOOL(*)(id,SEL,SEL))objc_msgSend)(self, sel_registerName("respondsToSelector:"), sel_registerName("inputs"))) {
				id arr = ((id(*)(id,SEL))objc_msgSend)(self, sel_registerName("inputs"));
				unsigned long cnt = arr != NULL ? ((unsigned long(*)(id,SEL))objc_msgSend)(arr, sel_registerName("count")) : 0;
				unsigned long ii;
				say("annibale: media: RECUP fan inputs count %lu\n", cnt);
				for (ii = 0; ii < cnt && ii < 12; ii++) {
					id it = ((id(*)(id,SEL,unsigned long))objc_msgSend)(arr, sel_registerName("objectAtIndex:"), ii);
					id ic = NULL, io = NULL, inode = NULL;
					if (it != NULL && ((BOOL(*)(id,SEL,SEL))objc_msgSend)(it, sel_registerName("respondsToSelector:"), sel_registerName("connection")))
						ic = ((id(*)(id,SEL))objc_msgSend)(it, sel_registerName("connection"));
					if (ic != NULL && ((BOOL(*)(id,SEL,SEL))objc_msgSend)(ic, sel_registerName("respondsToSelector:"), sel_registerName("output")))
						io = ((id(*)(id,SEL))objc_msgSend)(ic, sel_registerName("output"));
					if (io != NULL && ((BOOL(*)(id,SEL,SEL))objc_msgSend)(io, sel_registerName("respondsToSelector:"), sel_registerName("node")))
						inode = ((id(*)(id,SEL))objc_msgSend)(io, sel_registerName("node"));
					say("annibale: media: RECUP fan.input[%lu] %p conn %p output %p upnode %p %s\n", ii, it, ic, io, inode, inode ? object_getClassName(inode) : "-");
				}
			} else say("annibale: media: RECUP fan respondsTo inputs NO\n");
		}
	}
	if (g_fan_orig != NULL) ((void(*)(id,SEL,id,id))g_fan_orig)(self, _cmd, sb, input);
}

static void *
annibale_movie_stats_thread(void *arg)
{
	(void)arg;
	for (;;) {
		sleep(1);
		if (ann_now_ms() < g_stat_until) {
			int mi;
			{ static int uop; for (; uop < g_uo_npts && uop < 24; uop++) say("annibale: media: UOPT %d %llu\n", uop, g_uo_pts[uop] / 1000000ULL); }
			{ static int fip; for (; fip < g_fi_npts && fip < 24; fip++) say("annibale: media: FIPT %d %llu\n", fip, g_fi_pts[fip] / 1000000ULL); }
			say("annibale: media: SINKSTAT v %llu lv %llu a %llu la %llu o %llu drop %llu dp %llu\n",
			    g_sink_v, g_sink_v_pts / 1000000ULL, g_sink_a, g_sink_a_pts / 1000000ULL,
			    g_sink_o, g_movie_drop, g_movie_drop_pts / 1000000ULL);
			say("annibale: media: COMPSTAT in %llu ipts %llu emit %llu mtn %d\n", g_comp_in, g_comp_in_pts / 1000000ULL, g_comp_emit, g_mt_n);
			for (mi = 0; mi < g_mt_n; mi++) say("annibale: media: MTSTAT mt %08x st %08x n %llu first %llu last %llu\n", g_mt[mi].mt, g_mt[mi].st, g_mt[mi].n, g_mt[mi].first / 1000000ULL, g_mt[mi].last / 1000000ULL);
			for (mi = 0; mi < g_emit_n; mi++) say("annibale: media: EMITNODE %s n %llu last %llu\n", g_emit_tab[mi].name, g_emit_tab[mi].n, g_emit_tab[mi].last / 1000000ULL);
			say("annibale: media: RECSTAT rec_out %p rec_in %p emits %llu last %llu sw %llu fan_in_total %llu\n", (void *)g_rec_out, (void *)g_rec_in, g_rec_emits, g_rec_emits_pts / 1000000ULL, g_rec_switches, g_fin[0].n);
			say("annibale: media: RECUPSTAT fan %p recf_in %llu rfirst %llu rlast %llu upnode %p upout %p upemits %llu upfirst %llu uplast %llu probed %d\n", (void *)g_rec_fan, g_recf_in, g_recf_first / 1000000ULL, g_recf_last / 1000000ULL, (void *)g_up_node, (void *)g_up_out, g_up_emits, g_up_first / 1000000ULL, g_up_last / 1000000ULL, g_recf_probed);
			say("annibale: media: UOSTAT upout %p upemits %llu vide %llu other %llu first %llu last %llu img %llu data %llu none %llu npts %d\n", (void *)g_up_out, g_up_emits, g_uo_vide, g_uo_other, g_uo_first / 1000000ULL, g_uo_last / 1000000ULL, g_uo_img, g_uo_data, g_uo_none, g_uo_npts);
			{
				id c = (id)g_rec_conn; id ein = (id)g_rec_fan_in;
				long susp = -1, en = -1, del = -1, ret = -1, held = -1; unsigned long drop = 0;
				if (c != NULL) {
					if (((BOOL(*)(id,SEL,SEL))objc_msgSend)(c, sel_registerName("respondsToSelector:"), sel_registerName("suspended"))) susp = ((BOOL(*)(id,SEL))objc_msgSend)(c, sel_registerName("suspended"));
				}
				if (ein != NULL) {
					if (((BOOL(*)(id,SEL,SEL))objc_msgSend)(ein, sel_registerName("respondsToSelector:"), sel_registerName("isEnabled"))) en = ((BOOL(*)(id,SEL))objc_msgSend)(ein, sel_registerName("isEnabled"));
					if (((BOOL(*)(id,SEL,SEL))objc_msgSend)(ein, sel_registerName("respondsToSelector:"), sel_registerName("numberOfBuffersDropped"))) drop = ((unsigned(*)(id,SEL))objc_msgSend)(ein, sel_registerName("numberOfBuffersDropped"));
					if (((BOOL(*)(id,SEL,SEL))objc_msgSend)(ein, sel_registerName("respondsToSelector:"), sel_registerName("delayedBufferCount"))) del = ((int(*)(id,SEL))objc_msgSend)(ein, sel_registerName("delayedBufferCount"));
					if (((BOOL(*)(id,SEL,SEL))objc_msgSend)(ein, sel_registerName("respondsToSelector:"), sel_registerName("retainedBufferCount"))) ret = ((int(*)(id,SEL))objc_msgSend)(ein, sel_registerName("retainedBufferCount"));
					if (((BOOL(*)(id,SEL,SEL))objc_msgSend)(ein, sel_registerName("respondsToSelector:"), sel_registerName("indefinitelyHeldBufferCount"))) held = ((int(*)(id,SEL))objc_msgSend)(ein, sel_registerName("indefinitelyHeldBufferCount"));
				}
				say("annibale: media: CONNSTAT conn %p conn_n %llu | in %p inp_n %llu | susp %ld en %ld drop %lu delayed %ld ret %ld held %ld\n", c, g_conn_n, ein, g_inp_n, susp, en, drop, del, ret, held);
				{
					long byp = -1, cache = -1, pse = -1; id stage = NULL, mq = NULL;
					if (c != NULL) {
						SEL ssel = sel_registerName("respondsToSelector:");
						if (((BOOL(*)(id,SEL,SEL))objc_msgSend)(c, ssel, sel_registerName("bypassed"))) byp = ((BOOL(*)(id,SEL))objc_msgSend)(c, sel_registerName("bypassed"));
						if (((BOOL(*)(id,SEL,SEL))objc_msgSend)(c, ssel, sel_registerName("pipelineStage"))) stage = ((id(*)(id,SEL))objc_msgSend)(c, sel_registerName("pipelineStage"));
						if (((BOOL(*)(id,SEL,SEL))objc_msgSend)(c, ssel, sel_registerName("messageDispatchQueue"))) mq = ((id(*)(id,SEL))objc_msgSend)(c, sel_registerName("messageDispatchQueue"));
						if (((BOOL(*)(id,SEL,SEL))objc_msgSend)(c, ssel, sel_registerName("wantsMessageCachingWhileSuspended"))) cache = ((BOOL(*)(id,SEL))objc_msgSend)(c, sel_registerName("wantsMessageCachingWhileSuspended"));
						if (((BOOL(*)(id,SEL,SEL))objc_msgSend)(c, ssel, sel_registerName("pipelineStageExecutingOnConnectedInput"))) pse = ((BOOL(*)(id,SEL))objc_msgSend)(c, sel_registerName("pipelineStageExecutingOnConnectedInput"));
					}
					say("annibale: media: CONNSTATE byp %ld stage %p %s queue %p cache %ld pse %ld exits %llu lastdur %llu maxdur %llu dropped %llu\n", byp, stage, stage ? object_getClassName(stage) : "-", mq, cache, pse, g_conn_exits, g_conn_dur_last, g_conn_dur_max, g_conn_dropped);
				}
			}
			for (mi = 0; mi < g_fin_n; mi++) say("annibale: media: FIN %p n %llu first %llu last %llu\n", (void *)g_fin[mi].in, g_fin[mi].n, g_fin[mi].first / 1000000ULL, g_fin[mi].last / 1000000ULL);
			for (mi = 0; mi < g_fout_n; mi++) say("annibale: media: FOUT %p n %llu last %llu%s\n", (void *)g_fout[mi].out, g_fout[mi].n, g_fout[mi].last / 1000000ULL, g_fout[mi].out == g_rec_out ? " REC" : "");
		}
	}
	return NULL;
}

__attribute__((constructor))
static void
annibale_media_init(void)
{
	const char *name = getprogname();
	size_t length = 0;

	if (name == NULL || (strcmp(name, "mediaserverd") != 0 &&
	    strcmp(name, "cameracaptured") != 0 &&
	    strcmp(name, "deferredmediad") != 0)) {
		return;
	}
	if (strcmp(name, "deferredmediad") == 0) {
		register_hevc_encoder();
		(void)dlopen("/System/Library/PrivateFrameworks/CMCapture.framework/CMCapture", RTLD_LAZY | RTLD_GLOBAL);
		align_cmcapture_compression_caps();
		sysctlbyname("kern.annibale.say", NULL, NULL,
		    "media: loaded in deferredmediad\n", sizeof("media: loaded in deferredmediad\n"));
		return;
	}
	slide = (uintptr_t)_dyld_get_shared_cache_range(&length) - CACHE_BASE;
#if __has_feature(ptrauth_calls)
	metal_left_alone = !boot_arg("mediamtl=0");
#else
	metal_left_alone = boot_arg("mediamtl=1") || strcmp(name, "cameracaptured") == 0;
#endif
	if (!metal_left_alone) {
		say("annibale: %s: the Metal device leaves this process as soon as Metal is in "
		    "it (mediamtl=1 leaves it there)\n", name);
	}
	torch = open("/dev/annibale-torch", O_WRONLY);
	camera = access("/dev/annibale-camera", F_OK) == 0;
	if (torch >= 0) {
		flashlight_classes();
		say("annibale: %s: the kernel has a flashlight (/dev/annibale-torch)\n", name);
	}
	if (camera) {
		say("annibale: %s: the kernel has a camera (/dev/annibale-camera)\n", name);
		register_hevc_encoder();
	}
	/* On iOS 26, cameracaptured loads CMCapture on demand or via dyld shared cache; ensure CMCapture is loaded so hooks attach immediately */
	if (strcmp(name, "cameracaptured") == 0) {
		unlink("/private/var/mobile/Library/Preferences/com.apple.cameracapture.volatile.plist");
		unlink("/private/var/root/Library/Preferences/com.apple.cameracapture.volatile.plist");
		unlink("/private/var/preferences/com.apple.cameracapture.volatile.plist");
		CFPreferencesSetValue(CFSTR("CaptureSourceInfo"), NULL, CFSTR("com.apple.cameracapture.volatile"),
		    kCFPreferencesCurrentUser, kCFPreferencesCurrentHost);
		CFPreferencesSynchronize(CFSTR("com.apple.cameracapture.volatile"),
		    kCFPreferencesCurrentUser, kCFPreferencesCurrentHost);
		const char *fn = getenv("ANNIBALE_FIG_NOTES");
		bool want_notes = (fn != NULL && fn[0] != '\0' && strcmp(fn, "0") != 0) ||
		    access("/private/var/tmp/fig_notes", F_OK) == 0;
		CFPreferencesSetAppValue(CFSTR("fig_notes"), want_notes ? CFSTR("stderr") : NULL,
		    CFSTR("com.apple.coremedia"));
		CFPreferencesAppSynchronize(CFSTR("com.apple.coremedia"));
		(void)dlopen("/System/Library/PrivateFrameworks/CMCapture.framework/CMCapture", RTLD_LAZY | RTLD_GLOBAL);
		align_cmcapture_compression_caps();
		/* CMCapture/Viewfinder classes already in this image do not get another image_added() callback. */
		image_added(NULL, 0);
		{
			Class qn = objc_getClass("BWQuickTimeMovieFileSinkNode");
			if (qn != NULL) {
				unsigned mc = 0; Method *ml = class_copyMethodList(qn, &mc);
				say("annibale: MOVIESINK methods %u\n", mc);
				for (unsigned mi = 0; mi < mc; mi++) say("annibale: MOVIESINK %s\n", sel_getName(method_getName(ml[mi])));
				free(ml);
			} else say("annibale: MOVIESINK class missing\n");
		}
		{
			int ncls = objc_getClassList(NULL, 0);
			if (ncls > 0) {
				Class *cls = (Class *)malloc(sizeof(Class) * (size_t)ncls);
				int got = objc_getClassList(cls, ncls);
				for (int ci = 0; ci < got; ci++) {
					const char *cn = class_getName(cls[ci]);
					if (cn == NULL) continue;
					if (strstr(cn, "MovieFile") == NULL && strstr(cn, "SinkPipeline") == NULL && strstr(cn, "MovieSink") == NULL) continue;
					Class sup = class_getSuperclass(cls[ci]);
					unsigned mc = 0; Method *ml = class_copyMethodList(cls[ci], &mc);
					say("annibale: PIPEDUMP class %s super %s methods %u\n", cn, sup ? class_getName(sup) : "-", mc);
					for (unsigned mi = 0; mi < mc; mi++) say("annibale: PIPEDUMP %s %s\n", cn, sel_getName(method_getName(ml[mi])));
					free(ml);
				}
				free(cls);
			}
		}
		{
			int ncls2 = objc_getClassList(NULL, 0);
			if (ncls2 > 0) {
				Class *cls2 = (Class *)malloc(sizeof(Class) * (size_t)ncls2);
				int got2 = objc_getClassList(cls2, ncls2);
				SEL rsel = sel_registerName("renderSampleBuffer:forInput:");
				for (int ci = 0; ci < got2; ci++) {
					const char *cn = class_getName(cls2[ci]);
					if (cn == NULL || strstr(cn, "Compressor") == NULL) continue;
					{
						Method m = class_getInstanceMethod(cls2[ci], rsel);
						say("annibale: media: COMPCLASS %s method %s imp %p types %s\n", cn, m != NULL ? "yes" : "no", m != NULL ? (void *)method_getImplementation(m) : NULL, m != NULL ? method_getTypeEncoding(m) : "-");
						if (m != NULL && g_comp_orig == NULL) {
							g_comp_orig = method_getImplementation(m);
							method_setImplementation(m, (IMP)compressor_render_probe);
							say("annibale: media: COMPCLASS hooked %s\n", cn);
						}
					}
				}
				free(cls2);
			}
			{
				Class fan = objc_getClass("BWFanOutNode");
				if (fan != NULL) {
					Method fm = class_getInstanceMethod(fan, sel_registerName("renderSampleBuffer:forInput:"));
					say("annibale: media: FANOUT class %s render %s imp %p types %s\n", class_getName(fan), fm ? "yes" : "no", fm ? (void *)method_getImplementation(fm) : NULL, fm ? method_getTypeEncoding(fm) : "-");
					if (fm != NULL && g_fan_orig == NULL) { g_fan_orig = method_getImplementation(fm); method_setImplementation(fm, (IMP)fanout_render_probe); say("annibale: media: FANOUT hooked\n"); }
				} else say("annibale: media: FANOUT class missing\n");
			}
			{
				Class cc = objc_getClass("BWNodeConnection");
				if (cc != NULL) {
					Method cm = class_getInstanceMethod(cc, sel_registerName("consumeMessage:fromOutput:"));
					say("annibale: media: CONNHOOK BWNodeConnection consumeMessage:fromOutput: %s imp %p types %s\n", cm ? "yes" : "no", cm ? (void *)method_getImplementation(cm) : NULL, cm ? method_getTypeEncoding(cm) : "-");
					if (cm != NULL) {
						IMP cimp = method_getImplementation(cm);
						Dl_info ci;
						memset(&ci, 0, sizeof(ci));
						if (dladdr((const void *)cimp, &ci)) {
							size_t sl_len = 0;
							uintptr_t scbase = (uintptr_t)_dyld_get_shared_cache_range(&sl_len);
							say("annibale: media: CONNHOOK IMP %p dladdr base %p off %#lx fname %s cacheStart %p len %zu\n", (void *)cimp, ci.dli_fbase, (unsigned long)((uintptr_t)cimp - (uintptr_t)ci.dli_fbase), ci.dli_fname ? ci.dli_fname : "-", (void *)scbase, sl_len);
						} else say("annibale: media: CONNHOOK IMP %p dladdr failed\n", (void *)cimp);
					}
					if (cm != NULL && g_conn_orig == NULL) { g_conn_orig = method_getImplementation(cm); method_setImplementation(cm, (IMP)conn_consume_probe); }
				}
				{
					Method shm = class_getInstanceMethod(cc, sel_registerName("_messageShouldBeConsumed:"));
					say("annibale: media: SHOULDHOOK _messageShouldBeConsumed: %s imp %p types %s\n", shm ? "yes" : "no", shm ? (void *)method_getImplementation(shm) : NULL, shm ? method_getTypeEncoding(shm) : "-");
					if (shm != NULL && g_sh_orig == NULL) { g_sh_orig = method_getImplementation(shm); method_setImplementation(shm, (IMP)conn_should_consume_probe); }
				}
				{
					Class bp = objc_getClass("BWPipelineStage");
					if (bp != NULL) {
						Method bm = class_getInstanceMethod(bp, sel_registerName("sendMessage:toInput:"));
						if (bm != NULL) {
							IMP bimp = method_getImplementation(bm);
							Dl_info bi; memset(&bi, 0, sizeof(bi));
							if (dladdr((const void *)bimp, &bi))
								say("annibale: media: STAGEHOOK BWPipelineStage sendMessage:toInput: imp %p base %p off %#lx fname %s types %s\n", (void *)bimp, bi.dli_fbase, (unsigned long)((uintptr_t)bimp - (uintptr_t)bi.dli_fbase), bi.dli_fname ? bi.dli_fname : "-", method_getTypeEncoding(bm));
							else say("annibale: media: STAGEHOOK imp %p dladdr failed\n", (void *)bimp);
						} else say("annibale: media: STAGEHOOK method missing\n");
					} else say("annibale: media: STAGEHOOK BWPipelineStage class missing\n");
				}
				Class ic = objc_getClass("BWNodeInput");
				if (ic != NULL) {
					Method im = class_getInstanceMethod(ic, sel_registerName("handleMessage:"));
					say("annibale: media: CONNHOOK BWNodeInput handleMessage: %s imp %p types %s\n", im ? "yes" : "no", im ? (void *)method_getImplementation(im) : NULL, im ? method_getTypeEncoding(im) : "-");
					if (im != NULL && g_inp_orig == NULL) { g_inp_orig = method_getImplementation(im); method_setImplementation(im, (IMP)nodeinp_handle_probe); }
				}
			}
			{
				const char *cns[2] = { "BWNodeConnection", "BWNodeInput" };
				int qi;
				for (qi = 0; qi < 2; qi++) {
					Class dc = objc_getClass(cns[qi]);
					if (dc != NULL) {
						unsigned mc = 0; Method *ml = class_copyMethodList(dc, &mc); unsigned uj;
						say("annibale: media: CONNDUMP %s methods %u\n", cns[qi], mc);
						for (uj = 0; uj < mc; uj++) say("annibale: media: CONNDUMP %s %s %s\n", cns[qi], sel_getName(method_getName(ml[uj])), method_getTypeEncoding(ml[uj]));
						free(ml);
					} else say("annibale: media: CONNDUMP %s missing\n", cns[qi]);
				}
			}
		}
		{ pthread_t th; pthread_create(&th, NULL, annibale_movie_stats_thread, NULL); pthread_detach(th); }
	}
	front_cam_rotation_watch_start();
	{
		Dl_info info;
		char uuid_str[40] = "none", line[160];

		if (dladdr((const void *)&annibale_media_init, &info) && info.dli_fbase) {
			const struct mach_header_64 *mh = (const struct mach_header_64 *)info.dli_fbase;
			if (mh->magic == MH_MAGIC_64) {
				const struct load_command *lc = (const struct load_command *)(mh + 1);
				for (uint32_t i = 0; i < mh->ncmds; i++) {
					if (lc->cmd == LC_UUID && lc->cmdsize >= sizeof(struct uuid_command)) {
						const uint8_t *u = ((const struct uuid_command *)lc)->uuid;
						snprintf(uuid_str, sizeof(uuid_str),
						    "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
						    u[0], u[1], u[2], u[3], u[4], u[5], u[6], u[7],
						    u[8], u[9], u[10], u[11], u[12], u[13], u[14], u[15]);
						break;
					}
					lc = (const struct load_command *)((const char *)lc + lc->cmdsize);
				}
			}
		}
		snprintf(line, sizeof(line), "media: loaded in %s uuid=%s camera=%d torch=%d\n",
		    name, uuid_str, camera, torch >= 0);
		sysctlbyname("kern.annibale.say", NULL, NULL, line, strlen(line) + 1);
	}
	_dyld_register_func_for_add_image(image_added);         /* also called for every image already there */
}
