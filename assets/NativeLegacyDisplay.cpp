#include "NativeLegacyRequest.h"
// SPDX-License-Identifier: BSD-2-Clause-Patent
// Reuse the unchanged original generic framebuffer implementation. Unknown
// backend leaves stop; this class is not yet a published system display.
#include "OriginalLegacyFramebufferABI.h"
#include <IOKit/IOLib.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOTimerEventSource.h>
#include <kern/clock.h>
#include <kern/thread.h>
#include <IOKit/pwr_mgt/IOPM.h>
#include <IOKit/pwr_mgt/IOPMpowerState.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include <pexpert/pexpert.h>
extern "C" __attribute__((noreturn)) void native_legacy_backend_guard(unsigned,void *,void *);
extern "C" IOService *native_legacy_display_allocate(void);
extern "C" bool native_legacy_gop_mapping_observed(IOService *,IOMemoryMap *,uint32_t,uint32_t);
extern "C" void native_legacy_registration_observed(IOService *);
extern "C" void native_legacy_swap_stage(unsigned);
extern "C" void boot_progress_display_owned_now(void);
extern "C" void native_legacy_slot_hit(unsigned);
extern "C" void native_legacy_client_enter(task_t,uint32_t);
extern "C" void native_legacy_client_observed(IOReturn,IOUserClient *,uint32_t);
extern "C" void native_legacy_pm_observed(unsigned,IOReturn,unsigned long);
extern "C" IOMemoryDescriptor *native_legacy_surface_descriptor(OSObject *);
extern "C" uint64_t native_legacy_surface_width(OSObject *),native_legacy_surface_height(OSObject *);
extern "C" uint64_t native_legacy_surface_stride(OSObject *),native_legacy_surface_allocation(OSObject *);
extern "C" uint32_t native_legacy_surface_format(OSObject *),native_legacy_surface_planes(OSObject *);
extern "C" void native_legacy_frame_observed(unsigned kind,uint64_t count,uint64_t minx,uint64_t miny,uint64_t maxx,uint64_t maxy);
extern "C" void native_legacy_frame_colors_observed(const uint32_t *colors,const uint64_t *counts,uint64_t other);
extern "C" void native_legacy_swap_validation_observed(bool,unsigned,const void *,const void *);
// The surface of a rejected swap, as the validator read it: width, height, format, planes, stride, allocation, descriptor length.
extern "C" void native_legacy_surface_rejected(uint64_t,uint64_t,uint32_t,uint32_t,uint64_t,uint64_t,uint64_t);
extern "C" bool native_legacy_prepare_scanout(void);
extern "C" void native_legacy_transfer_observed(IOReturn,const void *,uint64_t);
extern "C" void native_legacy_copy_timing_observed(uint64_t ticks,uint64_t bytes);
extern "C" void native_legacy_retirement_observed(IOService *);
// GPU hand-off (boot-arg sheng-fb-gpu=1): the frame is offered to the privileged GPU client instead of being copied; the swap retires when the
// client reports the GPU copy done (native_legacy_gpu_complete). A refused offer or a failed copy uses the CPU copy below and is counted.
extern "C" bool native_legacy_gpu_offer(void *display,IOMemoryDescriptor *,uint64_t stride,uint32_t width,uint32_t height,uint32_t format,uint32_t dstOffset);
extern "C" void native_legacy_gpu_fallback_observed(int status);
/* A frame the GPU finished, so the display can stop holding the hand-off back. */
extern "C" void native_legacy_gpu_progress(void);
/* Published by the presenter as soon as the client reports a frame done, from the client's own thread - before the
 * work loop is asked to act on it. A submit running on that same loop can therefore wait for it without deadlocking,
 * which is what makes a frame retirable inside the submit that submitted it. */
extern volatile uint64_t native_gop_done_seq;
extern volatile int32_t native_gop_done_status;
extern volatile uint64_t native_gop_done_ns;
extern volatile uint64_t native_gop_offer_seq;
/* N287: the extent of the mapping the client reaches the scanout through (the presenter sets it at start). */
extern volatile uint64_t native_gop_scanout_bytes;
/* N289: which construction produced a mapping that covers both buffers (0 none needed, 4 none worked). */
extern volatile uint32_t native_gop_stretch_code;
/* N292: [0] scanout memory-type calls, [1] answered, [2] the answered descriptor's length in 64 KiB units. */
extern "C" volatile uint32_t native_gop_scanout_map_diag[3];
extern "C" volatile uint32_t native_gop_second_diag;   /* N301: did the client ask for 0x5344, and was it there */
/* N293: the client's open step (3 = the scanout would not map, 15 = serving) and its last frame's result. */
extern "C" volatile uint32_t native_gop_client_step, native_gop_client_result;
/* N297: tells the presenter where the flip's second buffer lives, so the client can map it as its own range. */
extern "C" void native_gop_set_second(uint64_t pa,uint64_t len);
// Must match the definition in Stage7Probe.cpp. The bound is checked because a mismatched size
// already cost one boot: a counter meant to explain a slow frame wrote past its array and took
// the kernel down with a data abort, which is a poor trade for a diagnostic.
// Read-back sink for the timed read-only sweep in nativeB3a8Copy: it keeps the loads alive.
static volatile uint64_t nativeB3a8SweepSink;
// Last frame's copy time, in nanoseconds. The frame rate is the question that matters here and
// nothing on this device can be logged, so the number is painted instead of printed.
static volatile uint64_t nativeB3a8CopyNs;
/* The gap between two frames the GPU client finished. On the hand-off path this is the frame period the panel is
 * really getting: the copy time below stops being written once the GPU serves the frames, so it would read as a
 * number from an earlier frame. */
static volatile uint64_t nativeB3a8GpuPeriodNs;
/* What the client costs for one frame: from the moment the offer was accepted to the moment it reported the
 * copy done. This is the number that decides whether the hand-off can hold a 60 Hz panel at all, and it is
 * the one reading this driver never had - every theory about a slow client has been a guess without it. */
static volatile uint64_t nativeB3a8GpuServiceNs;
/* Frames the compositor submits, and frames the CPU copy has to serve, folded into a one second window. The question
 * these answer is not how fast the hand-off is but how often anything is offered at all: if the compositor submits
 * fifteen frames a second, the GPU work is irrelevant to how the scrolling feels and the wall is somewhere else. */
static volatile uint32_t nativeRateOfferCount,nativeRateCpuCount,nativeRateOfferRate,nativeRateCpuRate;
static volatile uint32_t nativeRateSkipCount;
static volatile uint64_t nativeLastGpuDoneNs;
static uint64_t nativeRateWindow;
static void nativeRateTick(void) {
    const uint64_t now=mach_absolute_time();
    if(!nativeRateWindow){nativeRateWindow=now;return;}
    uint64_t ns=0;absolutetime_to_nanoseconds(now-nativeRateWindow,&ns);
    if(ns<1000000000ull)return;
    __atomic_store_n(&nativeRateOfferRate,__atomic_exchange_n(&nativeRateOfferCount,0,__ATOMIC_RELAXED),__ATOMIC_RELAXED);
    __atomic_store_n(&nativeRateCpuRate,__atomic_exchange_n(&nativeRateCpuCount,0,__ATOMIC_RELAXED),__ATOMIC_RELAXED);
    nativeRateWindow=now;
}
/* The last swap that produced nothing to offer: no b3a8 path (or no gpu-b3), or a BGRA surface that is not
 * the panel's size, which the client's 1:1 blit cannot take. Those frames are the CPU copy's business. */
static volatile uint64_t nativeNoOfferNs;
/* How many swaps since boot produced nothing for the GPU client. A long cyan bar on the panel is this
 * number: it is the part of the frame rate the hand-off cannot reach without a scale kernel for BGRA. */
static volatile uint64_t nativeNoOfferCount;
/* N243: what the frame that could not be offered actually was, so the reason is read off the frame rather than guessed. W and H
 * are the surface the compositor delivered; BPP10 is its bytes per row over its width, times ten - 40 for the four bytes a
 * pixel the hand-off needs, 80 for the eight-byte RGhA surface it cannot take. */
static volatile uint32_t nativeNoOfferW=0xffffffffu,nativeNoOfferH=0xffffffffu,nativeNoOfferBpp10;
/* N596: why a frame took the CPU copy. The board has been showing c= (frames the client could not serve) for days without
 * saying which gate stopped them, and the four gates are fixed by completely different things: nf the surface is a shape
 * the client was not offered (scaling or format), nc no client has ever mapped the scanout, nb the offer was refused
 * because the previous frame was still in the client's hands, ng the client was marked dead. */
volatile uint32_t nativeCpuNoFormat=0,nativeCpuNoClient=0,nativeCpuBusy=0,nativeCpuDead=0;
/* N600: what the frame the CPU path took actually was. Six readings of g=0 c=120 with every counter silent means the
 * description block above is never reached for these frames - so the numbers to look at are the shape itself: width,
 * height, whether the surface was the two-plane one, and which of the early returns the frame came through (tag 1 the
 * flip-active drop, 2 the real copy). */
volatile uint32_t nativeLastCpuW=0,nativeLastCpuH=0,nativeLastCpuB3=0,nativeLastCpuTag=0,nativeLastCpuStride=0;
/* N601: the tag said every counted frame came through the drop branch, and `c` counts both of them - a frame the CPU
 * copied and a frame the driver threw away. Those are opposite outcomes for the picture, so they get their own
 * counters: `nativeDropCount` is frames the panel never saw, `nativeCopyCount` is frames the CPU put on glass. */
volatile uint32_t nativeDropCount=0,nativeCopyCount=0;
/* N244: the size of the surface the compositor actually hands over, whatever shape it is in. N243 proved every frame takes the
 * two-plane path (the BGRA branch was never entered), so this is the number to compare against the panel. */
static volatile uint32_t nativeFrameW=0xffffffffu,nativeFrameH=0xffffffffu;
/* N246: what the compositor actually hands over, and how many frames no path accepts. The desktop and applications differ in
 * exactly this: a surface format this driver does not describe is not copied and not offered, the swap is retired as failed and
 * the panel keeps the previous frame, so a scroll alternates between a new position and a stale one. First and last byte of the
 * four-character code are enough to name it without spelling it out on a three-digit row. */
static volatile uint32_t nativeLastFmt,nativeLastPlanes,nativeFmtDrops;
/* A frame the hand-off refused because the previous one was still in the client's hands. The swap that was
 * refused then takes the CPU copy, and these two record when and how often that happened. */
static volatile uint64_t nativeRefuseNs;
static volatile uint64_t nativeRefuseCount;
// One number for the whole frame cannot say whether the surface read or the store to scanout owns the
// time, and they need opposite fixes. The row loop is timed in two halves: converting a surface row
// into cacheable memory (the bus work), and emitting panel rows from it (the arithmetic and the
// stores). Row 1 shows the first, row 6 the second.
static volatile uint64_t nativeB3a8ConvNs, nativeB3a8EmitNs;
// A read-only pass over the surface in the same shape as the real loop, run once every 64 frames.
// The frame total says nothing about which half owns the 68 ms; this pass is the read half on its
// own, so one photograph gives both numbers and the difference is the arithmetic plus the store.
// The scanout buffer is ordinary DRAM behind a device mapping, so every store to it is one ordered
// bus transaction: 18.4 MB a frame lands at roughly 300 MB/s, which is 60 ms. Mapping it cacheable
// turns the stores into ordinary cached writes, and one clean pass hands the frame to the panel.
static bool nativeDstCached=false;
// The read side of the conversion is latency, not bandwidth: every 16 bytes costs a bus round trip
// through a non-cacheable mapping. A cacheable mapping lets the core prefetch the 22 MB surface, but
// the compositor writes it through a mapping that bypasses this cache, so a cached line can be a
// frame old. Clean-and-invalidate by VA before the reads is the hand-off: it writes anything dirty
// back, drops the line, and the reads that follow come from memory exactly once.
static bool nativeSrcCached=false;
static void nativeSrcInvalidate(const void *base,uint64_t bytes) {
    uintptr_t p=reinterpret_cast<uintptr_t>(base)&~(uintptr_t)63u;
    const uintptr_t end=reinterpret_cast<uintptr_t>(base)+bytes;
    for(;p<end;p+=64)__asm__ volatile("dc civac, %0"::"r"(p):"memory");
    __asm__ volatile("dsb sy":::"memory");
}
static bool nativeDstCacheWanted(void) {
    static int want=-1;
    if(want<0) {unsigned v=0;want=(PE_parse_boot_argn("sheng-fbd",&v,sizeof v)&&v==1)?1:0;}
    return want==1;
}
static void nativeDstClean(volatile void *base,uint64_t bytes) {
    uintptr_t p=reinterpret_cast<uintptr_t>(base)&~(uintptr_t)63u;
    const uintptr_t end=reinterpret_cast<uintptr_t>(base)+bytes;
    for(;p<end;p+=64)__asm__ volatile("dc cvac, %0"::"r"(p):"memory");
    __asm__ volatile("dsb sy":::"memory");
}
extern "C" void native_gpu_debug_stats(uint64_t out[10]) __attribute__((weak));
/* Which panel rows already hold what the last blit wrote. The scanout memory keeps its contents
 * between frames, which is what lets an unchanged row cost nothing, so the record has to be dropped
 * whenever the memory no longer holds those rows: display stop/start, and the console drawing over
 * it before the system owns the panel. */
// One converted source row of a scale blit, reused by the panel rows that sample it.
#define NATIVE_B3A8_ROW_MAX 4096
// One assembled panel row, built in cached memory before it is stored to the scanout.
#define NATIVE_B3A8_LINE_MAX 4096
static bool nativeB3a8SigKnown __attribute__((unused))=false;

#define NATIVE_LEGACY_PHASE_SLOTS 8
extern "C" uint64_t native_legacy_phase[NATIVE_LEGACY_PHASE_SLOTS];
static inline uint64_t phaseMark(void) {return mach_absolute_time();}
static inline void phaseAdd(unsigned slot,uint64_t start) {
    if (slot < NATIVE_LEGACY_PHASE_SLOTS) native_legacy_phase[slot]+=mach_absolute_time()-start;
}
// Display refresh tick (boot-arg sheng-vsync=<Hz>, 0 or absent: off). The original family sends the compositor's vsync message (type 5)
// through native_legacy_vsync_notify, the unchanged original sender, but only a platform subclass calls it from the panel's vblank and
// that subclass is not part of this port: without it the render server never saw a vsync. The GOP scanout has no vblank interrupt, so a
// work-loop timer stands in for it while at least one client has vsync notifications enabled. Events: 0 armed, 1 sent, 2 idle (no client),
// 3 late (deadline passed, cadence restarted), 4 started, 5 refresh properties reported at that rate.
extern "C" void native_legacy_vsync_notify(void *display,uint64_t timestamp,uint64_t continuousTime,uint64_t interval);
// The unchanged original setDisplayRefreshProperties: publishes "IOMFBDisplayRefresh" from slot 301 (getRefreshAttributes below).
extern "C" bool native_legacy_set_refresh_properties(void *display);
extern "C" void pagani_panel_set_power(unsigned);
extern "C" void native_legacy_vsync_observed(unsigned event,unsigned hz);
extern "C" void native_legacy_hook_hit(const char *);
extern "C" void native_legacy_flag_state(void);
extern "C" void native_legacy_slot_args(const char *,uint32_t,uint32_t,uint32_t,uint32_t);
extern "C" void native_legacy_fb_thumb(const void *,uint64_t,uint32_t,uint32_t);
extern "C" uint64_t mach_continuous_time(void);
// 32-bit BGRA, plain ('BGRA') or in Apple's lossless-compressed spelling ('&BGA', one plane): the GPU that renders the surface here writes plain rows
// either way (no compression is implemented), so the bytes are the same.
static inline bool nativeBgra(uint32_t format,uint32_t planes) {
    return (format==0x42475241 && !planes) || (format==0x26424741 && planes<=1);
}
// 'b3a8' (RGB10A8_2P_XR10): two linear planes whose rows the surface does not report, rows aligned to 64 bytes,
// plane 0 = 10-bit RGB in 32-bit words, plane 1 = 8-bit alpha. The Metal bridge computes the same layout
// (b3a8Planes in drivers/AdrenoMetal) because the compositor picks this format once a Metal device exists.
static inline bool nativeB3a8(uint32_t format,uint32_t planes){return format==0x62336138u && planes==2;}
static bool nativeB3a8Layout(uint64_t w,uint64_t h,uint64_t allocation,uint64_t &row0,uint64_t &row1) {
    row0=(w*4u+63u)&~63ull;row1=(w+63u)&~63ull;
    return w&&h&&row0*h+row1*h<=allocation;
}
// sheng-fb-b3a8: 0 keeps the low 10-bit field in blue (B10G10R10A2), 1 swaps red and blue.
static unsigned nativeB3a8Order(void) {
    static int seen=-1;static unsigned order=0;
    if(seen<0) {unsigned v=0;seen=(PE_parse_boot_argn("sheng-fb-b3a8",&v,sizeof v)&&v)?1:0;order=seen?v:0;}
    return order;
}
/* 'b3a8' is RGB10A8_2P_XR10: the two planes carry the compositor's 8-bit sRGB codes in ten bits, which is
 * what the measured seam says - encoding them again lifted the picture instead of fixing it. What is left
 * is a panel that answers flat: the same content reads greyer on this display than on a reference one, so
 * the compensation has to darken the midtones, not lift them.
 *
 * sheng-fb-curves=1 splits the panel into eight vertical bands, band k converting through a gamma of
 * GAMMAS[k] (the first is the identity, so the untreated picture stays on screen as the reference). One
 * boot then shows every candidate at once, under one exposure, and the band that looks like a real screen
 * names the curve without a colorimeter. */
static const unsigned char nativeCurveTable[8][256]={
    /* 1.00 */ {           0,   1,   2,   3,   4,   5,   6,   7,   8,   9,  10,  11,  12,  13,  14,  15,
         16,  17,  18,  19,  20,  21,  22,  23,  24,  25,  26,  27,  28,  29,  30,  31,
         32,  33,  34,  35,  36,  37,  38,  39,  40,  41,  42,  43,  44,  45,  46,  47,
         48,  49,  50,  51,  52,  53,  54,  55,  56,  57,  58,  59,  60,  61,  62,  63,
         64,  65,  66,  67,  68,  69,  70,  71,  72,  73,  74,  75,  76,  77,  78,  79,
         80,  81,  82,  83,  84,  85,  86,  87,  88,  89,  90,  91,  92,  93,  94,  95,
         96,  97,  98,  99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111,
        112, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 127,
        128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143,
        144, 145, 146, 147, 148, 149, 150, 151, 152, 153, 154, 155, 156, 157, 158, 159,
        160, 161, 162, 163, 164, 165, 166, 167, 168, 169, 170, 171, 172, 173, 174, 175,
        176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187, 188, 189, 190, 191,
        192, 193, 194, 195, 196, 197, 198, 199, 200, 201, 202, 203, 204, 205, 206, 207,
        208, 209, 210, 211, 212, 213, 214, 215, 216, 217, 218, 219, 220, 221, 222, 223,
        224, 225, 226, 227, 228, 229, 230, 231, 232, 233, 234, 235, 236, 237, 238, 239,
        240, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255 },
    /* 1.15 */ {           0,   0,   1,   2,   2,   3,   3,   4,   5,   5,   6,   7,   8,   8,   9,  10,
         11,  11,  12,  13,  14,  14,  15,  16,  17,  18,  18,  19,  20,  21,  22,  23,
         23,  24,  25,  26,  27,  28,  29,  29,  30,  31,  32,  33,  34,  35,  36,  36,
         37,  38,  39,  40,  41,  42,  43,  44,  45,  46,  46,  47,  48,  49,  50,  51,
         52,  53,  54,  55,  56,  57,  58,  59,  60,  61,  61,  62,  63,  64,  65,  66,
         67,  68,  69,  70,  71,  72,  73,  74,  75,  76,  77,  78,  79,  80,  81,  82,
         83,  84,  85,  86,  87,  88,  89,  90,  91,  92,  93,  94,  95,  96,  97,  98,
         99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114,
        115, 116, 118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131,
        132, 133, 134, 135, 136, 137, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148,
        149, 150, 151, 152, 153, 155, 156, 157, 158, 159, 160, 161, 162, 163, 164, 165,
        166, 168, 169, 170, 171, 172, 173, 174, 175, 176, 177, 178, 180, 181, 182, 183,
        184, 185, 186, 187, 188, 190, 191, 192, 193, 194, 195, 196, 197, 198, 200, 201,
        202, 203, 204, 205, 206, 207, 208, 210, 211, 212, 213, 214, 215, 216, 217, 219,
        220, 221, 222, 223, 224, 225, 226, 228, 229, 230, 231, 232, 233, 234, 236, 237,
        238, 239, 240, 241, 242, 244, 245, 246, 247, 248, 249, 250, 252, 253, 254, 255 },
    /* 1.30 */ {           0,   0,   0,   1,   1,   2,   2,   2,   3,   3,   4,   4,   5,   5,   6,   6,
          7,   8,   8,   9,   9,  10,  11,  11,  12,  12,  13,  14,  14,  15,  16,  16,
         17,  18,  19,  19,  20,  21,  21,  22,  23,  24,  24,  25,  26,  27,  28,  28,
         29,  30,  31,  31,  32,  33,  34,  35,  36,  36,  37,  38,  39,  40,  41,  41,
         42,  43,  44,  45,  46,  47,  47,  48,  49,  50,  51,  52,  53,  54,  55,  56,
         57,  57,  58,  59,  60,  61,  62,  63,  64,  65,  66,  67,  68,  69,  70,  71,
         72,  73,  74,  75,  76,  76,  77,  78,  79,  80,  81,  82,  83,  84,  85,  86,
         88,  89,  90,  91,  92,  93,  94,  95,  96,  97,  98,  99, 100, 101, 102, 103,
        104, 105, 106, 107, 108, 109, 110, 112, 113, 114, 115, 116, 117, 118, 119, 120,
        121, 122, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 135, 136, 137, 138,
        139, 140, 141, 143, 144, 145, 146, 147, 148, 149, 151, 152, 153, 154, 155, 156,
        157, 159, 160, 161, 162, 163, 164, 166, 167, 168, 169, 170, 172, 173, 174, 175,
        176, 178, 179, 180, 181, 182, 184, 185, 186, 187, 188, 190, 191, 192, 193, 194,
        196, 197, 198, 199, 201, 202, 203, 204, 206, 207, 208, 209, 210, 212, 213, 214,
        215, 217, 218, 219, 220, 222, 223, 224, 226, 227, 228, 229, 231, 232, 233, 234,
        236, 237, 238, 240, 241, 242, 243, 245, 246, 247, 249, 250, 251, 252, 254, 255 },
    /* 1.45 */ {           0,   0,   0,   0,   1,   1,   1,   1,   2,   2,   2,   3,   3,   3,   4,   4,
          5,   5,   5,   6,   6,   7,   7,   8,   8,   9,   9,  10,  10,  11,  11,  12,
         13,  13,  14,  14,  15,  16,  16,  17,  17,  18,  19,  19,  20,  21,  21,  22,
         23,  23,  24,  25,  25,  26,  27,  28,  28,  29,  30,  31,  31,  32,  33,  34,
         34,  35,  36,  37,  38,  38,  39,  40,  41,  42,  42,  43,  44,  45,  46,  47,
         47,  48,  49,  50,  51,  52,  53,  54,  55,  55,  56,  57,  58,  59,  60,  61,
         62,  63,  64,  65,  66,  67,  68,  68,  69,  70,  71,  72,  73,  74,  75,  76,
         77,  78,  79,  80,  81,  82,  83,  84,  85,  87,  88,  89,  90,  91,  92,  93,
         94,  95,  96,  97,  98,  99, 100, 101, 102, 104, 105, 106, 107, 108, 109, 110,
        111, 112, 114, 115, 116, 117, 118, 119, 120, 122, 123, 124, 125, 126, 127, 129,
        130, 131, 132, 133, 134, 136, 137, 138, 139, 140, 142, 143, 144, 145, 147, 148,
        149, 150, 151, 153, 154, 155, 156, 158, 159, 160, 161, 163, 164, 165, 166, 168,
        169, 170, 172, 173, 174, 175, 177, 178, 179, 181, 182, 183, 185, 186, 187, 188,
        190, 191, 192, 194, 195, 196, 198, 199, 200, 202, 203, 205, 206, 207, 209, 210,
        211, 213, 214, 215, 217, 218, 220, 221, 222, 224, 225, 227, 228, 229, 231, 232,
        234, 235, 236, 238, 239, 241, 242, 243, 245, 246, 248, 249, 251, 252, 254, 255 },
    /* 1.60 */ {           0,   0,   0,   0,   0,   0,   1,   1,   1,   1,   1,   2,   2,   2,   2,   3,
          3,   3,   4,   4,   4,   5,   5,   5,   6,   6,   7,   7,   7,   8,   8,   9,
          9,  10,  10,  11,  11,  12,  12,  13,  13,  14,  14,  15,  15,  16,  16,  17,
         18,  18,  19,  19,  20,  21,  21,  22,  23,  23,  24,  25,  25,  26,  27,  27,
         28,  29,  29,  30,  31,  31,  32,  33,  34,  34,  35,  36,  37,  38,  38,  39,
         40,  41,  42,  42,  43,  44,  45,  46,  46,  47,  48,  49,  50,  51,  52,  53,
         53,  54,  55,  56,  57,  58,  59,  60,  61,  62,  63,  64,  64,  65,  66,  67,
         68,  69,  70,  71,  72,  73,  74,  75,  76,  77,  78,  79,  80,  81,  83,  84,
         85,  86,  87,  88,  89,  90,  91,  92,  93,  94,  95,  97,  98,  99, 100, 101,
        102, 103, 104, 106, 107, 108, 109, 110, 111, 113, 114, 115, 116, 117, 119, 120,
        121, 122, 123, 125, 126, 127, 128, 130, 131, 132, 133, 135, 136, 137, 138, 140,
        141, 142, 143, 145, 146, 147, 149, 150, 151, 153, 154, 155, 157, 158, 159, 161,
        162, 163, 165, 166, 167, 169, 170, 171, 173, 174, 176, 177, 178, 180, 181, 183,
        184, 185, 187, 188, 190, 191, 193, 194, 196, 197, 198, 200, 201, 203, 204, 206,
        207, 209, 210, 212, 213, 215, 216, 218, 219, 221, 222, 224, 225, 227, 228, 230,
        231, 233, 235, 236, 238, 239, 241, 242, 244, 245, 247, 249, 250, 252, 253, 255 },
    /* 1.80 */ {           0,   0,   0,   0,   0,   0,   0,   0,   1,   1,   1,   1,   1,   1,   1,   2,
          2,   2,   2,   2,   3,   3,   3,   3,   4,   4,   4,   4,   5,   5,   5,   6,
          6,   6,   7,   7,   8,   8,   8,   9,   9,  10,  10,  10,  11,  11,  12,  12,
         13,  13,  14,  14,  15,  15,  16,  16,  17,  17,  18,  18,  19,  19,  20,  21,
         21,  22,  22,  23,  24,  24,  25,  26,  26,  27,  28,  28,  29,  30,  30,  31,
         32,  32,  33,  34,  35,  35,  36,  37,  38,  38,  39,  40,  41,  41,  42,  43,
         44,  45,  46,  46,  47,  48,  49,  50,  51,  52,  53,  53,  54,  55,  56,  57,
         58,  59,  60,  61,  62,  63,  64,  65,  66,  67,  68,  69,  70,  71,  72,  73,
         74,  75,  76,  77,  78,  79,  80,  81,  82,  83,  84,  86,  87,  88,  89,  90,
         91,  92,  93,  95,  96,  97,  98,  99, 100, 102, 103, 104, 105, 107, 108, 109,
        110, 111, 113, 114, 115, 116, 118, 119, 120, 122, 123, 124, 126, 127, 128, 129,
        131, 132, 134, 135, 136, 138, 139, 140, 142, 143, 145, 146, 147, 149, 150, 152,
        153, 154, 156, 157, 159, 160, 162, 163, 165, 166, 168, 169, 171, 172, 174, 175,
        177, 178, 180, 181, 183, 184, 186, 188, 189, 191, 192, 194, 195, 197, 199, 200,
        202, 204, 205, 207, 208, 210, 212, 213, 215, 217, 218, 220, 222, 224, 225, 227,
        229, 230, 232, 234, 236, 237, 239, 241, 243, 244, 246, 248, 250, 251, 253, 255 },
    /* 2.00 */ {           0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   1,   1,   1,   1,
          1,   1,   1,   1,   2,   2,   2,   2,   2,   2,   3,   3,   3,   3,   4,   4,
          4,   4,   5,   5,   5,   5,   6,   6,   6,   7,   7,   7,   8,   8,   8,   9,
          9,   9,  10,  10,  11,  11,  11,  12,  12,  13,  13,  14,  14,  15,  15,  16,
         16,  17,  17,  18,  18,  19,  19,  20,  20,  21,  21,  22,  23,  23,  24,  24,
         25,  26,  26,  27,  28,  28,  29,  30,  30,  31,  32,  32,  33,  34,  35,  35,
         36,  37,  38,  38,  39,  40,  41,  42,  42,  43,  44,  45,  46,  47,  47,  48,
         49,  50,  51,  52,  53,  54,  55,  56,  56,  57,  58,  59,  60,  61,  62,  63,
         64,  65,  66,  67,  68,  69,  70,  71,  73,  74,  75,  76,  77,  78,  79,  80,
         81,  82,  84,  85,  86,  87,  88,  89,  91,  92,  93,  94,  95,  97,  98,  99,
        100, 102, 103, 104, 105, 107, 108, 109, 111, 112, 113, 115, 116, 117, 119, 120,
        121, 123, 124, 126, 127, 128, 130, 131, 133, 134, 136, 137, 139, 140, 142, 143,
        145, 146, 148, 149, 151, 152, 154, 155, 157, 158, 160, 162, 163, 165, 166, 168,
        170, 171, 173, 175, 176, 178, 180, 181, 183, 185, 186, 188, 190, 192, 193, 195,
        197, 199, 200, 202, 204, 206, 207, 209, 211, 213, 215, 217, 218, 220, 222, 224,
        226, 228, 230, 232, 233, 235, 237, 239, 241, 243, 245, 247, 249, 251, 253, 255 },
    /* 2.20 */ {           0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   1,
          1,   1,   1,   1,   1,   1,   1,   1,   1,   2,   2,   2,   2,   2,   2,   2,
          3,   3,   3,   3,   3,   4,   4,   4,   4,   5,   5,   5,   5,   6,   6,   6,
          6,   7,   7,   7,   8,   8,   8,   9,   9,   9,  10,  10,  11,  11,  11,  12,
         12,  13,  13,  13,  14,  14,  15,  15,  16,  16,  17,  17,  18,  18,  19,  19,
         20,  20,  21,  22,  22,  23,  23,  24,  25,  25,  26,  26,  27,  28,  28,  29,
         30,  30,  31,  32,  33,  33,  34,  35,  35,  36,  37,  38,  39,  39,  40,  41,
         42,  43,  43,  44,  45,  46,  47,  48,  49,  49,  50,  51,  52,  53,  54,  55,
         56,  57,  58,  59,  60,  61,  62,  63,  64,  65,  66,  67,  68,  69,  70,  71,
         73,  74,  75,  76,  77,  78,  79,  81,  82,  83,  84,  85,  87,  88,  89,  90,
         91,  93,  94,  95,  97,  98,  99, 100, 102, 103, 105, 106, 107, 109, 110, 111,
        113, 114, 116, 117, 119, 120, 121, 123, 124, 126, 127, 129, 130, 132, 133, 135,
        137, 138, 140, 141, 143, 145, 146, 148, 149, 151, 153, 154, 156, 158, 159, 161,
        163, 165, 166, 168, 170, 172, 173, 175, 177, 179, 181, 182, 184, 186, 188, 190,
        192, 194, 196, 197, 199, 201, 203, 205, 207, 209, 211, 213, 215, 217, 219, 221,
        223, 225, 227, 229, 231, 234, 236, 238, 240, 242, 244, 246, 248, 251, 253, 255 }
};

/* Index into nativeCurveTable: 2 is gamma 1.30, chosen by eye against a reference iPhone. */
static const unsigned NATIVE_CURVE_DEFAULT=2u;
static const unsigned char *nativeCurveActive=nullptr;   /* NULL: write the codes as they arrive */
/* Which conversion a frame took: 1 the 1:1 copy, 2 the strided copy, 3 the scale-to-fit blit, 4 the
 * BGRA path that only validates (the client has already blitted straight into the scanout). The
 * software backlight only exists inside 1..3, so a frame that alternates between 3 and 4 alternates
 * between dimmed and undimmed - the flicker this was added to confirm. */
static volatile int nativePathCode=0;
/* Published by the button driver for the diagnostic overlay. */
extern "C" volatile unsigned pagani_btn_pon;
extern "C" volatile unsigned pagani_btn_gpio;
extern "C" volatile unsigned pagani_btn_scan;
static int nativeB3a8CurveMode=-1;
/* sheng-fb-curves=1 applies one curve to the whole frame; =2 keeps the eight-band sweep that was
 * used to pick it. 0 or absent leaves the codes untouched. */
static inline int nativeB3a8Curves(void) {
    if(nativeB3a8CurveMode<0) {unsigned v=0;nativeB3a8CurveMode=PE_parse_boot_argn("sheng-fb-curves",&v,sizeof v)?(int)v:0;}
    return nativeB3a8CurveMode;
}
static inline uint32_t nativeB3a8Code(unsigned v) {
    return nativeCurveActive?nativeCurveActive[v&255u]:(v&255u);
}
static inline uint32_t nativeB3a8Pixel(uint32_t w) {
    return nativeB3a8Code(w)|(nativeB3a8Code(w>>8)<<8)|(nativeB3a8Code(w>>16)<<16)|0xff000000u;
}
// Two B10G10R10A2 pixels to two BGRA pixels in one register. "low" is bits 2..9 of each pixel, "mid"
// 12..19, "high" 22..29; each is shifted onto its byte and masked there, so nothing bleeds sideways.
static inline uint64_t nativeB3a8Pair(uint64_t v,unsigned order) {
    uint64_t o;
    if(order)
        o=((v>>22)&0x000000ff000000ffull)|((v>>4)&0x0000ff000000ff00ull)|
          ((v<<14)&0x00ff000000ff0000ull)|0xff000000ff000000ull;
    else
        o=((v>>2)&0x000000ff000000ffull)|((v>>4)&0x0000ff000000ff00ull)|
          ((v>>6)&0x00ff000000ff0000ull)|0xff000000ff000000ull;
    if(!nativeCurveActive)return o;
    return ((uint64_t)nativeB3a8Pixel((uint32_t)(o>>32))<<32)|nativeB3a8Pixel((uint32_t)o);
}
static inline void nativeB3a8LoadPair(const uint32_t *p,uint64_t &a,uint64_t &b) {
    __asm__ volatile("ldp %0,%1,[%2]":"=r"(a),"=r"(b):"r"(p));
}
static inline void nativeB3a8StorePair(uint32_t *p,uint64_t a,uint64_t b) {
    __asm__ volatile("stp %0,%1,[%2]"::"r"(a),"r"(b),"r"(p):"memory");
}
/* Known colours at known places, painted straight into the scanout after the frame. Whether the panel
 * shows these as written is the one test that separates "we wrote the wrong pixels" from "the display
 * lifts the black level": a black band that comes out grey is not our conversion. The ladder sits at
 * the top of the panel, where the bottom rows of a camera shot are the hardest to read, and it starts
 * with two blacks in a row - opaque black and colourless black - so a lifted black can be told apart
 * from a write whose alpha the panel is still honouring. It is written after the colour conversion, so
 * it also shows what the panel does with codes it is handed directly, which is the reference the
 * converted picture is judged against. */
static void nativeB3a8Ruler(volatile void *dst,uint32_t dstPitch,uint32_t dstW,uint32_t dstH) {
    static int ruler=-1;
    if(ruler<0) {unsigned v=0;ruler=(PE_parse_boot_argn("sheng-fb-ruler",&v,sizeof v)&&v==1)?1:0;}
    if(!ruler)return;
    static const uint32_t bars[8]={0xff000000u,0x00000000u,0xff303030u,0xff606060u,
                                   0xff909090u,0xffc0c0c0u,0xffffffffu,0xffff0000u};
    const uint32_t rowsEach=100;
    for(uint32_t band=0;band<8;band++) {
        for(uint32_t yy=0;yy<rowsEach;yy++) {
            const uint32_t y=band*rowsEach+yy;
            if(y>=dstH)break;
            volatile uint32_t *row=(volatile uint32_t *)((unsigned char *)dst+(uint64_t)y*dstPitch);
            for(uint32_t x=0;x<dstW;x++)row[x]=bars[band];
        }
    }
}
// The tight-stride conversion in the order the memory system prefers: eight 16-byte loads are
// issued before the first store, so a store never waits on a load. Ranged over [from,to) so one
// frame can be halved without duplicating the loop.
static void nativeB3a8FlatRun(uint32_t *flat,const uint32_t *s,uint64_t from,uint64_t to,unsigned order,uint32_t width) {
    uint64_t i=from;
    // 32 pixels per pass: eight 16-byte loads are issued before the first store, so the memory
    // system sees eight requests in flight instead of one, and a store never waits on a load.
    for(;i+32<=to;i+=32) {
    if(width)nativeCurveActive=nativeCurveTable[(((uint32_t)(i%width))*8u)/width];
        const uint32_t *sp=s+i;
        uint32_t *dp=flat+i;
        uint64_t a0,a1,b0,b1,c0,c1,d0,d1,e0,e1,f0,f1,g0,g1,h0,h1;
        nativeB3a8LoadPair(sp+0 ,a0,a1);
        nativeB3a8LoadPair(sp+4 ,b0,b1);
        nativeB3a8LoadPair(sp+8 ,c0,c1);
        nativeB3a8LoadPair(sp+12,d0,d1);
        nativeB3a8LoadPair(sp+16,e0,e1);
        nativeB3a8LoadPair(sp+20,f0,f1);
        nativeB3a8LoadPair(sp+24,g0,g1);
        nativeB3a8LoadPair(sp+28,h0,h1);
        nativeB3a8StorePair(dp+0 ,nativeB3a8Pair(a0,order),nativeB3a8Pair(a1,order));
        nativeB3a8StorePair(dp+4 ,nativeB3a8Pair(b0,order),nativeB3a8Pair(b1,order));
        nativeB3a8StorePair(dp+8 ,nativeB3a8Pair(c0,order),nativeB3a8Pair(c1,order));
        nativeB3a8StorePair(dp+12,nativeB3a8Pair(d0,order),nativeB3a8Pair(d1,order));
        nativeB3a8StorePair(dp+16,nativeB3a8Pair(e0,order),nativeB3a8Pair(e1,order));
        nativeB3a8StorePair(dp+20,nativeB3a8Pair(f0,order),nativeB3a8Pair(f1,order));
        nativeB3a8StorePair(dp+24,nativeB3a8Pair(g0,order),nativeB3a8Pair(g1,order));
        nativeB3a8StorePair(dp+28,nativeB3a8Pair(h0,order),nativeB3a8Pair(h1,order));
    }
    for(;i+16<=to;i+=16) {
    if(width)nativeCurveActive=nativeCurveTable[(((uint32_t)(i%width))*8u)/width];
        const uint32_t *sp=s+i;
        uint32_t *dp=flat+i;
        uint64_t a0,a1,a2,a3,a4,a5,a6,a7;
        nativeB3a8LoadPair(sp+0,a0,a1);
        nativeB3a8LoadPair(sp+4,a2,a3);
        nativeB3a8LoadPair(sp+8,a4,a5);
        nativeB3a8LoadPair(sp+12,a6,a7);
        nativeB3a8StorePair(dp+0,nativeB3a8Pair(a0,order),nativeB3a8Pair(a1,order));
        nativeB3a8StorePair(dp+4,nativeB3a8Pair(a2,order),nativeB3a8Pair(a3,order));
        nativeB3a8StorePair(dp+8,nativeB3a8Pair(a4,order),nativeB3a8Pair(a5,order));
        nativeB3a8StorePair(dp+12,nativeB3a8Pair(a6,order),nativeB3a8Pair(a7,order));
    }
    for(;i+4<=to;i+=4) {
    if(width)nativeCurveActive=nativeCurveTable[(((uint32_t)(i%width))*8u)/width];
        uint64_t a0,a1;
        nativeB3a8LoadPair(s+i,a0,a1);
        nativeB3a8StorePair(flat+i,nativeB3a8Pair(a0,order),nativeB3a8Pair(a1,order));
    }
    for(;i<to;i++) {
    if(width)nativeCurveActive=nativeCurveTable[(((uint32_t)(i%width))*8u)/width];
        const uint32_t v=s[i];
        const uint32_t low=(v>>2)&0xffu,mid=(v>>12)&0xffu,high=(v>>22)&0xffu;
        const uint32_t b=order?high:low,r=order?low:high;
        uint32_t out=b|(mid<<8)|(r<<16)|0xff000000u;
        if(nativeCurveActive)out=nativeB3a8Pixel(out);
        flat[i]=out;
    }
}
// Strided copy: the surface's row pitch and the panel's differ, so each row is converted on its own.
static void nativeB3a8Rows(volatile uint32_t *d,const uint32_t *s,uint32_t dstPitch,uint64_t row0,
                           uint32_t width,uint32_t height,unsigned order) {
    for(uint32_t y=0;y<height;y++) {
        uint32_t *dp=(uint32_t *)((unsigned char *)d+(uint64_t)y*dstPitch);
        const uint32_t *sp=(const uint32_t *)((const unsigned char *)s+(uint64_t)y*row0);
        for(uint32_t x=0;x<width;x++) {
            /* One curve for the whole frame: the eight-band sweep this used to index was an
             * experiment to choose the curve, and leaving it here painted eight vertical strips of
             * different gamma whenever a frame took this path. The caller sets the curve. */
            const uint32_t v=sp[x];
            const uint32_t low=(v>>2)&0xffu,mid=(v>>12)&0xffu,high=(v>>22)&0xffu;
            const uint32_t b=order?high:low,r=order?low:high;
            uint32_t out=b|(mid<<8)|(r<<16)|0xff000000u;
            if(nativeCurveActive)out=nativeB3a8Pixel(out);
            dp[x]=out;
        }
    }
}
/* Software backlight. The panel service publishes the level the system asked for, and this converter
 * folds it into the same table that carries the gamma correction: the DSI brightness command never
 * moved this panel, so the slider used to do nothing at all. Only dimming is offered - the default
 * level maps to 1.0, so a fresh boot looks exactly as it did, and moving the slider down dims it.
 * Multiplying in the encoded domain is not photometrically exact, but it is monotonic and free; a
 * powf per pixel is not something this loop can afford. */
extern "C" volatile unsigned pagani_panel_brightness_level;
extern "C" volatile unsigned pagani_panel_allocs;
extern "C" volatile unsigned pagani_panel_probe_code;
static unsigned char nativeCurveFinal[2][256];
static volatile int nativeCurveFinalWhich=0;
static unsigned nativeCurveFinalLevel=0;
static inline int nativeB3a8SoftBacklight(void) {
    static int seen=-1;
    if(seen<0) {unsigned v=0;seen=(PE_parse_boot_argn("sheng-fb-softbl",&v,sizeof v)&&v==1)?1:0;}
    return seen;
}
/* Slider position to panel drive, in percent. The eye is close to logarithmic, so a linear
 * percentage made the bottom of the slider fall away while its middle barely moved; these are
 * (0.03 + 0.97 p) ^ (1/2.2) at 1/32 steps, i.e. the slider drives perceived luminance and every
 * step feels about as large as the last. Interpolated, so the fades stay smooth. */
static const unsigned char nativeGainTable[33]={20,28,34,38,42,46,49,52,55,58,61,63,65,68,70,72,74,76,78,80,81,83,85,87,88,90,91,93,94,96,97,99,100};
static const unsigned char *nativeB3a8FinalCurve(void) {
    if(!nativeB3a8SoftBacklight())return nativeCurveTable[NATIVE_CURVE_DEFAULT];
    unsigned level=__atomic_load_n(&pagani_panel_brightness_level,__ATOMIC_RELAXED);
    const unsigned full=0xdbbu;   /* the range the panel service publishes as max */
    if(level>full)level=full;
    if(nativeCurveFinalLevel!=level) {
        /* Build into the other buffer and publish it with one store. The table used to be rewritten in
         * place; a second transfer starting while a frame was half copied therefore changed the curve
         * under it, and the frame came out with the top half at the old luminance and the bottom at the
         * new one - a hard horizontal edge and, over a scroll, the picture pulsing between two levels.
         * Frames now keep whatever buffer they started with, and a buffer is never written while in use. */
        /* The whole slider has to move the picture. The first cut only dimmed below the level the
         * panel boots at, so the upper half of the slider did nothing at all; now the range maps to
         * 12..100 percent, and the floor keeps the bottom readable instead of going black - a black
         * frame on a panel with no hardware backlight looks exactly like a dead machine. The floor
         * sits at 20 percent: 12 was still too dark to read the screen outdoors. */
        const unsigned step=full/32u;
        unsigned idx=level/step;if(idx>31u)idx=31u;
        const unsigned rem=level-idx*step;
        const unsigned gain=nativeGainTable[idx]+
            ((unsigned)(nativeGainTable[idx+1]-nativeGainTable[idx])*rem+step/2u)/step;
        const unsigned char *base=nativeCurveTable[NATIVE_CURVE_DEFAULT];
        unsigned char *dest=nativeCurveFinal[1-nativeCurveFinalWhich];
        for(unsigned i=0;i<256;i++) {
            unsigned v=(base[i]*gain+50u)/100u;
            dest[i]=(unsigned char)(v>255u?255u:v);
        }
        nativeCurveFinalLevel=level;
        __atomic_store_n(&nativeCurveFinalWhich,1-nativeCurveFinalWhich,__ATOMIC_RELEASE);
    }
    return nativeCurveFinal[nativeCurveFinalWhich];
}
/* Debug marks for the backlight service, which cannot report anything by itself: row one is the
 * service's start stage (green squares, red if negative), row two the number of brightness requests
 * that arrived, row three the level they asked for, as a bar across the panel. One photograph then
 * says whether the system talks to this service at all and how far it got. */
extern "C" volatile int pagani_panel_stage;
extern "C" volatile unsigned pagani_panel_brightness_requests;
extern "C" volatile unsigned pagani_panel_brightness_level;
extern "C" volatile unsigned pagani_panel_setprops_calls;
extern "C" volatile unsigned pagani_panel_control;
static inline int nativeB3a8BrtDbg(void) {
    static int seen=-1;
    if(seen<0) {unsigned v=0;seen=(PE_parse_boot_argn("sheng-fb-brtdbg",&v,sizeof v)&&v)?1:0;}
    return seen;
}
static void nativeB3a8Block(volatile void *dst,uint32_t dstPitch,uint32_t x,uint32_t y,uint32_t w,uint32_t h,uint32_t colour) {
    for(uint32_t r=0;r<h;r++) {
        volatile uint32_t *row=(volatile uint32_t *)((unsigned char *)dst+(uint64_t)(y+r)*dstPitch);
        for(uint32_t c=0;c<w;c++)row[x+c]=colour;
    }
}
static int nativeB3a8BrtMode(void) {
    static int mode=-1;
    if(mode<0) {unsigned v=0;mode=(PE_parse_boot_argn("sheng-fb-brtdbg",&v,sizeof v)&&v)?(int)v:0;}
    return mode;
}
/* The frame-rate view. Two questions, four rows, coarse units on purpose: a photograph of this band
 * is the only readout this device has, and the twelve-row ladder needs a tripod to read.
 *   row 1  the last CPU frame's copy time, one block per 2 ms (50 blocks = 100 ms)
 *   row 2  frames offered to the GPU client, one block per 64
 *   row 3  frames the client completed, one block per 64, blue
 *   row 4  frames refused by the client, one block per 64, red
 *   row 5  fallbacks (accepted then failed or timed out), one block each, magenta */
/* A five by seven digit, drawn at any scale. The readings on this panel kept being misread: colours wash out under a
 * coloured lamp, and a bar length needs an assumption about where the screen ends. Three digits cannot be misread. */
static void nativeB3a8Digit(volatile void *dst,uint32_t dstPitch,uint32_t x,uint32_t y,uint32_t sc,unsigned d) {
    static const uint8_t glyph[10][7]={
        {0x1F,0x11,0x11,0x11,0x11,0x11,0x1F},{0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},
        {0x1F,0x01,0x01,0x1F,0x10,0x10,0x1F},{0x1F,0x01,0x01,0x0F,0x01,0x01,0x1F},
        {0x11,0x11,0x11,0x1F,0x01,0x01,0x01},{0x1F,0x10,0x10,0x1F,0x01,0x01,0x1F},
        {0x1F,0x10,0x10,0x1F,0x11,0x11,0x1F},{0x1F,0x01,0x01,0x02,0x04,0x04,0x04},
        {0x1F,0x11,0x11,0x1F,0x11,0x11,0x1F},{0x1F,0x11,0x11,0x1F,0x01,0x01,0x1F}};
    if(d>9u)d=9u;
    for(unsigned r=0;r<7u;r++) {
        const uint8_t bits=glyph[d][r];
        for(unsigned c=0;c<5u;c++)
            if((bits>>(4u-c))&1u) nativeB3a8Block(dst,dstPitch,x+c*sc,y+r*sc,sc,sc,0xffffffffu);
    }
}
/* value in the low three digits, right aligned, with a dark plate behind it so the page cannot be mistaken for it. */
static void nativeB3a8Number(volatile void *dst,uint32_t dstPitch,uint32_t y,uint32_t sc,uint32_t value) {
    const uint32_t w=5u*sc+4u*sc,u=6u*sc;
    nativeB3a8Block(dst,dstPitch,0,y,3u*u,7u*sc+4u*sc,0xff000000u);
    if(value>999u)value=999u;
    uint32_t v=value;
    for(unsigned k=0;k<3u;k++) {
        const uint32_t d=v%10u;v/=10u;
        nativeB3a8Digit(dst,dstPitch,(2u-k)*u+sc,y+sc,sc,d);
    }
    (void)w;
}
/* TEMPORARY diagnostic, gated by pagani-panel-dbg=1. Four three-digit numbers on a black plate:
 *   1  the path this frame took (see nativePathCode)
 *   2  DSI HW_VERSION >> 24   - 0 means the register window is not backed by the DSI block at all
 *   3  DSI_CTRL bits 7:0      - bit 0 is the enable the panel service treats as fatal-if-zero
 *   4  DSI_CTRL bits 15:8
 * It settles two questions no log can answer on this board: whether the hardware backlight is
 * reachable at all, and whether the flicker is the frame path alternating. */
static inline int nativeB3a8PanelDbg(void) {
    static int seen=-1;
    /* N248: the value selects the page, not just whether one is drawn. 1 = the GPU six (N246), 2 = the Wi-Fi six
     * (the Cesta sequencer's debug window). Both were needed at once and the command line has no room for another
     * argument at 998 of 1000 bytes, so the page number rides on the argument that was already there. */
    /* N299: 7 and 8 are the read-only DPU probe (7 INTF1, 8 power domains alone). */
    if(seen<0) {unsigned v=0;seen=(PE_parse_boot_argn("pagani-panel-dbg",&v,sizeof v)&&v)?(v>=9?9:(v>=8?8:(v>=7?7:(v>=6?6:(v>=5?5:(v>=4?4:(v>=3?3:(v==2?2:1)))))))):0;}
    return seen;
}
extern "C" uintptr_t ml_io_map(uintptr_t phys,uint64_t size);
/* Published by the button driver: PM8550 gpio6 status candidates for volume-up. File scope, because
 * a linkage specification cannot appear inside a function body. */
extern "C" volatile unsigned pagani_btn_mask;
/* PaganiWifi's status words (PaganiWifi.h): [0] last step, [1] the error of that step, [2] the stage
 * asked for. Painted so a photograph replaces a log we cannot read: a stage that fails says where. */
extern "C" volatile int32_t pagani_wifi_status[32];
/* N248: the Cesta sequencer's debug window, sampled by PaganiWifi's heartbeat (see PaganiWifi.h). */
extern "C" volatile int32_t pagani_wifi_smdbg[32];
/* N249: the last 64 hand-offs, period and service time, and the numbers that describe their spread.
 * Every measurement on this path so far has been a running total (offers, completions, refusals), which
 * says how much work there was but never whether it arrived on time. A desktop that flickers while it
 * scrolls is one of exactly three shapes: the compositor is submitting at a cadence the panel does not
 * scan (period mean far from 8.3/16.6 ms, or a mean that sits between them), the client is late on
 * every frame (service close to or above the period), or a few frames take far too long (max period a
 * multiple of the mean while the mean is right). Those three read off one photograph of six numbers,
 * and they call for completely different fixes, so measuring them comes before touching the path. */
static uint32_t gFramePeriodUs[64], gFrameServiceUs[64];
static uint32_t gFramePos, gFrameSamples;
/* N253: a period longer than this is the compositor having nothing to draw, not a late frame. */
static constexpr uint32_t kFrameIdleUs = 50000;
static uint32_t gFrameIdle;
/* N256: the CPU share on the page was cumulative since boot, and the boot itself is minutes of CPU copies
 * before the Metal client exists, so it read half no matter what the pipeline was doing now. This ring holds
 * one bit per retired frame, in order, and the page divides over the window instead. */
/* N268: one byte per retired frame, holding the reason rather than a yes/no. "half the frames are copied" has two
 * completely different causes - an offer the client refused because it still held the previous frame, or the bypass left
 * behind by a frame the client lost - and only the split says which one to work on. */
enum : uint8_t { kRetireGpu = 1, kRetireRefused = 2, kRetireOther = 3 };
static uint8_t gRetireKind[64];
static uint32_t gRetirePos;
static void nativeRetireSample(uint32_t kind) { gRetireKind[gRetirePos & 63u] = (uint8_t)kind; gRetirePos++; }
static __attribute__((unused)) uint32_t nativeWindowShare(uint32_t kind) {
    const uint32_t n = gRetirePos < 64u ? gRetirePos : 64u;
    if (!n) return 0;
    uint32_t hit = 0;
    for (uint32_t i = 0; i < n; ++i) if (gRetireKind[i] == kind) hit++;
    return (hit * 100u + n / 2u) / n;
}
static __attribute__((unused)) uint32_t nativeCpuShareWindow(void) {
    const uint32_t n = gRetirePos < 64u ? gRetirePos : 64u;
    if (!n) return 0;
    uint32_t gpu = 0;
    for (uint32_t i = 0; i < n; ++i) gpu += (gRetireKind[i] == kRetireGpu);
    return ((n - gpu) * 100u + n / 2u) / n;
}
/* N251: why the first attempt read all zero. finishGpuSwap is the only place a sample is taken, and it takes one
 * only when the frame retired with status 0 and a previous frame exists; if the retire keeps timing out the ring
 * stays empty while the display still works - on the CPU copy path, which is exactly what tears. These four
 * counters say which of those it is, in the order the path passes them. */
static uint32_t gSwapCalls, gSwapOk, gSwapPeriod, gCpuFrames, gSwapFail;
/* N553: the frame cadence, on the panel instead of in the UFS log. Everything needed to tell "the compositor is only asking
 * for 60" from "it asks for 120 and this driver loses every other frame" already exists in the counters below, but it has only
 * ever been written to the log or drawn on the probe plate, so it could not be read on a working desktop. Eight words, filled
 * once every 120 finished frames: fps, microseconds per frame, how many of those frames the GPU served, how many fell back to
 * the CPU, the retire ok/fail pair, and the totals. */
extern "C" { volatile uint32_t native_display_stats[12]; }
extern "C" unsigned native_display_stat(unsigned i) { return i < 12u ? native_display_stats[i] : 0u; }
static void nativeFrameSample(uint64_t periodNs, uint64_t serviceNs) {
    const uint32_t periodUs = (uint32_t)(periodNs / 1000ull);
    /* N253: the desktop submits only when it has something to draw, so a pause at the lock screen or on a
     * still page arrives as one huge period. Counting those would describe how idle the phone was, not how
     * the panel is being fed - they are counted apart and left out of the ring. */
    if (periodUs > kFrameIdleUs) { gFrameIdle++; return; }
    const uint32_t slot = gFramePos & 63u;
    gFramePeriodUs[slot] = periodUs;
    gFrameServiceUs[slot] = (uint32_t)(serviceNs / 1000ull);
    gFramePos++;
    if (gFrameSamples < 64u) gFrameSamples++;
}
/* [0] samples [1] mean period us [2] max period us [3] mean service us [4] max service us
 * [5] frames whose service exceeded their period [6] slots in use [7] reserved */
extern "C" void native_frame_stats(uint32_t out[8]) {
    for (unsigned i = 0; i < 8u; ++i) out[i] = 0;
    const uint32_t n = gFrameSamples;
    if (!n) return;
    uint64_t sumP = 0, sumS = 0;
    uint32_t maxP = 0, maxS = 0, late = 0;
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t p = gFramePeriodUs[i], s = gFrameServiceUs[i];
        sumP += p; sumS += s;
        if (p > maxP) maxP = p;
        if (s > maxS) maxS = s;
        if (p && s > p) ++late;
    }
    out[0] = n;
    out[1] = (uint32_t)(sumP / n);
    out[2] = maxP;
    out[3] = (uint32_t)(sumS / n);
    out[4] = maxS;
    out[5] = late;
    out[6] = n;
}
// N228: the GPU's own counter, exported by Adreno830/A830Dcvs.cpp. It is the number of GPU submissions the driver has
// accepted since boot, so it answers "is the GPU actually taking work" without needing the overlay rows (which are
// currently not reaching the panel at all). Declared here rather than by including Adreno830's headers: the paint path
// must stay independent of that driver's build.
extern "C" uint32_t adreno830_cpu_hint(void);
extern "C" uint32_t adreno830_stage_now(void);
extern "C" uint32_t native_gpu_presenter_state(void);
extern "C" uint32_t native_adreno_last_mark(void);
extern "C" uint32_t native_adreno_fb_mark(void);
extern "C" uint32_t native_adreno_open_count(void);
extern "C" volatile int native_gpu_addon_files;
extern "C" volatile int native_gpu_addon_written;
extern "C" volatile int native_gpu_addon_same;
extern "C" volatile int native_gpu_addon_failed;
extern "C" volatile int native_gpu_addon_error;
extern "C" uint32_t native_adreno_mark_count(void);
extern "C" uint32_t native_adreno_foreign_opens(void);
extern "C" uint32_t native_adreno_name_reads(void);
extern "C" volatile int native_gpu_addon_stage;
extern "C" volatile int native_gpu_addon_status;
extern "C" volatile int native_gpu_addon2_stage;
extern "C" volatile int native_gpu_addon2_status;
extern "C" volatile uint32_t native_adreno_ngp_stats[5];
extern "C" uint32_t native_adreno_marks_high(void);
extern "C" uint32_t native_adreno_scanout_count(void);
extern "C" uint32_t native_adreno_named_opens(const char *name);
extern "C" uint32_t native_adreno_scanout_step(unsigned which);
extern "C" void native_gpu_debug_stats(uint64_t out[10]);
/* N220 started the six numbers 120 px in from the left edge; N221 centres them instead.
 * The plate a number paints is 3*6*12 = 216 px wide, so the left edge is (width-216)/2.
 * 120 stays as the fallback for the case where the frame width is not what we expect. */
static constexpr uint32_t kProbeDxFallback=120;
static constexpr uint32_t kProbePlateW=3u*6u*12u;
/* N235: a mount result as one three-digit number: stage (hundreds) and the error it stopped on (units and tens).
 * 500 = the union is up and shows both the sealed entry and the owner's own file; 1xx = the source directory was not
 * there; 2xx = the bindfs mount was refused; 3xx/4xx = the union came up but a lookup through it failed. */
static __attribute__((unused)) uint32_t nativeB3a8Packed(int stage, int status) {
    if (stage < 0) stage = 0;
    if (stage > 9) stage = 9;
    if (status < 0) status = 0;
    if (status > 99) status = 99;
    return uint32_t(stage * 100 + status);
}
/* N248: the Wi-Fi page, pagani-panel-dbg=2. Six numbers, same strip and pitch as the GPU page, so one photograph of
 * the panel answers whether the Cesta sequencer ever executed:
 *   1  how many of its fourteen debug words (qcom,pcie-sm-debug) have been non-zero at least once: 0 = the window
 *      stays empty, i.e. the sequencer has not written anything since boot; 1..14 = it has, and the row says how much
 *   2  how many of the fourteen have changed value between two samples: 0 with a live row 1 = it wrote once and
 *      stopped, anything higher = it is still moving (retrying, or running through its sequence)
 *   3  the OR of 0x1040, low nine bits     4  the OR of 0x1048, low nine bits
 *   5  0x1090 as it reads now, low eleven bits: bit 0 is the start bit this driver raises, so an even value here
 *      under a live row 1 means the sequencer took the bit and cleared it
 *   6  PARF_LTSSM 0x1b0, state field: 11 = Detect.Active, 17 = L0
 * Rows 1 and 2 at zero while the link sits at 11 is the answer that closes the Cesta line: the block is clocked and
 * writable (its start bit sticks) but its sequencer has never executed a single step. */
static void nativeB3a8WifiPaint(void *dst,uint32_t dstPitch,uint32_t width) {
    const uint32_t dx=(width>kProbePlateW)?((width-kProbePlateW)/2u):kProbeDxFallback;
    uint8_t *rows=static_cast<uint8_t *>(dst)+dx*4u;
    nativeB3a8Number(rows,dstPitch,2630,12,(uint32_t)__atomic_load_n(&pagani_wifi_smdbg[0],__ATOMIC_RELAXED));
    nativeB3a8Number(rows,dstPitch,2724,12,(uint32_t)__atomic_load_n(&pagani_wifi_smdbg[1],__ATOMIC_RELAXED));
    nativeB3a8Number(rows,dstPitch,2818,12,((uint32_t)__atomic_load_n(&pagani_wifi_smdbg[2],__ATOMIC_RELAXED))&0x1ffu);
    nativeB3a8Number(rows,dstPitch,2912,12,((uint32_t)__atomic_load_n(&pagani_wifi_smdbg[3],__ATOMIC_RELAXED))&0x1ffu);
    nativeB3a8Number(rows,dstPitch,3006,12,((uint32_t)__atomic_load_n(&pagani_wifi_smdbg[26],__ATOMIC_RELAXED))&0x7ffu);
    nativeB3a8Number(rows,dstPitch,3100,12,((uint32_t)__atomic_load_n(&pagani_wifi_smdbg[30],__ATOMIC_RELAXED))&0x3fu);
}
/* N253: the pacing page, pagani-panel-dbg=3, in the shape the measurement finally settled into:
 *   1  hand-off periods in the ring (64 = full)     2  mean period / 100 us     3  worst period / 100 us
 *   4  mean service / 100 us (offer -> completion)  5  share of painted frames that went to the CPU copy
 *      path, in per cent  6  frames whose shape no offer described (nativeNoOfferCount)
 * Idle pauses (period > 50 ms) are counted apart and left out: the desktop only submits when it has something
 * to draw, and a still page would otherwise describe how idle the phone was. Row 6 is the one that decides the
 * next move - a high number means the picture on the panel is mostly a full-screen CPU copy, and the tearing is
 * that copy writing rows the panel is already scanning, not a mistimed hand-off.
 * N251: the pacing page, pagani-panel-dbg=3, now also the trace of its own sampling:
 *   1  swaps finishGpuSwap retired       2  of those, status 0 (a frame the client really finished)
 *   3  of those, a period was available   4  samples in the ring (= 3 minus the first)
 *   5  mean period / 100                  6  mean service / 100
 * If 1 climbs while 2 stays at 0 the hand-off is timing out on every retire and the picture on the panel is
 * coming from the CPU copy path, not the GPU - a different fault from a mistimed one, and the tearing would be
 * the copy's. If 2 climbs and 3 stays at 0 the sampling condition is what is wrong, not the display.
 * N249: the pacing page, pagani-panel-dbg=3. Divided by 100 so three digits hold a millisecond value:
 *   1  frames sampled (64 = the ring is full)       2  mean period   3  worst period
 *   4  mean service  5  worst service               6  frames whose service overran their period
 * Read it while the desktop is being scrolled:
 *   2 = 166 -> the compositor is submitting at 60 Hz; 083 -> 120 Hz; anything near 125 means a cadence
 *   halfway between the two and a seam every few frames whatever the copy does.
 *   3 several times 2 with 2 correct -> individual frames are being dropped, not mistimed.
 *   4 close to 2 -> the client finishes the frame just as the next one arrives, so every frame is one
 *   scan late and the seam moves; 4 well under 2 with 5 high is the same fault, only intermittent.
 *   6 counts the frames where the hand-off could not have made the deadline at all. */
static void nativeB3a8FramePaint(void *dstv,uint32_t dstPitch,uint32_t width) {
    /* N250: centred like the other pages. nativeB3a8Number draws its plate from x=0, so the rows have to be
     * offset here; painted at the frame's own origin the six numbers sat against the curved left edge. */
    const uint32_t dx=(width>kProbePlateW)?((width-kProbePlateW)/2u):kProbeDxFallback;
    volatile void *dst=(volatile uint8_t *)dstv+(uint64_t)dx*4u;
    uint32_t s[8]={};
    native_frame_stats(s);
    /* N268: why the CPU is painting at all. The readings that made this page show noOffer=000 say every frame is described
     * correctly to the client, so the copies come from the two paths that were never counted; the split says which:
     *   1 sample count (64 once the ring is full)
     *   2 mean frame period / 100 us - 166 is 60 Hz, 083 is 120 Hz
     *   3 share of the last 64 retired frames that were copied on the CPU, in per cent
     *   4 of those, the share within the same window whose offer the client refused ("the previous frame is still in my
     *     hands") - if this is close to row 3 the hand-off is being declined, not missed
     *   5 mean service / 100 us (offer -> completion), which must stay under the period
     *   6 retirement failures - a client that returned nothing, or a refusal, for the frame it was handed */
    nativeB3a8Number(dst,dstPitch,2630,12,s[0]%1000u);
    nativeB3a8Number(dst,dstPitch,2724,12,(s[1]/100u)%1000u);
    /* N269: the frame rate is 17.9 ms against a 16.7 ms panel, and that 4 Hz beat is what moves the tear line, so the next
     * question is where the extra time goes. 3 and 6 are the two ends of the distribution (a mean of 17.9 with a max of 33
     * means ticks are being dropped, not that every frame is slow); 4 and 5 are the surface the client is actually scaling -
     * if it is not the panel's size the 11 ms includes an upscale, and if it is, the cost is the conversion alone. */
    nativeB3a8Number(dst,dstPitch,2818,12,(s[2]/100u)%1000u);
    nativeB3a8Number(dst,dstPitch,2912,12,(__atomic_load_n(&nativeFrameW,__ATOMIC_RELAXED)/10u)%1000u);
    nativeB3a8Number(dst,dstPitch,3006,12,(__atomic_load_n(&nativeFrameH,__ATOMIC_RELAXED)/10u)%1000u);
    nativeB3a8Number(dst,dstPitch,3100,12,(s[4]/100u)%1000u);
}

/*
 * N271: the display controller the firmware left running, read only.
 *
 * The K90 port shows that on SM8750 the panel is fed by MDSS (0x0ae00000) with a DPU 12.0, and that its source pipes can be
 * pointed at a second buffer at the start of a refresh - that is their tearing fix. The one thing that has to happen first is
 * the register clocks: with disp_cc's branches off, a read of the display controller never completes and the board resets
 * (which is exactly what happened when this driver read 0x0ae00000 earlier). So this page turns those branches on, reads what
 * the loader left running, and writes nothing else.
 *
 *   1 clock stage: 7 means the controller was readable; 1..6 say where it stopped
 *                   1 gcc_disp_ahb_clk  2 dispcc unmapped  3 mdss_gdsc off
 *                   4 mdss_ahb_clk      5 mdss_mdp_clk     6 mdss unmapped
 *   2 MDSS_HW_VERSION, low 8 bits
 *   3 MDP_HW_VERSION, low 8 bits (12 for a DPU 12.0)
 *   4 the CTL that drives a DSI interface, 9 when none does
 *   5 how many source pipes read the boot framebuffer
 *   6 the boot framebuffer's address >> 24 (0xfc means the splash region)
 */
/* ml_io_map() is already declared by the kernel headers this file includes; declaring it again conflicts. */
extern volatile uint64_t native_gop_physical;
extern "C" boolean_t pmap_valid_address(uint64_t pa);
/* The write-combining window for the second buffer (machine_routines.h has it, this file does not include that far): same
 * linkage as the kernel's own declaration, so no extern "C" here. */
extern "C" vm_offset_t ml_io_map_wcomb(vm_offset_t phys_addr, vm_size_t size);

enum : uint32_t { kMdssPhys = 0x0ae00000u, kMdssBytes = 0x94000u, kMdssMdp = 0x1000u };

static inline uint32_t mdssRead(vm_offset_t base, uint32_t off) {
    return *(volatile uint32_t *)(base + off);
}

/* A branch is enabled through bit 0 and reads "on" at bit 31; bit 1 means hardware control, which has it on whenever
 * something asks for it. Same sequence as the K90 port's flip_branch_on(). */
static bool mdssBranchOn(vm_offset_t cbcr) {
    const uint32_t was = *(volatile uint32_t *)cbcr;
    if (!(was & 1u)) {
        *(volatile uint32_t *)cbcr = was | 1u;
        __builtin_arm_dsb(0xf);
    }
    for (int i = 0; i < 200 && (*(volatile uint32_t *)cbcr >> 31); ++i) IODelay(5);
    const uint32_t now = *(volatile uint32_t *)cbcr;
    return !(now >> 31) || (now & 2u);
}

struct MdssProbe { uint32_t stage, mdssVer, dpuVer, ctl, pipes, fbHigh; };
static MdssProbe gMdss = { 0, 0, 0, 9, 0, 0 };
static vm_offset_t gMdssBase = 0;
static bool gMdssDone = false;

static void mdssProbe(void) {
    if (gMdssDone) return;
    gMdssDone = true;
    const uint64_t fb = native_gop_physical;
    gMdss.fbHigh = (uint32_t)((fb >> 24) & 0xffu);
    const vm_offset_t gcc = ml_io_map(0x127000u, 0x1000u);
    if (!gcc || !mdssBranchOn(gcc + 0x004u)) { gMdss.stage = 1; return; }
    const vm_offset_t dispcc = ml_io_map(0x0af00000u, 0x10000u);
    if (!dispcc) { gMdss.stage = 2; return; }
    if (!(mdssRead(dispcc, 0x9000u) >> 31)) { gMdss.stage = 3; return; }
    if (!mdssBranchOn(dispcc + 0x80b0u)) { gMdss.stage = 4; return; }
    if (!mdssBranchOn(dispcc + 0x8010u)) { gMdss.stage = 5; return; }
    const vm_offset_t mdss = ml_io_map(kMdssPhys, kMdssBytes);
    if (!mdss) { gMdss.stage = 6; return; }
    gMdssBase = mdss;
    gMdss.mdssVer = mdssRead(mdss, 0) & 0xffu;
    gMdss.dpuVer = mdssRead(mdss, kMdssMdp) & 0xffu;
    for (uint32_t n = 0; n < 6; ++n) {
        const uint32_t ctl = kMdssMdp + 0x15000u + 0x1000u * n;
        if (mdssRead(mdss, ctl + 0x0f4u) & 0x6u) { gMdss.ctl = n; break; }
    }
    static const uint32_t pipeBase[10] = { 0x4000u, 0x6000u, 0x8000u, 0xa000u, 0x24000u,
                                           0x26000u, 0x28000u, 0x2a000u, 0x2c000u, 0x2e000u };
    for (unsigned p = 0; p < 10; ++p) {
        const uint32_t pipe = kMdssMdp + pipeBase[p];
        const uint32_t at = mdssRead(mdss, pipe + 0x14u);
        if (mdssRead(mdss, pipe) != 0 && at != 0 && at >= fb && at < fb + 0x4000000ull) gMdss.pipes++;
    }
    gMdss.stage = 7;
}

static void nativeMdssPaint(void *dstv, uint32_t dstPitch, uint32_t width) {
    mdssProbe();
    const uint32_t dx = (width > kProbePlateW) ? ((width - kProbePlateW) / 2u) : kProbeDxFallback;
    volatile void *dst = (volatile uint8_t *)dstv + (uint64_t)dx * 4u;
    nativeB3a8Number(dst, dstPitch, 2630, 12, gMdss.stage % 1000u);
    nativeB3a8Number(dst, dstPitch, 2724, 12, gMdss.mdssVer % 1000u);
    nativeB3a8Number(dst, dstPitch, 2818, 12, gMdss.dpuVer % 1000u);
    nativeB3a8Number(dst, dstPitch, 2912, 12, gMdss.ctl % 1000u);
    nativeB3a8Number(dst, dstPitch, 3006, 12, gMdss.pipes % 1000u);
    nativeB3a8Number(dst, dstPitch, 3100, 12, gMdss.fbHigh % 1000u);
}


/*
 * N273: the flip, tried without changing what is on the panel.
 *
 * Every source pipe that reads the boot framebuffer is handed back the address it already holds, and then the controller
 * is asked to take it (CTL_FLUSH). That register clears itself at the refresh which latches the change, so a value that
 * goes clear proves the next frame can be flipped by writing one address and one flush - which is the whole of K90's
 * fb_flip. A value that only clears after CTL_START means each refresh needs a start as well; one that never clears
 * means this path is not the one driving the panel.
 *
 *   1 stage: 1..6 the clock chain stopped there (see mdssProbe)
 *            7 no pipe reads the boot framebuffer   8 a pipe reads it but no CTL drives a DSI
 *            9 the flush never cleared              10 the flush was taken
 *   2 how many source pipes read the boot framebuffer
 *   3 the CTL that drives a DSI interface, 9 when none does
 *   4 the flush: 1 taken as it was, 2 taken with a start each time, 0 never
 *   5 the DSI interface's frames over 200 ms (the refresh rate; 0 when it counts none in this mode)
 *   6 the boot framebuffer's address >> 24
 */
struct MdssFlip { uint32_t stage, pipes, ctl, latch, frames; };
static MdssFlip gFlip = { 0, 0, 9, 0, 0 };
static bool gFlipDone = false;

static void mdssFlipProbe(void) {
    if (gFlipDone) return;
    gFlipDone = true;
    mdssProbe();
    if (gMdss.stage != 7 || !gMdssBase) { gFlip.stage = gMdss.stage ? gMdss.stage : 1; return; }
    const uint64_t fb = native_gop_physical;
    static const uint32_t pipeBase[10] = { 0x4000u, 0x6000u, 0x8000u, 0xa000u, 0x24000u,
                                           0x26000u, 0x28000u, 0x2a000u, 0x2c000u, 0x2e000u };
    /* each pipe's bit in CTL_FLUSH, from mainline's dpu_hw_ctl.c */
    static const uint32_t pipeFlush[10] = { 1u << 0, 1u << 1, 1u << 2, 1u << 18, 1u << 11,
                                            1u << 12, 1u << 24, 1u << 25, 1u << 13, 1u << 14 };
    uint32_t mask = 0, flush = 0;
    for (unsigned p = 0; p < 10; ++p) {
        const uint32_t pipe = kMdssMdp + pipeBase[p];
        const uint32_t at = mdssRead(gMdssBase, pipe + 0x14u);
        if (mdssRead(gMdssBase, pipe) != 0 && at != 0 && at >= fb && at < fb + 0x4000000ull) {
            mask |= 1u << p;
            flush |= pipeFlush[p];
            ++gFlip.pipes;
        }
    }
    if (!mask) { gFlip.stage = 7; return; }
    uint32_t ctl = 9;
    for (uint32_t n = 0; n < 6; ++n) {
        if (mdssRead(gMdssBase, kMdssMdp + 0x15000u + 0x1000u * n + 0x0f4u) & 0x6u) { ctl = n; break; }
    }
    gFlip.ctl = ctl;
    if (ctl == 9) { gFlip.stage = 8; return; }
    const uint32_t CTL = kMdssMdp + 0x15000u + 0x1000u * ctl;
    /* The interface this CTL drives counts its frames; 200 ms of them is the panel's rate. */
    const uint32_t intf = (mdssRead(gMdssBase, CTL + 0x0f4u) & (1u << 2)) ? 2u : 1u;
    const uint32_t INTF = kMdssMdp + 0x34000u + 0x1000u * intf;
    const uint32_t before = mdssRead(gMdssBase, INTF + 0xacu);
    for (int i = 0; i < 200; ++i) IODelay(1000);
    gFlip.frames = (mdssRead(gMdssBase, INTF + 0xacu) - before) & 0xffffu;
    /* The same address back, through the same path a real flip would take. */
    for (unsigned p = 0; p < 10; ++p) {
        if (!(mask & (1u << p))) continue;
        const uint32_t pipe = kMdssMdp + pipeBase[p];
        *(volatile uint32_t *)(gMdssBase + pipe + 0x14u) = mdssRead(gMdssBase, pipe + 0x14u);
    }
    __builtin_arm_dsb(0xf);
    *(volatile uint32_t *)(gMdssBase + CTL + 0x018u) = flush | (1u << 17);
    __builtin_arm_dsb(0xf);
    bool taken = false;
    for (int i = 0; i < 500 && !taken; ++i) {
        if (!(mdssRead(gMdssBase, CTL + 0x018u) & flush)) { taken = true; gFlip.latch = 1; }
        else IODelay(100);
    }
    if (!taken) {
        *(volatile uint32_t *)(gMdssBase + CTL + 0x01cu) = 1u;
        __builtin_arm_dsb(0xf);
        for (int i = 0; i < 500 && !taken; ++i) {
            if (!(mdssRead(gMdssBase, CTL + 0x018u) & flush)) { taken = true; gFlip.latch = 2; }
            else IODelay(100);
        }
    }
    gFlip.stage = taken ? 10u : 9u;
}

static void nativeMdssFlipPaint(void *dstv, uint32_t dstPitch, uint32_t width) {
    mdssFlipProbe();
    const uint32_t dx = (width > kProbePlateW) ? ((width - kProbePlateW) / 2u) : kProbeDxFallback;
    volatile void *dst = (volatile uint8_t *)dstv + (uint64_t)dx * 4u;
    nativeB3a8Number(dst, dstPitch, 2630, 12, gFlip.stage % 1000u);
    nativeB3a8Number(dst, dstPitch, 2724, 12, gFlip.pipes % 1000u);
    nativeB3a8Number(dst, dstPitch, 2818, 12, gFlip.ctl % 1000u);
    nativeB3a8Number(dst, dstPitch, 2912, 12, gFlip.latch % 1000u);
    nativeB3a8Number(dst, dstPitch, 3006, 12, gFlip.frames % 1000u);
    nativeB3a8Number(dst, dstPitch, 3100, 12, gMdss.fbHigh % 1000u);
}


/*
 * N280: the frame shown after this one - boot-arg sheng-fb-gpu=2 (the same argument, a value the hand-off does not use,
 * because the command line sits at 997 of its 1000 bytes).
 *
 * The panel is refreshed faster than a frame takes to draw (121 Hz measured, 11.1 ms to put a frame on it), so with one
 * buffer the scan always catches the write and the picture tears. Two buffers fix it the way every display controller
 * does: draw into the one that is not being scanned, then point the source pipes at it at the start of a refresh. N273
 * proved the controller takes a flush without a start; N279 proved it keeps scanning when the pipes are on a second
 * buffer placed after the framebuffer in the splash region. This is that, every frame.
 *
 *   A is the boot framebuffer (what the loader and this driver already use);
 *   B is the same layout on a MiB boundary after it, mapped write-combining through an IOMemoryDescriptor - ml_io_map*
 *   is for device memory only and panics if handed DRAM (N274/N276: io_map -> kmem_alloc_guard_internal).
 *
 * Nothing here is on unless the boot argument asks for it, and if any step fails the driver keeps its single-buffer path.
 */
struct NativeFlip {
    bool ready, begun, placed, onScreen;
    vm_offset_t mdss;
    uint32_t mask, flush, ctl, offset[10];
    uint64_t pa[2];
    uint8_t *vaB;
    uint32_t pitch, rows;
    uint32_t presents, failures;
};
static NativeFlip gFl = { false, false, false, false, 0, 0, 0, 9, { 0 }, { 0, 0 }, 0, 0, 0, 0, 0 };
/* N338: how the finished frame reaches the panel.
 *   0  the pipes move onto the other buffer (everything before this patch)
 *   1  the bytes are copied into the buffer the panel is already scanning
 *   2  the client is handed offset 0 and draws straight into that buffer; nothing has to move at all
 * The gate in front of the pipes needed servedLast, ready, the presenter and a matching target at the same instant;
 * any one of them false froze the panel without a word. A copy needs none of them. */
static int gFlMode = 1;   /* N338: the command line is at its 1000-byte limit, so the copy is the default */
static uint8_t *gFlVaA = nullptr;
static uint64_t gFlBootBytes = 0;
static volatile uint32_t gFlCopyOK = 0, gFlCopyUs = 0;
/* N341: the display link, counted where it is raised. sent = vblanks handed to the render server, idle = a tick
 * that found no client wanting one, late = a deadline missed by more than one interval, arm = how often the tick
 * was re-armed. on/armed are the two conditions the tick itself returns early on. */
static volatile uint32_t gVsyncSent = 0, gVsyncArm = 0, gVsyncIdle = 0, gVsyncLate = 0;
static volatile uint32_t gVsyncOn = 0, gVsyncArmedNow = 0, gVsyncHzNow = 0;
/* N344: with sheng-vsync-force=1 the tick runs whether or not a render server ever registered, so a sent
 * count says nothing about delivery. This is the one number that does: is anything in the notification queue. */
static volatile uint32_t gVsyncHasClient = 0;
/* N345: the gap between two ticks, in milliseconds. 16 is 60 Hz; anything larger is the work loop starving
 * the timer, which a client registering for vsync would feel as a dead display link. */
static volatile uint32_t gVsyncPeriodMs = 0;
static uint64_t gVsyncPrev = 0;
/* N346: CoreAnimation clocks the window server by "IOMFBDisplayRefresh". Without that property it takes the
 * panel for a fixed 60 Hz one and never asks for frames at the rate this one runs at - which is what a render
 * server that draws five frames and then goes quiet looks like from the inside. QuartzCore reads four keys:
 * three intervals in 2^-32 s and, only for displayRefreshStepMachTime, mach ticks. Feeding ticks to the
 * intervals made a 120 Hz panel look like 26844 Hz on 16.5, so the units are not interchangeable. */
static volatile uint32_t gRefreshProp = 0;
static void publishRefresh(IOService *fb, uint32_t hz) {
    if (!fb || hz < 24 || hz > 480) return;
    OSDictionary *d = OSDictionary::withCapacity(4);
    if (!d) return;
    const uint64_t interval = (1ULL << 32) / hz;
    uint64_t ticks = 0;
    nanoseconds_to_absolutetime(1000000000ull / hz, &ticks);
    struct { const char *k; uint64_t v; } keys[4] = {
        { "displayMinRefreshInterval", interval },
        { "displayMaxRefreshInterval", interval },
        { "displayRefreshStep", interval },
        { "displayRefreshStepMachTime", ticks },
    };
    for (unsigned i = 0; i < 4; i++) {
        OSNumber *n = OSNumber::withNumber(keys[i].v, 64);
        if (n) { d->setObject(keys[i].k, n); n->release(); }
    }
    fb->setProperty("IOMFBDisplayRefresh", d);
    d->release();
    gRefreshProp = fb->getProperty("IOMFBDisplayRefresh") ? 1u : 0u;
}
/* N341: how the CPU copy ended, and the format the surface arrived in: 138 is b3a8 (0x62336138), 241 is BGRA. */
static volatile uint32_t gXferOk = 0, gXferBad = 0, gXferFmt = 0;
/* N342: the last process the kernel took down by a signal, and how many have gone that way. Called from
 * exit_with_reason() in kern_exit.c for anything with WIFSIGNALED(rv), not just the critical daemons - with
 * panic_on_crash_disabled=1 a compositor that crashed leaves no other trace at all. */
static volatile uint32_t gFrameInfoCalls = 0;
static volatile uint32_t gExitPid = 0, gExitSig = 0, gExitCount = 0;
static volatile uint32_t gExitC0 = 0, gExitC1 = 0, gExitC2 = 0;
extern "C" void miro_exit_record(unsigned int pid, int rv, unsigned int c0, unsigned int c1, unsigned int c2) {
    if (!(rv & 0x7f)) return;                      /* a plain exit, not a death */
    gExitPid = pid % 1000u;
    gExitSig = (unsigned int)(rv & 0x7f);
    gExitC0 = c0; gExitC1 = c1; gExitC2 = c2;
    gExitCount = gExitCount + 1u;
}
/* What the last copy did: rows written, which layout, and how many of 32 sampled pixels did not arrive (N285). */
static uint32_t gCopyMismatch = 0, gCopySrcZero = 0, gCopyRows = 0, gCopyB3a8 = 0;
/* N311: retirements skipped because the request was not the queue head; the page says so with bit 32. */
static volatile uint32_t gRetireSkipped = 0;
extern "C" volatile uint32_t native_gop_complete_rejects;
/* N313: counters the live plate reads. kicks counts every kickSwapQueue entry, presentCalls every attempt to move the
 * pipes, flipTries every frame-boundary wait, and kickGate the bit set of gates that refused the last kick (32 = there
 * was a swap waiting behind it). */
static volatile uint32_t gKicks = 0, gPresentCalls = 0, gFlipTries = 0, gKickGate = 0;
/* N363: the frame last handed to the client, kept so the vsync tick can hand it over again when the swap loop
 * goes quiet. Without this the driver only ever offers from inside the client's own swap, so one refused swap
 * leaves both sides waiting - 612 asks answered 0 times in the last boot. */
static IOMemoryDescriptor *gKeepMem = nullptr;
static uint64_t gKeepStride = 0;
static uint32_t gKeepW = 0, gKeepH = 0, gKeepFmt = 0, gKeepOff = 0;
static volatile uint32_t gReoffers = 0;
/* N314: how many offers in a row went by without the client completing one, and whether the client has been written off.
 * The break-even is six: one late completion costs a frame, six in a row means the client is not coming back and every
 * further offer only costs the compositor another 4.8 ms wait. */
static volatile uint32_t gGpuRunTimeouts = 0, gGpuClientDead = 0;
/* N315: which clause of activateOnlyPendingSwap ever refused, and how many retirements did go through.
 *   gRetCur  the current-swap slot (this+5472) was already occupied - sticky, nothing can be activated after it
 *   gRetHead the request being retired was not the queue head (this+5480) - the frame came one submit late
 * The current slot is read through the same offsets OriginalLegacyFramebufferABI.h uses; nothing here writes them. */
static volatile uint32_t gRetOk = 0, gRetCur = 0, gRetHead = 0;
/* N316: set when the frame handed to the client was already retired in that same submit, so the completion path must
 * not retire it a second time - the generation is gone from the queue. */
static bool gGpuRetiredNow = false;
extern "C" volatile uint64_t native_gop_gpu_offers;
extern "C" volatile uint64_t native_gop_wait_stats[7];
extern "C" volatile uint64_t native_gop_offer_spent_ns;   // N640: kernel time inside the hand-off
/* N348: digitizer reports the input driver actually got into the HID stack. See PaganiInput.cpp. */
extern "C" volatile unsigned pagani_touch_reports;
/* N349: when the compositor last handed us a swap, on the kernel clock. Two numbers that look the
 * same on a still picture -- a renderer that is stopped and one that is crawling -- read very
 * differently here: the first grows without bound while the second keeps resetting. The gap between
 * two consecutive swaps is the rate it is actually running at, not the rate it claims. */
static volatile uint32_t gSwapMs = 0, gSwapGapMs = 0, gClientOpens = 0;
/* N350: the kick runs every couple of seconds and keeps seeing a pending swap, yet nothing is
 * offered and nothing is retired. Two of the ways out of that function leave the request in the
 * queue and say nothing, so from the plate a stuck request and an idle compositor look identical.
 * These name the way out: 2 the request did not validate, 4 the surface is not an IOSurface. */
static volatile uint32_t gStuckGate = 0, gStuckKicks = 0;
static volatile uint32_t gRefuseMask = 0;
/* N413: the firmware video mode is only reachable through PE_current_console(), which on this kernel is a plain
 * copy of PE_state.video that always returns 0. These capture the last mode seen at a kick together with the mode
 * the family itself was asked for, so the on-screen board can put the two side by side instead of collapsing the
 * comparison into one refusal bit. */
static volatile uint32_t gPeW=0,gPeH=0,gPeDepth=0,gPanelW=0,gPanelH=0;
/* N352: pids of the two processes that have to be running for anything to move. Zero means the
 * process is not in the process list at all - not crashed by a signal (that is recorded elsewhere),
 * just gone. */
extern "C" unsigned miro_proc_lookup(const char *name);
/* N359: SpringBoard leaving, counted from the exit path so a clean exit shows up too. */
static volatile uint32_t gSbExitPid = 0, gSbExitCount = 0, gSbExitCode = 0;
extern "C" void miro_sb_exit_record(unsigned int pid, int rv) {
    gSbExitPid = pid;
    gSbExitCode = (uint32_t)(rv & 0xffff);
    gSbExitCount = gSbExitCount + 1u;
}
/* N353: the GPU's own book, from adreno830_status. Both processes are alive and the display path is
 * perfect, so whatever stops the screen is something they are waiting for. A ring that keeps taking
 * submissions and stops retiring them is a GPU that never finishes, and the thread that submitted
 * is parked on the fence with no way out. submits == retired means the GPU is keeping up and the
 * stall is above it. Offsets are pinned by the static_assert in Adreno830Status.h: submits at 192. */
struct MiroA830Counters {
    /* aux[0] is the command processor's own pointers, packed rptr | wptr << 32 (A830Cp.cpp). A wptr that
     * runs ahead while rptr never moves is the ring taking work the CP is not reading, which is exactly
     * what 92 submissions with no retirement and no fault anywhere would look like from outside. */
    /* N364: the header, spelled out instead of skipped. These 48 bytes are Adreno830Status's magic/version, the
     * A830Stage and A830State words, the step and reason of the last state change, then reg/value/expect. The
     * driver writes A830Lost plus a reason the moment it gives up on the block, and from then on nothing completes. */
    volatile uint32_t magic;
    volatile uint16_t version, bytes;
    volatile uint8_t stage, state;
    volatile uint16_t step;
    volatile uint16_t reason, attempts;
    volatile uint32_t ioreturn, hfi_late;
    volatile uint64_t reg, value, expect;
    volatile uint64_t aux[6];
    unsigned char pad[96];
    volatile uint64_t submits, retired, irqs, fence_irqs,
                          waits, wait_timeouts, late_wakeups;
                          /* N355: the fault block starts right after the seven 64-bit counters (192+56=248),
                           * and rows[] at 304 pins the whole layout. A GMU fault or a hang here says the GPU
                           * stack fell over on its own, not that it was never asked to do anything. */
                          volatile uint32_t faults, smmu_faults, gmu_faults, hangs, recoveries, hfi_errors,
                          wptr_retries, underruns; };
extern MiroA830Counters adreno830_status;
/* N358: live ring pointers, published by the ring itself on every submit and every space check. */
extern "C" volatile uint32_t a830_ring_dbg_wptr_value, a830_ring_dbg_wptr_writes, a830_ring_dbg_dropped,
                              a830_ring_dbg_failures, a830_ring_dbg_rptr;
/* N361: sampled by the GPU driver's fence watchdog through A830Irq::sampleStall(). */
extern "C" volatile uint32_t a830_stall_ao, a830_stall_rl0, a830_stall_rbbm;
extern "C" volatile uint32_t a830_ring_word[8], a830_cp_ib1_rem;
/* N365: the driver counts fence waits and submission times from the caller's side.
 *   wait_outer[4]  waits that ended as kIOReturnTimeout   [3] the longest wait, us
 *   submit_outer[3] the longest sampled submission, us   [2] the sampled one, [4] samples */
extern "C" volatile uint64_t native_adreno_wait_outer[6], native_adreno_submit_outer[6];
/* N336: how the client's completions actually arrive, if they arrive at all. */
extern "C" volatile uint64_t native_gop_gpu_completions, native_gop_gpu_abandoned;
extern "C" volatile uint32_t native_gop_last_status;

/* 1 when the boot argument asks for the flip (sheng-fb-gpu=2, the CPU draws; =3, the GPU client does). */
static int nativeFlipMode(void) {
    static int mode = -1;
    if (mode < 0) {
        unsigned v = 0;
        mode = (PE_parse_boot_argn("sheng-fb-gpu", &v, sizeof v) && (v == 2 || v == 3)) ? 1 : 0;
    }
    return mode;
}

/* 1 when the client, not this driver, fills the off-screen buffer (sheng-fb-gpu=3). */
static int nativeFlipGpu(void) {
    static int gpu = -1;
    if (gpu < 0) {
        unsigned v = 0;
        gpu = (PE_parse_boot_argn("sheng-fb-gpu", &v, sizeof v) && v == 3) ? 1 : 0;
    }
    return gpu;
}

/* What the last offer told the client: where inside the scanout mapping that frame went. The flip is only taken onto a
 * buffer the client has already finished, so the two are compared before the pipes are moved. */
/* N555: when a frame last reached the glass, as opposed to when one was merely offered.
 *
 * N554 gated the console on the offer clock and the screen came back empty: an offer is a request, and the bootloader's
 * own pipeline keeps offering from the first second while nothing of ours is on the panel yet, so the board muted itself
 * before it had anything to be quiet for. This clock only moves in nativeFlipPresent, after the pipes were moved or the
 * copy landed, so "recent" now means the glass really is being repainted. */
static volatile uint64_t gLastPresentNs = 0;
extern "C" unsigned native_legacy_present_idle_ms(void);
static uint32_t gGpuTarget = 0xffffffffu;
/* N335: which of the four terms of the flip gate held on the last offer. 1 servedLast, 2 ready,
 * 4 nativeFlipGpu(), 8 the target matched the offscreen offset. 15 is the only value that flips. */
static volatile uint32_t gFlipGate = 0;

/* Set once the client refuses the flip's destination: the hand-off keeps serving, into the firmware framebuffer alone. */
static bool gGpuFlipBroken = false;

/* N300: the latch on the frame boundary.
 *
 * SRC0_ADDR is taken the instant CTL_FLUSH is written, so a flush written mid-scan splits the panel between two frames.
 * INTF1's frame counter is the only clock this driver can see, and page 7 says it turns 119 times a second; wait for the
 * next turn, then flush at the top of the frame. The spin is bounded to a little over one frame, so a panel that has
 * stopped scanning (auto-refresh on a static screen) costs one frame of latency and nothing else. */
static uint32_t gSyncFlips = 0, gSyncWaits = 0, gSyncGives = 0;

static void nativeFlipSync(void) {
    if (nativeB3a8PanelDbg() != 9) return;                      /* only the flip test page pays for this */
    if (!gFl.mdss) return;
    const uint32_t fc = kMdssMdp + 0x34000u + 0x1000u + 0xacu;  /* INTF1 FRAME_COUNT */
    const uint32_t before = mdssRead(gFl.mdss, fc);
    ++gSyncFlips;
    gFlipTries=gFlipTries+1;
    /* N313: the spin used to be 60000 unbounded reads - roughly 12 ms of uncached MMIO on the compositor's own thread,
     * per flip, with no way to give up early. Half a frame is the most this can cost now. */
    uint64_t budget = 0;
    nanoseconds_to_absolutetime(4000000ull, &budget);
    const uint64_t started = mach_absolute_time();
    for (int i = 0; i < 400; ++i) {
        if (mdssRead(gFl.mdss, fc) != before) { ++gSyncWaits; return; }
        if (mach_absolute_time() - started >= budget) break;
        IODelay(20);
    }
    ++gSyncGives;
}

/* The pipes onto buffer WHICH, taken at the next refresh. True when the controller cleared the flush. */
static bool nativeFlipPoint(int which) {
    for (unsigned p = 0; p < 10; ++p) {
        if (!(gFl.mask & (1u << p))) continue;
        static const uint32_t base[10] = { 0x4000u, 0x6000u, 0x8000u, 0xa000u, 0x24000u,
                                           0x26000u, 0x28000u, 0x2a000u, 0x2c000u, 0x2e000u };
        *(volatile uint32_t *)(gFl.mdss + kMdssMdp + base[p] + 0x14u) = (uint32_t)(gFl.pa[which] + gFl.offset[p]);
    }
    __builtin_arm_dsb(0xf);
    nativeFlipSync();                                           /* N300: the new address is latched at the frame top */
    const uint32_t ctl = kMdssMdp + 0x15000u + 0x1000u * gFl.ctl;
    *(volatile uint32_t *)(gFl.mdss + ctl + 0x018u) = gFl.flush | (1u << 17);
    __builtin_arm_dsb(0xf);
    for (int i = 0; i < 500; ++i) {
        if (!(mdssRead(gFl.mdss, ctl + 0x018u) & gFl.flush)) return true;
        IODelay(100);
    }
    *(volatile uint32_t *)(gFl.mdss + ctl + 0x01cu) = 1u;
    __builtin_arm_dsb(0xf);
    for (int i = 0; i < 500; ++i) {
        if (!(mdssRead(gFl.mdss, ctl + 0x018u) & gFl.flush)) return true;
        IODelay(100);
    }
    return false;
}

/* Once: the clocks, the pipes, the CTL, and the second buffer. Any failure leaves the driver as it was. */
/* N302: B is placed as soon as its geometry is known, not as soon as the first frame is written.
 *
 * Page 9's row 1 read 011 - the client asked for the second range and got nothing, because the range was only published
 * from nativeFlipBegin(), which runs on the first framebuffer write, while the client asks for 0x5344 in open(), right
 * after it maps the framebuffer, and asks once. Placement needs no controller register at all, so it is split out and
 * the hand-off calls it before it hands out the framebuffer descriptor. */
static bool nativeFlipPlace(uint64_t fbPa, uint32_t pitch, uint32_t rows) {
    if (gFl.placed) return gFl.vaB != nullptr;
    if (!fbPa || !pitch || !rows) return false;
    gFl.pitch = pitch;
    gFl.rows = rows;
    gFl.pa[0] = fbPa;
    const uint64_t fb = fbPa;
    const uint64_t bytes = (uint64_t)pitch * rows;
    /* A quarter of a megabyte of slack: the diagnostic plates are 132 rows tall and the last one starts at row 3100, so
     * the paint reaches 32 rows past the frame. The boot framebuffer's own mapping runs past that and never minded
     * (N282 faulted on exactly that write into a mapping that ended with the frame). */
    const uint64_t mapBytes = bytes + 0x40000ull;
    const uint64_t bb = (fb + bytes + 0xfffffull) & ~0xfffffull;
    /* The client reaches this buffer through the same mapping of the framebuffer it draws into, and the presenter
     * stretches that mapping to cover both (N287) - so the bound is the mapping's own extent when it is known, and the
     * splash region's when it is not (the CPU-only flip, where no presenter is running). */
    const uint64_t covered = native_gop_scanout_bytes;
    const uint64_t end = fb + (covered ? covered : 0x2b00000ull);
    if (bb + mapBytes > end) return false;
    for (uint64_t at = bb; at < bb + mapBytes; at += 0x100000ull) {
        if (pmap_valid_address(at)) return false;
    }
    IOMemoryDescriptor *desc = IOMemoryDescriptor::withPhysicalAddress((IOPhysicalAddress)bb, (IOByteCount)mapBytes,
                                                                     kIODirectionOut);
    if (!desc) return false;
    /* The option set the rest of this file already maps framebuffer memory with: the cache option alone, never
     * kIOMapAnywhere (N281 faulted on the first store into a mapping made that way). */
    IOMemoryMap *map = desc->map(kIOMapWriteCombineCache);
    desc->release();
    if (!map || !map->getVirtualAddress() || map->getLength() < mapBytes) return false;
    gFl.vaB = (uint8_t *)map->getVirtualAddress();      /* the display's lifetime: never unmapped */
    gFl.pa[1] = bb;
    gFl.placed = true;
    /* N297: the client needs a mapping that begins here to build its second target, so the range is published. */
    native_gop_set_second(bb,mapBytes);
    return true;
}

/* N302: called by the hand-off before the framebuffer descriptor goes out. */
extern "C" void native_flip_prepare(uint64_t fbPa, uint32_t pitch, uint32_t rows) {
    if (!nativeFlipMode()) return;
    nativeFlipPlace(fbPa, pitch, rows);
}

/* N426: the panel's tone curve belongs at scanout, not in the copy loop.
 *
 * nativeCurveTable's gamma 1.30 was folded into the CPU copy's ten-to-eight-bit conversion because that copy was the only
 * writer. The Metal client writes the frame itself now, so the correction has to live where every writer passes: the DSPP
 * gamma-correction block between the layer mixer and the interface. Its LUT is 1024 ten-bit entries per channel, packed
 * two to a 32-bit register (bits 0..9 and 16..25), c0 green, c1 blue, c2 red; the block is switched on by bit 0 of its own
 * base register once the table has been swapped in. Selected by sheng-fb-gc=1, so a wrong block address costs one boot
 * instead of a rebuild, and gc reports the readback so a silent no-op is visible. */
static inline void mdssWriteReg(vm_offset_t base, uint32_t off, uint32_t value) {
    *(volatile uint32_t *)(base + off) = value;
}
static volatile uint32_t gGammaBase = 0, gGammaEnable = 0;
static void nativeGammaProgram(void)
{
    unsigned sel = 0;
    if (!PE_parse_boot_argn("sheng-fb-gc", &sel, sizeof(sel)) || !sel || !gMdssBase) {
        return;
    }
    /* The DSPP that serves the interface this driver flips: one block per CTL, GC at 0x17c0 inside it. */
    const uint32_t gc = kMdssMdp + 0x45000u + 0x1000u * (uint32_t)gFl.ctl + 0x17c0u;
    const unsigned char *curve = nativeCurveTable[NATIVE_CURVE_DEFAULT];
    gGammaBase = gc;
    mdssWriteReg(gMdssBase, gc + 0x08u, 0);
    mdssWriteReg(gMdssBase, gc + 0x10u, 0);
    mdssWriteReg(gMdssBase, gc + 0x18u, 0);
    for (uint32_t i = 0; i < 512u; ++i) {
        /* Entries 2i and 2i+1 of the 1024-entry table, each read from the 256-entry curve and widened to ten bits. */
        const uint32_t low = ((uint32_t)curve[(2u * i) >> 2] * 1023u + 127u) / 255u;
        const uint32_t high = ((uint32_t)curve[(2u * i + 1u) >> 2] * 1023u + 127u) / 255u;
        const uint32_t packed = low | (high << 16);
        mdssWriteReg(gMdssBase, gc + 0x04u, packed);
        mdssWriteReg(gMdssBase, gc + 0x0cu, packed);
        mdssWriteReg(gMdssBase, gc + 0x14u, packed);
    }
    mdssWriteReg(gMdssBase, gc + 0x1cu, 1u);
    mdssWriteReg(gMdssBase, gc, 1u);
    __builtin_arm_dsb(0xf);
    gGammaEnable = mdssRead(gMdssBase, gc) & 1u;
}
/* N432: a diagnostic hold.
 *
 * Every board line this driver writes is painted straight into the scanned buffer, and on a healthy system the compositor
 * draws over it within one interval - which is why every reading since N379 had to be taken from a boot that had stalled.
 * The gate below is the opposite of that: from 45 s of uptime, in a 16 s cycle, the first 8 s drop every submit without
 * handing it to the client and without copying it, so the panel keeps scanning the last frame while the board repaints
 * itself over it once a second. A photograph taken during the hold reads the counters of a live system.
 *
 * sheng-fb-hold=1 selects it; without the argument the gate is a single cached branch that is always false. */
static volatile unsigned gHoldDrops = 0;
/* N437: the darkest and brightest code in the surface the compositor hands over, sampled while the picture is held.
 * Everything so far inferred the tone from the picture; these two numbers say what the source actually contains. If mn
 * comes back at 16 rather than 0, the surface is video-range and every "black" on screen is a lifted black by
 * construction - which is exactly what a black that is not black looks like. */
static volatile unsigned gSurfMin = 999, gSurfMax = 0;
/* N438: the same two numbers for the scanout - what the client actually put on glass - so the two can be compared.
 * A source that reaches 0 whose scanout does not is a conversion that lifted the black; two equal minima put the lift
 * downstream of the client. */
static volatile unsigned gDstMin = 999, gDstMax = 0, gDstBlack = 0;
/* N554: the same question the hold asks, asked continuously instead of once: is a client submitting right now?
 *
 * The hold is a decision made after three minutes and, from then on, it is either on or off. What actually decides
 * whether a store into the scanout survives is much simpler - was there a frame in the last few hundred milliseconds.
 * When there was, nothing this driver paints is on the glass long enough to be scanned, and the attempt is not just
 * wasted: it lands as a black patch with a fragment of a digit, once a second, which is exactly the flashing that made
 * the board unreadable on the one boot where the desktop came up. 700 ms is four frames at 120 Hz and a comfortable
 * margin over one at 60. */
static bool nativeIdleGate(void) {
    return native_legacy_present_idle_ms() >= 700u;
}

static bool nativeHoldGate(void)
{
    /* N565: the volume-up key now freezes the panel for fifteen seconds instead of asking the console to paint over a live
     * desktop.
     *
     * N564's press did work, and the photograph showed why painting over a moving picture is the wrong answer: six rows
     * that appear for two seconds while the compositor keeps drawing underneath read as a flash, and a camera catches a
     * band of digits rather than six lines. A held panel has no race at all - the client is refused, the frame stops, the
     * console owns the glass - so the same key that used to flash now gives a still picture. Fifteen seconds is enough to
     * frame a shot and short enough that the rejected submits are not a hang: the client retries, and the previous holds
     * have shown the system survives far longer than this. */
    {
        extern volatile unsigned miro_board_ping;
        static unsigned seen = 0;
        static uint64_t until = 0;
        const unsigned ping = __atomic_load_n(&miro_board_ping, __ATOMIC_RELAXED);
        const uint64_t now = mach_absolute_time();
        if (ping != seen) {
            seen = ping;
            uint64_t span = 0;
            /* N602: thirty seconds was chosen when a reading needed time to become steady. The window is one second
             * now, so six is enough to read the screen and short enough that the client is not refused for long. */
            nanoseconds_to_absolutetime(6000000000ull, &span);
            until = now + span;
        }
        if (until && now < until) return true;
    }
    /* N434: the first cut measured uptime with the board's own one-second counter, resolved weakly across the two
     * components. A weak reference that does not bind reads as zero, and the gate then never opened - the board still
     * flashed once a second between compositor frames, which is exactly what was seen. The clock is taken here instead,
     * so the gate depends on nothing but this file: 10 s of every 14 s from 45 s of uptime. */
    static int on = -1;
    if (on < 0) { unsigned v = 0; on = (PE_parse_boot_argn("sheng-fb-hold", &v, sizeof v) && v) ? 1 : 0; }
    if (!on) return false;
    /* N435: N434 opened the gate at 45 s, which is while SpringBoard is still drawing its first frames. A dropped
     * submit is a submit the compositor never gets a completion for, so the boot stalled at the logo - the two
     * photographs taken minutes apart still showed it. The gate now waits three minutes, by which time the desktop is
     * up, and takes six seconds out of twenty instead of ten out of fourteen, so a photograph is still easy but the
     * system is never starved of completions for long. */
    /* The timer, not a counter: a gate that waits for a present can deadlock on the boot it is meant to observe. */
    uint64_t ns = 0;
    absolutetime_to_nanoseconds(mach_continuous_time(), &ns);
    const uint64_t t = ns / 1000000000ull;
    /* N445: even nine in ten kept a window in which everything that animates redrew at once, and that window
     * is what still read as flashing. The hold is absolute now: after the arming time no frame is offered at all,
     * so the panel scans a single frame and the only writer left is the board's own heartbeat, which paints into
     * the buffer the panel is scanning. Nothing to flicker.
     * N450: 150 s rather than 120. Twice the hold opened while this boot was still at the logo, and a dropped
     * submit is a submit the compositor never gets a completion for, so the observation stalled the very boot it
     * was meant to watch. Ninety seconds is the usual time to the desktop; 150 leaves a margin.
     * N451: a timer alone cannot tell a desktop from a logo. The gate now latches only once the client has taken
     * three hundred frames, which is proof that the interface is up and drawing; a boot that is still at the console
     * simply never freezes, and the board stays readable on the console's own frame the way it did in the last
     * photograph. The latch is one-way: once the hold has begun it does not reopen mid-frame. */
    static bool latched = false;
    if (!latched) {
        /* N560: sixty seconds, not a hundred and fifty. The arming time was chosen when a boot could still be sitting on the
         * console at a hundred and twenty seconds; the desktop on this build appears in about ninety, and every extra second
         * is a second in which the board - the only channel there is - stays suppressed by the very frames it is waiting for.
         * The frame count below is the real proof that the interface is up; the clock only keeps the hold out of launchd. */
        /* N562: five minutes, because this build needs four and a half to show a home screen, and a hold that lands during
         * launchd does not just fail to observe the boot - it stops it. The 60 s attempt froze the panel at the Apple logo
         * with SpringBoard at 27 and the install services not yet up, which is a picture of the hold, not of the bug. */
        if (t < 300ull) return false;
        /* N557: three hundred presented frames, not three hundred offers. The hold's job is to stop a client that is
         * putting pictures on the glass - which is exactly what presents count. Offers count requests, and a boot that
         * answers them from the bootloader's own pipeline would latch before the desktop ever drew. */
        /* N560: six hundred, about ten seconds of a live interface, so the hold cannot land on the first frames of a
         * SpringBoard that is still assembling its first page. */
        /* N563: no frame count at all.
         *
         * Three attempts used one - 300, 600, 60 - and every readback was the same: a live desktop with no board on it,
         * which means the hold never latched and this gate was the reason. A frame counter only moves inside
         * nativeFlipPresent, and on this boot the picture is written straight into the scanout (sheng-fb-mode=2) and
         * reaches the panel without passing through that call at all - presents can sit at zero for the whole boot while
         * the screen is perfectly live. The hold's question was never "how many frames"; it is "the desktop is up and has
         * been for minutes", and the clock above answers that by itself. */

        latched = true;
    }
    return true;
}

/* Once: the clocks, the pipes and the CTL that put B on screen. B itself was placed by nativeFlipPlace(). */
static void nativeFlipBegin(uint32_t pitch, uint64_t fbPa, void *bootVa, uint64_t bootBytes) {
    if (gFl.begun) return;
    gFl.begun = true;
    gFlVaA = (uint8_t *)bootVa;
    gFlBootBytes = bootBytes;
    {   /* N338: read once, here, because nativeFlipDst() asks on every frame. */
        unsigned mv = 0;
        if (PE_parse_boot_argn("sheng-fb-mode", &mv, sizeof mv)) gFlMode = (int)(mv % 4u);
    }
    if (!nativeFlipMode()) return;
    if (!nativeFlipPlace(fbPa, pitch, 3200)) return;
    mdssProbe();
    if (gMdss.stage != 7 || !gMdssBase) return;
    gFl.mdss = gMdssBase;
    const uint64_t fb = fbPa;
    static const uint32_t base[10] = { 0x4000u, 0x6000u, 0x8000u, 0xa000u, 0x24000u,
                                       0x26000u, 0x28000u, 0x2a000u, 0x2c000u, 0x2e000u };
    static const uint32_t flushBit[10] = { 1u << 0, 1u << 1, 1u << 2, 1u << 18, 1u << 11,
                                           1u << 12, 1u << 24, 1u << 25, 1u << 13, 1u << 14 };
    for (unsigned p = 0; p < 10; ++p) {
        const uint32_t pipe = kMdssMdp + base[p];
        const uint32_t at = mdssRead(gMdssBase, pipe + 0x14u);
        if (mdssRead(gMdssBase, pipe) != 0 && at != 0 && at >= fb && at < fb + 0x4000000ull) {
            gFl.mask |= 1u << p;
            gFl.flush |= flushBit[p];
            gFl.offset[p] = at - (uint32_t)fb;
        }
    }
    if (!gFl.mask) return;
    for (uint32_t n = 0; n < 6; ++n) {
        if (mdssRead(gMdssBase, kMdssMdp + 0x15000u + 0x1000u * n + 0x0f4u) & 0x6u) { gFl.ctl = n; break; }
    }
    if (gFl.ctl == 9) return;
    nativeGammaProgram();
    gFl.onScreen = 0;
    gFl.ready = true;
}

/* Where this frame is drawn: the buffer that is not on screen. */
static void *nativeFlipDst(void *bootVa) {
    if (!gFl.ready || gGpuFlipBroken) return bootVa;
    /* N338: in both copy modes what gets written is the buffer the panel is reading, because nothing will move
     * afterwards. Only the flip mode wants the one that is off screen. */
    if (gFlMode) return gFl.onScreen ? gFl.vaB : bootVa;
    return gFl.onScreen ? bootVa : gFl.vaB;
}

static uint64_t nativeFlipDstLength(uint64_t bootBytes) {
    /* the frame, not the mapped slack: nothing but the plates is allowed past the last row */
    return (gFl.ready && !gGpuFlipBroken) ? (uint64_t)gFl.pitch * gFl.rows : bootBytes;
}

/* Bytes from the framebuffer to the buffer that is not being scanned: where the client must draw. */
static uint64_t nativeFlipOffscreenOffset(void) {
    if (!gFl.ready || gGpuFlipBroken) return 0;
    /* N338 mode 2: no second buffer is needed, because the client writes the one on the panel. */
    if (gFlMode == 2) return 0;
    return gFl.onScreen ? 0 : (gFl.pa[1] - gFl.pa[0]);
}

/* N289: the offset to give the client - and only when its mapping really covers that much. The client's mapping is
 * mode.bytes, the same number published above, and a frame aimed past its end is a refused frame; refusing one costs
 * the hand-off (N288 froze the panel on the CPU copy). Returning 0 keeps the hand-off on the firmware framebuffer,
 * which is the one-buffer build this phone ran for days. */
static uint64_t nativeFlipClientDst(void) {
    const uint64_t off = nativeFlipOffscreenOffset();
    if (!off) return 0;
    const uint64_t covered = native_gop_scanout_bytes;
    const uint64_t frame = (uint64_t)gFl.pitch * gFl.rows;
    if (!covered || covered < off + frame + 0x1000ull) return 0;
    return off;
}

static void nativeLivePaint(void);
static void nativeLiveCompact(void);
static void nativeBannerProbe(void);

/* N338: the bytes that make up one frame, bounded by the boot mapping the shorter of the two buffers lives in. */
static uint64_t nativeCopyBytes(void) {
    uint64_t n = (uint64_t)gFl.pitch * (uint64_t)gFl.rows;
    if (gFlBootBytes && n > gFlBootBytes) n = gFlBootBytes;
    return n;
}

/* The finished frame is in the buffer the panel is not reading; move it across. Nothing is asked of the controller,
 * so there is no flush to lose, no latch to miss, no budget to run out of - the panel picks the change up on its own
 * next refresh because this is the memory it scans. */
static bool nativeCopyToScreen(void) {
    if (!gFl.vaB || !gFlVaA) return false;
    uint8_t *dst = gFl.onScreen ? gFl.vaB : gFlVaA;
    uint8_t *src = gFl.onScreen ? gFlVaA : gFl.vaB;
    if (dst == src) return false;
    const uint64_t n = nativeCopyBytes();
    if (!n) return false;
    const uint64_t t0 = mach_absolute_time();
    memcpy(dst, src, (size_t)n);
    __builtin_arm_dsb(0xf);
    if (nativeDstCached && dst == gFlVaA) nativeDstClean(dst, n);
    uint64_t ns = 0;
    absolutetime_to_nanoseconds(mach_absolute_time() - t0, &ns);
    __atomic_store_n(&gFlCopyUs, (uint32_t)(ns / 1000ull), __ATOMIC_RELAXED);
    __atomic_add_fetch(&gFlCopyOK, 1u, __ATOMIC_RELAXED);
    return true;
}

/* The frame is ready. Flip mode moves the pipes onto it and hopes the controller agrees; the copy modes have already
 * put it where the panel looks. calledWithPixels: the caller itself wrote into the scanned buffer, so nothing to move
 * - only the plates, which the copy just buried. */
static void nativeFlipPresent(bool alreadyOnScreen) {
    if (!gFl.ready || gGpuFlipBroken) return;
    gPresentCalls=gPresentCalls+1;
    /* N397: a presented frame hands the panel over to the system in *either* mode.
     *
     * Until now only the CPU copy path claimed ownership (native_legacy_transfer_observed ->
     * boot_progress_display_owned_now), and that path is not used while frames go through the GPU. So the diagnostic
     * console kept painting its own text straight into the scanout buffer, once per second for the poll rows and once
     * per frame for the client probe lines. The interface was being drawn and immediately buried: the panel showed a
     * wall of console text and nothing else. Claiming it here mutes the console for good; the counters keep running and
     * still reach the UFS log. */
    boot_progress_display_owned_now();
    if (gFlMode) {
        bool moved = false;
        if (gFlMode == 1 && !alreadyOnScreen) moved = nativeCopyToScreen();
        if (alreadyOnScreen || moved) nativeLivePaint();
        ++gFl.presents;
        __atomic_store_n(&gLastPresentNs, mach_absolute_time(), __ATOMIC_RELEASE);
        return;
    }
    const int target = gFl.onScreen ? 0 : 1;
    if (nativeFlipPoint(target)) {
        gFl.onScreen = target;
        ++gFl.presents;
        __atomic_store_n(&gLastPresentNs, mach_absolute_time(), __ATOMIC_RELEASE);
        /* N380: the plates have to be repainted onto the buffer that has just been put on the glass.
         *
         * While the client was freezing, the digits stayed for minutes because nothing overwrote them. Now that frames
         * flow, the live thread's two-second paint is wiped by the next frame 8 ms later - the screen came back clean and
         * the board became unreadable at exactly the moment it started being useful. The client only ever writes the
         * buffer it is drawing into, so a plate written right after a flip is on the scanned side for a whole interval,
         * and alternating the two buffers keeps a number on the glass continuously. Throttled and small, because this runs
         * on the frame path. */
        nativeLiveCompact();
    } else {
        ++gFl.failures;
    }
}

/* N402: the heartbeat row on the glass reads this. The board's own plates are unreadable while the interface is
 * absent, so the frame counters have to reach the one line that is still painted. */
/* N567: the hold, asked from outside this file.
 *
 * The five presses that produced one flash each were not a paint problem: on this boot every frame reaches the panel
 * through the GPU hand-off (sheng-fb-mode=2, g=120 c=0 in the readback), and that path never asked the hold anything -
 * the check lived only in the legacy transfer, which this boot does not use. So the panel was never actually stopped, the
 * client kept writing into the buffer being scanned, and the board's six rows were overwritten a few milliseconds after
 * they were painted. Offering nothing while the key window is open is what finally leaves the glass to the console. */
extern "C" bool native_display_hold(void) { return nativeHoldGate(); }

/* N613: the GPU service time the b3a8 path already samples (offer -> completion), in milliseconds, so the panel can
 * tell a slow client from a fast one that never gets asked. 0xffffffff means no frame was served yet. */
extern "C" unsigned native_legacy_gpu_service_ms(void) {
    const uint64_t ns = __atomic_load_n(&nativeB3a8GpuServiceNs, __ATOMIC_RELAXED);
    return ns ? (unsigned)(ns / 1000000ull) : 0xffffffffu;
}

extern "C" unsigned native_legacy_present_count(void) { return (unsigned)gFl.presents; }

/* N403: ready*10 + mode. 13 = framebuffer placed and the GPU hand-off path armed, 3 = mode without a placed
 * framebuffer, 0 = the driver never got that far. Everything downstream of this number was zero, and the two
 * explanations (nothing submits vs. nothing is wired up) look identical from the counters alone. */
extern "C" unsigned native_legacy_ready_state(void) { return (gFl.ready ? 10u : 0u) + (unsigned)gFlMode; }
/* N403b: 0 here means the swap method was never entered at all - the client never asked for a frame. Any other
 * value with presents stuck at 0 means it asked and we refused. */
extern "C" unsigned native_legacy_present_calls(void) { return (unsigned)gPresentCalls; }

/* N555: how long the panel has gone without a frame reaching it, in milliseconds (0xffffffff: never one). The console
 * waits on this instead of the offer clock - see gLastPresentNs. */
extern "C" unsigned native_legacy_present_idle_ms(void) {
    const uint64_t t = __atomic_load_n(&gLastPresentNs, __ATOMIC_RELAXED);
    if (!t) return 0xffffffffu;
    const uint64_t now = mach_absolute_time();
    if (now <= t) return 0u;
    uint64_t ns = 0;
    absolutetime_to_nanoseconds(now - t, &ns);
    const uint64_t ms = ns / 1000000ull;
    return ms > 0xfffffffeull ? 0xfffffffeu : (unsigned)ms;
}
/* N410: validation accepting a swap only means the superclass was told it may proceed; the work is done in
 * kickSwapQueue() -> kickOnce(), and kickOnce() refuses on one of five gates before it ever presents. With 2271
 * accepted swaps and no presents, the question is no longer "does the system submit" but "which gate refuses". */
extern "C" unsigned native_legacy_kick_count(void) { return (unsigned)gKicks; }
extern "C" unsigned native_legacy_kick_gate(void) { return (unsigned)gKickGate; }
extern "C" unsigned native_legacy_stuck_gate(void) { return (unsigned)gStuckGate; }
extern "C" unsigned native_legacy_stuck_kicks(void) { return (unsigned)gStuckKicks; }
extern "C" unsigned native_legacy_refuse_mask(void) { return (unsigned)gRefuseMask; }
/* N424: the flip's own state, for the one question the flicker turns on: whether the second buffer was ever placed and
 * whether the panel is currently scanning it. 0 the last flip gate (bit0 served, bit1 ready, bit2 gpu, bit3 target),
 * 1 gFl.onScreen, 2 gFlMode, 3 the second buffer's physical address is non-zero. */
extern "C" unsigned native_legacy_flip_state(unsigned which)
{
    switch(which){
        case 0:return (unsigned)gFlipGate;
        case 1:return gFl.onScreen?1u:0u;
        case 2:return (unsigned)gFlMode;
        case 3:return gFl.pa[1]?1u:0u;
        case 4:return gGammaEnable;
        /* N432: which surface the compositor is actually handing over, and which conversion it took. 1 means the two-plane
         * ten-bit 'b3a8' surface the Metal client scales, 2 the 8-bit BGRA surface it blits, 3 anything else - and pt is
         * the CPU copy's own verdict (0 nothing, 1 one-to-one, 2 strided, 3 scaled, 4 validated only). Both are needed to
         * tell "the client served it and my tone curve should have run" from "the CPU copied it and the curve is moot". */
        case 6:return (nativeB3a8(__atomic_load_n(&nativeLastFmt,__ATOMIC_RELAXED),__atomic_load_n(&nativeLastPlanes,__ATOMIC_RELAXED)))?1u:
                      (nativeBgra(__atomic_load_n(&nativeLastFmt,__ATOMIC_RELAXED),__atomic_load_n(&nativeLastPlanes,__ATOMIC_RELAXED))?2u:3u);
        case 7:return (unsigned)__atomic_load_n(&nativeLastPlanes,__ATOMIC_RELAXED);
        case 8:return (unsigned)nativePathCode;
        case 9:return (unsigned)gHoldDrops;
        case 10:return (unsigned)gSurfMin;
        case 11:return (unsigned)gSurfMax;
        case 12:return (unsigned)gDstMin;
        case 13:return (unsigned)gDstMax;
        case 14:return (unsigned)gDstBlack;
        default:return gGammaBase ? (gGammaBase & 0xffffu) : 0u;
    }
}
/* 0 firmware width, 1 firmware height, 2 firmware depth, 3 panel width, 4 panel height. */
/* 0 the client was declared gone, 1 run timeouts, 2 scanout descriptors answered, 3 frames the CPU path took. */
extern "C" unsigned native_legacy_gpu_gate(unsigned which)
{
    switch(which){
        case 0:return (unsigned)gGpuClientDead;
        case 1:return (unsigned)gGpuRunTimeouts;
        case 2:return (unsigned)native_gop_scanout_map_diag[1];
        default:return (unsigned)__atomic_load_n(&nativeRateCpuCount,__ATOMIC_RELAXED);
    }
}
/* N601: 0 frames dropped without a copy, 1 frames the CPU copied. */
extern "C" unsigned native_legacy_frame_split(unsigned which)
{
    return (unsigned)__atomic_load_n(which ? &nativeCopyCount : &nativeDropCount, __ATOMIC_RELAXED);
}

/* N605: the millisecond gap between two kicks - the rate the compositor asks for, before this driver has had any
 * say. The board has been showing presents per second and calling it the frame rate; if the gap is eight and the
 * presents are five, the driver is what is slow, and if the gap is two hundred then no display change can help. */
extern "C" unsigned native_legacy_kick_gap(void)
{
    return (unsigned)__atomic_load_n(&gSwapGapMs, __ATOMIC_RELAXED);
}

/* 0 submits no offer described, 1/2 the shape of the last such surface, 3 its stride per pixel. */
extern "C" unsigned native_legacy_no_offer(unsigned which)
{
    switch(which){
        case 0:return (unsigned)__atomic_load_n(&nativeNoOfferCount,__ATOMIC_RELAXED);
        case 1:return (unsigned)__atomic_load_n(&nativeNoOfferW,__ATOMIC_RELAXED);
        case 2:return (unsigned)__atomic_load_n(&nativeNoOfferH,__ATOMIC_RELAXED);
        default:return (unsigned)__atomic_load_n(&nativeNoOfferBpp10,__ATOMIC_RELAXED);
    }
}
extern "C" unsigned native_legacy_pe_geom(unsigned which)
{
    switch(which){case 0:return (unsigned)gPeW;case 1:return (unsigned)gPeH;case 2:return (unsigned)gPeDepth;
                  case 3:return (unsigned)gPanelW;case 4:return (unsigned)gPanelH;default:return 0u;}
}

/* Page 6: what the flip is doing. 1 ready, 2 presents, 3 failures, 4 which buffer is on screen, 5 Hz, 6 fb >> 24. */
static void nativeMdssTestPaint(void *dstv, uint32_t dstPitch, uint32_t width) {
    const uint32_t dx = (width > kProbePlateW) ? ((width - kProbePlateW) / 2u) : kProbeDxFallback;
    volatile void *dst = (volatile uint8_t *)dstv + (uint64_t)dx * 4u;
    /* N292: row 1 ready | 2 answered | 4 refused; row 2 the answered descriptor's 64 KiB units (600 = 37.5 MiB). */
    nativeB3a8Number(dst, dstPitch, 2630, 12,
                     (gFl.ready ? 1u : 0u) | (native_gop_scanout_map_diag[1] ? 2u : 0u) |
                     (native_gop_scanout_map_diag[0] > native_gop_scanout_map_diag[1] ? 4u : 0u) |
                     ((native_gop_second_diag & 1u) ? 8u : 0u) |      /* N301: the client asked for the second buffer */
                     ((native_gop_second_diag & 2u) ? 16u : 0u) |     /* N301: it existed when it asked */
                     (gRetireSkipped ? 32u : 0u) |                    /* N311: a retirement was skipped */
                     (native_gop_complete_rejects ? 64u : 0u));        /* N311: a receipt was refused */
    nativeB3a8Number(dst, dstPitch, 2724, 12, native_gop_scanout_map_diag[2] % 1000u);
    nativeB3a8Number(dst, dstPitch, 2818, 12, gFl.failures % 1000u);
    /* N287: how much of the framebuffer region the client's mapping covers, and where the second buffer sits in it. The
     * second number only exists when the buffer could be placed, and the stamp on the page is only worth reading when
     * both are there: 037 / 019 is what this board should say. */
    /* N291: the fraction as well - 035 alone cannot tell a 37.5 MiB mapping from the 35 MiB one the map was born with. */
    /* N312: was the covered length's tail (a constant 848). The flips the controller actually took say far more: this
     * number climbing while the panel is frozen means the flips happen and the panel does not show them. */
    nativeB3a8Number(dst, dstPitch, 2912, 12, gFl.presents % 1000u);
    /* N293: row 5 the client's open step, row 6 its last frame's result - the two things the descriptor readings cannot say. */
    nativeB3a8Number(dst, dstPitch, 3006, 12, native_gop_client_step % 1000u);
    /* N289: row 6 is the stretch code (0 nothing needed, 1..3 which construction worked, 4 none did), and 900 + the
     * code means the hand-off is serving the firmware framebuffer alone because the client cannot reach the second. */
    nativeB3a8Number(dst, dstPitch, 3100, 12, native_gop_client_result % 1000u);
}

/* N313: the readout has to survive the freeze it exists to explain.
 *
 * Every page so far is painted from the frame path, so a stalled pipeline freezes the numbers along with the picture -
 * N312's `059 573 000 001 030 000` is exactly that: a photograph of the last frame before the pipeline stopped, not of
 * the state it stopped in. This thread paints a twelve-number plate straight onto whichever buffer the panel is scanning,
 * every two seconds, regardless of what the frame path is doing. Two columns, six rows, top left, clear of the bottom
 * strip the frame path uses.
 *
 * Row 1 of the left column is this thread's own tick count, and that is the whole point: if it keeps climbing while the
 * rest stand still, the kernel is alive and nothing is submitting frames; if it stops too, the kernel itself stopped
 * inside this driver. Those two readings send the next change in opposite directions, and one photograph tells them
 * apart. The rest:
 *
 *   left  ticks | kicks | offers | presents | presentCalls | flipTries
 *   right kicks' last refusal | client completions | waits | wait timeouts | retire skips | refused receipts
 */
static volatile uint32_t gLiveTicks = 0, gLiveOn = 0;
/* N322: initproc's exit reason, pushed in from proc_should_trigger_panic so the board can carry it. */
extern "C" { volatile uint32_t miroInitExitNs = 0, miroInitExitSig = 0, miroInitExitCode = 0;
                volatile uint32_t miroInitExitExc = 0, miroInitExitUcode = 0;
                /* N325: a user PC needs more than 32 bits, so the subcode is kept whole. */
                volatile unsigned long long miroInitExitUsub = 0;
                /* N326: where the trap came from - recorded at the brk, not at process exit. */
                volatile unsigned long long miroBrkLr = 0; volatile unsigned int miroBrkTag = 0;
                volatile unsigned int miroBrkSeen = 0, miroBrkCount = 0;
                /* N328: what was actually delivered to initproc by handle_ux_exception. */
                volatile unsigned int miroUxExc = 0, miroUxCode = 0, miroUxName = 0;
                volatile unsigned int miroUxSeen = 0, miroUxCount = 0;
                /* N329: where in the kernel SIGTRAP on initproc was raised. Kept, unused since N331. */
                volatile unsigned int miroSrcA = 0, miroSrcB = 0, miroSrcCount = 0;
                volatile unsigned int miroSrcN0 = 0, miroSrcN1 = 0;
                /* N331: the trap itself. pc is the brk instruction, lr the caller it returns to. */
                volatile unsigned long long miroBrkPc = 0;
                volatile unsigned int miroUxPid = 0, miroUxC0 = 0, miroUxC1 = 0, miroUxC2 = 0;
                volatile unsigned int miroUxIsInit = 0;
                /* N332: who trapped, and who the kernel thinks initproc is - by pid and name, because
                 * a bare pointer said nothing about either. */
                volatile unsigned int miroBrkPid = 0, miroBrkC0 = 0, miroBrkC1 = 0, miroBrkC2 = 0;
                volatile unsigned int miroInitPid = 0, miroInitC0 = 0, miroInitC1 = 0, miroInitC2 = 0; }
static uint8_t *gLiveVaA = nullptr;
static uint32_t gLivePitch = 0, gLiveWidth = 0;
/* N433: which buffer the panel is scanning right now, and its pitch, for the diagnostic board.
 *
 * The board used to paint into the firmware framebuffer unconditionally. In the flip modes the panel scans something else
 * half the time, and in the single-buffer mode it scans B outright, so a board painted into A never reached the glass. The
 * hold added in N432 freezes the picture precisely so the board can be read, which is pointless if it lands off screen. */
extern "C" void *native_legacy_scanout_va(unsigned *pitchPixels)
{
    if (!gFl.ready) { if (pitchPixels) *pitchPixels = 0; return nullptr; }
    if (pitchPixels) *pitchPixels = gLivePitch;
    void *va = gFl.onScreen ? (void *)gFl.vaB : (void *)gLiveVaA;
    return (va && pitchPixels && *pitchPixels) ? va : nullptr;
}

/* The three-digit painter, at an x the caller chooses: the plate needs two columns and every other page is centred. */
static void nativeB3a8NumberAt(volatile void *dst,uint32_t dstPitch,uint32_t x,uint32_t y,uint32_t sc,uint32_t value) {
    const uint32_t u = 6u * sc;
    nativeB3a8Block(dst, dstPitch, x, y, 3u * u, 7u * sc + 4u * sc, 0xff000000u);
    if (value > 999u) value = 999u;
    uint32_t v = value;
    for (unsigned k = 0; k < 3u; k++) {
        const uint32_t d = v % 10u; v /= 10u;
        nativeB3a8Digit(dst, dstPitch, x + (2u - k) * u + sc, y + sc, sc, d);
    }
}

/* N319: one phase timer in milliseconds, for the plate. The slots are the ones phaseAdd() fills. */
__attribute__((unused)) static uint32_t nativePhaseMs(unsigned slot) {
    if (slot >= 8u) return 0u;
    uint64_t ns = 0;
    absolutetime_to_nanoseconds(native_legacy_phase[slot], &ns);
    const uint32_t ms = (uint32_t)(ns / 1000000ull);
    return ms > 999u ? 999u : ms;
}

/* N367: the plate is painted into both buffers, identically.
 *
 * With the flip alive the panel alternates the two on the glass, and a photograph of that blends the two frames - N366's
 * board came back as double exposure (025 over 152) and read as nothing. The live thread used to paint only the buffer it
 * believed was being scanned, so the two copies held numbers from different ticks. Painting both means whichever frame the
 * camera catches, the digits are the same ones. */
static volatile void *gLivePaintTarget = nullptr;
static void nativeLivePaintBody(void) {
    if (nativeB3a8PanelDbg() != 9) return;
    if (!gLiveVaA || !gLiveWidth || !gLivePitch) return;
    volatile void *p = gLivePaintTarget;
    if (!p) return;
    const uint32_t x0 = 64u, x1 = 64u + 3u * 6u * 12u + 24u;
    nativeB3a8NumberAt(p, gLivePitch, x0, 320, 12, gLiveTicks % 1000u);
    nativeB3a8NumberAt(p, gLivePitch, x1, 320, 12, gKicks % 1000u);
    nativeB3a8NumberAt(p, gLivePitch, x0, 414, 12,
                       (uint32_t)(__atomic_load_n(&native_gop_gpu_offers, __ATOMIC_RELAXED) % 1000u));
    nativeB3a8NumberAt(p, gLivePitch, x1, 414, 12, gFl.presents % 1000u);
    nativeB3a8NumberAt(p, gLivePitch, x0, 508, 12, gPresentCalls % 1000u);
    nativeB3a8NumberAt(p, gLivePitch, x1, 508, 12, gFlipTries % 1000u);
    /* N315: left the client-written-off flag, right the completions the client did report. */
    /* N319: where the milliseconds of one kick go. Slots: 1 prepare_scanout, 5 the copy, 2 finishTransfer, 3 the
     * surface map, 0 the framebuffer thumbnail, 4 the rest of the submit before the copy. A number near 999 on any of
     * them is the whole frame budget in one phase, which is the only way a 120 Hz panel ends up at 1.7 fps. */
    /* N342: the CPU path's own book, on a row the clock never reaches.
     *   602  copies that retired a frame | copies refused (frame retired empty) | format the surface arrived in
     * 138 is b3a8 (0x62336138), 241 is BGRA, anything else is a surface we never learned to read. */
    /* N362: N361 answered its question - the counter kept running (56 -> 218) with RBBM_STATUS stuck at 1 and no
     * decode error, so the block is clocked and the CP is waiting on something inside a packet. These cells read the
     * packet itself, decoded straight from the ring: a TYPE7 header is opcode<<8 | count.
     *   602  opcode at the read pointer | its payload count | opcode four words earlier (the one just finished)
     *   RBBM_STATUS still matters, so it rides in the cell that carried the doorbell drop count. */
    /* N364: what the GPU driver thinks of itself. A830State: 0 idle, 1 busy, 2 done, 3 failed, 4 stopped, 5 lost,
     * 6 recovering, 7 slumber. A830Lost is written with a reason the moment the stack gives up on the block, and from
     * then on nothing completes - which is exactly a compositor blocked inside Metal with no other symptom anywhere.
     *   602  state | reason | step within the stage
     * Reason 18 is a hang, 19 a CP fault, 14 a GMU fault, 5 a timeout. */
    /* N377: the driver's own verdict comes back, because the freeze is now a GPU hang rather than a display one.
     * N376's video froze with 1 frame outstanding, no fault anywhere, and CP_IB1_REM at 331 - the command processor
     * stopped in the middle of an indirect buffer. The question that decides everything is whether the watchdog saw it:
     * A830State 5 (lost) with reason 18 (hang) means the driver gave up on the block and every later completion is
     * impossible; state 2 (done) means the stall is invisible to the driver and the watchdog itself is the bug.
     *   602  state | reason | step */
    nativeB3a8NumberAt(p, gLivePitch, x0, 602, 12, adreno830_status.state % 1000u);
    nativeB3a8NumberAt(p, gLivePitch, x1, 602, 12, adreno830_status.reason % 1000u);
    /* N371: the frame rate moves here, into the cell that always read 000 (the sampled submission time). The retired-skip
     * counter matters more right now: N370 froze with presents == offers == completions, the flip ready and 712 fence
     * waits timed out - which is what a swap that never got retired looks like from the client's side. */
    nativeB3a8NumberAt(p, gLivePitch, x1 + 3u * 6u * 12u + 24u, 602, 12, adreno830_status.step % 1000u);
    /* The pace numbers move to rows 2 and 3, which used to carry the flip operands N317 already settled. */
    nativeB3a8NumberAt(p, gLivePitch, x0, 414, 12,
                       (uint32_t)(__atomic_load_n(&native_gop_gpu_offers, __ATOMIC_RELAXED) % 1000u));
    nativeB3a8NumberAt(p, gLivePitch, x1, 414, 12, gRetOk % 1000u);
    nativeB3a8NumberAt(p, gLivePitch, x0, 508, 12, gPresentCalls % 1000u);
    nativeB3a8NumberAt(p, gLivePitch, x1, 508, 12, gRetireSkipped % 1000u);
    /* N348: touch reports, on the one cell of this row that was free. */
    nativeB3a8NumberAt(p, gLivePitch, x1 + 3u * 6u * 12u + 24u, 508, 12, pagani_touch_reports % 1000u);
    /* N322: the row that says why initproc died - namespace, the signal, and the low bits of the subcode. All
     * three stay 000 when it never happened, which is the healthy case. */
    {
        const uint32_t x2 = x1 + 3u * 6u * 12u + 24u;
        /* N367: the flip chain's books, one number per link that can break.
         *   884  frames the client could not finish (or a flip the controller refused)
         *        flip written off *10 + client declared gone
         *        consecutive failures, the count that decides the client is gone at six
         * 000 00 000 is a chain that never missed. `001 00 001` is one bad frame, nothing given up on.
         * `004 01 006` is a client declared gone: from there every frame is a CPU copy. */
        nativeB3a8NumberAt(p, gLivePitch, x0, 884, 12, gFl.failures % 1000u);
        /* N370: the middle cell now leads with gFl.ready, because `nativeFlipPresent()` returns before it counts anything
         * when the second buffer is not usable - and that looks identical to "no present was ever asked for". 100 = the
         * flip is ready, 0 = it is not, so the two causes can no longer be confused in one photograph. */
        nativeB3a8NumberAt(p, gLivePitch, x1, 884, 12,
                           (uint32_t)((gFl.ready ? 100u : 0u) + (gGpuFlipBroken ? 10u : 0u) + (gGpuClientDead ? 1u : 0u)));
        nativeB3a8NumberAt(p, gLivePitch, x2, 884, 12, gGpuRunTimeouts % 1000u);
        /* N323: the Mach exception behind that signal - type, code, subcode - on a row the clock never covers.
         * 006/000/000 means a plain `brk` (assert or os_crash); a non-zero subcode is usually a fault address. */
        /* N325: the whole 64-bit address as six groups of three digits, most significant first on the upper row,
         * so it reads the way a number is written: [2650 L][2650 M][2650 R] then [2744 L][2744 M][2744 R].
         * What killed it (006/001 = brk) moves up one row to 2556. */
        /* N332: name the process the kernel took for initproc - pid, then two characters of p_comm
         * (108 097 = "la"). The exit reason moves to 2650 so the six-group address row is freed. */
        /* N335: the flip gate instead of a dead exit record.
         *   2556  gate bits (15 = all four held) | flips the controller took | flips it refused
         *   2650  client target >> 16 | offscreen offset >> 16 | broken*100 + which buffer is on screen
         * A gate of 7 with 0/0 next to it and two different targets on 2650 is the mapping that is too
         * small - the client is drawing into the buffer the panel is already scanning. */
        /* N336: the presenter's books.
         *   2556  completions the client returned | receipts refused | frames abandoned by the watchdog
         *   2650  last completion status | how many times the client asked for work | done_seq
         * completions 0 with offers > 0 means the client never says "done": the flip gate can never open,
         * and the compositor's own WAIT_SWAP cannot retire either - which is the frozen desktop, both ends. */
        /* N339: the copy works - three frames reached the panel - so what is painted now is the side that stops.
         *   1800  offers the presenter made | presents (frames put on the panel) | completions the client returned
         *   1894  last copy in microseconds | retirements that went through | retirements skipped
         *   2556  copies made | how many times the client asked for work | how many of those timed out
         *   2650  gate bits on the last submit | client written off (1) | mode*10 + which buffer is scanned
         * offers climbing while completions stay put is a client that cannot finish a frame; waits[1] climbing
         * with them says it is the 4.8 ms budget expiring, and 2650's middle cell says whether it was then written
         * off and moved to the CPU copy. */
        nativeB3a8NumberAt(p, gLivePitch, x0, 2556, 12,
                           (uint32_t)(__atomic_load_n(&native_gop_gpu_offers, __ATOMIC_RELAXED) % 1000ull));
        nativeB3a8NumberAt(p, gLivePitch, x1, 2556, 12, gFl.presents % 1000u);
        nativeB3a8NumberAt(p, gLivePitch, x2, 2556, 12,
                           (uint32_t)(__atomic_load_n(&native_gop_gpu_completions, __ATOMIC_RELAXED) % 1000ull));
        nativeB3a8NumberAt(p, gLivePitch, x0, 2650, 12,
                           (uint32_t)(__atomic_load_n(&native_gop_wait_stats[0], __ATOMIC_RELAXED) % 1000ull));
        nativeB3a8NumberAt(p, gLivePitch, x1, 2650, 12,
                           (uint32_t)(__atomic_load_n(&native_gop_wait_stats[1], __ATOMIC_RELAXED) % 1000ull));
        nativeB3a8NumberAt(p, gLivePitch, x2, 2650, 12, gFlipGate % 1000u);
        /* N331: the psignal probe could never fire - an unhandled Mach exception becomes a signal
         * inside threadsignal(), which fills uu_siglist and builds the exit reason itself and never
         * calls psignal(). What is painted now is the trap: where the brk is, where it returns to,
         * the trap tag, and what handle_ux_exception was handed (pid, and whether p == initproc).
         *   1800  brk PC / 1e9, / 1e6 % 1e3, / 1e3 % 1e3   -> [009][305][558] = 9,305,558,xxx
         *   1894  the same split of the LR, i.e. the caller of the crashing stub
         *   1988  brk count | trap tag (ESR ISS, bit31 = ptrauth) | is-initproc*100 + pid
         *   2082  the first three characters of the process name as ASCII codes
         * A PC above 0x100000000 with an LR inside 0x100000000..0x10006C000 means the trap is in a
         * library and launchd called it - LR - 0x100000000 is then the stub offset in launchd. */
        /* N360:
         *   1800  SpringBoard pid | the pid of the last process that died to a signal | that signal
         *   1894  that process's name, first three characters as ASCII -> 067 111 109 is "Com"
         *   1988  CP read pointer | last doorbell value | doorbell writes the AHB fence dropped
         *   2082  brk count | the pid that trapped | its first character
         */
        /* N374: the GPU's own counters, because that is where the freeze now lives.
         *
         * N373 froze with 2082 = 000 000 003 - not one offer refused and not one receipt refused - so the 120 ms wait was
         * never the frame rate and shortening it changed nothing. What did happen: 140 offers, 135 completions, and then
         * the client stopped submitting altogether while SpringBoard stayed alive. The question that separates the two
         * remaining causes is whether the GPU stopped signalling or the client stopped asking, and it is exactly these
         * nine numbers:
         *   1800  submissions | fence interrupts | all interrupts
         *   1894  fence waits | waits that timed out | late wake-ups
         *   2082  faults | SMMU faults | GMU faults
         * submits climbing with fence_irqs frozen is a ring the CP stopped reading. Both frozen is a client that gave up.
         * Any fault or hang at all is the driver's own verdict and outranks both. */
        nativeB3a8NumberAt(p, gLivePitch, x0, 1800, 12, (uint32_t)(adreno830_status.submits % 1000ull));
        nativeB3a8NumberAt(p, gLivePitch, x1, 1800, 12, (uint32_t)(adreno830_status.fence_irqs % 1000ull));
        nativeB3a8NumberAt(p, gLivePitch, x2, 1800, 12, (uint32_t)(adreno830_status.irqs % 1000ull));
        nativeB3a8NumberAt(p, gLivePitch, x0, 1894, 12, (uint32_t)(adreno830_status.waits % 1000ull));
        nativeB3a8NumberAt(p, gLivePitch, x1, 1894, 12, (uint32_t)(adreno830_status.wait_timeouts % 1000ull));
        nativeB3a8NumberAt(p, gLivePitch, x2, 1894, 12, adreno830_status.hangs % 1000u);
        nativeB3a8NumberAt(p, gLivePitch, x0, 1988, 12, a830_ring_dbg_rptr % 1000u);
        nativeB3a8NumberAt(p, gLivePitch, x1, 1988, 12, a830_ring_dbg_wptr_value % 1000u);
        /* N362: what is left of the indirection buffer in front of the CP. */
        nativeB3a8NumberAt(p, gLivePitch, x2, 1988, 12, a830_cp_ib1_rem % 1000u);
        /* N373: the refusal counts, which is what the frame rate is made of.
         *   2082  offers the presenter refused | completion receipts it refused | brk traps (kept, it was never the story)
         * A refused offer means the client had not picked up the previous frame; a refused receipt means the client
         * answered one offer late. Both stall the compositor, and neither was visible on the plate before. */
        nativeB3a8NumberAt(p, gLivePitch, x0, 2082, 12, adreno830_status.faults % 1000u);
        nativeB3a8NumberAt(p, gLivePitch, x1, 2082, 12, adreno830_status.smmu_faults % 1000u);
        nativeB3a8NumberAt(p, gLivePitch, x2, 2082, 12, adreno830_status.gmu_faults % 1000u);
        /* N332: the six-group exit subcode is gone - it was the stale uu_subcode of whichever thread
         * exited, and the brk rows carry the address that matters. */
    }
}

/* N368: back to the scanned buffer only.
 *
 * N367 painted both, so that an alternating panel would not photograph as double exposure. It also wrote the buffer that
 * had just been handed to the GPU client, and N367 is the first build that reset by itself before the desktop was
 * touched - no panic text, black screen, reboot. One buffer is one writer: the plate goes where the panel is looking,
 * and whatever the client draws into the other one wipes the digits that were there.
 * The double exposure came from the swap-time probe painting digits into the buffer about to be handed over, and that
 * call is gone too (see the offer path), so a photograph reads one number again. */
/* N380: five numbers, small, painted onto whatever the panel is scanning right now. Called from the flip path, so it is
 * paid for out of the frame budget: eight-pixel digits, twenty milliseconds apart, and nothing else. */
static void nativeLiveCompact(void) {
    /* N446: same reason, and worse - this one runs every 20 ms.
     * N554: and it must not run at all while frames are flowing, whatever the hold says. */
    if (nativeHoldGate() || !nativeIdleGate()) return;
    if (!gLiveVaA || !gLiveWidth || !gLivePitch) return;
    static uint64_t last = 0;
    const uint64_t now = mach_absolute_time();
    if (last) {
        uint64_t since = 0;
        absolutetime_to_nanoseconds(now - last, &since);
        if (since < 20000000ull) return;
    }
    last = now;
    /* N381: both buffers, because guessing wrong is what happened.
     *
     * N380 painted the buffer the driver believed was on the glass, and the settings page came back perfectly clean - not
     * one digit, not even the big ones from the two-second paint. With frames flowing, the only way that happens is that
     * the guess was inverted or stale: the client was writing the buffer we called "on screen" and its frame landed on
     * top of the plate every interval. Two buffers, five small numbers, and it no longer matters which one the pipes are
     * pointed at. */
    volatile void *a = (volatile void *)gLiveVaA;
    volatile void *b = gFl.ready ? (volatile void *)gFl.vaB : nullptr;
    const uint32_t sc = 8u, x0 = 64u, x1 = 64u + 3u * 6u * sc + 24u;
    for (unsigned pass = 0; pass < 2u; ++pass) {
        volatile void *t = pass ? b : a;
        if (!t || (pass && t == a)) continue;
        nativeB3a8NumberAt(t, gLivePitch, x0, 320, sc, gLiveTicks % 1000u);
        nativeB3a8NumberAt(t, gLivePitch, x1, 320, sc, gKicks % 1000u);
        nativeB3a8NumberAt(t, gLivePitch, x0, 414, sc,
                           (uint32_t)(__atomic_load_n(&native_gop_gpu_offers, __ATOMIC_RELAXED) % 1000u));
        nativeB3a8NumberAt(t, gLivePitch, x1, 414, sc, gFl.presents % 1000u);
        nativeB3a8NumberAt(t, gLivePitch, x0, 602, sc, adreno830_status.state % 1000u);
    }
}

/* N382: two white blocks, one per buffer, so the question "are our writes on the glass at all" is answered by a
 * photograph instead of an argument.
 *
 * N381 painted the five numbers into both buffers from the flip path and the screen still came back clean - not one digit,
 * not even the big twelve-pixel ones the two-second thread draws. Either our stores never reach the memory the panel
 * scans, or the panel scans something that is not ours; the plates cannot tell the two apart, because a plate that is
 * wiped looks exactly like a plate that was never displayed. These blocks are drawn thirty times a second, unmissable, and
 * separate: the one at the top goes only into the firmware buffer, the one at y=400 only into the second buffer. */
static void nativeBannerProbe(void) {
    if (!gLiveVaA || !gLivePitch) return;
    nativeB3a8Block((volatile void *)gLiveVaA, gLivePitch, 100u, 60u, 300u, 100u, 0xffffffffu);
    if (gFl.ready && gFl.vaB)
        nativeB3a8Block((volatile void *)gFl.vaB, gLivePitch, 100u, 400u, 300u, 100u, 0xffffffffu);
}

static void nativeLivePaint(void) {
    /* N446: under the hold the heartbeat owns the top of the frame; the plate's numbers sit at y 320..602, which is
     * rows 2 to 5 of the board, so painting here erases what is being read.
     * N554: and with a client submitting, the frame that follows buries this paint anyway - so wait for the panel to stop. */
    if (nativeHoldGate() || !nativeIdleGate()) return;
    volatile void *a = (volatile void *)gLiveVaA;
    volatile void *b = gFl.ready ? (volatile void *)gFl.vaB : nullptr;
    volatile void *t = (gFl.onScreen && b) ? b : a;
    if (!t) return;
    /* N372: a photograph of a live flip is a photograph of two frames, and after a freeze the two buffers hold numbers
     * from different ticks - which is why the last several boards read as two numbers on top of each other (022 over 592)
     * exactly when the reading mattered most. So: paint the scanned buffer always, and paint the other one as well only
     * when the panel has not moved for a whole tick. In that state there is nothing to race - the client has stopped
     * submitting, which is the very condition being measured - and both buffers then carry the same digits for ever. */
    static uint32_t lastPresents = 0;
    const bool frozen = (gFl.presents == lastPresents);
    lastPresents = gFl.presents;
    /* N376: the plate thread stopped mid-frame, and it stopped before the UI did.
     *
     * N374's video is what proves it: from frame 700 onwards the digits are byte-identical while the settings list keeps
     * scrolling for another seven seconds, then the panel goes black half a second after the last live frame. The thread
     * is a bare `for(;;){ IOSleep(2000); ticks++; paint(); }` - it cannot exit - so the 36th paint never returned. The only
     * thing in there that can block without a fault is a store into the scanout while the GPU is writing memory, and the
     * one window where that is certain is while a frame is outstanding. So: wait (bounded) for the hand-off to be idle and
     * skip the tick if it never is. Two milliseconds of patience, then paint anyway - a stale plate is worse than a rare
     * collision. */
    for (unsigned i = 0; i < 8u; ++i) {
        if (__atomic_load_n(&native_gop_offer_seq, __ATOMIC_ACQUIRE) ==
            __atomic_load_n(&native_gop_done_seq, __ATOMIC_ACQUIRE)) break;
        IODelay(250);
    }
    gLivePaintTarget = t;
    nativeLivePaintBody();
    if (frozen && b && b != t) { gLivePaintTarget = b; nativeLivePaintBody(); }
}

/* N322: called from XNU the moment initproc is about to take the kernel down. Paint straight away rather than
 * waiting for the next two-second tick, because the board is the only record we get. */
/* N326: runs on the trapping thread inside sleh, before the signal is delivered. Nothing but stores. */
extern "C" int proc_selfpid(void);

/* N329: first SIGTRAP aimed at initproc; later ones only bump the counter. */
extern "C" void miro_sigtrap_src(unsigned long long ra0, unsigned long long ra1,
                                  unsigned int pid, unsigned int n0, unsigned int n1) {
    const unsigned long long kBase = 0xfffffff000000000ull;
    (void)pid;
    if (miroSrcCount != 0u) { if (miroSrcCount < 999u) { miroSrcCount = miroSrcCount + 1u; } return; }
    miroSrcCount = 1u;
    miroSrcA = (unsigned int)((ra0 - kBase) & 0xffffffffull);
    miroSrcB = (unsigned int)((ra1 - kBase) & 0xffffffffull);
    miroSrcN0 = n0;
    miroSrcN1 = n1;
}

/* N328: called from handle_ux_exception. N331: no filter - the pid and the name are the evidence
 * now, and initproc's own delivery wins the slot even if something else traps first. */
extern "C" void miro_ux_record(unsigned int isinit, unsigned int pid, unsigned int c0, unsigned int c1,
    unsigned int c2, unsigned int exc, unsigned int code) {
    const unsigned int first = (miroUxSeen == 0u) ? 1u : 0u;
    if (!first && !isinit) { return; }
    if (isinit) { if (miroUxCount < 999u) { miroUxCount = miroUxCount + 1u; } }
    else { miroUxCount = 1u; }
    miroUxSeen = 1u;
    miroUxIsInit = isinit ? 1u : 0u;
    miroUxPid = pid % 1000u;
    miroUxC0 = c0; miroUxC1 = c1; miroUxC2 = c2;
    miroUxExc = exc;
    miroUxCode = code;
}

/* N332: called from miro_brk_note (kern_proc.c), which is where a struct proc exists, so the trap
 * now carries the process that took it. */
extern "C" void miro_user_brk_record(unsigned long long pc, unsigned long long lr, unsigned int tag,
    unsigned int pid, unsigned int c0, unsigned int c1, unsigned int c2) {
    if (miroBrkSeen) { if (miroBrkCount < 999u) { miroBrkCount = miroBrkCount + 1u; } return; }
    miroBrkSeen = 1u;
    miroBrkCount = 1u;
    miroBrkPc = pc;
    miroBrkLr = lr;
    miroBrkTag = tag;
    miroBrkPid = pid % 1000u;
    miroBrkC0 = c0; miroBrkC1 = c1; miroBrkC2 = c2;
}

extern "C" void miro_initproc_exit_diag(unsigned int ns, unsigned int sig, unsigned int code,
                                       unsigned int pid, unsigned int c0, unsigned int c1, unsigned int c2) {
    miroInitExitNs = ns % 1000u;
    miroInitExitSig = sig % 1000u;
    miroInitExitCode = code % 1000u;
    miroInitPid = pid % 1000u;
    miroInitC0 = c0; miroInitC1 = c1; miroInitC2 = c2;
    nativeLivePaint();
}

static void nativeLiveThread(void *, wait_result_t) {
    for (;;) {
        IOSleep(2000);
        gLiveTicks=gLiveTicks+1;
        nativeLivePaint();
    }
}

/* N383: the blocks need a thread that is certainly running.
 *
 * N382 drew them from the vsync tick, and the answer came back "neither" - which is either the most important fact so far
 * or a thread that never fired, and those two are indistinguishable from a photograph. The live thread is proof that a
 * kernel thread here does run (its tick count climbs), so the probe moves to one of its own: twenty times a second, two
 * blocks, plus the five numbers. If nothing appears now, our stores really are not on the glass. */
static void nativeProbeThread(void *, wait_result_t) {
    for (;;) {
        IOSleep(50);
        nativeBannerProbe();
        nativeLiveCompact();
    }
}

/* The frame path is the only place that knows where the framebuffer is, so the plate learns its geometry from the first
 * paint it witnesses and the thread starts there. */
static void nativeLiveStart(void *bootVa, uint32_t pitch, uint32_t width) {
    gLiveVaA = (uint8_t *)bootVa; gLivePitch = pitch; gLiveWidth = width;
    if (gLiveOn || nativeB3a8PanelDbg() != 9) return;
    gLiveOn = 1;
    thread_t t = nullptr;
    if (kernel_thread_start(nativeLiveThread, nullptr, &t) == KERN_SUCCESS && t) thread_deallocate(t);
    { thread_t pt = nullptr; if (kernel_thread_start(nativeProbeThread, nullptr, &pt) == KERN_SUCCESS && pt) thread_deallocate(pt); }
}

/* N299: the logger this block calls is declared further down; C++ needs it here. */
extern "C" void miro_log_append(const char *);
extern "C" int native_adreno_metal_boot_line(char *, int);   /* N1001 */
/* N299 (D0): the display controller, read only - pages 7 and 8.
 *
 * The K90 port and the N271/N273 readings settled two things: the disp_cc branches must be on before any read of the
 * controller completes (an unpowered read never returns and the board resets), and INTF1 keeps counting frames while the
 * panel is fed by the loader's pipeline. This samples that counter twice a second apart and reports what the panel really
 * does. Nothing is written to the controller, and CTL/SSPP/SMMU are never read.
 *
 * N300: the first sample lands 12 s in and a second one 6 s later, and row 1 now names the step it reached (17 entered,
 * 18 FRAME_COUNT returned, 8 counters moving, 9 bus all ones, 10 counters frozen, 16 no one-second window) - a rate of 0
 * and a sample that never happened used to print the same thing. */
struct DpuProbe { uint32_t stage, teHz, fcPerSec, ar, status, pwr, tear; };
static DpuProbe gDpu = { 0, 0, 0, 0, 0, 0, 0 };
static bool gDpuStarted = false;

static void dpuProbePower(void) {
    uint32_t p = 0;
    const vm_offset_t dispcc = ml_io_map(0x0af00000u, 0x10000u);
    if (dispcc) {
        if (mdssRead(dispcc, 0x9000u) >> 31) p |= 1u;          /* 1 mdss gdsc on */
        if (!(mdssRead(dispcc, 0x80b0u) >> 31)) p |= 2u;        /* 2 mdss_ahb_clk branched */
        if (!(mdssRead(dispcc, 0x8010u) >> 31)) p |= 4u;        /* 4 mdss_mdp_clk branched */
    }
    gDpu.pwr = p;
}

static void dpuProbeSample(void) {
    if (!gMdssBase) return;
    const uint32_t intf = kMdssMdp + 0x34000u + 0x1000u;        /* INTF1 */
    gDpu.stage = 17;                                            /* N300: entered, about to read the counters */
    uint32_t fc0 = mdssRead(gMdssBase, intf + 0xacu);
    gDpu.stage = 18;                                            /* N300: FRAME_COUNT read returned at all */
    uint32_t ic0 = mdssRead(gMdssBase, intf + 0x298u);
    const uint64_t t0 = mach_absolute_time();
    IOSleep(1000);
    uint32_t fc1 = mdssRead(gMdssBase, intf + 0xacu);
    uint32_t ic1 = mdssRead(gMdssBase, intf + 0x298u);
    uint64_t ns = 0;
    absolutetime_to_nanoseconds(mach_absolute_time() - t0, &ns);
    if (ns < 1000000ull) { gDpu.stage = 16; return; }
    gDpu.fcPerSec = (uint32_t)(((uint64_t)(uint32_t)(fc1 - fc0) * 1000000000ull) / ns);
    /* D0 v2: 0x298 is a read pointer - frame in [31:16], line in [15:0]. TE is the frame field's delta; the whole word's
     * delta was the line field rolling, which is what printed 937. */
    const uint32_t rp0 = (ic0 >> 16) & 0xffffu, rp1 = (ic1 >> 16) & 0xffffu;
    gDpu.teHz = (uint32_t)(((uint64_t)((rp1 - rp0) & 0xffffu) * 1000000000ull) / ns);
    gDpu.ar = mdssRead(gMdssBase, intf + 0x2b4u);               /* D0 v2: keep bit31 (on/off) and the low 16 */
    gDpu.status = mdssRead(gMdssBase, intf + 0x26cu) & 0xffu;   /* D0 v2: STATUS is 0x26C, not TIMING_ENGINE_EN */
    gDpu.tear = mdssRead(gMdssBase, intf + 0x284u) & 0xffu;     /* D0 v2: TEAR_CHECK */
    /* N300: zero frames and "never sampled" used to print the same number, so say which this is. */
    if (fc0 == 0xffffffffu && fc1 == 0xffffffffu) gDpu.stage = 9;    /* the bus answers all ones: nothing clocked */
    else if (fc1 == fc0 && ic1 == ic0) gDpu.stage = 10;              /* read fine, and neither counter moved */
    else gDpu.stage = 8;
    {char line[112];
     snprintf(line, sizeof line, "DpuProbe: safe sample TE=%uHz FC=%u/s AR=%08x ST=%u TC=%u PWR=%u",
              gDpu.teHz, gDpu.fcPerSec, gDpu.ar, gDpu.status, gDpu.tear, gDpu.pwr);
     miro_log_append(line);}
}

/* N392: the boot stops right after the SpringBoard load line and the console is the only channel left. Every five
 * seconds this prints what the Data volume and the userland are doing, so the last still screen says whether the data
 * disk is being written at all (w stays 0 = nothing is initialising it) and which of launchd / SpringBoard /
 * backboardd still exists (0 = gone). */
extern "C" void native_ram_block_persist_state(uint32_t *, uint64_t *, uint64_t *, uint64_t *, uint64_t *);

static void nativeDiagThread(void *, wait_result_t) {
    uint64_t lastPresents = 0;
    for (unsigned tick = 1; ; ++tick) {
        IOSleep(5000);
        uint32_t state = 0; uint64_t pages = 0, present = 0, writes = 0, errors = 0;
        native_ram_block_persist_state(&state, &pages, &present, &writes, &errors);
        const uint64_t puts = gFl.presents;
        char line[128];
        snprintf(line, sizeof line, "MIROFPS t=%u p=%llu d=%llu s=%u w=%llu\n",
                 tick * 5u, puts, puts - lastPresents, state, writes);
        lastPresents = puts;
        miro_log_append(line);
        {   /* N997: the GPU hand-off and the addon staging, so a console-only round says which gate is shut. */
            extern volatile uint64_t native_gop_gpu_offers, native_gop_gpu_completions, native_gop_gpu_failures;
            extern volatile int native_gpu_addon_stage, native_gpu_addon_status, native_gpu_addon2_stage, native_gpu_addon2_status;
            extern volatile int native_gpu_addon3_stage, native_gpu_addon3_status, native_gpu_addon_files;
            char ga[128];
            snprintf(ga, sizeof ga, "MIROGA t=%u off=%llu comp=%llu fail=%llu files=%d ga=%d/%d g2=%d/%d g3=%d/%d ap=%u bb=%u",
                     tick * 5u, (unsigned long long)native_gop_gpu_offers, (unsigned long long)native_gop_gpu_completions,
                     (unsigned long long)native_gop_gpu_failures, native_gpu_addon_files,
                     native_gpu_addon_stage, native_gpu_addon_status, native_gpu_addon2_stage, native_gpu_addon2_status,
                     native_gpu_addon3_stage, native_gpu_addon3_status,
                     miro_proc_lookup("adrenoprobed"), miro_proc_lookup("backboardd"));
            miro_log_append(ga);
            /* N1001 removed: the Adreno-diag read from this thread made the kernel die before the log opened. */
        }
        IOLog("[XNU] MIRODIAG t=%u s=%u p=%llu pr=%llu w=%llu e=%llu ld=%u sb=%u bb=%u\n",
              tick * 5u, state, pages, present, writes, errors,
              miro_proc_lookup("launchd"), miro_proc_lookup("SpringBoard"), miro_proc_lookup("backboardd"));
    }
}

static void nativeDiagStart(void) {
    static bool started = false;
    if (started) return;
    started = true;
    thread_t t = nullptr;
    if (kernel_thread_start(nativeDiagThread, nullptr, &t) == KERN_SUCCESS && t) thread_deallocate(t);
}

static void dpuProbeThread(void *, wait_result_t) {
    IOSleep(12000);                                             /* N300: was 150 s - the answer has to be readable */
    dpuProbeSample();
    IOSleep(6000);
    dpuProbeSample();                                           /* a second look, so one stall cannot pose as the rate */
    thread_terminate(current_thread());
}

static void dpuProbeStart(bool powerOnly) {
    if (gDpuStarted) return;
    gDpuStarted = true;
    dpuProbePower();
    if (powerOnly) { gDpu.stage = 9; return; }                   /* page 8: domains alone, MDSS untouched */
    mdssProbe();                                                /* clocks on, controller readable */
    gDpu.stage = gMdss.stage;
    if (gMdss.stage != 7) return;
    thread_t t = nullptr;
    if (kernel_thread_start(dpuProbeThread, nullptr, &t) == KERN_SUCCESS && t) thread_deallocate(t);
}

static void nativeDpuPaint(void *dstv, uint32_t dstPitch, uint32_t width, bool powerOnly) {
    dpuProbeStart(powerOnly);
    const uint32_t dx = (width > kProbePlateW) ? ((width - kProbePlateW) / 2u) : kProbeDxFallback;
    volatile void *dst = (volatile uint8_t *)dstv + (uint64_t)dx * 4u;
    nativeB3a8Number(dst, dstPitch, 2630, 12, gDpu.stage % 1000u);
    nativeB3a8Number(dst, dstPitch, 2724, 12, gDpu.teHz % 1000u);
    nativeB3a8Number(dst, dstPitch, 2818, 12, gDpu.fcPerSec % 1000u);
    /* D0 v2: row 4 is autorefresh as one number - hundreds digit on/off, last two frames per TE. */
    nativeB3a8Number(dst, dstPitch, 2912, 12,
                     ((gDpu.ar >> 31) & 1u) * 100u + (gDpu.ar & 0xffffu) % 100u);
    nativeB3a8Number(dst, dstPitch, 3006, 12, gDpu.status % 1000u);
    nativeB3a8Number(dst, dstPitch, 3100, 12, gDpu.tear % 1000u);
}

/* N312: both buffers. With the flip on, nativeFlipDst() names the buffer that is NOT on the panel, so a frozen screen
 * carried no numbers at all - the one state where they matter most. Two six-number plates cost nothing. */
static void nativeB3a8ProbePaint(void *dst,uint32_t dstPitch,uint32_t width);
static void nativeB3a8ProbePaintBoth(uint32_t pitch,uint32_t width,void *bootVa) {
    if(bootVa) nativeLiveStart(bootVa,pitch,width);
    if(bootVa) nativeB3a8ProbePaint(bootVa,pitch,width);
    if(gFl.vaB && gFl.vaB!=(uint8_t *)bootVa) nativeB3a8ProbePaint(gFl.vaB,pitch,width);
}

static void nativeB3a8ProbePaint(void *dst,uint32_t dstPitch,uint32_t width) {
    if(nativeB3a8PanelDbg()==9) {nativeMdssTestPaint(dst,dstPitch,width);return;}  /* N300: flip test page */
    if(nativeB3a8PanelDbg()==2) {nativeB3a8WifiPaint(dst,dstPitch,width);return;}
    if(nativeB3a8PanelDbg()==3) {nativeB3a8FramePaint(dst,dstPitch,width);return;}
    if(nativeB3a8PanelDbg()==4) {nativeMdssPaint(dst,dstPitch,width);return;}
    if(nativeB3a8PanelDbg()==5) {nativeMdssFlipPaint(dst,dstPitch,width);return;}
    if(nativeB3a8PanelDbg()==6) {nativeMdssTestPaint(dst,dstPitch,width);return;}
    if(nativeB3a8PanelDbg()==7) {nativeDpuPaint(dst,dstPitch,width,false);return;}
    if(nativeB3a8PanelDbg()==8) {nativeDpuPaint(dst,dstPitch,width,true);return;}
    /* Six numbers from PaganiWifi, so one photograph replaces a log we cannot read. They sit in the panel's bottom strip
     * (rows 2630 and down) because the console renderer only maps the first 2666 of the 3200 lines: while the boot log still
     * covers the screen these six stay visible under it, which is what makes a slow boot readable at all.
     *   1  the last step reached
     *   2  that step's error, zero for none
     *   3  N206: PCS_STATUS1, the PHY's own status word. Bit 6 (0x40) stays set until the PHY is out of reset and configured,
     *      so anything from 64 up reads as "the PHY is not ready"; the vendor's own log prints "PHY is ready!" 2.4 ms after
     *      the link enable, so a number with bit 6 clear means the PHY is up and the fault is past it
     *   4  N205: 10 + the LTSSM state PARF 0x1b0 ended on, measured over a four-second watch taken AFTER the state machine was
     *      taken down and brought back up. 10 = never left detect, 11 = back on Detect.Active, 26 = L0
     *   5  N208: 100 + the LOWEST state that same watch saw, taken after PERST# was asserted at the card for 50 ms and
     *      released. 100 = the field dropped to Detect.Quiet when the card was reset, so the card reaches the controller;
     *      101 = it never left Detect.Active even then, so nothing on the card side moves the state machine
     *   N218: drawn at 12 instead of 9 (a third larger) — 94 rows apart is what the unmapped strip below the
     *   console's 2666 lines allows, and 8*12 = 96 barely overlaps the next row rather than colliding with it.
     *   6  N206: PHY 0x440, the power-down / reference-clock-driver word as it stands. 3 is what the vendor leaves during a
     *      working link, 0 is test power-down and hard-resets this phone whenever it is written. 3 here means the PHY was not
     *      left powered down by the sequence */
    uint32_t step=0,err=0,ltssm=0,elbiLtssm=0,smStart=0,pads=0;   /* 4 and 5 now carry the two LTSSM masks (N202) */
    __asm__ volatile("dmb sy" ::: "memory");
    int32_t s0=__atomic_load_n(&pagani_wifi_status[0],__ATOMIC_RELAXED);
    int32_t s1=__atomic_load_n(&pagani_wifi_status[1],__ATOMIC_RELAXED);
    int32_t s7=__atomic_load_n(&pagani_wifi_status[7],__ATOMIC_RELAXED);
    int32_t s8=__atomic_load_n(&pagani_wifi_status[8],__ATOMIC_RELAXED);
    int32_t s31=__atomic_load_n(&pagani_wifi_status[31],__ATOMIC_RELAXED);
    int32_t s30=__atomic_load_n(&pagani_wifi_status[30],__ATOMIC_RELAXED);
    step=(uint32_t)(s0<0?-s0:s0);
    err=(uint32_t)(s1<0?-s1:s1);
    ltssm=(uint32_t)(s7<0?-s7:s7)&0x7ffu;          // N217: 700 = the reference clock was voted, 7nn = it was not
                                                   // (was PCS_STATUS1 & 0x7f in N206, then the MX level in N216)
    elbiLtssm=(uint32_t)(s30<0?-s30:s30);          // 10 + the state the watch ended on (no mask: 10..73)
    smStart=(uint32_t)(s31<0?-s31:s31);            // 100 + the highest state it saw (100..163)
    pads=(uint32_t)(s8<0?-s8:s8)&0x7ffu;           // N215: 900 = command DB read, 91x = the class of its failure
                                                    // (was PHY 0x440 in N206; the &7 there ate the two high digits)
    /* N220: the six sat against the panel's curved left edge, which eats the first digit of the last number. Draw them
     * a fixed distance in from that edge instead; the row pitch is untouched, so they stay inside the strip the console
     * does not map. */
    /* N241: one snapshot of the hand-off's counters per frame, so the six numbers describe the same instant. */
    uint64_t gpuStats[10]={};
    native_gpu_debug_stats(gpuStats);
    const uint32_t dx=(width>kProbePlateW)?((width-kProbePlateW)/2u):kProbeDxFallback;
    uint8_t *rows=static_cast<uint8_t *>(dst)+dx*4u;
    /* N235: the six rows now answer why nothing uses the GPU rather than what the GPU is doing. Driver, presenter and
     * the addon's forty-seven file writes are all settled, and the one thing left is that no process ever runs the Metal
     * path. Rows 1 and 2 are the two union mounts the addon asks for at boot: the plugin bundle into LaunchDaemons' sibling
     * /System/Library/Extensions, and the addon's own launchd plists (which repoint bluetoothd and iomfb_fdr_loader at
     * adrenoprobed) into /System/Library/LaunchDaemons. 500 on both means launchd can see the job and Metal can see the
     * bundle; anything else says which mount stopped and with what error. */
    /* N237: the plugin loads now (N236: 13 connections, 37 markers), so the six rows move on to how far into that
     * load it got and whether any work reached the ring. Row 1 is the newest marker, low twelve bits: 0x5f0/0x5f1 the
     * bridge self-test passed/failed, 0x6f0/0x6f1 the frontend checks, 0x6800/0x6801 the Turnip library path and its
     * R_OK, 0x6e0x the framebuffer-branch writes, 0x6700/0x6701/0x6702 serveScanout entered/probed/opening. */
    /* N238: sheng-fb-gpu is 1 again, now that the plugin really loads, and the six rows follow the hand-off itself:
     * [0] frames the presenter offered and the client took, [1] completions it returned, [2] submissions the ring
     * accepted, and the newest marker split over rows 4 and 6 so it can be read past 999. */
    /* N239: row 1 is backboardd's own connection count - the render server is the only process whose Metal use matters for
     * composition, and 0 means the plugin was never loaded into it at all, whatever the other processes did. */
    /* N240: the scanout client's steps, family by family. Row 1 counts open()'s six steps (6 = one attempt went all the way
     * to the presenter, 12 = two attempts, 4/5 = it stopped at mapScanout), row 2 the first wait, row 3 a frame offered,
     * row 4 the GPU copy returning. Zero on row 3 with a full row 1 means the client is ready and simply never gets a frame,
     * which is the presenter's side, not the plugin's. */
    /* N241: the client's six open steps all ran and its first wait was taken but no frame ever arrived (N240: 6/1/0/0),
     * so the question moved to this side. Row 1 is nativeNoOfferCount: submits where the surface did not have the exact
     * geometry the hand-off needs (sw==width, sh==height, stride==width*4), which is the one way an offer is never even
     * attempted. Rows 2-4 are the hand-off's own counters - offers attempted, refused, frames that fell back to CPU -
     * and row 6 the presenter's accepted offers, which is the number the client would have seen. */
        /* N242: row 1 is the framebuffer-branch patch's verdict, low byte of its marker: 66 = the branch is a NOP now, so the
     * render server chose its plain 8-bit framebuffer; 65 = the site holds a different instruction on this build; 64 =
     * unreadable; 80..87 = the protect/write steps failed; 0 = the patch was never attempted. N241 showed every frame
     * refused before an offer (row 1 climbed while offers, refusals, fallbacks, status and accepted all stayed 0), which is
     * the geometry test failing - and 8 bytes per pixel is the reason it can. */
        /* N244: row 1 is the offers the hand-off actually attempted. It has been 0 on every build so far, because the geometry test
     * only ever described a BGRA surface and this compositor hands over the two-plane one. With sheng-fb-gpu-b3=1 the two-plane
     * frame is offered as NGP_B3A8 and the client scales it (GpuScanoutPresenter.h: kFormatB3A8 -> scale()). */
        /* N246: row 1 is the first character of the last frame's surface format code, row 2 the last character, row 3 its plane
     * count. 'b'+'8'+2 is the two-plane surface the hand-off serves; 'B'+'A'+0 or '&'+'A'+1 the plain BGRA one; anything else is
     * a format no path here describes, and every such frame is dropped (row 4 counts them). */
    nativeB3a8Number(rows,dstPitch,2630,12,(uint32_t)((__atomic_load_n(&nativeLastFmt,__ATOMIC_RELAXED)>>24)&0xffu));
    /* N228: row 2 is the GPU bring-up stage and row 6 the accepted-submission count, while the overlay's own "GPU RUN"
     * row is not reaching the panel at all. Stage 10 is S10 done, i.e. the whole stack came up; a smaller number is the
     * stage it stopped in. The submission count on its own would not settle it - the desktop is composed by CPU here
     * (sheng-fb-gpu=0), so a healthy driver can legitimately sit at zero submissions - but read together they separate
     * "never came up" from "up and idle" from "up and working". */
    /* N235: the daemons union. Stage 1 = /private/var/ngpu/daemons missing, 2 = the mount refused, 3/4 = a lookup
     * through the union failed afterwards, 5 with 00 = launchd sees org.blu-sharky.adrenoprobed.plist and launchd is the
     * only suspect left. */
    /* N237: submissions the driver accepted since boot (adreno830_cpu_hint). Non-zero is the only proof that the GPU
     * is actually executing work rather than merely being reachable; it counts jobs the ring took, not frames shown. */
    /* N239: markers from the 0x6700 range - the scanout client's own steps. Zero means the render server never reached
     * serveScanout, which is why the presenter has nobody to hand frames to. */
        /* N242: row 2 keeps nativeNoOfferCount from N241. It should stop climbing once the surface is 4 bytes per pixel. */
        /* N243: row 2 is the bytes per row over the surface width, times ten: 040 = four bytes a pixel (what the hand-off needs),
     * 080 = eight (the RGhA surface it refuses). 000 means no frame was recorded yet. */
        /* N244: row 2 is completions the client returned - frames the GPU copied and handed back. */
        nativeB3a8Number(rows,dstPitch,2724,12,(uint32_t)(__atomic_load_n(&nativeLastFmt,__ATOMIC_RELAXED)&0xffu));
    /* N230: row 3 is the GPU hand-off state, not PARF 0x1b0 any more. 17 = the argument was read and the presenter was
     * created, so the missing piece is on the userspace side (nothing ever submits); 16 = the argument was read but the
     * presenter never came up; 0 = the argument never arrived at all. 0x1b0 has said 0x101 on every build for a day and
     * is settled, so the row is worth more here. */
    /* N231: row 3 is the newest progress marker the Metal plugin sent (low twelve bits): 1520/1521 = bridge self-test
     * passed/failed, 1776/1777 = frontend checks passed/failed, 1792..1794 = serveScanout entered/probed/opening,
     * 0 = the plugin never reached the scanout stage at all. The hand-off value that was here is settled (17). */
    /* N232: rows 3 and 6 are the two counters that say whether the Metal plugin ever ran: every accelerator open it made,
     * and every progress marker it sent. Both zero means it was never loaded in this boot; an open with no marker means it
     * loaded and stopped before the first step; markers with no scanout marker means it stopped inside the checks. */
    /* N234: the GPU addon's own counters, straight from kern_exec.c. Row 3 packs files written (hundreds) and files already
     * equal (units): 505 = all five written fresh, 005 = all five already there. Row 6 packs failures (hundreds) and files
     * found in the addon (units): 005 = five files, none refused. A non-zero failure count means the plugin never reached
     * /private/var/ngpu, which is why nothing ever opened the accelerator. */
    /* N235: reads of the MetalPluginName property - the step a process takes just before it loads the plugin bundle.
     * Zero here means Metal discovery never started in this boot, so the fault is upstream of both the plugin and the
     * daemon, in whatever decides the render server should use Metal. */
    /* N237: the plugin's own connections (13 on N236, so the loader path is proven). */
        /* N242: row 3 is the offers the hand-off actually attempted, the number that was stuck at 0. */
        /* N243: row 3 is the surface width in hundreds: 014 = 1440, which is the panel (sheng-fb-geometry=1440x3200). */
        /* N244: row 3 is the last copy's result code (GpuScanoutPresenter.h): 0 ok, 1 bad frame, 2 bad scanout, 3 no resource,
     * 4 the GPU refused the command buffer, 5 the plane-1 bounds check in scale(), 6 a format that reached no branch. */
        nativeB3a8Number(rows,dstPitch,2818,12,(uint32_t)__atomic_load_n(&nativeLastPlanes,__ATOMIC_RELAXED));
    /* N235: accelerator opens that were not the Adreno plugin's (the original IOGPU library asks with another type and
     * is refused). Non-zero means a client did reach the accelerator but by the IOGPU route, which this driver does not
     * serve - that is a different fault from "nothing looked at all". */
    /* N237: markers the plugin has sent in total (37 on N236). Rising while row 1 stays put means new processes load the
     * plugin and stop at the same place; rising while row 1 climbs means what loads keeps getting further. */
        /* N242: row 4 is refusals - an offer turned away because the previous frame is still in the client's hands. */
        /* N243: row 4 is the surface height in hundreds: 032 = 3200. */
        /* N244: row 4 is fallbacks - frames the client could not serve, which hand the swap back to the CPU copy. */
        /* N246: row 4 is frames dropped because no path here describes their format. This is the number that explains a desktop
     * that flickers while applications do not. */
    nativeB3a8Number(rows,dstPitch,2912,12,(uint32_t)(__atomic_load_n(&nativeFmtDrops,__ATOMIC_RELAXED)%1000u));
    /* N235: the plugin's own connections (kept from N232: zero on every build so far). */
    /* N237: the bring-up stage (15 = RUNNING). A value other than 15 here would mean the driver fell back out of
     * running after the plugin started talking to it. */
        /* N242: row 5 is completions the client returned (native_gop_gpu_completions): a frame the GPU copied and handed back.
     * Non-zero here alongside row 3 is the hand-off actually working. */
        /* N243: row 5 keeps nativeNoOfferCount: it should stop climbing once a frame passes the geometry test. */
    /* N246: row 5 is offers attempted and row 6 completions, so a format change can be told apart from a copy failure. */
    nativeB3a8Number(rows,dstPitch,3006,12,(uint32_t)(gpuStats[0]%1000u));
    /* N235: progress markers from the plugin (kept from N232). */
    /* N237: accelerator opens refused for not being the plugin's type (the IOGPU route). */
    /* N238: thousands of the newest marker. 1 = 0x5f0/0x6f0 class (self-test, frontend), 1.5-1.8 = the Turnip and
     * framebuffer steps, 1.79x = serveScanout entered, 2.63x = the 0x6700 scanout range. */
    /* N240: total markers, to show at a glance that the counters above are live (it was 37 when the plugin first loaded). */
        /* N242: row 6 is the last hand-off failure's IOReturn, the code that says why an offer was turned down. */
        /* N243: row 6 is offers actually attempted - the number that has never left 0. */
        /* N244: row 6 is the handed-over surface width in hundreds. The two-plane surface is not panel-sized by nature; the client
     * scales it, and 014 = 1440 would mean it happens to match. */
        nativeB3a8Number(rows,dstPitch,3100,12,(uint32_t)(gpuStats[2]%1000u));
    /* N228: rows 2 and 6 no longer carry these two readings, but they are still computed so the frame-to-frame work
     * stays the same; a bare use keeps -Wunused-but-set-variable quiet. */
    (void)err; (void)pads; (void)ltssm; (void)step; (void)elbiLtssm; (void)smStart;
    (void)native_gpu_addon_stage; (void)native_gpu_addon_status;
    (void)native_gpu_addon2_stage; (void)native_gpu_addon2_status;
    (void)native_adreno_name_reads;
}
static void nativeB3a8BrtRate(volatile void *dst,uint32_t dstPitch,uint32_t width) {    /* Ten rows, one question each, photographed in one shot. Row 0 is the cost of a CPU frame (white, 4 ms a
     * block). Rows 1-4 are the hand-off itself: green offers out, blue completions back, red refusals, cyan waits
     * by the client (256 a block, so the row stops saturating after a few seconds of activity). Row 5 is the display driver keeping the picture with its own copy (magenta, one
     * a fallback), row 6 what the client costs per frame (2 ms a block). Row 7 is the set of completion
     * codes the client has answered with since boot: six fixed slots for codes 1..6, green when that code has been
     * seen, dark when it has not. Row 8 is the last code in binary: four slots, green for 1 and dark for 0, plus a
     * fifth slot filled when the code is larger than 15 (the watchdog's abort is one of those). Row 9 is what a CPU
     * copy of the last such frame cost (4 ms a block), with the source-cache marker at its right end. */
    /* COLOSSUS: a reading that survives a photo taken at an angle through a coloured room. The ten thin rows
     * above need a steady hand and a good lens; these two shapes need neither.
     *   square at (0,840) 300x300   colour = the last completion code (black: 0, no refusal)
     *   six 150x150 slots at y=1170, 160 apart   green = that code has been reported since boot
     * Codes: 1 not ready, 2 bad frame, 3 no pipeline, 4 the GPU refused the command, 5 plane-1 geometry,
     * 6 no format branch; white = a code above 15 (the watchdog's abort). */
    {
        uint64_t big[10]={0,0,0,0,0,0,0,0,0,0};
        if(native_gpu_debug_stats)native_gpu_debug_stats(big);
        const uint32_t last=(uint32_t)big[6],seen=(uint32_t)big[7];
        /* 0.5 s of liveness: a stamp this recent means that cause is happening now, not at boot. */
        uint64_t nowNs=0;absolutetime_to_nanoseconds(mach_absolute_time(),&nowNs);
        const uint64_t staleNs=500ull*1000ull*1000ull;
        const bool recentFallback=big[9] && nowNs>big[9] && nowNs-big[9]<staleNs;
        const bool recentSkip=big[8] && nowNs>big[8] && nowNs-big[8]<staleNs;
        const uint64_t noOffer=__atomic_load_n(&nativeNoOfferNs,__ATOMIC_RELAXED);
        const bool recentNoOffer=noOffer && nowNs>noOffer && nowNs-noOffer<staleNs;
        const uint64_t refuseNs=__atomic_load_n(&nativeRefuseNs,__ATOMIC_RELAXED);
        const bool recentRefuse=refuseNs && nowNs>refuseNs && nowNs-refuseNs<staleNs;
        uint32_t colour=0xff000000u;
        if(last>15u)colour=0xffffffffu;
        else if(last==1u)colour=0xffff0000u;
        else if(last==2u)colour=0xffffff00u;
        else if(last==3u)colour=0xff0000ffu;
        else if(last==4u)colour=0xffff8000u;
        else if(last==5u)colour=0xff00ffffu;
        else if(last==6u)colour=0xffff00ffu;
        nativeB3a8Block(dst,dstPitch,0,840,260,260,colour);
        nativeB3a8Block(dst,dstPitch,280,840,260,260,recentFallback?0xffff0000u:0xff303030u);
        nativeB3a8Block(dst,dstPitch,560,840,260,260,recentSkip?0xffffff00u:0xff303030u);
        nativeB3a8Block(dst,dstPitch,840,840,260,260,recentNoOffer?0xff00ffffu:0xff303030u);
        nativeB3a8Block(dst,dstPitch,1120,840,260,260,recentRefuse?0xffff0000u:0xff303030u);
        for(unsigned code=1;code<=6u;code++)
            nativeB3a8Block(dst,dstPitch,(code-1u)*160u,1170,150,150,(seen>>code)&1u?0xff00ff00u:0xff303030u);
        /* Two bars, 40 px a count: cyan = frames with no format to offer, magenta = frames the client lost.
         * Comparing their lengths says which of the two the CPU copies come from. */
        {
            /* Four steps, not a proportional bar: a count of 64 used to wrap to 0 in the mask and read as "none".
             * The lengths are 0 / 25% / 50% / 75% / 100% of the panel, so the gauge cannot be misread. */
            const uint32_t noOffer=(uint32_t)__atomic_load_n(&nativeNoOfferCount,__ATOMIC_RELAXED);
            const uint32_t fbs=(uint32_t)big[3];
            const uint32_t step[5]={(uint32_t)width,(uint32_t)(width/4u*3u),(uint32_t)(width/2u),(uint32_t)(width/4u),0};
            const uint32_t noLen=step[noOffer==0?4:(noOffer<4?3:(noOffer<16?2:(noOffer<64?1:0)))];
            const uint32_t fbLen=step[fbs==0?4:(fbs<4?3:(fbs<16?2:(fbs<64?1:0)))];
            nativeB3a8Block(dst,dstPitch,0,1360,width,60,0xff202020u);
            nativeB3a8Block(dst,dstPitch,0,1440,width,60,0xff202020u);
            const uint32_t refs=(uint32_t)__atomic_load_n(&nativeRefuseCount,__ATOMIC_RELAXED);
            const uint32_t refLen=step[refs==0?4:(refs<4?3:(refs<16?2:(refs<64?1:0)))];
            nativeB3a8Block(dst,dstPitch,0,1520,width,60,0xff202020u);
            if(noLen)nativeB3a8Block(dst,dstPitch,0,1360,noLen,60,0xff00ffffu);
            if(fbLen)nativeB3a8Block(dst,dstPitch,0,1440,fbLen,60,0xffff00ffu);
            if(refLen)nativeB3a8Block(dst,dstPitch,0,1520,refLen,60,0xffff8000u);
        }
    }
    /* Four numbers, low on the panel where nothing else is drawn, big enough to read from a photograph taken at an
     * angle in a coloured room:
     *   y=1560  frames the compositor submitted in the last second     (0..999)
     *   y=1700  frames the CPU copy had to serve in the last second    (0..999)
     *   y=1840  frames dropped instead of copied (since boot)          (0..999)
     *   y=1980  the client's own cost for the last frame, in ms        (0..999)
     * The first two together decide where the wall is: if the compositor is only submitting twenty frames a second,
     * no amount of hand-off work can make the scrolling smoother, and the work belongs somewhere else entirely. */
    {
        uint64_t rs[10]={0,0,0,0,0,0,0,0,0,0};
        if(native_gpu_debug_stats)native_gpu_debug_stats(rs);
        const uint32_t offerRate=__atomic_load_n(&nativeRateOfferRate,__ATOMIC_RELAXED);
        const uint32_t cpuRate=__atomic_load_n(&nativeRateCpuRate,__ATOMIC_RELAXED);
        const uint32_t skips=__atomic_load_n(&nativeRateSkipCount,__ATOMIC_RELAXED);
        const uint64_t svc=__atomic_load_n(&nativeB3a8GpuServiceNs,__ATOMIC_RELAXED);
        nativeB3a8Number(dst,dstPitch,1560u,20u,offerRate);
        nativeB3a8Number(dst,dstPitch,1700u,20u,cpuRate);
        nativeB3a8Number(dst,dstPitch,1840u,20u,skips);
        nativeB3a8Number(dst,dstPitch,1980u,20u,(uint32_t)(svc/1000000ull));
        {   /* A red tick under the first number when the GPU completed a frame in the last half second: the number
             * above it is meaningless without it, since a client that never answers submits nothing to measure. */
            const uint64_t last=__atomic_load_n(&nativeLastGpuDoneNs,__ATOMIC_RELAXED);
            uint64_t nowNs=0;absolutetime_to_nanoseconds(mach_absolute_time(),&nowNs);
            if(last && nowNs>last && nowNs-last<500000000ull)
                nativeB3a8Block(dst,dstPitch,0,1620u,width,16,0xffff0000u);
        }
    }
    const uint32_t rowH=60,top=150,step=rowH+8u,gap=110;
    for(unsigned row=0;row<10u;row++)nativeB3a8Block(dst,dstPitch,0,top+row*step,width,rowH,0xff000000u);
    uint64_t st[10]={0,0,0,0,0,0,0,0,0,0};
    if(native_gpu_debug_stats)native_gpu_debug_stats(st);
    const uint64_t ns=__atomic_load_n(&nativeB3a8CopyNs,__ATOMIC_RELAXED);
    {
        // Row 0: the period between two frames the GPU finished, 4 ms a block. 4 blocks is 60 Hz, 2 is 120 Hz.
        const uint64_t period=__atomic_load_n(&nativeB3a8GpuPeriodNs,__ATOMIC_RELAXED);
        const uint32_t blocks=(uint32_t)(period/4000000ull);
        for(uint32_t i=0;i<blocks && i<17u;i++)nativeB3a8Block(dst,dstPitch,i*80u,top,56,rowH,0xffffffffu);
    }
    {
        const uint32_t counts[4]={(uint32_t)(st[0]/256ull),(uint32_t)(st[2]/256ull),(uint32_t)(st[1]/256ull),(uint32_t)(st[4]/256ull)};
        const uint32_t colours[4]={0xff00ff00u,0xff0000ffu,0xffff0000u,0xff00ffffu};
        for(unsigned r=0;r<4u;r++)
            for(uint32_t i=0;i<counts[r] && i<12u;i++)
                nativeB3a8Block(dst,dstPitch,i*gap,top+(1u+r)*step,64,rowH,colours[r]);
    }
    for(uint32_t i=0;i<(uint32_t)(st[3]&15ull);i++)
        nativeB3a8Block(dst,dstPitch,i*gap,top+5u*step,64,rowH,0xffff00ffu);
    /* Row 6: what the client costs for one frame, from offer to completion, 2 ms a block. Two blocks is a frame at
     * 60 Hz with room to spare; nine is one panel interval; seventeen (the end of the row) is 34 ms, which cannot
     * keep 60 Hz no matter what the compositor does. */
    {
        const uint64_t svc=__atomic_load_n(&nativeB3a8GpuServiceNs,__ATOMIC_RELAXED);
        const uint32_t blocks=(uint32_t)(svc/2000000ull);
        for(uint32_t i=0;i<blocks && i<12u;i++)
            nativeB3a8Block(dst,dstPitch,i*gap,top+6u*step,64,rowH,0xff0080ffu);
    }
    {
        const uint32_t seen=(uint32_t)st[7];
        for(unsigned code=1;code<=6u;code++)
            nativeB3a8Block(dst,dstPitch,(code-1u)*gap,top+7u*step,64,rowH,(seen>>code)&1u?0xff00ff00u:0xff303030u);
    }
    {
        const uint32_t last=(uint32_t)st[6];
        for(unsigned bit=0;bit<4u;bit++)
            nativeB3a8Block(dst,dstPitch,bit*90u,top+8u*step,56,rowH,(last>>bit)&1u?0xff00ff00u:0xff303030u);
        if(last>15u)nativeB3a8Block(dst,dstPitch,4u*90u,top+8u*step,56,rowH,0xff00ffffu);
    }
    {
        // Row 9: what a CPU copy of this frame would have cost, 4 ms a block (the number row 0 used to carry).
        const uint32_t blocks=(uint32_t)(ns/4000000ull);
        for(uint32_t i=0;i<blocks && i<17u;i++)nativeB3a8Block(dst,dstPitch,i*80u,top+9u*step,56,rowH,0xffc0c0c0u);
        if(nativeSrcCached)nativeB3a8Block(dst,dstPitch,width-40u,top+9u*step,32,rowH,0xff00ffffu);
    }
}
static void nativeB3a8BrtMarks(volatile void *dst,uint32_t dstPitch,uint32_t width) {
    if(nativeB3a8BrtMode()==2) {nativeB3a8BrtRate(dst,dstPitch,width);return;}
    const int stage=__atomic_load_n(&pagani_panel_stage,__ATOMIC_RELAXED);
    const unsigned requests=__atomic_load_n(&pagani_panel_brightness_requests,__ATOMIC_RELAXED);
    const unsigned level=__atomic_load_n(&pagani_panel_brightness_level,__ATOMIC_RELAXED);
    const unsigned allocs=__atomic_load_n(&pagani_panel_allocs,__ATOMIC_RELAXED);
    const unsigned probe=__atomic_load_n(&pagani_panel_probe_code,__ATOMIC_RELAXED);
    const unsigned calls=__atomic_load_n(&pagani_panel_setprops_calls,__ATOMIC_RELAXED);
    const unsigned control=__atomic_load_n(&pagani_panel_control,__ATOMIC_RELAXED);
    const uint32_t rowH=56,pitch=76,top=150;
    /* The rows start below the notch: painted at y=0 they sat under the bezel and one photograph
     * showed only the bottom half of the stack. Row 1 how often a panel service was asked for,
     * row 2 the probe bits, row 3 the start ladder, row 4 brightness requests (the row that shows
     * whether the sandbox let backboardd through), row 5 the level as a cyan bar, row 6 every
     * setProperties entry, row 7 the DSI control bits. */
    for(unsigned row=0;row<13u;row++)nativeB3a8Block(dst,dstPitch,0,top+row*(rowH+4u),width,rowH,0xff000000u);
    for(uint32_t i=0;i<allocs && i<20u;i++)nativeB3a8Block(dst,dstPitch,i*pitch,top,48,rowH,0xffffffffu);
    for(unsigned bit=0;bit<8u;bit++)
        nativeB3a8Block(dst,dstPitch,bit*pitch,top+(rowH+4u),48,rowH,(probe>>bit)&1u?0xff00ff00u:0xff303030u);
    {
        const uint32_t colour=stage<0?0xffff0000u:0xff00ff00u;
        const uint32_t squares=(uint32_t)(stage<0?-stage:stage);
        for(uint32_t i=0;i<squares && i<20u;i++)nativeB3a8Block(dst,dstPitch,i*pitch,top+2u*(rowH+4u),48,rowH,colour);
    }
    for(uint32_t i=0;i<requests && i<20u;i++)nativeB3a8Block(dst,dstPitch,i*pitch,top+3u*(rowH+4u),48,rowH,0xffffffffu);
    {
        const uint32_t bar=(uint32_t)(((uint64_t)level*width)/0xdbbu);
        if(bar)nativeB3a8Block(dst,dstPitch,0,top+4u*(rowH+4u),bar,rowH,0xff00ffffu);
    }
    for(uint32_t i=0;i<calls && i<20u;i++)nativeB3a8Block(dst,dstPitch,i*pitch,top+5u*(rowH+4u),48,rowH,0xffffffffu);
    for(unsigned bit=0;bit<8u;bit++)
        nativeB3a8Block(dst,dstPitch,bit*pitch,top+6u*(rowH+4u),48,rowH,(control>>bit)&1u?0xff00ff00u:0xff303030u);
    /* Rows 8..12 answer the frame-rate question. Row 8 is the last CPU frame's copy time as a bar
     * across the panel: 100 ms fills it, so a photograph reads the number directly (a tenth of the
     * width is 10 ms). Rows 9..12 are the hand-off counters, capped at 32: offers to the GPU client,
     * completions it reported, refusals, and fallbacks. Offers with no completions and a growing
     * refusal count means nothing in userspace ever waits for a frame, so the CPU path is the only
     * one that runs and this bar is the whole budget. */
    {
        const uint64_t ns=__atomic_load_n(&nativeB3a8CopyNs,__ATOMIC_RELAXED);
        uint32_t bar=(uint32_t)((ns/1000000ull)*width/100ull);
        if(ns&& !bar)bar=1u;
        if(bar>width)bar=width;
        if(bar)nativeB3a8Block(dst,dstPitch,0,top+7u*(rowH+4u),bar,rowH,0xff00ffffu);
    }
    {
        uint64_t st[6]={0,0,0,0,0,0};
        if(native_gpu_debug_stats)native_gpu_debug_stats(st);
        const uint32_t colours[4]={0xffffffffu,0xff00ff00u,0xffff0000u,0xffff00ffu};
        for(unsigned i=0;i<4u;i++)
            for(uint32_t k=0;k<(uint32_t)(st[i]&31u);k++)
                nativeB3a8Block(dst,dstPitch,k*pitch,top+(8u+i)*(rowH+4u),48,rowH,colours[i]);
    }
}
static bool nativeB3a8Copy(volatile void *dst,uint64_t dstLength,uint32_t dstPitch,const void *src,uint64_t srcLength,
                           uint64_t row0,uint32_t width,uint32_t height) {
    if(!dst||!src||!width||!height||!dstPitch||srcLength<(uint64_t)row0*height)return false;
    const unsigned order=nativeB3a8Order();
    volatile uint32_t *d=(volatile uint32_t *)dst;
    const uint32_t *s=(const uint32_t *)src;
    const uint64_t pixels=(uint64_t)width*height;
    if((uint64_t)dstPitch==(uint64_t)width*4ull && row0==(uint64_t)width*4ull &&
       pixels*4ull<=dstLength && pixels*4ull<=srcLength) {
        uint32_t *flat=(uint32_t *)dst;
        const int curves=nativeB3a8Curves();
        nativePathCode=1;
        if(curves==2) {
            /* The sweep that chose the curve: eight bands, identity on the left. */
            nativeB3a8FlatRun(flat,s,0,pixels,order,width);
            nativeCurveActive=nullptr;
            for(uint32_t y=0;y<height;y++) {
                uint32_t *row=flat+(uint64_t)y*width;
                for(uint32_t band=1;band<8u;band++) {
                    const uint32_t x0=width*band/8u;
                    for(uint32_t x=x0-1u;x<x0+1u;x++)row[x]=0xffff00ffu;
                }
            }
        } else if(curves==1) {
            /* gamma 1.30, the band that read as a normal screen next to the reference phone,
             * folded together with whatever brightness the system last asked for. */
            nativeCurveActive=nativeB3a8FinalCurve();
            nativeB3a8FlatRun(flat,s,0,pixels,order,0);
            /* Not cleared: a second frame may be converting with it right now. */
        } else nativeB3a8FlatRun(flat,s,0,pixels,order,0);
        // cp covers the read and the write together, which cannot say which side to attack next.
        // One frame in 128 reads the source again, stores nothing, and is timed on its own: the loop
        // shape matches the real one so the number is the read half of cp. The frame it lands on shows
        // a larger pre=/own=; that is this pass, not a regression.
        {
            static unsigned sweeps;
            if(((sweeps++)&127u)==0) {
                const uint64_t mark=phaseMark();
                uint64_t acc=0,a,b;
                for(uint64_t k=0;k+4<=pixels;k+=4) {
                    nativeB3a8LoadPair(s+k,a,b);
                    acc^=a^b;
                }
                phaseAdd(6,mark);
                nativeB3a8SweepSink=acc;
            }
        }
        nativeB3a8Ruler(dst,dstPitch,width,height);
        if(nativeB3a8BrtDbg())nativeB3a8BrtMarks(dst,dstPitch,width);
        __asm__ volatile("" ::: "memory");
        return true;
    }
    for(uint32_t y=0;y<height;y++) {
        const uint64_t offset=(uint64_t)y*dstPitch;
        if(offset+(uint64_t)width*4u>dstLength)return false;
    }
    /* This path used to run with whatever nativeCurveActive the last 1:1 frame had left behind, and
     * the 1:1 frame clears it before returning - so a strided frame was converted with no gamma at
     * all while the frame before it had one. Set it here so every path of a frame agrees. */
    nativeCurveActive=(nativeB3a8Curves()==1)?nativeB3a8FinalCurve():nullptr;
    nativePathCode=2;
    nativeB3a8Rows(d,s,dstPitch,row0,width,height,order);
    /* Left set on purpose: a concurrent frame may still be running with it, and the next frame sets it
     * again before it converts anything. Clearing it here stripped the curve from whatever was half
     * converted at that moment - one more way a single frame mixed two luminances. */
    nativeB3a8Ruler(dst,dstPitch,width,height);
    return true;
}
extern "C" void miro_log_append(const char *);
/* The 8-bit BGRA path. This is what the kernel fell back to while the GPU client did the blit
 * itself: native_legacy_copy_layout() only validates its arguments and copies nothing, so the branch
 * was correct exactly as long as someone else had already written the scanout. With the GPU path off
 * (sheng-fb-gpu=0, chosen so the software backlight covers every frame) nobody did, and every client
 * that presents BGRA - the software keyboard among them - left the previous picture in place: the
 * keyboard's frame and its globe key drew, its keys did not. Copy here, through the same curve the
 * 10-bit paths use, so both surface shapes carry the same brightness. */
static bool nativeBgraCopy(volatile void *dst,uint64_t dstLength,uint32_t dstPitch,const void *src,
                           uint64_t srcLength,uint64_t row0,uint32_t width,uint32_t height) {
    if(!dst||!src||!width||!height||!dstPitch||!row0) return false;
    if((uint64_t)height*dstPitch>dstLength) return false;
    if(row0<(uint64_t)width*4u || srcLength<(uint64_t)row0*(uint64_t)height) return false;
    nativeCurveActive=(nativeB3a8Curves()==1)?nativeB3a8FinalCurve():nullptr;
    nativePathCode=4;
    for(uint32_t y=0;y<height;y++) {
        volatile uint32_t *d=(volatile uint32_t *)((unsigned char *)dst+(uint64_t)y*dstPitch);
        const uint32_t *s=(const uint32_t *)((const unsigned char *)src+(uint64_t)y*row0);
        if(nativeCurveActive) for(uint32_t x=0;x<width;x++) d[x]=nativeB3a8Pixel(s[x]);
        else for(uint32_t x=0;x<width;x++) d[x]=s[x];
    }
    __asm__ volatile("" ::: "memory");
    return true;
}
// Scale-to-fit. The compositor can hand over a surface whose size is not the panel's - this kernel's
// UI renders at 1536x2048 and is blitted onto a 1440x3200 screen - and refusing those frames left the
// system with no display at all. Nearest neighbour is the right amount of resampling here: the job is
// to get a picture onto the panel, and one fixed-point step per row keeps a multiply out of the pixel
// loop, which matters because the source is read through a device mapping where every access costs a
// bus round trip.
static bool nativeB3a8Scale(volatile void *dst,uint64_t dstLength,uint32_t dstPitch,
                            const void *src,uint64_t srcLength,uint64_t row0,uint64_t row1,
                            uint32_t srcW,uint32_t srcH,uint32_t dstW,uint32_t dstH,unsigned order) {
    struct __attribute__((aligned(16))) Pair16 { uint64_t a,b; };
    if(!dst||!src||!srcW||!srcH||!dstW||!dstH||!dstPitch)return false;
    if(srcLength<(uint64_t)row0*srcH)return false;
    if((uint64_t)dstH*dstPitch>dstLength)return false;
    if(srcW>NATIVE_B3A8_ROW_MAX || dstW>NATIVE_B3A8_LINE_MAX)return false;
    static __attribute__((aligned(16))) uint32_t rowCache[NATIVE_B3A8_ROW_MAX];
    static __attribute__((aligned(16))) uint32_t lineBuf[NATIVE_B3A8_LINE_MAX];
    static uint32_t sigW=0,sigH=0,sigPitch=0;
    if(sigW!=dstW || sigH!=dstH || sigPitch!=dstPitch) {sigW=dstW;sigH=dstH;sigPitch=dstPitch;nativeB3a8SigKnown=false;}
    /* The UI renders at 1536x2048 and is scaled onto the 1440x3200 panel, so nearly every frame the
     * system presents takes this path. It never selected a curve: nativeB3a8Pair() applies whatever
     * nativeCurveActive holds, the 1:1 path sets it for its own frame and clears it again, so scaled
     * frames were converted with no gamma and no software backlight. Brightness therefore only moved
     * on the occasional 1:1 frame - the slider lagged and the picture flickered between the two. */
    nativeCurveActive=(nativeB3a8Curves()==1)?nativeB3a8FinalCurve():nullptr;
    nativePathCode=3;
    const uint32_t stepX=(uint32_t)(((uint64_t)srcW<<16)/dstW);
    const uint32_t *const base=(const uint32_t *)src;
    const bool wide16=(((uintptr_t)dst)&15u)==0 && (dstPitch&15u)==0;
    uint32_t cachedRow=0xffffffffu;
    uint64_t convAcc=0,emitAcc=0;
    for(uint32_t y=0;y<dstH;y++) {
        const uint64_t t0=phaseMark();
        uint64_t sy=((uint64_t)y*srcH)/dstH;
        if(sy>=srcH)sy=srcH-1;
        if((uint32_t)sy!=cachedRow) {
            /* A panel row samples a surface row, and the surface is smaller than the panel, so each
             * surface row feeds one or two panel rows: convert it once into cacheable memory and
             * sample that, instead of reading the uncached surface again for every panel row. */
            const uint32_t *in=base+sy*(row0/4u);
            /* The second plane is the coverage of the layer, and it is not always full: the boot
             * logo hands over a surface whose colour plane is undefined wherever the logo is not
             * drawn, and forcing those pixels opaque put that junk on the panel - the black splash
             * background came out as a lavender wash. Transparent stays black here. */
            const unsigned char *cover=row1?(const unsigned char *)base+row0*srcH+sy*row1:nullptr;
            uint32_t i=0;
            /* Thirty-two pixels a pass: eight colour loads leave before the first store, so the core
             * keeps eight requests to the surface in flight instead of four. The surface is read
             * through an uncached mapping, where latency is the whole cost, so the number in flight
             * is the throughput. 2048 is sixty-four of these, so this loop covers a whole row. */
            for(;i+32<=srcW;i+=32) {
                uint64_t a0,a1,b0,b1,c0,c1,d0,d1,e0,e1,f0,f1,g0,g1,h0,h1;
                nativeB3a8LoadPair(in+i+0 ,a0,a1);
                nativeB3a8LoadPair(in+i+4 ,b0,b1);
                nativeB3a8LoadPair(in+i+8 ,c0,c1);
                nativeB3a8LoadPair(in+i+12,d0,d1);
                nativeB3a8LoadPair(in+i+16,e0,e1);
                nativeB3a8LoadPair(in+i+20,f0,f1);
                nativeB3a8LoadPair(in+i+24,g0,g1);
                nativeB3a8LoadPair(in+i+28,h0,h1);
                if(cover) {
                    uint64_t k0=~0ull,k1=~0ull,k2=~0ull,k3=~0ull;
                    __asm__ volatile("ldp %0,%1,[%2]":"=r"(k0),"=r"(k1):"r"((const void *)(cover+i)));
                    __asm__ volatile("ldp %0,%1,[%2]":"=r"(k2),"=r"(k3):"r"((const void *)(cover+i+16)));
                    if((k0&k1&k2&k3)!=~0ull) {
                        const uint64_t v16[16]={a0,a1,b0,b1,c0,c1,d0,d1,e0,e1,f0,f1,g0,g1,h0,h1};
                        const uint64_t c4[4]={k0,k1,k2,k3};
                        for(unsigned k=0;k<32;k++) {
                            const uint32_t v=(uint32_t)(v16[k>>1]>>((k&1)?32:0));
                            const unsigned al=(unsigned)((c4[k>>3]>>((k&7)*8))&0xffu);
                            if(!al) {rowCache[i+k]=0xff000000u;continue;}
                            const uint32_t lo=(v>>2)&0xffu,mi=(v>>12)&0xffu,hi=(v>>22)&0xffu;
                            rowCache[i+k]=(order?hi:lo)|(mi<<8)|((order?lo:hi)<<16)|0xff000000u;
                        }
                        continue;
                    }
                }
                nativeB3a8StorePair(rowCache+i+0 ,nativeB3a8Pair(a0,order),nativeB3a8Pair(a1,order));
                nativeB3a8StorePair(rowCache+i+4 ,nativeB3a8Pair(b0,order),nativeB3a8Pair(b1,order));
                nativeB3a8StorePair(rowCache+i+8 ,nativeB3a8Pair(c0,order),nativeB3a8Pair(c1,order));
                nativeB3a8StorePair(rowCache+i+12,nativeB3a8Pair(d0,order),nativeB3a8Pair(d1,order));
                nativeB3a8StorePair(rowCache+i+16,nativeB3a8Pair(e0,order),nativeB3a8Pair(e1,order));
                nativeB3a8StorePair(rowCache+i+20,nativeB3a8Pair(f0,order),nativeB3a8Pair(f1,order));
                nativeB3a8StorePair(rowCache+i+24,nativeB3a8Pair(g0,order),nativeB3a8Pair(g1,order));
                nativeB3a8StorePair(rowCache+i+28,nativeB3a8Pair(h0,order),nativeB3a8Pair(h1,order));
            }
            /* Sixteen pixels per pass: four 16-byte colour loads and one coverage load. Reading the
             * coverage plane a byte at a time cost 5.6M single-byte reads on a 2048x2732 surface and
             * took the frame from 118 ms to 415 ms. */
            /* Four 16-byte colour loads go into registers and are converted there, never through a
             * stack array: a load parked into the stack cannot retire until the bus answers, so the
             * eight transactions became eight round trips one after another. This is the same shape
             * as the 1:1 copy - issue the loads, then convert and store - which moves the identical
             * bytes at 620 MB/s on the same memory, and it is the difference between 140 MB/s and
             * something a compositor can live with. The coverage plane is almost always full, so the
             * common case stays on that path and the per-pixel one only handles a clear byte. */
            for(;i+16<=srcW;i+=16) {
                uint64_t a0,a1,b0,b1,c0,c1,d0,d1;
                nativeB3a8LoadPair(in+i+0 ,a0,a1);
                nativeB3a8LoadPair(in+i+4 ,b0,b1);
                nativeB3a8LoadPair(in+i+8 ,c0,c1);
                nativeB3a8LoadPair(in+i+12,d0,d1);
                if(cover) {
                    uint64_t k0=~0ull,k1=~0ull;
                    __asm__ volatile("ldp %0,%1,[%2]":"=r"(k0),"=r"(k1):"r"((const void *)(cover+i)));
                    if((k0&k1)!=~0ull) {
                        const uint64_t src8[8]={a0,a1,b0,b1,c0,c1,d0,d1};
                        for(unsigned k=0;k<16;k++) {
                            const uint32_t v=(uint32_t)(src8[k>>1]>>((k&1)?32:0));
                            const unsigned al=(unsigned)(((k<8?k0>>(k*8):k1>>((k-8u)*8))&0xffu));
                            if(!al) {rowCache[i+k]=0xff000000u;continue;}
                            const uint32_t lo=(v>>2)&0xffu,mi=(v>>12)&0xffu,hi=(v>>22)&0xffu;
                            rowCache[i+k]=(order?hi:lo)|(mi<<8)|((order?lo:hi)<<16)|0xff000000u;
                        }
                        continue;
                    }
                }
                nativeB3a8StorePair(rowCache+i+0 ,nativeB3a8Pair(a0,order),nativeB3a8Pair(a1,order));
                nativeB3a8StorePair(rowCache+i+4 ,nativeB3a8Pair(b0,order),nativeB3a8Pair(b1,order));
                nativeB3a8StorePair(rowCache+i+8 ,nativeB3a8Pair(c0,order),nativeB3a8Pair(c1,order));
                nativeB3a8StorePair(rowCache+i+12,nativeB3a8Pair(d0,order),nativeB3a8Pair(d1,order));
            }
            for(;i<srcW;i++) {
                const uint32_t v=in[i];
                if(cover && !cover[i]) {rowCache[i]=0xff000000u;continue;}
                const uint32_t lo=(v>>2)&0xffu,mi=(v>>12)&0xffu,hi=(v>>22)&0xffu;
                rowCache[i]=(order?hi:lo)|(mi<<8)|((order?lo:hi)<<16)|0xff000000u;
            }
            cachedRow=(uint32_t)sy;
        }
        const uint64_t t1=phaseMark();convAcc+=t1-t0;
        uint32_t xf=0;
        /* Across x the surface is wider than the panel, and nearest neighbour throws away three
         * columns in ten. Those columns are where a glyph's stems and a separator's hairline live, so
         * a page of black text on white came back pale and broken up - the picture read as washed out
         * while every individual value was correct. Averaging the two columns a destination pixel
         * straddles keeps their darkness: one multiply and one shift per channel, on a row that is
         * already in cacheable memory, so the cost is noise next to the bus read of the surface. */
        /* The blend below is the cheap form of the same idea; see the note there. */
        for(uint32_t x=0;x<dstW;x++) {
            uint32_t a=xf>>16;
            if(a>=srcW)a=srcW-1;
            const uint32_t p0=rowCache[a];
            uint32_t b=a+1u;if(b>=srcW)b=srcW-1u;
            const uint32_t p1=rowCache[b];
            /* Half-and-half of the two columns, as a half-add per byte: two masks, two shifts, one
             * add, and no channel can carry into its neighbour. The exact 1.42:1 weights would be
             * 0.58/0.42, which looks the same and cost three multiplies a pixel - 28 ms a frame,
             * measured. What has to stay is that both columns contribute: dropping one of them is
             * what erased the glyph stems. */
            lineBuf[x]=(((p0&0xfefefeu)>>1)+((p1&0xfefefeu)>>1))|0xff000000u;
            xf+=stepX;
        }
        unsigned char *d=(unsigned char *)dst+(uint64_t)y*dstPitch;
        const uint32_t pairs=dstW>>1;
        uint32_t x=0;
        if(wide16) {
            /* Sixteen bytes per store: the scanout memory charges per bus write. */
            const uint64_t *q64=(const uint64_t *)(const void *)lineBuf;
            uint32_t p=0;
            for(;p+2<=pairs;p+=2) {
                Pair16 v={q64[p],q64[p+1]};
                __builtin_memcpy((void *)(uintptr_t)(d+(uint64_t)p*8u),&v,sizeof v);
            }
            volatile uint64_t *o64=(volatile uint64_t *)(void *)d;
            for(;p<pairs;p++) o64[p]=q64[p];
            x=pairs<<1;
        } else {
            volatile uint64_t *o64=(volatile uint64_t *)(void *)d;
            for(uint32_t p=0;p<pairs;p++)
                o64[p]=(uint64_t)lineBuf[p<<1]|((uint64_t)lineBuf[(p<<1)+1]<<32);
            x=pairs<<1;
        }
        for(;x<dstW;x++)((volatile uint32_t *)(void *)d)[x]=lineBuf[x];
        {const uint64_t t2=phaseMark();emitAcc+=t2-t1;}
    }
    {
        uint64_t ns=0;
        absolutetime_to_nanoseconds(convAcc,&ns);__atomic_store_n(&nativeB3a8ConvNs,ns,__ATOMIC_RELAXED);
        absolutetime_to_nanoseconds(emitAcc,&ns);__atomic_store_n(&nativeB3a8EmitNs,ns,__ATOMIC_RELAXED);
    }
    nativeB3a8SigKnown=true;
    {
        static unsigned seen;
        if((++seen&0x1fu)==0) {
            uint64_t rs=0,gs=0,bs=0,n=0;
            for(uint32_t y=0;y<dstH;y+=64) {
                volatile uint32_t *row=(volatile uint32_t *)((unsigned char *)dst+(uint64_t)y*dstPitch);
                for(uint32_t x=0;x<dstW;x+=32) {
                    const uint32_t v=row[x];
                    bs+=v&0xffu;gs+=(v>>8)&0xffu;rs+=(v>>16)&0xffu;++n;
                }
            }
            uint64_t asum=0,an=0;
            if(row1) {
                for(uint32_t y=0;y<srcH;y+=32) {
                    const unsigned char *c=(const unsigned char *)base+row0*srcH+y*row1;
                    for(uint32_t x=0;x<srcW;x+=16){asum+=c[x];++an;}
                }
            }
            char l[96];
            snprintf(l,sizeof l,"FB r=%u g=%u b=%u a=%u n=%u",(unsigned)(rs/n),(unsigned)(gs/n),
                     (unsigned)(bs/n),(unsigned)(an?asum/an:255),(unsigned)n);
            miro_log_append(l);
            /* The average cannot say what the surface holds where the picture is dark, and that is the
             * whole question: a background that is written as 0x80-ish lavender either came out of the
             * compositor that way or was made here. Six raw pixels and the two alpha fields are enough
             * to tell which, and one row of the alpha plane says whether the coverage is worth honouring
             * at all - an average of 255 in every frame means it never was. */
            {
                const uint32_t sx[6]={0,srcW>>1,srcW?srcW-1u:0u,0,srcW>>1,srcW?srcW-1u:0u};
                const uint32_t sy[6]={0,0,0,srcH?srcH-1u:0u,srcH>>1,srcH>>1};
                for(unsigned i=0;i<6;i++) {
                    const uint32_t v=base[(uint64_t)sy[i]*(row0/4u)+sx[i]];
                    unsigned a=0xff;
                    if(row1)a=((const unsigned char*)base+row0*srcH+(uint64_t)sy[i]*row1)[sx[i]];
                    char pl[96];
                    snprintf(pl,sizeof pl,"PX%u x=%u y=%u v=%08x a=%02x",i,sx[i],sy[i],v,a);
                    miro_log_append(pl);
                }
                if(row1) {
                    const uint32_t my=srcH>>1;
                    const unsigned char *c=(const unsigned char *)base+row0*srcH+(uint64_t)my*row1;
                    const uint32_t *p=base+(uint64_t)my*(row0/4u);
                    unsigned z=0,f=0,m=0,k0=0,k1=0,k2=0,k3=0;
                    for(uint32_t x=0;x<srcW;x++) {
                        const unsigned char a=c[x];
                        if(!a)++z;else if(a==0xff)++f;else ++m;
                        switch(p[x]>>30){case 0:++k0;break;case 1:++k1;break;case 2:++k2;break;default:++k3;}
                    }
                    char al[96];
                    snprintf(al,sizeof al,"AH z=%u f=%u m=%u a2=%u,%u,%u,%u",z,f,m,k0,k1,k2,k3);
                    miro_log_append(al);
                }
            }
        }
    }
    nativeB3a8Ruler(dst,dstPitch,dstW,dstH);
    __asm__ volatile("" ::: "memory");
    return true;
}

extern "C" void miro_log_append(const char *);
static void miroTailProbe(uint64_t base,uint64_t baseLen);

// Calibration ruler: eight 25-line bars at known panel rows in the strip the client
// never draws into (rows 2800..3199). Painting them through the *extended* mapping
// proves which panel rows the controller actually fetches from that memory.
static void miroRulerPaint(volatile void *dst,uint64_t dstLen,uint32_t pitch,uint32_t width,uint32_t rows) {
    static const uint32_t colors[8]={0xffff0000u,0xffff8000u,0xffffff00u,0xff00ff00u,
                                     0xff00ffffu,0xff0000ffu,0xffff00ffu,0xffffffffu};
    char line[96];
    if(!dst||!pitch||!width||!rows)return;
    unsigned painted=0;
    for(unsigned i=0;i<8;i++) {
        const uint32_t y0=2800u+i*50u;
        if((uint64_t)y0+25u>rows)break;
        for(uint32_t y=y0;y<y0+25u;y++) {
            const uint64_t off=(uint64_t)y*pitch;
            if(off+(uint64_t)width*4u>dstLen)continue;
            volatile uint32_t *p=(volatile uint32_t *)dst+off/4u;
            for(uint32_t x=0;x<width;x++)p[x]=colors[i];
            painted++;
        }
    }
    __asm__ volatile("dsb sy" ::: "memory");
    snprintf(line,sizeof line,"RL bars=%u rows=%u pitch=%u",painted/25u,rows,pitch);
    miro_log_append(line);
}
static void miroDisplayTestFill(IOMemoryMap *mapping,uint32_t width,uint32_t height);
class NativeLegacyDisplay : public IOMobileFramebufferLegacy {
    OSDeclareDefaultStructors(NativeLegacyDisplay)
    IOMemoryMap *bootMapping=nullptr;
    uint32_t scanBudget=32;
    void *shadow=nullptr;uint64_t shadowBytes=0;bool shadowValid=false;
    bool primary=false;
    bool logicalPM=false;
    bool transferred=false;
    // The read rectangle of the accepted swap: the region of the surface to present. Equal to the
    // panel when the system renders at panel size, smaller when it renders at its own UI size and
    // expects this driver to scale it up.
    uint32_t blitW=0,blitH=0;
    unsigned retiredCount=0;
    unsigned collectCalls=0;
    // Every request the validator accepted and the family has not retired yet. A client may submit swap N+1 while swap N is still on the GPU
    // (int-131: swap 3 was validated during swap 2's GPU copy and one remembered pointer lost swap 2, which then never retired and left
    // every wait on it busy), so more than one can be pending.
    const OriginalLegacySwapRequest *validated[8]={};
    // The firmware buffer is 1440 px per line while PE reports a different mode of
    // the same total size (1200x3200 / 4800 B); copying at the reported pitch
    // shears every row by 240 px, so the reported geometry can be pinned with
    // sheng-fb-geometry=WxH.
    uint32_t geomWidth=0,geomHeight=0;
    bool geomClamped=false;
    /* Frames actually retired, and how many of them the GPU served against how many the CPU copied. The per-frame cost is
     * known (1.3 ms against 90 ms), so what is left to measure is the rate the pipeline really delivers: a render server
     * that only manages thirty a second would feel sluggish however fast one frame is. */
    uint64_t fpsFrames=0,fpsStart=0,fpsGpu=0,fpsCpu=0;
    // N639: how many refresh ticks actually reached a client in the same window the frame count is taken over.
    uint64_t fpsVsync=0;
    // N640: the previous window's cumulative readings, so this window's rates can be taken as differences.
    uint64_t fpsOffersSeen=0,fpsSpentSeen=0,fpsWaitsSeen=0,fpsWaitNsSeen=0;
    bool lastFrameByGpu=false;
    void loadGeometry() {
        if(geomWidth)return;
        char arg[24]={};
        if(!PE_parse_boot_argn("sheng-fb-geometry",arg,(int)sizeof(arg)))return;
        uint32_t w=0,h=0;const char *q=arg;
        while(*q>='0'&&*q<='9'){w=w*10+(uint32_t)(*q-'0');q++;}
        if(*q=='x'||*q=='X')q++;
        while(*q>='0'&&*q<='9'){h=h*10+(uint32_t)(*q-'0');q++;}
        if(w>=320&&h>=320){geomWidth=w;geomHeight=h;}
    }
    void getDisplayDimensions(uint32_t *width,uint32_t *height) override {
        loadGeometry();
        if(geomWidth&&geomHeight) {
            // Never claim more rows than the firmware mapping holds; clamp once so
            // the value the guest sees stays stable.
            if(!geomClamped && bootMapping) {
                const uint64_t cap=bootMapping->getLength()/((uint64_t)geomWidth*4u);
                if(cap>=400 && cap<(uint64_t)geomHeight) geomHeight=(uint32_t)cap;
                geomClamped=true;
            }
            if(width)*width=geomWidth;
            if(height)*height=geomHeight;
            return;
        }
        IOMobileFramebufferLegacy::getDisplayDimensions(width,height);
    }
    bool isValidated(const OriginalLegacySwapRequest *request) const {
        if(!request)return false;
        for(auto entry: validated)if(entry==request)return true;
        return false;
    }
    void removeValidated(const OriginalLegacySwapRequest *request) {for(auto &entry: validated)if(entry==request)entry=nullptr;}
    void addValidated(const OriginalLegacySwapRequest *request) {
        if(isValidated(request))return;
        for(auto &entry: validated)if(!entry){entry=request;return;}
        validated[0]=request;
    }
    const OriginalLegacySwapRequest *gpuRequest=nullptr;
    uint64_t gpuLength=0;
    bool gpuBypass=false;
    // A GPU frame is retired by the client, and nothing on our side waits for it. When the client accepts one and
    // then never answers, the request stays pending and the compositor stops submitting: the panel freezes on the
    // console page and every process ends up parked in its swap wait. A deadline turns that into the existing
    // fallback instead of a hang, which is the difference between a bad boot and a dead session.
    uint64_t gpuPendingSince=0;
    uint64_t gpuLimitAbs=0;
    /* When the client last reported a finished frame. A refusal is only turned into a dropped frame while
     * this is fresh: a client that is gone must fall back to the CPU copy within one interval, not freeze
     * the panel with drops it can no longer serve. */
    uint64_t gpuLastDoneNs=0;
    // The refresh tick runs on the family's work loop, the loop of the command gate that registers and removes the vsync clients, so the
    // client queue at +5592 never changes while the sender walks it.
    IOTimerEventSource *vsyncTimer=nullptr;
    uint64_t vsyncInterval=0,vsyncNext=0;
    unsigned vsyncHz=0;
    bool vsyncArmed=false;
    bool displayOn=true;
    bool vsyncForce=false;
    bool vsyncWanted() const {
        const void *head=nullptr;memcpy(&head,reinterpret_cast<const unsigned char *>(this)+5592,sizeof(head));return head;
    }
    // Selector 72's registration of a vsync client ends in kickSwapQueue (slot 290), which arms the tick; the tick stops by itself once
    // the last client is removed.
    void armVsync() {
        if(!displayOn || !vsyncTimer || vsyncArmed)return;
        gVsyncArm=gVsyncArm+1u;gVsyncOn=displayOn?1u:0u;gVsyncArmedNow=1u;
        gVsyncHasClient=vsyncWanted()?1u:0u;
        // sheng-vsync-force=1 keeps the tick running even with an empty notification
        // queue: a render server waiting for the first vblank would otherwise never
        // get one and would stop submitting after its initial frames.
        if(!vsyncForce && !vsyncWanted()){native_legacy_vsync_observed(6,vsyncHz);return;}
        vsyncArmed=true;vsyncNext=mach_absolute_time()+vsyncInterval;
        vsyncTimer->wakeAtTime(vsyncNext);native_legacy_vsync_observed(0,vsyncHz);
    }
    static void vsyncFired(OSObject *owner,IOTimerEventSource *) {static_cast<NativeLegacyDisplay *>(owner)->vsyncTick();}
    void vsyncTick() {
        vsyncArmed=false;gVsyncArmedNow=0u;gVsyncHasClient=vsyncWanted()?1u:0u;
        if(!displayOn || !vsyncTimer)return;
        if(!vsyncForce && !vsyncWanted()){gVsyncIdle=gVsyncIdle+1u;native_legacy_vsync_observed(2,vsyncHz);return;}
        fpsVsync++;
        const uint64_t now=mach_absolute_time();
        nativeBannerProbe();
        if(gVsyncPrev){uint64_t d=0;absolutetime_to_nanoseconds(now-gVsyncPrev,&d);gVsyncPeriodMs=(uint32_t)(d/1000000ull);}
        gVsyncPrev=now;
        if(gpuRequest && gpuPendingSince && gpuLimitAbs && now-gpuPendingSince>gpuLimitAbs) {
            miro_log_append("GTO deadline");
            finishGpuSwap(-2);
        }
        /* N363: 12 ticks is 200 ms at 60 Hz. If not one offer was accepted in that window while a client exists, hand
         * the last frame over again. The presenter refuses while a frame is still out, so a healthy loop is unaffected. */
        {
            static uint64_t lastOffers = 0;
            static unsigned warm = 0;
            if(++warm >= 12u) {
                warm = 0;
                const uint64_t now2 = __atomic_load_n(&native_gop_gpu_offers, __ATOMIC_RELAXED);
                if(gKeepMem && now2 == lastOffers && !gGpuClientDead) {
                    gReoffers = gReoffers + 1u;
                    native_legacy_gpu_offer(this, gKeepMem, gKeepStride, gKeepW, gKeepH, gKeepFmt, gKeepOff);
                }
                lastOffers = __atomic_load_n(&native_gop_gpu_offers, __ATOMIC_RELAXED);
            }
        }
        native_legacy_vsync_notify(this,now,mach_continuous_time(),vsyncInterval);
        gVsyncSent=gVsyncSent+1u;gVsyncOn=displayOn?1u:0u;gVsyncHzNow=vsyncHz;gVsyncArmedNow=1u;
        native_legacy_vsync_observed(1,vsyncHz);
        vsyncNext+=vsyncInterval;
        if(vsyncNext<=now){gVsyncLate=gVsyncLate+1u;vsyncNext=now+vsyncInterval;native_legacy_vsync_observed(3,vsyncHz);}
        vsyncArmed=true;vsyncTimer->wakeAtTime(vsyncNext);
    }
    void startVsync() {
        unsigned hz=0;PE_parse_boot_argn("sheng-vsync",&hz,sizeof(hz));
        if(hz<24 || hz>240 || !primary || !bootMapping || vsyncTimer)return;
        IOWorkLoop *loop=getWorkLoop();
        if(!loop)return;
        IOTimerEventSource *timer=IOTimerEventSource::timerEventSource(this,&NativeLegacyDisplay::vsyncFired);
        if(!timer)return;
        if(loop->addEventSource(timer)!=kIOReturnSuccess){timer->release();return;}
        nanoseconds_to_absolutetime(1000000000ull/hz,&vsyncInterval);
        vsyncHz=hz;vsyncTimer=timer;native_legacy_vsync_observed(4,hz);
        publishRefresh(this, hz);
        {unsigned f=0;if(PE_parse_boot_argn("sheng-vsync-force",&f,sizeof f)&&f==1){vsyncForce=true;miro_log_append("VSF forced");}}
        // A client may already have registered: arm under the gate, like the registration does.
        loop->runAction([](OSObject *owner,void *,void *,void *,void *)->IOReturn {
            static_cast<NativeLegacyDisplay *>(owner)->armVsync();return kIOReturnSuccess;
        },this);
    }
    void stopVsync() {
        if(!vsyncTimer)return;
        vsyncTimer->cancelTimeout();
        if(IOWorkLoop *loop=getWorkLoop())loop->removeEventSource(vsyncTimer);
        OSSafeReleaseNULL(vsyncTimer);vsyncArmed=false;
    }
public:
    // Called by the GPU client's completion (any thread): the swap is finished on the framebuffer's work loop.
    void gpuComplete(int status) {
        struct Args {NativeLegacyDisplay *display;int status;} args={this,status};
        IOWorkLoop *loop=getWorkLoop();
        auto action=[](OSObject *,void *a0,void *,void *,void *)->IOReturn {
            Args *a=static_cast<Args *>(a0);a->display->finishGpuSwap(a->status);return kIOReturnSuccess;
        };
        if(loop)loop->runAction(action,this,&args);else finishGpuSwap(status);
    }
    void free() override {stopVsync();if(logicalPM){PMstop();logicalPM=false;}primary=false;OSSafeReleaseNULL(bootMapping);IOMobileFramebufferLegacy::free();}
    void stop(IOService *provider) override {
        native_legacy_hook_hit("stop");
        stopVsync();
        transferred=false;for(auto &entry: validated)entry=nullptr;gpuRequest=nullptr;
        if(logicalPM){PMstop();logicalPM=false;}
        primary=false;nativeB3a8SigKnown=false;IOMobileFramebufferLegacy::stop(provider);OSSafeReleaseNULL(bootMapping);
    }
    // The panel is already lit by the firmware's GOP framebuffer, which is the one thing the original code's power-state word (display+5840,
    // the "powered" half of the state pair next to +5836) is meant to say; the platform subclass that normally writes it is not part of this
    // port, so without it the user client's wait (selector 6) answers kIOReturnBusy forever and the compositor never presents. This is the
    // original state setter (virtual 354, the one the original code calls with this same request shape) with only the powered word named.
    void announcePoweredByFirmware() {
        struct StateRequest {uint32_t skipRequested,requested,skipPowered,powered;uint8_t changed;uint8_t pad[11];} request={1,0,0,1,1,{}};
        typedef int (*Setter)(void *,StateRequest *,bool);
        Setter setter=reinterpret_cast<Setter *>(*reinterpret_cast<void **>(this))[354];
        setter(this,&request,false);
    }
    bool start(IOService *provider) override {
        native_legacy_hook_hit("start");
        nativeB3a8SigKnown=false;
        if(!startDisplay(provider))return false;
        nativeDiagStart();
        startVsync();
        /* N398: the framebuffer is ours and vsync is running, so the frame path is live. From here the diagnostic
         * console must not paint: it draws into the same scanout memory the compositor fills, and its once-a-second
         * poll rows plus the per-frame probe lines were burying the interface. Nothing else needs it - the counters
         * still reach the UFS log. */
        boot_progress_display_owned_now();
        return true;
    }
    bool startDisplay(IOService *provider) {
        if(!IOMobileFramebufferLegacy::start(provider))return false;
        if(primary && bootMapping)announcePoweredByFirmware();
        unsigned enabled=0;PE_parse_boot_argn("offline-legacy-pm",&enabled,sizeof(enabled));
        if(!enabled)return true;
        unsigned phase=0;PE_parse_boot_argn("offline-legacy-phase",&phase,sizeof(phase));
        if(enabled!=1 || phase!=4 || !provider || !bootMapping || !primary) {
            native_legacy_pm_observed(1,kIOReturnNotReady,0);IOMobileFramebufferLegacy::stop(provider);return false;
        }
        // Actual IOKit PM lifecycle for logical scanout scheduling only. GOP
        // provides no panel power switch: neither state advertises physical
        // power output, power control or a hardware power transition.
        static IOPMPowerState states[2]={};
        states[0].version=states[1].version=1;
        states[1].capabilityFlags=kIOPMDeviceUsable;
        PMinit();logicalPM=initialized;
        if(!logicalPM){native_legacy_pm_observed(1,kIOReturnNotReady,0);IOMobileFramebufferLegacy::stop(provider);return false;}
        provider->joinPMtree(this);
        IOReturn status=registerPowerDriver(this,states,2);native_legacy_pm_observed(1,status,0);
        if(status==kIOReturnSuccess){status=changePowerStateToPriv(1);native_legacy_pm_observed(2,status,1);}
        if(status!=kIOReturnSuccess){PMstop();logicalPM=false;IOMobileFramebufferLegacy::stop(provider);return false;}
        native_legacy_swap_stage(0x1000u|(logicalPM?1u:0u)|((status==kIOReturnSuccess)?2u:0u));
        return true;
    }
    IOReturn setPowerState(unsigned long ordinal,IOService *device) override {
        native_legacy_hook_hit("setPower");
        if(!logicalPM)return IOMobileFramebufferLegacy::setPowerState(ordinal,device);
        if(ordinal>1 || !bootMapping){native_legacy_pm_observed(3,kIOReturnUnsupported,ordinal);return kIOReturnUnsupported;}
        native_legacy_pm_observed(3,kIOReturnSuccess,ordinal);
        IOReturn status=IOMobileFramebufferLegacy::setPowerState(ordinal,device);
        if(status==kIOReturnSuccess) {
            pagani_panel_set_power((unsigned)ordinal);
            if(IOWorkLoop *loop=getWorkLoop())loop->runAction([](OSObject *owner,void *value,void *,void *,void *)->IOReturn {
                auto self=static_cast<NativeLegacyDisplay *>(owner);
                self->displayOn=(uintptr_t)value!=0;
                {char line[48];snprintf(line,sizeof line,"PWR on=%d ord=%u",self->displayOn?1:0,(unsigned)(uintptr_t)value);miro_log_append(line);}
                if(self->displayOn)self->armVsync();
                else if(self->vsyncTimer){self->vsyncTimer->cancelTimeout();self->vsyncArmed=false;}
                return kIOReturnSuccess;
            },this,reinterpret_cast<void *>(ordinal));
        }
        native_legacy_pm_observed(4,status,ordinal);return status;
    }
    // The explicit offline system-client experiment publishes only the real
    // GOP mode. Unknown backend calls retain their stop-with-caller guards.
    void registerService(IOOptionBits options=0) override {
        native_legacy_hook_hit("register");native_legacy_flag_state();
        unsigned enabled=0;PE_parse_boot_argn("offline-legacy-register",&enabled,sizeof(enabled));
        if(enabled!=1)native_legacy_backend_guard(84,this,__builtin_return_address(0));
        unsigned hz=0;PE_parse_boot_argn("sheng-vsync",&hz,sizeof(hz));
        if(primary && hz>=24 && hz<=240)native_legacy_set_refresh_properties(this);
        IOService::registerService(options);native_legacy_registration_observed(this);
    }
    bool isMainDisplay() override {native_legacy_hook_hit("isMain");return primary;}
    // GOP timing is firmware-owned; report our logical scanout state.
    bool isTimingEnabled() override {native_legacy_hook_hit("isTiming");return primary && bootMapping && displayOn;}
    bool getRefreshAttributes(uint64_t *words,bool fixed) override {
        native_legacy_hook_hit("refreshAttr");
        if(!IOMobileFramebufferLegacy::getRefreshAttributes(words,fixed) || !words)return false;
        unsigned hz=0;PE_parse_boot_argn("sheng-vsync",&hz,sizeof(hz));
        if(hz<24 || hz>240)return true;
        unsigned locked=0;PE_parse_boot_argn("sheng-vsync-fixed",&locked,sizeof(locked));
        const uint64_t interval=(1ull<<32)/hz;
        uint64_t machTime=0;nanoseconds_to_absolutetime(interval*1000000000ull>>32,&machTime);
        words[0]=interval;words[1]=machTime;
        if(fixed || locked==1){words[2]=interval;words[3]=machTime;}
        native_legacy_vsync_observed(5,hz);
        return true;
    }
    // A swap the client submitted while the previous one was still on its way (transferred) is not kicked by the family again: without the
    // re-kick after each retirement it waited for the next submission (int-143: every offer came one frame late, a still screen showed the
    // previous frame until the user touched it again). A retirement inside a kick only asks the running kick to loop.
    bool kicking=false,rekick=false;
    void kickSwapQueue() override {
        native_legacy_hook_hit("kick");
        armVsync();
        if(kicking){rekick=true;return;}
        kicking=true;
        // Where the frame time actually goes, in two numbers. dt is the gap between one kick and
        // the next -- the compositor's own cadence when it has nothing to hand over, or ours when
        // it does -- and own is what the kick itself costs. A slow interface cannot otherwise be
        // told apart from a compositor that is only asked twice a second, and every theory built
        // on the wrong one of those costs a flash and a reboot.
        const uint64_t started=mach_absolute_time();
        {
            static uint64_t previous;
            static unsigned seen;
            if(previous && ((++seen&0x1fu)==0)) {
                uint64_t gap=0;absolutetime_to_nanoseconds(started-previous,&gap);
                char line[64];
                snprintf(line,sizeof line,"KP dt=%llu req=%d",(unsigned long long)(gap/1000),pendingSwapRequest()?1:0);
                miro_log_append(line);
            }
            previous=started;
        }
        for (unsigned i=0;i<NATIVE_LEGACY_PHASE_SLOTS;++i) native_legacy_phase[i]=0;
        do {
            rekick=false;
            kickOnce();
            gpuBypass=false;
        } while(rekick && !transferred);
        kicking=false;
        {
            static unsigned seen;
            if((++seen&0x1fu)==0) {
                uint64_t own=0;absolutetime_to_nanoseconds(mach_absolute_time()-started,&own);
                char line[128];
                uint64_t th=0,pr=0,fi=0;
                absolutetime_to_nanoseconds(native_legacy_phase[0],&th);
                absolutetime_to_nanoseconds(native_legacy_phase[1],&pr);
                absolutetime_to_nanoseconds(native_legacy_phase[2],&fi);
                uint64_t mp=0,pre=0,cp=0,cr=0;
                absolutetime_to_nanoseconds(native_legacy_phase[3],&mp);
                absolutetime_to_nanoseconds(native_legacy_phase[4],&pre);
                absolutetime_to_nanoseconds(native_legacy_phase[5],&cp);
                absolutetime_to_nanoseconds(native_legacy_phase[6],&cr);
                snprintf(line,sizeof line,"KO own=%llu th=%llu pr=%llu fi=%llu mp=%llu cp=%llu cr=%llu pre=%llu",
                         (unsigned long long)(own/1000),(unsigned long long)(th/1000),
                         (unsigned long long)(pr/1000),(unsigned long long)(fi/1000),
                         (unsigned long long)(mp/1000),(unsigned long long)(cp/1000),
                         (unsigned long long)(cr/1000),(unsigned long long)(pre/1000));
                miro_log_append(line);
            }
        }
    }
    void kickOnce() {
        gKicks=gKicks+1;
        const uint64_t kickT0=mach_absolute_time();
        unsigned enabled=0;PE_parse_boot_argn("offline-legacy-transfer",&enabled,sizeof(enabled));
        native_legacy_swap_stage(0x3000u|(enabled?1u:0u)|(transferred?2u:0u)|(logicalPM?4u:0u)|(bootMapping?8u:0u)|(primary?16u:0u));
        if(enabled!=1 || transferred || !logicalPM || !bootMapping || !primary) {
            /* Every later swap dies on one of these gates; name the gate instead of
             * leaving the compositor silent with no way to tell why. */
            /* N313: which gate refused, in one number the live plate can show. 2 transferred, 1 the transfer argument,
             * 4 no logical power management, 8 no framebuffer, 16 not the main display, plus 32 when a swap was waiting
             * behind the refusal - a refusal with work queued is the one that freezes the screen. */
            gKickGate=((enabled!=1)?1u:0u)|(transferred?2u:0u)|(!logicalPM?4u:0u)|(!bootMapping?8u:0u)|
                      (!primary?16u:0u)|(pendingSwapRequest()?32u:0u);
            static unsigned keSeen;
            if(++keSeen <= 10) {
                char ke[112];
                snprintf(ke,sizeof ke,"KE n=%u en=%u tr=%u pm=%u bm=%u pr=%u req=%d",
                         keSeen,enabled,transferred?1u:0,logicalPM?1u:0,bootMapping?1u:0,
                         primary?1u:0,pendingSwapRequest()?1:0);
                miro_log_append(ke);
            }
            return;
        }
        const OriginalLegacySwapRequest *request=pendingSwapRequest();
        if(request){const uint32_t nowMs=(uint32_t)(mach_absolute_time()/1000000ull);
            gSwapGapMs=nowMs-gSwapMs;gSwapMs=nowMs;}
        {
            static unsigned swSeen;
            char swLine[112];
            snprintf(swLine,sizeof swLine,"SW n=%u req=%d vs=%d gm=%ux%u len=%llu",++swSeen,request?1:0,vsyncWanted()?1:0,geomWidth,geomHeight,(unsigned long long)(bootMapping?bootMapping->getLength():0));
            miro_log_append(swLine);
        }
        /* N411: the three ways a kick can end without doing any work, each with its own number. 1 = the queue handed
         * back no request at all, 2 = a request whose validation we never recorded (a different pointer than the one
         * validateSwap() saw), 4 = a surface that is not an IOSurface. Without these the only visible symptom is
         * "thousands of kicks, no presents", which is compatible with all three. */
        if(!request){gStuckGate=1u;gStuckKicks=gStuckKicks+1u;return;}
        if(!isValidated(request)){gStuckGate=2u;gStuckKicks=gStuckKicks+1u;return;}
        // This bounded first-frame transfer preserves the original queue's
        // resource ownership. Separately gated retirement follows the copy;
        // neither path signals a hardware fence, announces a vblank or
        // claims general producer synchronization.
        // The owned GPU instrument completes its work before submission.
        // The separate original software-renderer experiment uses completed
        // synchronous CPU surfaces, with no GPU or display fence fabricated.
        OSObject *surface=nullptr;
        memcpy(&surface,reinterpret_cast<const unsigned char *>(request)+2624,sizeof(surface));
        if(!surface) {
            // Validated blank swap (all layers disabled over black): solid-fill the actual GOP.
            PE_Video blank={};
            uint32_t bw=0,bh=0;getDisplayDimensions(&bw,&bh);
            uint64_t blankLength=(uint64_t)bw*bh*4;
            unsigned pv=0;
            const uint32_t bpitch=(PE_parse_boot_argn("sheng-fb-pitch",&pv,sizeof(pv))&&pv)?pv:blank.v_rowBytes;
            if(bpitch && (uint64_t)bh*bpitch>bootMapping->getLength())
                bh=(uint32_t)(bootMapping->getLength()/bpitch);
            if(PE_current_console(&blank) || blank.v_baseAddr!=bootMapping->getPhysicalAddress() ||
               (!geomWidth && (blank.v_width!=bw || blank.v_height!=bh)) || blank.v_depth!=32 || blank.v_rotate ||
               !native_legacy_surface_bounds(bw,bh,bpitch,bootMapping->getLength(),bootMapping->getLength())) {
                native_legacy_transfer_observed(kIOReturnNotReady,request,0);retireFailed(request);return;
            }
            {const uint64_t p=phaseMark();const bool ok=native_legacy_prepare_scanout();phaseAdd(1,p);if(!ok) {native_legacy_transfer_observed(kIOReturnNotReady,request,0);retireFailed(request);return;}}
            if(!native_legacy_fill_pixels(reinterpret_cast<volatile void *>(bootMapping->getVirtualAddress()),
                bootMapping->getLength(),bpitch,bw,bh,0xff000000U)) {
                native_legacy_transfer_observed(kIOReturnBadArgument,request,0);retireFailed(request);return;
            }
            __asm__ volatile("dsb sy" ::: "memory");
            shadowValid=false;
            transferred=true;
            native_legacy_frame_observed(1,0,0,0,0,0);
            {const uint32_t colors[4]={0xff000000U,0,0,0};const uint64_t counts[4]={(uint64_t)bw*bh,0,0,0};native_legacy_frame_colors_observed(colors,counts,0);}
            native_legacy_transfer_observed(kIOReturnSuccess,request,blankLength);
            {const uint64_t p=phaseMark();finishTransfer(request);phaseAdd(2,p);}
            return;
        }
        if(!surface->metaCast("IOSurface")){gStuckGate=4u;gStuckKicks=gStuckKicks+1u;return;}
        IOMemoryDescriptor *memory=native_legacy_surface_descriptor(surface);
        PE_Video video={};
        uint32_t width=0,height=0;getDisplayDimensions(&width,&height);
        uint64_t length=(uint64_t)width*height*4;
        uint64_t sourceStride=native_legacy_surface_stride(surface);
        uint64_t allocation=native_legacy_surface_allocation(surface);
        // The firmware buffer is 1440 px per line (5760 B) while PE reports 1200 px
        // (4800 B) of the same total size; copying at the reported pitch shears each
        // row by 240 px. sheng-fb-pitch pins the real destination stride.
        static int pitchSeen=-1;
        static uint32_t pitchOverride=0;
        if(pitchSeen<0) {
            unsigned v=0;
            pitchSeen=(PE_parse_boot_argn("sheng-fb-pitch",&v,sizeof(v))&&v)?1:0;
            pitchOverride=pitchSeen?v:0;
        }
        const uint32_t pitch=pitchOverride?pitchOverride:video.v_rowBytes;
        // Never write past the firmware mapping: at the wider stride fewer rows fit.
        if(pitch && (uint64_t)height*pitch>bootMapping->getLength())
            height=(uint32_t)(bootMapping->getLength()/pitch);
        /* N413: PE_current_console() here is `*info = PE_state.video; return 0;`, so the leading negation never
         * carried information - the four terms after it did. Each one now reports itself instead of all of them
         * arriving as bit 32. */
        PE_current_console(&video);
        const bool baseOk=video.v_baseAddr==bootMapping->getPhysicalAddress();
        const bool depthOk=video.v_depth==32;
        const bool rotateOk=!video.v_rotate;
        const bool geomOk=geomWidth || (video.v_width==width && video.v_height>=height);
        const bool consoleOk=baseOk && depthOk && rotateOk && geomOk;
        {__atomic_store_n(&gPeW,video.v_width,__ATOMIC_RELAXED);
         __atomic_store_n(&gPeH,video.v_height,__ATOMIC_RELAXED);
         __atomic_store_n(&gPeDepth,(uint32_t)video.v_depth,__ATOMIC_RELAXED);
         __atomic_store_n(&gPanelW,width,__ATOMIC_RELAXED);
         __atomic_store_n(&gPanelH,height,__ATOMIC_RELAXED);}
        uint64_t b3row0=0,b3row1=0;
        gXferFmt=(uint32_t)(native_legacy_surface_format(surface)%1000u);
        const bool b3a8=nativeB3a8(native_legacy_surface_format(surface),native_legacy_surface_planes(surface)) &&
            nativeB3a8Layout(native_legacy_surface_width(surface),native_legacy_surface_height(surface),allocation,b3row0,b3row1);
        {__atomic_store_n(&nativeFrameW,(uint32_t)native_legacy_surface_width(surface),__ATOMIC_RELAXED);
         __atomic_store_n(&nativeFrameH,(uint32_t)native_legacy_surface_height(surface),__ATOMIC_RELAXED);}
        /* The surface may be smaller than the panel: the compositor now asks for a scale-to-fit blit
         * (a 1536x2048 iPad surface onto the 1440x3200 panel), so the rows actually read are the
         * source rectangle validation stored, not the panel. Measuring the surface against the panel
         * refused the frame with kIOReturnNotReady even after validation had accepted it, which is the
         * e00002d8 in the swap log and why the picture never appeared on this firmware. */
        uint32_t srcW=width,srcH=height;
        if(b3a8 && blitW && blitH &&
           blitW<=native_legacy_surface_width(surface) && blitH<=native_legacy_surface_height(surface)) {
            srcW=blitW;srcH=blitH;
        }
        {const uint32_t sf=native_legacy_surface_format(surface),sp=native_legacy_surface_planes(surface);
         __atomic_store_n(&nativeLastFmt,sf,__ATOMIC_RELAXED);__atomic_store_n(&nativeLastPlanes,sp,__ATOMIC_RELAXED);
         if(!b3a8 && !nativeBgra(sf,sp))__atomic_fetch_add(&nativeFmtDrops,1,__ATOMIC_RELAXED);}
        /* N412: this one compound condition refuses frames without leaving a trace, and on this boot it is the last
         * place a kick can disappear: kicks run, presents stay at zero, and none of the three earlier exits fired.
         * Each reason gets a bit so the refusal names itself instead of only being counted as "no frame". */
        uint32_t refuse=0;
        if(!memory) refuse|=1u;
        else if(!memory->metaCast("IOMemoryDescriptor")) refuse|=2u;
        else if(b3a8 ? allocation>memory->getLength()
                     : !native_legacy_surface_bounds(srcW,srcH,sourceStride,allocation,memory->getLength())) refuse|=4u;
        if(native_legacy_surface_width(surface)<srcW || native_legacy_surface_height(surface)<srcH) refuse|=8u;
        if(!b3a8 && !nativeBgra(native_legacy_surface_format(surface),native_legacy_surface_planes(surface))) refuse|=16u;
        if(!baseOk) refuse|=32u;
        if(!depthOk) refuse|=128u;
        if(!rotateOk) refuse|=256u;
        if(!geomOk) refuse|=512u;
        if(!native_legacy_surface_bounds(width,height,pitch,bootMapping->getLength(),bootMapping->getLength())) refuse|=64u;
        /* N413: the geometry term is advisory only. The memory a blit writes is bootMapping, already bounded by the
         * check above, so a firmware mode that disagrees with the panel cannot overshoot anything - it only means PE
         * is describing an older mode. The other reasons still refuse. */
        if(refuse & ~512u) {
            __atomic_store_n(&gRefuseMask,refuse,__ATOMIC_RELAXED);
            gStuckGate=8u;gStuckKicks=gStuckKicks+1u;
            native_legacy_transfer_observed(kIOReturnNotReady,request,0);retireFailed(request);return;
        }
        /* N432: the hold sits after the refusals so a frame that could never be shown still reports why, and before both
         * the copy and the hand-off so neither writes over the board. */
        if(nativeHoldGate()){
            gHoldDrops=gHoldDrops+1u;
            /* N437: once every 64 dropped submits, read a grid of the surface's own codes. Plane 0 is one 32-bit word
             * a pixel with the blue field in bits 11..2, so the code the conversion would use is (word >> 2) & 255.
             * Only min and max are kept: the question is whether black in the source is 0 or something higher. */
            /* N438: dense rows, every pixel, both buffers. The first grid sampled one pixel in 64 and in a light UI it
             * never met black text, which is why it came back with 96 as the darkest code - a number that describes the
             * grid, not the frame. */
            if((gHoldDrops & 255u)==1u && memory && b3a8 && b3row0 && srcW && srcH && b3row0*srcH<=memory->getLength()) {
                IOMemoryMap *smp=memory->map(kIOMapAnywhere|kIOMapReadOnly);
                if(smp) {
                    const uint8_t *base=(const uint8_t *)smp->getVirtualAddress();
                    unsigned lo=255u,hi=0u;
                    for(uint32_t y=0;y<srcH;y+=4u) {
                        const uint32_t *row=(const uint32_t *)(base+(uint64_t)y*b3row0);
                        for(uint32_t x=0;x<srcW;x++) {
                            const unsigned code=(row[x]>>2)&255u;
                            if(code<lo)lo=code;
                            if(code>hi)hi=code;
                        }
                    }
                    smp->release();
                    if(lo<=hi){gSurfMin=lo;gSurfMax=hi;}
                }
                /* The scanout the client drew into: same question, read with the display's own pitch. */
                const uint8_t *dst=(const uint8_t *)nativeFlipDst(reinterpret_cast<void *>(bootMapping->getVirtualAddress()));
                if(dst && pitch && height) {
                    unsigned dlo=255u,dhi=0u,blk=0u;
                    for(uint32_t y=0;y<height;y+=4u) {
                        const uint32_t *row=(const uint32_t *)(dst+(uint64_t)y*pitch);
                        for(uint32_t x=0;x<width;x++) {
                            const unsigned code=row[x]&255u;   /* 8-bit BGRA: blue in the low byte */
                            if(code<dlo)dlo=code;
                            if(code>dhi)dhi=code;
                            if(code<=8u)blk++;
                        }
                    }
                    if(dlo<=dhi){gDstMin=dlo;gDstMax=dhi;gDstBlack=blk>999u?999u:blk;}
                }
            }
            native_legacy_transfer_observed(kIOReturnNotReady,request,0);retireFailed(request);return;}
        // The diagnostic renderer repaints the page over the scanout until it is told the system owns the display; the GPU path needs that as much
        // as the CPU copy (int-093: accepted swaps were GPU-copied under a page that kept drawing).
        if(!gpuBypass) {
            {const uint64_t p=phaseMark();const bool ok=native_legacy_prepare_scanout();phaseAdd(1,p);if(!ok) {native_legacy_transfer_observed(kIOReturnNotReady,request,0);retireFailed(request);return;}}
        }
        /* The hand-off can describe a frame in either shape the compositor uses: a BGRA surface at the panel's size, or the
         * 10-bit two-plane surface the compositor picks once a Metal device exists (sheng-fb-gpu-b3=1). The second one is a
         * different size and a different format, so a client that serves it scales and converts it; a client that cannot
         * fails the copy, which is one counted fallback and gpuBypass below, and the CPU path keeps the picture. */
        static int gpuB3=-1;
        /* N260: the value is kept, not flattened to yes/no. 1 is b3a8 only, exactly as before; 3 also lets the hand-off
         * describe a BGRA surface of any size, which the client can now sample onto the panel (scanout_bgra_scale in
         * shaders/scanout_convert.ll). The command line sits at its ceiling, so this rides an argument that is already
         * there rather than adding one; sheng-fb-gpu-b3=1 restores the old behaviour without a rebuild. */
        if(gpuB3<0){unsigned v=0;gpuB3=(PE_parse_boot_argn("sheng-fb-gpu-b3",&v,sizeof v)&&v)?(int)v:0;}
        uint32_t gpuFormat=0,gpuW=0,gpuH=0;uint64_t gpuStride=0;
        if(b3a8) {
            if(gpuB3 && b3row0) {
                gpuFormat=4u /*NGP_B3A8*/;gpuStride=b3row0;
                gpuW=(uint32_t)native_legacy_surface_width(surface);
                gpuH=(uint32_t)native_legacy_surface_height(surface);
            }
        } else {
            /* The client's plain path is a 1:1 blit and it checks the frame against the panel on both axes, so a BGRA
             * surface that is not the panel's size cannot be served by it. Offering one was a refused frame
             * (kBadFrame, the code the panel showed) and a skip window of 68 ms copies for every scroll that used a
             * different surface. Described honestly, it is simply not offered: the CPU copy scales it. */
            const uint32_t sw=(uint32_t)native_legacy_surface_width(surface),sh=(uint32_t)native_legacy_surface_height(surface);
            {__atomic_store_n(&nativeNoOfferW,sw,__ATOMIC_RELAXED);__atomic_store_n(&nativeNoOfferH,sh,__ATOMIC_RELAXED);
             __atomic_store_n(&nativeNoOfferBpp10,sw?uint32_t((sourceStride*10ull)/sw):0u,__ATOMIC_RELAXED);}
            /* N254: a padded pitch is not a reason to refuse the frame. The client handles a source pitch that
             * differs from the scanout's - it builds a linear texture over the surface pages and lets the blit
             * write rows at the scanout's pitch, or copies row by row when the pitch cannot be tiled - and it
             * validates stride*(height-1)+row <= bytes itself. Requiring exactly width*4 here sent every padded
             * BGRA frame to the CPU copy for nothing, which is half of what the pacing page was counting. What
             * stays required is what the client cannot do: a whole number of pixels per row, and the panel's
             * size, because the BGRA path is a blit and does not scale. */
            /* N260: with gpuB3>=3 the client scales (scanout_bgra_scale), so the panel's size stops being a requirement.
             * That requirement is why roughly half of the desktop's frames were never offered and were copied whole on
             * the CPU: translating BGRA runs one for one, but drawing it runs at the UI's own size. A client that cannot
             * scale the frame refuses it (kBadFrame), which is the counted fallback and the bypass this path already
             * has, so a plugin without the kernel loses nothing but the attempt. */
            if((gpuB3>=3 || (sw==width && sh==height)) && sourceStride>=(uint64_t)sw*4ull && !(sourceStride&3u)) {
                gpuFormat=1u /*NGP_BGRX8888*/;gpuStride=sourceStride;gpuW=sw;gpuH=sh;
            }
        }
        if(!gpuFormat && !gpuBypass) {__atomic_store_n(&nativeNoOfferNs,mach_absolute_time(),__ATOMIC_RELAXED);
            __atomic_fetch_add(&nativeNoOfferCount,1,__ATOMIC_RELAXED);}
        /* Retire the frame the previous submit handed over, before this one is offered. The family advances one
         * generation per submit and completes only the generation it is on, so the retirement has to happen inside a
         * submit and before the queue moves - that is the invariant every panic in this driver broke
         * (finishTransfer -> completeCurrentSwap -> assert). Doing it here rather than after the offer costs nothing
         * in the common case, because the frame was handed over a whole interval ago, and it keeps the submit off the
         * client's own latency: the GPU keeps one frame in flight while the compositor keeps its cadence, which is the
         * difference between the frame rate the client can sustain and the frame rate the compositor is allowed. */
        bool servedLast=false;
        if(gpuRequest) {
            const uint64_t seq=__atomic_load_n(&native_gop_offer_seq,__ATOMIC_ACQUIRE);
            /* N427: the porting guide is explicit about this one - the compositor submits the swap when its command
             * buffer is scheduled, not when the GPU has finished, so a display that flips without waiting scans a
             * surface the GPU is still writing and the panel flickers. 4.8 ms is shorter than a 120 Hz interval
             * (8.3 ms), so the wait timed out on a healthy frame - `fl` bit 0 was clear - and the flip went ahead
             * anyway. The bound now spans a whole interval plus the client's own 1-4 ms completion latency. */
            for(unsigned waited=0;waited<60u && gpuRequest;waited++) {
                if(__atomic_load_n(&native_gop_done_seq,__ATOMIC_ACQUIRE)==seq)break;
                /* N245: 200 us steps, not 1 ms ones. The completion is published from the client's thread somewhere between 1 and
                 * 4 ms after the offer, and a 1 ms grid rounds every retire up to the next whole millisecond - on the display's
                 * own work loop, ahead of the next frame. Five times finer with the same 24-step bound (4.8 ms). */
                IODelay(200);
            }
            const bool served=__atomic_load_n(&native_gop_done_seq,__ATOMIC_ACQUIRE)==seq;
            servedLast=served;
            finishGpuSwap(served?(int)__atomic_load_n(&native_gop_done_status,__ATOMIC_RELAXED):-2);
        }
        nativeFlipBegin(pitch,bootMapping->getPhysicalAddress(),
                        reinterpret_cast<void *>(bootMapping->getVirtualAddress()),bootMapping->getLength());
        /* N287: the frame the client finished is the one to show now. Flipping here - after its completion, before this
         * frame is offered - is what keeps the pair in step: the client is always pointed at the buffer the panel is not
         * scanning, and the pipes move onto its work a whole interval after it was written, never during it. The
         * comparison guards the case where a CPU frame in between already presented that same buffer. */
        {
            /* N335: the gate, term by term. nativeFlipGpu() is cheap (a cached boot-arg) but it is asked
             * once and the answer is reused, so what is painted is what the decision actually used. */
            const bool fg=nativeFlipGpu();
            const bool tm=(gGpuTarget==(uint32_t)nativeFlipOffscreenOffset());
            gFlipGate=(servedLast?1u:0u)|(gFl.ready?2u:0u)|(fg?4u:0u)|(tm?8u:0u);
            /* N337: the flip moved into finishGpuSwap. Doing it here as well would flip twice for the same
             * frame - once on its completion, once when the next submit noticed it. */
        }
        bool refusedFrame=false;
        /* N320: nobody to hand a frame to unless a client has actually mapped this scanout at least once. Without
         * that check the offer is accepted by the presenter with no user client behind it, the frame is never
         * completed, and every submit pays the timeout fallback - the one path that mixes the same-submit retirement
         * with a frame nobody will ever finish. `native_gop_scanout_map_diag[1]` counts the descriptors answered, so it
         * is exactly "a client has been here". */
        const bool clientSeen = native_gop_scanout_map_diag[1] != 0;
        /* N596: name the gate that sends this frame to the CPU copy. */
        if(!gpuBypass) {
            if(!gpuFormat) __atomic_fetch_add(&nativeCpuNoFormat,1,__ATOMIC_RELAXED);
            else if(!clientSeen) __atomic_fetch_add(&nativeCpuNoClient,1,__ATOMIC_RELAXED);
            else if(gGpuClientDead) __atomic_fetch_add(&nativeCpuDead,1,__ATOMIC_RELAXED);
        }
        if(gpuFormat && !gpuBypass && clientSeen && !gGpuClientDead && (!nativeFlipMode() || nativeFlipGpu())) {
            /* Two attempts. An offer is refused for exactly one reason: the previous frame is still in the client's
             * hands. Waiting for that frame and asking again turns a 68 ms CPU copy into a frame the GPU serves in
             * the couple of milliseconds it was already spending on the one before it. The retry is also what keeps
             * the queue in order - this family advances one generation at a time, so a copy is only ever taken when
             * nothing is outstanding, which is the one condition under which retiting it does not trip
             * completeCurrentSwap. The wait is bounded, happens only on refusal, and the abort below is the case
             * where the client is not coming back at all. */
            for(unsigned attempt=0;attempt<2u;attempt++) {
                /* N287: with the flip on, this frame goes into the buffer the panel is not scanning. Without it (or
                 * when the second buffer could not be placed) the offset is 0, which is the firmware framebuffer and
                 * exactly what this path always did. */
                const uint32_t dstOffset=(uint32_t)nativeFlipClientDst();
                if(native_legacy_gpu_offer(this,memory,gpuStride,gpuW,gpuH,gpuFormat,dstOffset)) {
                    gGpuTarget=dstOffset;
                    if(gKeepMem!=memory) {
                        if(gKeepMem)gKeepMem->release();
                        gKeepMem=memory;
                        if(gKeepMem)gKeepMem->retain();
                    }
                    gKeepStride=gpuStride;gKeepW=gpuW;gKeepH=gpuH;gKeepFmt=gpuFormat;gKeepOff=dstOffset;
                    {char go[96];snprintf(go,sizeof go,"GO offer f=%u w=%u h=%u st=%llu",gpuFormat,gpuW,gpuH,(unsigned long long)gpuStride);miro_log_append(go);}
                    // The GPU writes the scanout memory behind the CPU's back: the differential copy's picture of it is stale from now on.
                    native_legacy_swap_stage(1);
                    __atomic_fetch_add(&nativeRateOfferCount,1,__ATOMIC_RELAXED);
                    if(!gpuLimitAbs){unsigned ms=0;if(!PE_parse_boot_argn("sheng-fb-gpu-ms",&ms,sizeof ms)||!ms)ms=120;
                        nanoseconds_to_absolutetime((uint64_t)ms*1000000ull,&gpuLimitAbs);}
                    gpuPendingSince=mach_absolute_time();
                    shadowValid=false;gpuRequest=request;gpuLength=length;transferred=true;
                    /* N316: retire here, while this request is still the queue head. One submit later the head is
                     * the frame the compositor queued behind it and activateOnlyPendingSwap refuses on `head !=
                     * request` - which is exactly what N315 measured (current empty, head mismatched, GPU frames
                     * skipped 1:1). A refused retirement never reaches completeCurrentSwap, the fence never signals,
                     * and the compositor blocks on it for ever: the freeze. The cost is that the fence fires while
                     * the GPU is still writing; the compositor can then reuse the source surface one frame early. */
                    retireInSubmit(request);
                    gGpuRetiredNow=true;
                    /* Not waited for here. Every reading we have says the submit must not sit on the client: with the
                     * fence interrupt unattached a wait is quantised to the sixteen millisecond safety slice, and a
                     * submit that blocks for that long sets the pace for the whole compositor. The frame is retired at
                     * the top of the next submit, which is inside a submit and before the queue moves, so the ordering
                     * the family enforces still holds. */
                    /* N249: the served path returns here, so the page has to be painted before it does or
                     * the numbers would only ever update on the CPU fallbacks. Cheap: six three-digit plates. */
                    /* The plates go where this frame was drawn, which is the buffer about to be shown (N287: with
                     * the flip on, the firmware framebuffer is only half of the time). */
                    /* N368: nothing is painted here any more. This is the surface the client is about to draw into; the live thread
                     * already owns the plates on the scanned buffer, and a second writer here is what put two different
                     * numbers into the two buffers. */
                    return;
                }
                if(attempt || !gpuRequest) break;
                refusedFrame=true;
                __atomic_fetch_add(&nativeRefuseCount,1,__ATOMIC_RELAXED);
                __atomic_store_n(&nativeRefuseNs,mach_absolute_time(),__ATOMIC_RELAXED);
                /* Wait for the frame the client is holding, in small steps so the completion can land on its own
                 * thread. 120 ms is the point at which the client is treated as gone - the same verdict the vsync
                 * watchdog reaches, and the abort below retires the frame in order rather than out of it. */
                /* N373: this loop is the frame rate, and it was set to 120 ms on the assumption that a refusal means the
                 * client is gone. It is not: a refusal means the client has not picked the last frame up yet, and waiting
                 * inside its own submit guarantees it never will - the compositor is blocked here, so it cannot render the
                 * frame whose completion is being waited for. N371's board measured the result: 8 fps, 516 fence waits
                 * timed out, kick count 66 against 19 GPU offers, every refused frame paying the full 208 ms of the two
                 * loops. Fifteen steps is 3 ms: long enough for a completion that is already in flight, short enough that a
                 * real refusal costs one frame and not a fifth of a second. */
                for(unsigned waited=0;waited<15u && gpuRequest;waited++) IODelay(200);
            }
            if(gpuRequest) finishGpuSwap(-2);
        }
        /* This frame is about to be copied on the CPU, and the copy retires its swap at the end. The family advances
         * one generation at a time and retires only the generation it is on, so a copy that completes while an older
         * GPU frame is still outstanding reaches completeCurrentSwap for a generation the queue has not advanced to:
         * that is the kernel exception whose backtrace is finishTransfer -> completeCurrentSwap -> opaque34, and it
         * needs no exotic timing, only one refused offer followed by a CPU copy. Retire the overdue frame first, in
         * order. The call clears gpuRequest, hands the frame the client still holds back to the queue and sets the
         * bypass that keeps the next frames on this path until the following kick, which is the policy already used
         * when a client loses a frame. */
        if(gpuRequest) finishGpuSwap(-2);
        /* N378: a frame the GPU did not serve in time is dropped, not copied.
         *
         * N377 froze with every counter in agreement: 483 offers, 483 completions, 602 = state 2 (Done), reason 0,
         * hangs 0, faults 0, flip gate 15 - and the compositor never submitted again. Nothing in this driver left a
         * mark, because the one thing here that can park a client thread silently is the CPU copy: it writes about
         * eighteen megabytes into the scanout and then waits on `dsb sy` for those writes to retire, and a posted write
         * that never retires parks the thread for ever. The plate thread hung exactly that way two builds ago, writing
         * the same memory. And it is not rare: 193 of 676 frames were taking this path.
         *
         * So the frame is retired either way - the picture stays one interval behind instead of risking a dead core.
         * The old note here said dropping made the display worse; that was measured when a drop also meant an empty
         * queue. With the GPU hand-off in place the next frame is already on its way. */
        /* N414: the drop was meant for a frame the GPU was handed and did not finish. A frame that was never
         * offered has no such reservation - gpuFormat stayed 0, so nothing was ever in flight - and dropping it
         * is the silent black panel this boot has been chasing: every swap accepted, zero offers, zero presents,
         * nothing copied. Only a frame that could actually be offered may be dropped here; one the GPU cannot
         * describe at all falls through to the CPU copy, which is the only thing that can still put it on glass. */
        /* N423: N414/N415 let an un-offered frame through to the CPU copy, which was the only way to a picture while
         * nothing served the hand-off. The client does serve it now (the scanout stage reports PF r0 and the offer
         * sequence climbs), so a copy is no longer a rescue: it writes the buffer the client is drawing into and the
         * panel alternates between two writers, which is the flicker. Back to dropping: the GPU already has the frame. */
        if(nativeFlipGpu() && gFl.ready && !gGpuClientDead) {
            nativeRateTick();
            nativeRetireSample(kRetireRefused);
            __atomic_store_n(&nativeLastCpuTag,1,__ATOMIC_RELAXED);
            __atomic_fetch_add(&nativeDropCount,1,__ATOMIC_RELAXED);
            __atomic_store_n(&nativeLastCpuW,width,__ATOMIC_RELAXED);
            __atomic_store_n(&nativeLastCpuH,height,__ATOMIC_RELAXED);
            __atomic_store_n(&nativeLastCpuB3,b3a8?1u:0u,__ATOMIC_RELAXED);
            __atomic_store_n(&nativeLastCpuStride,(uint32_t)sourceStride,__ATOMIC_RELAXED);
            __atomic_fetch_add(&nativeRateCpuCount,1,__ATOMIC_RELAXED);
            retireFailed(request);
            return;
        }
        /* A frame the hand-off did not serve is copied when the GPU path is not the one in use. */
        nativeRateTick();
        nativeRetireSample(refusedFrame?kRetireRefused:kRetireOther);
        __atomic_store_n(&nativeLastCpuTag,2,__ATOMIC_RELAXED);
        __atomic_fetch_add(&nativeCopyCount,1,__ATOMIC_RELAXED);
        __atomic_store_n(&nativeLastCpuW,width,__ATOMIC_RELAXED);
        __atomic_store_n(&nativeLastCpuH,height,__ATOMIC_RELAXED);
        __atomic_store_n(&nativeLastCpuB3,b3a8?1u:0u,__ATOMIC_RELAXED);
        __atomic_store_n(&nativeLastCpuStride,(uint32_t)sourceStride,__ATOMIC_RELAXED);
        __atomic_fetch_add(&nativeRateCpuCount,1,__ATOMIC_RELAXED);
        {
            char cf[192];
            snprintf(cf,sizeof cf,"CF a w=%u h=%u sw=%llu sh=%llu ss=%llu al=%llu ml=%llu p=%u cok=%d b3=%d",
                     width,height,
                     (unsigned long long)native_legacy_surface_width(surface),
                     (unsigned long long)native_legacy_surface_height(surface),
                     (unsigned long long)sourceStride,(unsigned long long)allocation,
                     (unsigned long long)memory->getLength(),pitch,consoleOk?1:0,b3a8?1:0);
            miro_log_append(cf);
        }
        const uint64_t mapMark=phaseMark();
        /* kIOMapReadOnly alone leaves this a device mapping, where every access is one ordered bus
         * transaction: the conversion read 18 MB at 160 MB/s (116 ms) however the loop was written.
         * Write-combining is Normal Non-cacheable - still uncached, so a surface the GPU wrote cannot
         * come back stale - but reorderable, so the core holds several loads in flight. That is what
         * turns the read into a stream instead of a queue of round trips. */
        /* A cacheable mapping would let the core prefetch this 22 MB surface instead of paying a bus
         * round trip per 16 bytes, which is where 140 of the 158 ms went. The catch is coherence: if
         * the compositor writes the surface through a mapping that bypasses the cache, a cached read
         * can serve stale lines, and the picture stops moving. It is a boot argument, and the log
         * says which mapping was taken, so the experiment costs one reboot either way. */
        static int srcCache=-1;
        if(srcCache<0){unsigned v=0;srcCache=(PE_parse_boot_argn("sheng-fb-src-cache",&v,sizeof v)&&v==1)?1:0;}
        IOMemoryMap *source=memory->map(kIOMapAnywhere|kIOMapReadOnly|
                                       (srcCache?kIOMapDefaultCache:kIOMapWriteCombineCache));
        int cacheTaken=srcCache?1:0;
        if(!source && srcCache) {
            source=memory->map(kIOMapAnywhere|kIOMapReadOnly|kIOMapWriteCombineCache);
            cacheTaken=0;
        }
        nativeSrcCached=(cacheTaken==1);
        {
            static int said=-1;
            if(said!=cacheTaken) {
                said=cacheTaken;
                char sc[64];
                snprintf(sc,sizeof sc,"SC cache=%d ok=%d",cacheTaken,source?1:0);
                miro_log_append(sc);
            }
        }
        phaseAdd(3,mapMark);
        if(!source || !source->getVirtualAddress() || source->getLength()<allocation) {
            OSSafeReleaseNULL(source);native_legacy_transfer_observed(kIOReturnNoMemory,request,0);retireFailed(request);return;
        }
        if(nativeSrcCached) {
            const uint64_t mapLength=source->getLength();
            nativeSrcInvalidate((const void *)source->getVirtualAddress(),
                                allocation<mapLength?allocation:mapLength);
        }
        /* A mapping shorter than the surface's declared rows is information, not a
         * reason to drop the frame: copy the rows that are actually mapped and say
         * how many were skipped, so a short map shows a picture instead of nothing. */
        uint32_t copyRows=height;
        {
            const uint64_t mapLength=source->getLength();
            const uint64_t rowBytes=b3a8?b3row0:sourceStride;
            /* A scale blit reads srcH surface rows and writes height panel rows, so the map budget
             * applies to the rows read; clamping the written rows by the source map would leave the
             * bottom of the panel stale. */
            uint32_t readRows=b3a8?srcH:copyRows;
            if(rowBytes) {uint64_t fit=mapLength/rowBytes;if(fit<readRows)readRows=(uint32_t)fit;}
            if(b3a8) srcH=readRows; else copyRows=readRows;
            {
                char cf[96];
                snprintf(cf,sizeof cf,"CF b mpl=%llu rows=%u/%u src=%ux%u",(unsigned long long)mapLength,
                         copyRows,height,srcW,srcH);
                miro_log_append(cf);
            }
            if(!copyRows || !srcH) {OSSafeReleaseNULL(source);native_legacy_transfer_observed(kIOReturnBadArgument,request,0);retireFailed(request);return;}
        }
        {
        const uint64_t copyMark=phaseMark();
        const bool scalePresent=b3a8 && (srcW!=width || srcH!=copyRows);
        bool copied=false;
        if(b3a8) {
            /* N280: into the buffer that is not on the panel; the flip after the copy puts it there. */
            volatile void *dstSurface=reinterpret_cast<volatile void *>(nativeFlipDst(reinterpret_cast<void *>(bootMapping->getVirtualAddress())));
            const uint64_t dstBytes=nativeFlipDstLength(bootMapping->getLength());
            const void *srcSurface=reinterpret_cast<const void *>(source->getVirtualAddress());
            copied = scalePresent
                   ? nativeB3a8Scale(dstSurface,dstBytes,pitch,srcSurface,source->getLength(),
                                     b3row0,b3row1,srcW,srcH,width,copyRows,nativeB3a8Order())
                   : nativeB3a8Copy(dstSurface,dstBytes,pitch,srcSurface,source->getLength(),
                                    b3row0,width,copyRows);
        } else {
            nativePathCode=4;
            /* N284: this branch had been left on the boot framebuffer, so with the flip on, the frame went to A while
             * the plates went to B and the panel showed a black screen with six numbers on it (N283). */
            copied = nativeBgraCopy(reinterpret_cast<volatile void *>(nativeFlipDst(reinterpret_cast<void *>(bootMapping->getVirtualAddress()))),
                                    nativeFlipDstLength(bootMapping->getLength()),pitch,
                                    reinterpret_cast<const void *>(source->getVirtualAddress()),
                                    source->getLength(),sourceStride,width,copyRows);
        }
        if(nativeB3a8PanelDbg())
            nativeB3a8ProbePaintBoth(pitch,width,reinterpret_cast<void *>(bootMapping->getVirtualAddress()));
        {uint64_t ns=0;absolutetime_to_nanoseconds(mach_absolute_time()-copyMark,&ns);
         __atomic_store_n(&nativeB3a8CopyNs,ns,__ATOMIC_RELAXED);}
        phaseAdd(5,copyMark);
        if(!copied) {
            miro_log_append("CF c first copy refused");
            OSSafeReleaseNULL(source);native_legacy_transfer_observed(kIOReturnBadArgument,request,0);retireFailed(request);return;
        }
        /* N285/N286: the same thirty-two points in the compositor's surface and in the buffer the pipes are about to be
         * pointed at, counted as all-zero words. Both numbers at once answer what one cannot: the source says whether
         * the frame that arrives is black to begin with, the destination whether it arrived at all. */
        {
            gCopyRows=copyRows;gCopyB3a8=b3a8?1u:0u;gCopyMismatch=0;gCopySrcZero=0;
            if(copied && copyRows>300u) {
                const uint32_t dstPitch=(uint32_t)pitch;
                const uint32_t srcPitch=(uint32_t)(b3a8?b3row0:sourceStride);
                const volatile uint32_t *d=(const volatile uint32_t *)nativeFlipDst(reinterpret_cast<void *>(bootMapping->getVirtualAddress()));
                const uint32_t *sp=(const uint32_t *)source->getVirtualAddress();
                for(unsigned i=0;i<32u;i++) {
                    const uint32_t y=100u+(uint32_t)((uint64_t)i*(copyRows-200u)/32u);
                    const uint32_t x=200u+(uint32_t)((uint64_t)i*1000u/32u);
                    if(!d[(uint64_t)y*(dstPitch/4u)+x])++gCopyMismatch;
                    if(srcPitch && !sp[(uint64_t)y*(srcPitch/4u)+x])++gCopySrcZero;
                }
            }
        }
        }
        // The two content scans read every pixel again; they only describe the first frames (the probe keeps 32).
        if(scanBudget && !b3a8) {
            --scanBudget;
            uint64_t scan[5];
            if(native_legacy_frame_scan(reinterpret_cast<const void *>(source->getVirtualAddress()),source->getLength(),sourceStride,width,copyRows,scan))
                native_legacy_frame_observed(0,scan[0],scan[1],scan[2],scan[3],scan[4]);
            uint32_t colors[4];uint64_t counts[4],other=0;
            if(native_legacy_frame_colors(reinterpret_cast<const void *>(source->getVirtualAddress()),source->getLength(),sourceStride,width,copyRows,colors,counts,&other))
                native_legacy_frame_colors_observed(colors,counts,other);
        }
        if(!native_legacy_prepare_scanout()) {
            OSSafeReleaseNULL(source);native_legacy_transfer_observed(kIOReturnNotReady,request,0);retireFailed(request);return;
        }
        phaseAdd(4,kickT0);
        uint64_t copyStart;__asm__ volatile("isb\n\tmrs %0, cntpct_el0":"=r"(copyStart));
        uint64_t stored=UINT64_MAX;
        if(b3a8) {
            /* The two-plane conversion above is the store: it wrote every visible
             * pixel as 8-bit BGRA. The differential and plain copies below read the
             * same buffer with a single row stride, which a plane layout does not
             * have (the surface reports 1472 bytes for a 1440 px plane-1 row), so
             * they can only fail. Treat the frame as stored and account it. */
            stored=length;
        } else {
            // Store only what changed since the previous frame (the scanout memory is slow device memory).
            uint64_t need=(uint64_t)width*height*4;
            // Differential copy is opt-in (sheng-fb-diff=1): on hardware it reads the whole source every frame and was not faster
            // than the plain copy (143-285 ms per swap either way), and the first boots with it were followed by an unresponsive
            // lock screen that disappeared with the plain copy (int-005).
            static int diffOff=-1;
            if(diffOff<0){unsigned v=0;PE_parse_boot_argn("sheng-fb-diff",&v,sizeof v);diffOff=(v!=1);}
            /* N284: the differential copy compares against what the buffer held last time, and with two buffers the one
             * being written holds the frame before last - so it is off while the flip is on. */
            if(nativeFlipMode())diffOff=1;
            if(!diffOff && !shadow && need<=(64ull<<20)){shadow=IOMallocAligned((vm_size_t)need,16384);if(shadow){shadowBytes=need;shadowValid=false;}}
            if(!diffOff && shadow && shadowBytes>=need)
                stored=native_legacy_copy_diff(reinterpret_cast<volatile void *>(nativeFlipDst(reinterpret_cast<void *>(bootMapping->getVirtualAddress()))),
                    nativeFlipDstLength(bootMapping->getLength()),pitch,reinterpret_cast<const void *>(source->getVirtualAddress()),
                    source->getLength(),sourceStride,width,height,shadow,shadowValid);
            if(stored!=UINT64_MAX)shadowValid=true;
        }
        if(!b3a8 && stored==UINT64_MAX) {
            shadowValid=false;
            if(!native_legacy_copy_pixels(reinterpret_cast<volatile void *>(nativeFlipDst(reinterpret_cast<void *>(bootMapping->getVirtualAddress()))),
                nativeFlipDstLength(bootMapping->getLength()),pitch,reinterpret_cast<const void *>(source->getVirtualAddress()),
                source->getLength(),sourceStride,width,copyRows)) {
                OSSafeReleaseNULL(source);native_legacy_transfer_observed(kIOReturnBadArgument,request,0);retireFailed(request);return;
            }
            stored=length;
        }
        __asm__ volatile("dsb sy" ::: "memory");
        if(nativeDstCached && bootMapping && !gFl.ready)
            nativeDstClean(reinterpret_cast<volatile void *>(bootMapping->getVirtualAddress()),
                           (uint64_t)height*(uint64_t)pitch);
        {
            static int rulerOn=-1;
            if(rulerOn<0){unsigned v=0;rulerOn=(PE_parse_boot_argn("sheng-fb-ruler",&v,sizeof v)&&v==2)?1:0;}
            if(rulerOn==1)miroRulerPaint(reinterpret_cast<volatile void *>(bootMapping->getVirtualAddress()),
                                         bootMapping->getLength(),pitch,width,3200u);
        }
        {uint64_t copyEnd;__asm__ volatile("isb\n\tmrs %0, cntpct_el0":"=r"(copyEnd));
         native_legacy_copy_timing_observed(copyEnd-copyStart,stored);}
        OSSafeReleaseNULL(source);
        nativeFlipPresent(true);
        transferred=true;
        gXferOk=gXferOk+1u;
        native_legacy_transfer_observed(kIOReturnSuccess,request,length);
        {const uint64_t p=phaseMark();finishTransfer(request);phaseAdd(2,p);}
    }
    // The GPU client reported its copy (status 0) or lost it. Success retires the swap like a finished copy; anything else uses the CPU copy.
    void finishGpuSwap(int status) {
        const OriginalLegacySwapRequest *request=gpuRequest;
        if(!request) {
            /* N370: this is the freeze, and it is not on the GPU side at all.
             *
             * Every present in this driver lives inside this function, and this function returned here - so a frame the
             * client finished after the submit that offered it had already let go was retired by the client's own thread,
             * completed, counted, and then thrown away without ever reaching the glass. N369's plate shows it exactly:
             * offer 45..54, completions 46..48, gGpuFlipBroken clear, client alive, consecutive failures 1 - and presents 4,
             * fps 0. The frames were finished; nobody showed them. N336 wrote the same observation down and answered it by
             * moving the present into the request path; this is the other half, for the completions that arrive outside it.
             *
             * The pixels are in the buffer the client was pointed at, which is what gGpuTarget names. Present them. */
            if(status==0 && nativeFlipGpu() && gFl.ready && !gGpuFlipBroken &&
               (gFlMode || gGpuTarget==(uint32_t)nativeFlipOffscreenOffset())) { nativeFlipPresent(false); fpsCount(true); }
            return;
        }
        const uint64_t pendingSince=gpuPendingSince;
        gpuRequest=nullptr;gpuPendingSince=0;
        /* N316: read and clear in one place, so the four exits below agree on it. */
        const bool gpuRetiredNow=gGpuRetiredNow;
        gGpuRetiredNow=false;
        gSwapCalls++;
        if(status==0) gSwapOk++; else gSwapFail++;   /* N255: the retire got a refused or timed-out client */
        if(status==0) gGpuRunTimeouts=0;
        else {
            /* N379: six misses in a row used to end the GPU path for the rest of the boot, and N378's plate caught what
             * that does: 884 = 070 101 006 - the client written off, offers frozen at 152 while the compositor was still
             * alive, screen dead. At 120 Hz the panel interval is 8.3 ms and the present is waited for 4.8 ms of it, so a
             * miss is the ordinary case, not a verdict. A missed frame is retired (N378 drops it instead of copying), the
             * next submit offers again, and a late completion still presents through the completion path (N370). The
             * counter stays, because it is the measurement; it just no longer condemns anything. */
            gGpuRunTimeouts=gGpuRunTimeouts+1;
        }
        if(status==0) {
            /* N337: the flip lives here.
             *
             * N336 said the client does complete its frames (3 of 6 offers, status 0) - it completes them
             * between submits, from its own thread, and that call clears gpuRequest. The next submit then
             * finds gpuRequest false, skips the wait that sets servedLast, and never reaches the one call
             * site of nativeFlipPresent(). The panel kept the boot picture while the client worked.
             *
             * A frame that finished is exactly a frame whose pixels exist, so this is where the pipes
             * should move onto it: no 4.8 ms budget, no race with the submit that follows. */
            if(nativeFlipGpu() && gFl.ready && !gGpuFlipBroken &&
               (gFlMode || gGpuTarget==(uint32_t)nativeFlipOffscreenOffset())) { nativeFlipPresent(false); fpsCount(true); }
            /* What the GPU actually left in the scanout, read back across one row. Six samples 240 px apart settle the two
             * possible shapes of this fault at once: if they are equal the buffer itself holds the frame six times (the
             * client scaled into the wrong destination geometry), and if they differ the buffer holds one picture and the
             * panel is scanning it with a row pitch other than the one written (a kernel-side geometry problem). */
            {static int probe=0;
             if(probe<4 && bootMapping && geomWidth) {
                 probe++;
                 uint32_t pv=0;
                 const uint32_t pitch=(PE_parse_boot_argn("sheng-fb-pitch",&pv,sizeof pv)&&pv)?pv:(uint32_t)geomWidth*4u;
                 const volatile uint32_t *base=(const volatile uint32_t *)bootMapping->getVirtualAddress();
                 const uint32_t y=geomHeight>8?geomHeight/3u:0u;
                 char rb[96];int n=0;
                 n+=snprintf(rb+n,sizeof rb-n,"RB y=%u",y);
                 for(uint32_t k=0;k<6;k++) {
                     // 240 px apart on purpose: 1440/6, so equal values mean the buffer itself repeats every sixth of a row.
                     const uint32_t x=100u+240u*k;
                     n+=snprintf(rb+n,sizeof rb-n," %08x",base[(uint64_t)y*(pitch/4u)+x]);
                 }
                 miro_log_append(rb);
             }}
            /* The period is only meaningful between two frames the GPU finished: a CPU frame between them would
             * report the copy time instead of the hand-off's own cadence. */
            {static uint64_t previousGpu;
             const uint64_t now=mach_absolute_time();
             uint64_t periodNs=0, serviceNs=0;
             /* N252: lastFrameByGpu is cleared by every CPU frame, and one runs between GPU frames far more often
              * than the offer counters suggest, so the pair was never true at the same time and no sample was ever
              * taken. The only fact the period needs is that a previous GPU completion exists; a CPU frame in between
              * then shows up as one long period, which is true and worth seeing. */
             if(previousGpu) {uint64_t ns=0;absolutetime_to_nanoseconds(now-previousGpu,&ns);
                 periodNs=ns;
                 __atomic_store_n(&nativeB3a8GpuPeriodNs,ns,__ATOMIC_RELAXED);}
             previousGpu=now;gpuLastDoneNs=now;
             __atomic_store_n(&nativeLastGpuDoneNs,now,__ATOMIC_RELAXED);
             if(pendingSince){
                 /* N253: this used to measure completion -> retire, and the retire happens on the very tick the
                  * completion lands, so it always came out at a few microseconds and painted as 000. What matters
                  * is offer -> completion: the time the client took to serve the frame. */
                 const uint64_t doneAt=__atomic_load_n(&native_gop_done_ns,__ATOMIC_RELAXED);
                 const uint64_t end=(status==0 && doneAt && doneAt>pendingSince)?doneAt:now;
                 uint64_t svc=0;absolutetime_to_nanoseconds(end-pendingSince,&svc);
                 serviceNs=svc;
                 __atomic_store_n(&nativeB3a8GpuServiceNs,svc,__ATOMIC_RELAXED);}
             /* N249: one sample per frame the GPU finished. The first one after a CPU frame has no period
              * to report (previousGpu was reset), so it is skipped rather than recorded as a spike. */
             if(periodNs) {gSwapPeriod++;nativeFrameSample(periodNs,serviceNs);}
             nativeRetireSample(kRetireGpu);}
            native_legacy_gpu_progress();
            native_legacy_transfer_observed(kIOReturnSuccess,request,gpuLength);
            lastFrameByGpu=true;
            if(gpuRetiredNow) finishRetiredSwap(); else finishTransfer(request,true);return;
        }
        native_legacy_gpu_fallback_observed(status);
        /* The client lost this frame. Its request is still ours, and the compositor is waiting for it: retire it here with
         * whatever the panel already holds, then let every later frame take the CPU path (gpuBypass). Leaving it pending is
         * what froze the screen at boot: one 2048x2732 surface was accepted, the client answered a VM error, and from then
         * on no swap was ever completed again. One stale frame costs one interval; a dropped request costs the session. */
        /* N287b: with the flip on, the first refusal costs only the flip. Put the pipes back on the firmware framebuffer
         * and keep serving from there - one buffer, the picture that tears a little, not the CPU copy that starves the
         * compositor. A second failure finds the flip already off and takes the path below. */
        if(nativeFlipGpu() && gFl.ready && !gGpuFlipBroken) {
            /* N366: one bad frame used to end the flip for the rest of the boot. gGpuFlipBroken is never cleared, and
             * nativeFlipPresent() returns before it counts anything while the flag is set, so a single completion with a
             * non-zero status turned the panel into a still picture while the client kept finishing frames behind it.
             * N365's plate caught exactly that: three presents, then sixty-two completed frames that never reached the
             * glass. A frame the client could not finish costs that frame, not the display. Count it, retire it in order,
             * leave the pipes where they are, and let the next completed frame flip them. */
            ++gFl.failures;
            transferred=false;
            native_legacy_transfer_observed(kIOReturnSuccess,request,gpuLength);
            if(gpuRetiredNow) finishRetiredSwap(); else finishTransfer(request,true);
            kickSwapQueue();
            return;
        }
        gpuBypass=true;transferred=false;
        native_legacy_transfer_observed(kIOReturnSuccess,request,gpuLength);
        if(gpuRetiredNow) finishRetiredSwap(); else finishTransfer(request,true);
        kickSwapQueue();
    }
    /* A frame that cannot be copied still has to leave the queue. The family retires a swap only through its own
     * completion, so every early return in the copy path used to abandon the request it was handed: the compositor
     * then waits for a flip that never comes and submits nothing more - a frozen panel, not a dropped frame. This is
     * the one place that failure is turned into a retirement; the picture stays as it was, which is what "not
     * copied" means. */
    void retireFailed(const OriginalLegacySwapRequest *request) {
        if(!request)return;
        gXferBad=gXferBad+1u;
        /* N316: a frame the offer path already retired must not be retired twice; only the latch and the kick remain. */
        if(gGpuRetiredNow) { gGpuRetiredNow=false; transferred=false; kickSwapQueue(); return; }
        finishTransfer(request,true);
    }
    // Separately gated retirement after a real scanout store, shared by copied and blank frames.
    /* N316: the retirement half of finishTransfer, without the latch and without the kick - used from the offer
     * path, where the frame must be retired while it is still the head but the transfer has not finished yet. */
    bool retireInSubmit(const OriginalLegacySwapRequest *request) {
        if(!request) return false;
        const bool ftAct=activateOnlyPendingSwap(request);
        if(ftAct) {
            removeValidated(request);
            IOMobileFramebufferLegacy::completeCurrentSwap();
            retiredCount++;
            gRetOk=gRetOk+1;
            native_legacy_retirement_observed(this);
        } else {
            gRetireSkipped=gRetireSkipped+1;
        }
        return ftAct;
    }
    /* The tail of a retirement the offer path already did: the latch comes off and the queue is kicked, but the
     * generation is not completed twice. */
    void finishRetiredSwap(void) { transferred=false; kickSwapQueue(); }

    /* N557: the cadence, counted wherever the frame was retired.
     *
     * N553 put fps on the panel and it read zero on a live desktop: the window was opened in finishTransfer, which is the
     * CPU-copy path, while every frame on this boot is retired in finishGpuSwap. A frame finished by the GPU is a frame on
     * the glass just as much as a copied one, so the window moves into one place both paths call, with the path named
     * instead of remembered in a flag. */
    void fpsCount(bool byGpu) {
        /* N611: the reading was measuring the hold, not the screen. Pressing the key closes nativeHoldGate() for six
         * seconds, every GPU offer in that window is refused, and each frame falls back to an 18 MB CPU copy - so the
         * one-second window the key lands in was always the slowest second this boot would ever have. That is why a
         * screen with ok=187 GPU retirements behind it read "g=0 c=7 ms=157", and why nothing done to the GPU made the
         * number move. Frames retired while the hold is up are not frames the eye is judging, so they are not counted
         * and the window is closed: the statistics keep the last value taken before the press, which is the second the
         * press was about. */
        if(native_display_hold()) {fpsStart=0;fpsFrames=0;fpsGpu=0;fpsCpu=0;fpsVsync=0;return;}
        const uint64_t now=mach_absolute_time();
        if(!fpsStart)fpsStart=now;
        fpsFrames++;
        if(byGpu)fpsGpu++;else fpsCpu++;
        /* N602: the window was the last 128 frames, and a screen drawing nine frames a second takes fourteen seconds to
         * fill it - so a photograph taken the instant the key landed was describing the screen from before the press,
         * which is why two shots of the same page could read 9 and 71 fps. One second of wall clock instead: these
         * numbers now describe the second the key was pressed in, which is the second the eye was judging. */
        {uint64_t win=0;absolutetime_to_nanoseconds(now-fpsStart,&win);
        if(win>=1000000000ull) {
            uint64_t us=0;absolutetime_to_nanoseconds(now-fpsStart,&us);us/=1000ull;
            char fr[96];
            snprintf(fr,sizeof fr,"FR n=%llu us=%llu g=%llu c=%llu",
                     (unsigned long long)fpsFrames,(unsigned long long)us,
                     (unsigned long long)fpsGpu,(unsigned long long)fpsCpu);
            miro_log_append(fr);
            /* N553: the same numbers for the panel. fps is derived from the window itself rather than from the panel's
             * nominal rate, so a cadence that is really 60 shows up as 60 however the driver was configured. */
            native_display_stats[0]=us?(uint32_t)(((uint64_t)fpsFrames*1000000ull)/us):0u;
            native_display_stats[1]=fpsFrames?(uint32_t)(us/(uint64_t)fpsFrames):0u;
            native_display_stats[2]=(uint32_t)fpsGpu;
            native_display_stats[3]=(uint32_t)fpsCpu;
            native_display_stats[4]=gSwapOk;
            native_display_stats[5]=gSwapFail;
            native_display_stats[6]=gSwapCalls;
            native_display_stats[7]=gCpuFrames;
            native_display_stats[8]=(uint32_t)fpsVsync;
            /* N640: offers, waits and the kernel's own share of each, over this window. o is how many frames the
             * client submitted to the hand-off, w how many times it asked for one back: with the tick at 109 and the
             * panel presenting 8, o near 8 says the client takes a tenth of a second to build a frame and this driver
             * is innocent; o near 100 says the frames arrive and the hand-off or the flip loses them; k is the
             * microsecond the kernel spends inside an offer, which for any answer above has to be small. */
            {
                const uint64_t offers=__atomic_load_n(&native_gop_gpu_offers,__ATOMIC_RELAXED);
                const uint64_t spent=__atomic_load_n(&native_gop_offer_spent_ns,__ATOMIC_RELAXED);
                const uint64_t waits=__atomic_load_n(&native_gop_wait_stats[0],__ATOMIC_RELAXED);
                const uint64_t waitns=__atomic_load_n(&native_gop_wait_stats[6],__ATOMIC_RELAXED);
                const uint64_t dOffers=offers-fpsOffersSeen,dSpent=spent-fpsSpentSeen;
                native_display_stats[9]=(uint32_t)(dOffers%10000u);
                native_display_stats[10]=(uint32_t)((waits-fpsWaitsSeen)%10000u);
                native_display_stats[11]=(uint32_t)(dOffers?(dSpent/dOffers)/1000ull:0ull);
                fpsOffersSeen=offers;fpsSpentSeen=spent;fpsWaitsSeen=waits;fpsWaitNsSeen=waitns;
            }
            fpsFrames=0;fpsGpu=0;fpsCpu=0;fpsVsync=0;fpsStart=now;
        }}
    }
    void finishTransfer(const OriginalLegacySwapRequest *request,bool force=false) {
        unsigned retire=0,cpuPresent=0;
        {
            fpsCount(lastFrameByGpu);
            if(!lastFrameByGpu)gCpuFrames++;
            lastFrameByGpu=false;
        }
        if(bootMapping) {
            uint32_t tw=0,th=0;getDisplayDimensions(&tw,&th);
            {const uint64_t p=phaseMark();native_legacy_fb_thumb((const void *)bootMapping->getVirtualAddress(),bootMapping->getLength(),tw,th);phaseAdd(0,p);}
        }
        PE_parse_boot_argn("offline-legacy-retire",&retire,sizeof(retire));
        PE_parse_boot_argn("offline-legacy-cpu-present",&cpuPresent,sizeof(cpuPresent));
        if(retire==1 || cpuPresent==1 || force) {
            // Only after the real copy and store barrier: select the actual
            // pending head and let the unchanged family release it and wake
            // waiters. This reports memory scanout completion, not a panel
            // vblank or hardware fence. Producer completion must precede
            // submission; this does not implement asynchronous GPU sync.
            {
                {
                    const unsigned char *self=reinterpret_cast<const unsigned char *>(this);
                    const void *cur=nullptr,*head=nullptr;
                    memcpy(&cur,self+5472,sizeof cur);
                    memcpy(&head,self+5480,sizeof head);
                    if(cur) gRetCur=1;
                    if(head!=(const void *)request) gRetHead=1;
                }
                bool ftAct=activateOnlyPendingSwap(request);
                if(ftAct) gRetOk=gRetOk+1;
                char ftLine[64];
                snprintf(ftLine,sizeof ftLine,"FT act=%d r=%d",ftAct?1:0,(int)retire);
                miro_log_append(ftLine);
                /* N311: the latch comes off either way. When the family has already advanced past this request the
                 * generation must not be completed again - that is the reentrancy the guard above exists for - but the
                 * swap still has to leave the queue. Returning here left transferred set and the queue unkicked, and
                 * the client's WAIT_SWAP then timed out for ever: one frame on the panel, then nothing. */
                if(ftAct) {
                    removeValidated(request);
                    IOMobileFramebufferLegacy::completeCurrentSwap();
                    retiredCount++;
                    native_legacy_retirement_observed(this);
                } else {
                    gRetireSkipped=gRetireSkipped+1;
                }
            }
            // The unchanged family has retired this generation and released
            // its current reference. Permit the next independently validated
            // single pending frame. Keep the latch set while completion can
            // reenter this method, and whenever retirement remains disabled.
            transferred=false;
            kickSwapQueue();
        }
    }
    IOReturn collectCompletionReports(uint32_t,void *,uint32_t *count,uint32_t) override {
        // The ABI shell has no body for the original helper (a qualified call lands in
        // __cxa_pure_virtual), so report an empty, successful collection: the family's
        // completeCurrentSwap() already released the generation and woke its waiters,
        // and an error here makes the client treat the whole display as failed.
        collectCalls++;
        if(count)*count=0;
        if(collectCalls<=4 || (collectCalls&127u)==0) {
            char line[64];
            snprintf(line,sizeof line,"CC calls=%u retired=%u",collectCalls,retiredCount);
            miro_log_append(line);
        }
        return kIOReturnSuccess;
    }
    bool validateSwap(const OriginalLegacySwapRequest *request) override {
        native_legacy_hook_hit("validate");
        // Qualified original request fields are packed; use memcpy for each
        // access. Accept only one full-frame, untransformed, nonplanar BGRA
        // surface with real original backing memory. No generic capability
        // or success is supplied for other layer/format/geometry contracts.
        auto bytes=reinterpret_cast<const unsigned char *>(request);
        auto word=[&](unsigned offset){uint32_t value=0;memcpy(&value,bytes+offset,4);return value;};
        OSObject *surface=nullptr;unsigned reason=1;bool accepted=false;
        unsigned enabled=0;PE_parse_boot_argn("offline-legacy-validate",&enabled,sizeof(enabled));
        if(enabled==1 && logicalPM && primary && bootMapping && request) {
            reason=2;OSObject *surfaces[4]={};memcpy(surfaces,bytes+2624,sizeof(surfaces));surface=surfaces[0];
            uint32_t width=0,height=0;getDisplayDimensions(&width,&height);
            if(surface && surface->metaCast("IOSurface") && !surfaces[1] && !surfaces[2] && !surfaces[3] &&
               native_legacy_single_layer_state(word(792),word(796),word(800))) {
                reason=3;
                uint32_t rectA[4]={},rectB[4]={};
                memcpy(rectA,bytes+17,sizeof rectA);
                memcpy(rectB,bytes+81,sizeof rectB);
                const bool rectAWhole = rectA[0]==0 && rectA[1]==0 && rectA[2]==width && rectA[3]==height;
                const bool rectBWhole = rectB[0]==0 && rectB[1]==0 && rectB[2]==width && rectB[3]==height;
                /* The first rectangle is the read side of the blit and started naming the surface the
                 * compositor drew into rather than the panel: a 1440x3200 swap arrives with
                 * rc=0,0,1536,2048|0,0,1440,3200 and was refused, which left the system with no display
                 * at all (1485 identical rejections, then the diagnostic console stayed up for good).
                 * When the surface handed to us is exactly the panel there is nothing to scale, so the
                 * read rectangle cannot change what is presented; accept and copy it straight. A surface
                 * of any other size still goes through the strict path, because scaling is not
                 * implemented and a blind copy of a differently sized surface is garbage. */
                // Only the second rectangle has to name the panel: it is the write side. The first one is
                // the read side and is allowed to be a different size, which is what a scale-to-fit blit
                // looks like. Whether the surface can honour it is checked below.
                (void)rectAWhole;
                const bool rectangles = rectBWhole;
                bool options=true;for(unsigned offset=804;offset<=812;offset+=4)options=options && word(offset)==0;
                if(width && height && rectangles && options && word(816)==width && word(820)==height) {
                    reason=4;
                    IOMemoryDescriptor *memory=native_legacy_surface_descriptor(surface);
                    // A surface larger than the display (rows or lines padded to the GPU's alignment) is accepted: only the visible rectangle,
                    // which the request's rectangles already name as the whole display, is copied.
                    const uint32_t sformat=native_legacy_surface_format(surface);
                    const uint32_t splanes=native_legacy_surface_planes(surface);
                    uint64_t b3row0=0,b3row1=0;
                    const bool b3layout=nativeB3a8(sformat,splanes) &&
                        nativeB3a8Layout(native_legacy_surface_width(surface),native_legacy_surface_height(surface),
                            native_legacy_surface_allocation(surface),b3row0,b3row1);
                    // Read geometry: the first rectangle when the surface really is that big, otherwise
                    // the panel. Anything else would read outside the surface handed to us.
                    const uint32_t readW=(rectA[2] && rectA[2]<=native_legacy_surface_width(surface))?rectA[2]:width;
                    const uint32_t readH=(rectA[3] && rectA[3]<=native_legacy_surface_height(surface))?rectA[3]:height;
                    if(native_legacy_surface_width(surface)>=readW && native_legacy_surface_height(surface)>=readH &&
                       (nativeBgra(sformat,splanes) || b3layout) &&
                       memory && memory->metaCast("IOMemoryDescriptor") &&
                       (b3layout ? native_legacy_surface_allocation(surface)<=memory->getLength() :
                        native_legacy_surface_bounds(readW,readH,native_legacy_surface_stride(surface),
                            native_legacy_surface_allocation(surface),memory->getLength()))) {
                        reason=0;accepted=true;blitW=readW;blitH=readH;
                    } else {
                        native_legacy_surface_rejected(native_legacy_surface_width(surface),native_legacy_surface_height(surface),
                            native_legacy_surface_format(surface),native_legacy_surface_planes(surface),native_legacy_surface_stride(surface),
                            native_legacy_surface_allocation(surface),memory?memory->getLength():0);
                    }
                }
            }
        }
        if(!accepted && reason==2 && !surface && enabled==1) {
            // No surface in any slot and every updated layer disabled over black: present a blank screen.
            OSObject *none[4]={};memcpy(none,bytes+2624,sizeof(none));
            uint32_t width=0,height=0;getDisplayDimensions(&width,&height);
            bool options=true;for(unsigned offset=804;offset<=812;offset+=4)options=options && word(offset)==0;
            if(!none[0] && !none[1] && !none[2] && !none[3] && width && height && options &&
               word(816)==width && word(820)==height && native_legacy_blank_state(word(792),word(796),word(800))) {
                reason=5;accepted=true;
            } else if(!none[0] && !none[1] && !none[2] && !none[3] && width && height &&
                      word(816)==width && word(820)==height &&
                      (word(800)==0u || word(800)==0xff000000u)) {
                // A swap that carries no surface at all has nothing to composite: whatever
                // the layer masks look like, the only content it can name is the black
                // background. Treat it as blank instead of rejecting the frame outright --
                // the rejected blank is what left the compositor waiting on a flip that
                // never came (slot 176 returned Busy forever).
                reason=6;accepted=true;
            }
        }
        if(!accepted) {
            static unsigned rejectedSeen;
            if(rejectedSeen<24) {
                uint32_t rect0[4]={},rect1[4]={};
                memcpy(rect0,bytes+17,sizeof(rect0));memcpy(rect1,bytes+81,sizeof(rect1));
                char vr[96];
                ++rejectedSeen;
                snprintf(vr,sizeof vr,"VR%u r=%u ms=%08x/%08x/%08x g=%ux%u rc=%u,%u,%u,%u|%u,%u,%u,%u o=%08x,%08x,%08x",
                         rejectedSeen,reason,word(792),word(796),word(800),word(816),word(820),
                         rect0[0],rect0[1],rect0[2],rect0[3],rect1[0],rect1[1],rect1[2],rect1[3],
                         word(804),word(808),word(812));
                miro_log_append(vr);
                {
                    // The surface we were actually handed: the number that says whether the client wants a
                    // scaled blit (surface is its own UI size) or something else entirely.
                    char sg[96];
                    snprintf(sg,sizeof sg,"SR w=%llu h=%llu f=%08x p=%u st=%llu al=%llu",
                             surface?(unsigned long long)native_legacy_surface_width(surface):0ull,
                             surface?(unsigned long long)native_legacy_surface_height(surface):0ull,
                             surface?native_legacy_surface_format(surface):0u,
                             surface?native_legacy_surface_planes(surface):0u,
                             surface?(unsigned long long)native_legacy_surface_stride(surface):0ull,
                             surface?(unsigned long long)native_legacy_surface_allocation(surface):0ull);
                    miro_log_append(sg);
                }
            }
        }
        if(accepted)addValidated(request);else removeValidated(request);
        native_legacy_swap_validation_observed(accepted,reason,request,surface);return accepted;
    }
    // The original slot-188 caller passes a uint32_t output and consumes an
    // IOReturn. Its implementation assumes an AppleARMIODevice provider.
    // Query our actual generic provider instead; GOP supplies no dot pitch.
    // miro-b4: log and forward the four original methods the compositor actually
    // reaches (169/176/177 from the attribute query + wait, 217 from the 1288-byte
    // setter). Bodies stay the original ones; only a log line is added.
    IOReturn opaque169(void *a,void *b) override {
        IOReturn st=IOMobileFramebufferLegacy::opaque169(a,b);
        native_legacy_slot_args("s169",(uint32_t)(uintptr_t)a,(uint32_t)(uintptr_t)b,0,(uint32_t)st);
        return st;
    }
    IOReturn opaque176(void *a,void *b,uint32_t c,uint32_t d,uint32_t e) override {
        IOReturn st=IOMobileFramebufferLegacy::opaque176(a,b,c,d,e);
        native_legacy_slot_args("s176",c,d,e,(uint32_t)st);
        return st;
    }
    IOReturn opaque177(void *a,void *b) override {
        IOReturn st=IOMobileFramebufferLegacy::opaque177(a,b);
        native_legacy_slot_args("s177",(uint32_t)(uintptr_t)a,(uint32_t)(uintptr_t)b,0,(uint32_t)st);
        return st;
    }
    IOReturn opaque178(void *a,void *b,uint64_t c) override {
        IOReturn st=IOMobileFramebufferLegacy::opaque178(a,b,c);
        // The family queues the submitted swap here (head at +5480). Nothing in this
        // port kicks that queue, so take it and run the verified transfer path.
        const OriginalLegacySwapRequest *request=pendingSwapRequest();
        native_legacy_slot_args("s178",(uint32_t)(uintptr_t)a,(uint32_t)(uintptr_t)b,request?1u:0u,(uint32_t)st);
        if(request) {
            native_legacy_hook_hit("submit178");
            if(validateSwap(request))kickSwapQueue();
            else {
                /* A rejected swap still has to be retired. Leaving it in the family's queue is what ended the session at
                 * swap 9: the compositor waits for the flip it already submitted and never submits another, so the panel
                 * keeps whatever it had and every later frame is refused for the same reason. Nothing was copied, and a
                 * frame that is not copied is exactly what a rejection means - so retire it and let the next one come. */
                native_legacy_transfer_observed(kIOReturnNotReady,request,0);
                finishTransfer(request,true);
            }
        }
        return st;
    }
    IOReturn opaque217(void *a,uint32_t b) override {
        IOReturn st=IOMobileFramebufferLegacy::opaque217(a,b);
        native_legacy_slot_args("s217",(uint32_t)(uintptr_t)a,b,0,(uint32_t)st);
        return st;
    }
    IOReturn getDotPitch(uint32_t *pitch) override {
        native_legacy_hook_hit("dotPitch");
        if(!pitch)return kIOReturnBadArgument;
        *pitch=0;IOService *provider=getProvider();if(!provider)return kIOReturnNotReady;
        OSObject *property=provider->getProperty("dot-pitch");
        if(!property)return kIOReturnNotFound;
        OSData *data=OSDynamicCast(OSData,property);
        if(!data || data->getLength()!=sizeof(*pitch))return kIOReturnBadArgument;
        memcpy(pitch,data->getBytesNoCopy(),sizeof(*pitch));return kIOReturnSuccess;
    }
    // Selector 74 enumerates optional frame-info trace keys, not display
    // modes. This backend implements no trace-key subscription contract.
    IOReturn supportedFrameInfo(uint32_t,uint32_t *count,char *key,uint32_t *mask) override {
        native_legacy_hook_hit("frameInfo");
        if(!count)return kIOReturnBadArgument;
        /* N347: the caller passes two output scalars and only looks at the second one when the first is above
         * zero. Answering Unsupported left both unset and the compositor without a frame description; answering
         * with a written count of zero and a cleared descriptor is the shape the family itself uses. */
        *count=0;
        if(mask)*mask=0;
        if(key)bzero(key,64);
        gFrameInfoCalls=gFrameInfoCalls+1u;
        return kIOReturnSuccess;
    }
    IOReturn newUserClient(task_t task,void *security,UInt32 type,IOUserClient **client) override {
        native_legacy_hook_hit("newUserClient");
        gClientOpens=gClientOpens+1u;
        native_legacy_client_enter(task,type);
        IOReturn status=IOMobileFramebufferLegacy::newUserClient(task,security,type,client);
        native_legacy_client_observed(status,status==kIOReturnSuccess && client?*client:nullptr,type);return status;
    }
    bool startHardware() override {
        native_legacy_hook_hit("startHW");
        unsigned enabled=0;
        PE_parse_boot_argn("offline-legacy-gop",&enabled,sizeof(enabled));
        if(enabled!=1)return false;
        PE_Video video={};IOService *provider=getProvider();
        if(!provider || PE_current_console(&video) || !video.v_baseAddr ||
           !video.v_width || !video.v_height || video.v_depth!=32 || video.v_rotate ||
           video.v_width>16384 || video.v_height>16384 || video.v_rowBytes<video.v_width*4 ||
           video.v_rowBytes>UINT64_MAX/video.v_height)return false;
        // Write-combined, not cache-inhibited: the CPU writes every visible pixel of the
        // 1440x3200 surface straight into this mapping. Uncached stores cost ~150 ms per
        // frame (the family measured 143-285 ms per swap); normal non-cacheable memory lets
        // the bus merge them. The dsb sy after the copy is the flush.
        IOMemoryMap *mapping=provider->mapDeviceMemoryWithIndex(0,kIOMapWriteCombineCache);
        if(!mapping)return false;
        // PE describes the buffer as 1200x3200 (15360000 B), but the panel scans 1440 px
        // lines: the same carveout continues past that mapping and those rows are still
        // fetched by the controller, so map the whole 1440x3200 frame ourselves.
        {
            unsigned wide=0;PE_parse_boot_argn("sheng-fb-wide",&wide,sizeof wide);
            const uint64_t full=(uint64_t)1440u*3200u*4u;
            if(wide==1 && mapping->getLength()<full) {
                IOMemoryDescriptor *desc=IOMemoryDescriptor::withPhysicalAddress(
                    (IOPhysicalAddress)video.v_baseAddr,(IOByteCount)full,kIODirectionOut);
                if(desc) {
                    const IOOptionBits scanOpt=nativeDstCacheWanted()?kIOMapDefaultCache:kIOMapWriteCombineCache;
                    IOMemoryMap *big=desc->map(scanOpt);
                    desc->release();
                    if(big && big->getVirtualAddress() && big->getLength()==full) {
                        nativeDstCached=nativeDstCacheWanted();
                        OSSafeReleaseNULL(mapping);mapping=big;
                        miro_log_append("WD ok len=18432000");
                    } else {miro_log_append("WD map fail");OSSafeReleaseNULL(big);}
                } else miro_log_append("WD desc fail");
            }
        }
        bool valid=mapping->getVirtualAddress() && mapping->getPhysicalAddress()==video.v_baseAddr &&
                   mapping->getLength()>=video.v_rowBytes*video.v_height;
        if(valid) {
            installBootDimensions((uint32_t)video.v_width,(uint32_t)video.v_height);
            uint32_t width=0,height=0;getDisplayDimensions(&width,&height);
            // A pinned geometry (sheng-fb-geometry) reports the real 1440 px line
            // while PE still describes the same buffer as 1200x3200, so equality with
            // the PE mode is the wrong test: require only that the reported mode fits
            // inside the firmware mapping.
            valid=geomWidth ? (width && height &&
                              (uint64_t)height*(uint64_t)geomWidth*4u<=mapping->getLength())
                            : (width==video.v_width && height==video.v_height);
            // The original swap validator compares the client surface against this
            // object's own mode state (ivars 5808/5812), which installBootDimensions
            // above just set to the PE mode. Publish the pinned geometry there too,
            // otherwise every 1440-wide surface is refused with kIOReturnBadArgument.
            if(valid && geomWidth) installBootDimensions(width,height);
            if(valid) {
                OSSafeReleaseNULL(bootMapping);bootMapping=mapping;mapping=nullptr;primary=video.v_display==1;
                native_legacy_swap_stage(0x2000u|(primary?1u:0u)|(logicalPM?2u:0u)|((video.v_display==1)?4u:0u));
                valid=native_legacy_gop_mapping_observed(this,bootMapping,width,height);
                {unsigned tail=0;PE_parse_boot_argn("sheng-fb-tail",&tail,sizeof tail);
                 if(tail==1)miroTailProbe(bootMapping->getPhysicalAddress(),bootMapping->getLength());}
                unsigned fillTest=0;PE_parse_boot_argn("miro-display-fill",&fillTest,sizeof fillTest);
                if(valid && fillTest==1)miroDisplayTestFill(bootMapping,width,height);
            }
        }
        OSSafeReleaseNULL(mapping);return valid;
    }
#define LEAF(n) __attribute__((noreturn,noinline)) void opaque##n() override { native_legacy_slot_hit(n); native_legacy_backend_guard(n,this,__builtin_return_address(0)); }
    LEAF(211)
    LEAF(245)
    LEAF(246)
    LEAF(306)
    LEAF(307)
    LEAF(338)
#undef LEAF
};
// Diagnostic: prove the mapped GOP is the visible scanout by painting one solid frame.
static void miroDisplayTestFill(IOMemoryMap *mapping,uint32_t width,uint32_t height) {
    char line[96];
    if(!mapping || !mapping->getVirtualAddress() || !width || !height ||
       mapping->getLength()<(uint64_t)width*height*4) {
        snprintf(line,sizeof line,"FILL skip len=%llu",(unsigned long long)(mapping?mapping->getLength():0));
        miro_log_append(line);return;
    }
    volatile void *dst=reinterpret_cast<volatile void *>(mapping->getVirtualAddress());
    int ok=native_legacy_fill_pixels(dst,mapping->getLength(),(uint64_t)width*4,width,height,0xff2060c0u);
    __asm__ volatile("dsb sy" ::: "memory");
    snprintf(line,sizeof line,"FILL ok=%d %ux%u len=%llu",ok,width,height,
        (unsigned long long)mapping->getLength());
    miro_log_append(line);
}


// The firmware mapping covers 15360000 bytes, which is 2666.67 lines of the real
// 5760-byte stride while the panel scans 3200 lines. Probe whether the memory just
// past the mapping is still framebuffer: map it and paint two marker bands (row
// 2672 green, row 3192 magenta). If they appear on the panel the full frame is
// writable and the display can report 1440x3200.
static void miroTailProbe(uint64_t base,uint64_t baseLen) {
    char line[112];
    const uint64_t stride=1440ull*4ull;
    const uint64_t need=3200ull*stride-baseLen;
    if(need==0||need>8ull*1024*1024){snprintf(line,sizeof line,"TL skip need=%llu",(unsigned long long)need);miro_log_append(line);return;}
    IOMemoryDescriptor *desc=IOMemoryDescriptor::withPhysicalAddress((IOPhysicalAddress)(base+baseLen),(IOByteCount)need,kIODirectionOut);
    if(!desc){miro_log_append("TL desc fail");return;}
    IOMemoryMap *map=desc->map(kIOMapInhibitCache);
    desc->release();
    if(!map||!map->getVirtualAddress()){OSSafeReleaseNULL(map);miro_log_append("TL map fail");return;}
    volatile uint32_t *va=(volatile uint32_t *)map->getVirtualAddress();
    const uint64_t got=map->getLength();
    struct {uint64_t row;uint32_t color;} bands[2]={{2672u,0xff00ff00u},{3192u,0xffff00ffu}};
    int painted=0;
    for(int b=0;b<2;b++) {
        for(uint64_t y=bands[b].row;y<bands[b].row+8;y++) {
            uint64_t off=y*stride-baseLen;
            if(off+stride>got)continue;
            volatile uint32_t *p=va+off/4;
            for(uint64_t x=0;x<1440;x++)p[x]=bands[b].color;
            painted++;
        }
    }
    __asm__ volatile("dsb sy" ::: "memory");
    snprintf(line,sizeof line,"TL ok=%d len=%llu",painted,(unsigned long long)got);
    miro_log_append(line);
    OSSafeReleaseNULL(map);
}

OSDefineMetaClassAndStructors(NativeLegacyDisplay,IOMobileFramebufferLegacy)
IOService *native_legacy_display_allocate(void) {return new NativeLegacyDisplay;}
extern "C" void native_legacy_gpu_complete(void *display,int status) {if(display)static_cast<NativeLegacyDisplay *>(display)->gpuComplete(status);}
