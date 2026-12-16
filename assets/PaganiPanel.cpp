// SPDX-License-Identifier: BSD-2-Clause-Patent
#include "OriginalBacklightABI.h"
#include "../PaganiInput/Mapping.h"
#include <PaganiPeripherals.h>
#include <pexpert/pexpert.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOTimerEventSource.h>
#include <libkern/c++/OSNumber.h>
#include "../BootProgress/PeripheralStatus.h"

/* The brightness the system asked for, readable by the display path: the DSI command alone never
 * moved this panel, so the frame converter folds the level into its own table instead. */
extern "C" volatile unsigned pagani_panel_brightness_level=PAGANI_BRIGHTNESS_DEFAULT;
/* 0 not started, 1 DSI mapped, 2 timer running, 3 registered, negative: the step that failed.
 * The display path paints this on the panel, because a silent service is otherwise invisible. */
extern "C" volatile int pagani_panel_stage=0;
/* How many times the probe asked for a panel service, and the code the probe itself computed
 * (bit0 service, bit3 init, bit4 attach, bit7 started). */
extern "C" volatile unsigned pagani_panel_allocs=0;
extern "C" volatile unsigned pagani_panel_probe_code=0;
/* How many brightness requests arrived, and how many DSI commands were issued. */
extern "C" volatile unsigned pagani_panel_brightness_requests=0;
extern "C" volatile unsigned pagani_panel_command_count=0;
/* Every setProperties entry, brightness key or not: CoreBrightness may be knocking with a
 * dictionary this driver does not recognise, and a zero here says nobody knocked at all. */
extern "C" volatile unsigned pagani_panel_setprops_calls=0;
/* The DSI host control register as read during start(); bit0 is the enable the link reports. */
extern "C" volatile unsigned pagani_panel_control=0;
/* N441: dsi_panel_command refuses every write while this register is non-zero (a command still owned by
 * the engine), and while control bit0 is clear. Reading both is free and says which of the two gates is
 * shut, which decides whether the missing backlight is a register problem or a service problem. */
extern "C" volatile unsigned pagani_panel_gate=0;
/* N442: rq=87 and cm=0 say the slider reaches this service and every DSI write is refused at the first
 * gate, control bit0. The next question is whether 0xae94000 is the DSI at all: HW_VERSION reads 0 in a
 * block that is not there, and reads a version in one that is. These are read once, read-only, inside
 * the page the service already maps - no new mapping, nothing written. */
extern "C" volatile unsigned pagani_panel_hwver=0;
/* The second instance, same offsets: a live HW_VERSION here and a clear bit0 there names the controller. */
extern "C" volatile unsigned pagani_panel_hwver1=0;
extern "C" volatile unsigned pagani_panel_control1=0;
/* N443: 0 nothing tried yet, 1 the packet went out, 2 a gate refused it, 3 no DMA_DONE. */
extern "C" volatile unsigned pagani_panel_dcs_rc=0;
extern "C" volatile unsigned pagani_panel_dcs_base=0;
extern "C" volatile unsigned pagani_panel_status=0;
extern "C" volatile unsigned pagani_panel_fifo=0;
// The display PM callback publishes a value, never a pointer into a detachable service.
static unsigned requestedPower=1;
extern "C" void pagani_panel_set_power(unsigned on) {__atomic_store_n(&requestedPower,on?1:0,__ATOMIC_RELEASE);}

/* The reference port's DCS brightness write, register for register: park the FIFO, push the long packet
 * header 0xc0390003 and the payload "51 high low", point the DMA at the FIFO, trigger, wait for
 * DMA_DONE, then put every register back. Returns 1 sent, 2 refused, 3 no completion. */
static unsigned dcs_write_dbv(PeripheralWindow &w,unsigned value) {
    if (PeripheralWindow::read(&w,0x15c)!=0) return 2;                 /* test pattern generator in use */
    for (unsigned n=0;n<200u;n++) {                                    /* command DMA idle */
        if (!(PeripheralWindow::read(&w,8)&2u)) break;
        IODelay(100);
        if (n==199u) return 3;
    }
    const uint32_t dma=PeripheralWindow::read(&w,0x3c);
    const uint32_t r390=PeripheralWindow::read(&w,0x390);
    const uint32_t saved=PeripheralWindow::read(&w,0x4c);
    const uint32_t enables=PeripheralWindow::read(&w,0x110)&0xa222aa02u;
    PeripheralWindow::write(&w,0x110,enables|1u);
    PeripheralWindow::write(&w,0x15c,0x30006u);
    PeripheralWindow::write(&w,0x17c,0xc0390003u);
    PeripheralWindow::write(&w,0x17c,0xff000000u|((value&0xffu)<<16)|(((value>>8)&0xffu)<<8)|0x51u);
    PeripheralWindow::write(&w,0x3c,(dma&~0xc4000000u)|(1u<<28));
    PeripheralWindow::write(&w,0x390,r390&~2u);
    PeripheralWindow::write(&w,0x4c,8);
    PeripheralWindow::write(&w,0x90,1);
    unsigned n=0;
    for (;n<5000u;n++) {
        if (PeripheralWindow::read(&w,0x110)&1u) break;
        IODelay(10);
    }
    PeripheralWindow::write(&w,0x110,enables|1u);
    PeripheralWindow::write(&w,0x15c,0);
    PeripheralWindow::write(&w,0x1ec,1);IODelay(1);PeripheralWindow::write(&w,0x1ec,0);
    PeripheralWindow::write(&w,0x3c,dma);
    PeripheralWindow::write(&w,0x390,r390);
    PeripheralWindow::write(&w,0x4c,saved);
    return n<5000u?1u:3u;
}

class PaganiPanel : public AppleARMBacklight {
    OSDeclareDefaultStructors(PaganiPanel)
    PeripheralWindow dsi,second;
    PeripheralWindow *active=nullptr;
    IOWorkLoop *loop=nullptr;
    IOTimerEventSource *timer=nullptr;
    bool added=false,running=false,failed=false,linkUp=false;
    unsigned appliedPower=1,level=PAGANI_BRIGHTNESS_DEFAULT;
    uint32_t requestedLevel=PAGANI_BRIGHTNESS_DEFAULT;
    bool first=true;
    uint64_t commands=0;
    void observe(const char *stage,int rc,uint32_t value) {
        boot_progress_peripheral(PAGANI_PANEL,stage,rc,value,__atomic_load_n(&commands,__ATOMIC_RELAXED));
    }
    void publish() {
        auto b=OSDictionary::withCapacity(3),p=OSDictionary::withCapacity(1);
        auto lo=OSNumber::withNumber(0ULL,32),hi=OSNumber::withNumber(PAGANI_BRIGHTNESS_MAX,32),v=OSNumber::withNumber(level,32);
        if (b && p && lo && hi && v) {
            b->setObject("min",lo);b->setObject("max",hi);b->setObject("value",v);
            p->setObject("brightness",b);setProperty("IODisplayParameters",p);
        }
        OSSafeReleaseNULL(lo);OSSafeReleaseNULL(hi);OSSafeReleaseNULL(v);OSSafeReleaseNULL(b);OSSafeReleaseNULL(p);
        setProperty("brightness",level,32);setProperty("PanelDisplayOn",appliedPower!=0);
    }
    static void tick(OSObject *owner,IOTimerEventSource *) {
        auto self=static_cast<PaganiPanel *>(owner);
        if (!__atomic_load_n(&self->running,__ATOMIC_ACQUIRE) || __atomic_load_n(&self->failed,__ATOMIC_ACQUIRE)) return;
        const unsigned power=__atomic_load_n(&requestedPower,__ATOMIC_ACQUIRE);
        const unsigned goal=__atomic_load_n(&self->requestedLevel,__ATOMIC_ACQUIRE);
        bool changed=false;
        unsigned mode=0;if(!PE_parse_boot_argn("sheng-panel-dcs",&mode,sizeof mode))mode=0;
        int rc=0;
        if (mode) {
            /* N443: the whole vendor helper stops at (CTRL & 1), which this board reads as zero, so the
             * level goes out through our own writer and through the instance that answered. linkUp is
             * the vendor helper's precondition and is deliberately not consulted here.
             * N444: neither instance answers HW_VERSION, so "the instance that answered" does not exist. Mode
             * 2 forces the write on DSI0 - but only after two minutes, so a bus problem cannot take the boot
             * with it, and only once per level. */
            bool armed=false;
            /* A dead or gated block answers nothing; four attempts are enough to tell "refused" from "accepted"
             * and few enough that the 16 ms tick cannot hammer a block that is not there. */
            static unsigned tries=0;
            if (mode==2) {
                uint64_t ns=0;
                absolutetime_to_nanoseconds(mach_continuous_time(),&ns);
                armed=(ns/1000000000ull)>=120ull && self->active;
            } else {
                armed=(pagani_panel_hwver || pagani_panel_hwver1)!=0 && self->active;
            }
            if (armed && tries<4u && (self->first || goal!=self->level)) {
                ++tries;
                const unsigned value=goal<5u?5u:(goal>PAGANI_BRIGHTNESS_MAX?PAGANI_BRIGHTNESS_MAX:goal);
                const unsigned sent=dcs_write_dbv(*self->active,value);
                __atomic_store_n(&pagani_panel_dcs_rc,sent,__ATOMIC_RELEASE);
                if (sent==1u) {
                    self->level=goal;self->first=false;changed=true;
                    __atomic_add_fetch(&self->commands,1,__ATOMIC_RELAXED);
                    __atomic_add_fetch(&pagani_panel_command_count,1,__ATOMIC_RELAXED);
                }
            }
        } else {
        auto io=self->dsi.io();
        if (self->linkUp && power!=self->appliedPower) {
            rc=dsi_panel_command(&io,power?0x29:0x28,0);
            if (!rc) {self->appliedPower=power;changed=true;__atomic_add_fetch(&self->commands,1,__ATOMIC_RELAXED);}
            self->observe("DSI power",rc,power);
        }
        unsigned softbl=0;
        if(!PE_parse_boot_argn("sheng-fb-softbl",&softbl,sizeof softbl))softbl=0;
        if (self->linkUp && !rc && softbl!=1 && (self->first || (power && goal!=self->level))) {
            rc=dsi_panel_command(&io,0x51,goal);
            if (!rc) {self->level=goal;self->first=false;changed=true;__atomic_add_fetch(&self->commands,1,__ATOMIC_RELAXED);}
            self->observe("DSI brightness",rc,goal);
        }
        }
        if (rc) {
            __atomic_store_n(&self->failed,true,__ATOMIC_RELEASE);self->setProperty("PanelError",(uint32_t)rc,32);
            IOLog("Pagani panel command failed: %d; requests disabled\n",rc);return;
        }
        if (changed) self->publish();
        if (self->timer) self->timer->setTimeoutMS(16);
    }
    void cleanup() {
        __atomic_store_n(&running,false,__ATOMIC_RELEASE);
        if (timer) {timer->cancelTimeout();if (added) loop->removeEventSource(timer);}
        added=false;OSSafeReleaseNULL(timer);OSSafeReleaseNULL(loop);dsi.release();second.release();
    }
public:
    // The original constructor supplies storage and ancestry; no Apple hardware lifecycle is called.
    bool init(OSDictionary *properties=nullptr) override {return IOService::init(properties);}
    IOWorkLoop *getWorkLoop() const override {return loop;}
    bool start(IOService *provider) override {
        observe("service start",0,0);
        __atomic_store_n(&pagani_panel_stage,1,__ATOMIC_RELEASE);
        if (!IOService::start(provider)) {__atomic_store_n(&pagani_panel_stage,-2,__ATOMIC_RELEASE);observe("service start",kIOReturnError,0);return false;}
        __atomic_store_n(&pagani_panel_stage,2,__ATOMIC_RELEASE);
        if (!dsi.map(PAGANI_DSI_BASE,0x1000)) {
            observe("DSI map",kIOReturnNoMemory,0);cleanup();IOService::stop(provider);return false;
        }
        __atomic_store_n(&pagani_panel_stage,3,__ATOMIC_RELEASE);
        uint32_t control=PeripheralWindow::read(&dsi,4);
        __atomic_store_n(&pagani_panel_control,control,__ATOMIC_RELEASE);
        __atomic_store_n(&pagani_panel_gate,PeripheralWindow::read(&dsi,0x15c),__ATOMIC_RELEASE);
        __atomic_store_n(&pagani_panel_hwver,PeripheralWindow::read(&dsi,0),__ATOMIC_RELEASE);
        __atomic_store_n(&pagani_panel_status,PeripheralWindow::read(&dsi,0x10),__ATOMIC_RELEASE);
        __atomic_store_n(&pagani_panel_fifo,PeripheralWindow::read(&dsi,8),__ATOMIC_RELEASE);
        active=&dsi;
        if (second.map(PAGANI_DSI_BASE+0x2000,0x1000)) {
            __atomic_store_n(&pagani_panel_hwver1,PeripheralWindow::read(&second,0),__ATOMIC_RELEASE);
            __atomic_store_n(&pagani_panel_control1,PeripheralWindow::read(&second,4),__ATOMIC_RELEASE);
            /* The instance that answers HW_VERSION is the one wired to a controller; if only the second
             * does, the panel is on DSI1 and the first is gated. */
            if (pagani_panel_hwver==0 && pagani_panel_hwver1!=0) {
                active=&second;
                __atomic_store_n(&pagani_panel_dcs_base,(unsigned)(PAGANI_DSI_BASE+0x2000),__ATOMIC_RELEASE);
                linkUp=true;
            } else {
                __atomic_store_n(&pagani_panel_dcs_base,(unsigned)PAGANI_DSI_BASE,__ATOMIC_RELEASE);
                second.release();
            }
        }
        /* This board reports the DSI host block disabled, and treating that as fatal cost the system
         * its only backlight: start() returned false, nothing registered, and CoreBrightness had no
         * service to send a level to, so the slider moved nothing. The bit is informational now: the
         * link is never written while it reads disabled, and the service registers regardless so the
         * frame converter can dim what the system asks for. */
        linkUp=(control&1)!=0;
        if (!linkUp) observe("DSI disabled",kIOReturnNotReady,control);
        loop=IOWorkLoop::workLoop();timer=IOTimerEventSource::timerEventSource(this,tick);
        added=loop && timer && loop->addEventSource(timer)==kIOReturnSuccess;
        /* This board often has no usable work loop this early, and bailing out here cost the system its
         * only backlight: nothing was registered, so CoreBrightness never found a service to send a
         * level to and the brightness slider did nothing at all. A level is one synchronous DSI write,
         * tens of microseconds, so it is applied straight from setProperties when there is no timer to
         * defer it to. The service registers either way. */
        if (!added) observe("timer",kIOReturnNoResources,0);
        __atomic_store_n(&pagani_panel_stage,added?4:6,__ATOMIC_RELEASE);
        __atomic_store_n(&running,true,__ATOMIC_RELEASE);tick(this,nullptr);
        /* A command that fails must not take the service down either: without the service there is no
         * backlight at all, and the failure is already visible as the red stage marks. */
        if (__atomic_load_n(&failed,__ATOMIC_ACQUIRE)) __atomic_store_n(&pagani_panel_stage,-9,__ATOMIC_RELEASE);
        // Publish only with real AppleARMBacklight ancestry: CoreBrightness uses IOObjectConformsTo.
        setProperty("backlight-control",true);setProperty("Built-In",true);
        setProperty("PanelMaxBrightness",PAGANI_BRIGHTNESS_MAX,32);
        setProperty("PanelRefreshSource","firmware timing; software presentation at 60 Hz");
        /* CoreBrightness scans for a registered service carrying backlight-control and then reads the
         * level range out of IODisplayParameters. Publishing that dictionary only after a command had
         * succeeded left the property absent at registration time, so the scan found a backlight with
         * no range and never came back - the slider moved nothing at all. */
        /* backboardd drives CoreBrightness, and its sandbox profile refuses set-properties on this service
         * (it sends FadePeriod with every level). The kernel patch zzwb-native-sandbox-grant-set-properties
         * lets this named process stand in for the sandbox verdict; without it the request never arrives
         * and the brightness slider moves nothing at all. */
        setProperty("NativeSandboxGrantProcess","backboardd");
        publish();
        __atomic_store_n(&pagani_panel_stage,5,__ATOMIC_RELEASE);
        registerService();return true;
    }
    IOReturn setProperties(OSObject *properties) override {
        __atomic_add_fetch(&pagani_panel_setprops_calls,1,__ATOMIC_RELAXED);
        auto dict=OSDynamicCast(OSDictionary,properties);
        if (!dict) return kIOReturnBadArgument;
        auto raw=dict->getObject("brightness");
        if (!raw) return kIOReturnSuccess;
        auto value=OSDynamicCast(OSNumber,raw);
        if (!value || value->unsigned64BitValue()>PAGANI_BRIGHTNESS_MAX) return kIOReturnBadArgument;
        if (!__atomic_load_n(&running,__ATOMIC_ACQUIRE) || __atomic_load_n(&failed,__ATOMIC_ACQUIRE)) return kIOReturnNotReady;
        __atomic_store_n(&pagani_panel_brightness_level,value->unsigned32BitValue(),__ATOMIC_RELEASE);
        __atomic_add_fetch(&pagani_panel_brightness_requests,1,__ATOMIC_RELAXED);
        if (!__atomic_load_n(&added,__ATOMIC_ACQUIRE)) {
            const uint32_t goal=value->unsigned32BitValue();
            if (!linkUp) {
                /* No timer and no link: the level still has to reach the frame converter and the
                 * published range, which is all CoreBrightness needs to keep sending levels. */
                level=goal;first=false;publish();
                observe("DSI disabled",kIOReturnNotReady,goal);
            } else {
                auto io=dsi.io();
                const int rc=dsi_panel_command(&io,0x51,goal);
                if (!rc) {
                    level=goal;first=false;
                    __atomic_add_fetch(&commands,1,__ATOMIC_RELAXED);
                    __atomic_add_fetch(&pagani_panel_command_count,1,__ATOMIC_RELAXED);
                    publish();
                }
                observe("DSI brightness",rc,goal);
            }
        }
        // shortcut: apply the target without FadePeriod interpolation; add fades after transport qualification.
        __atomic_store_n(&requestedLevel,value->unsigned32BitValue(),__ATOMIC_RELEASE);
        observe("brightness request",0,value->unsigned32BitValue());
        return kIOReturnSuccess;
    }
    void stop(IOService *provider) override {cleanup();IOService::stop(provider);}
    void free() override {cleanup();IOService::free();}
    void unqualifiedBacklightMethod() override {
        panic("PaganiPanel: unsupported AppleARMBacklight slot 168");
    }
};
OSDefineMetaClassAndStructors(PaganiPanel,AppleARMBacklight)
extern "C" IOService *pagani_panel_allocate(void) {
    __atomic_add_fetch(&pagani_panel_allocs,1,__ATOMIC_RELAXED);
    IOService *service=new PaganiPanel;
    if(!service)__atomic_store_n(&pagani_panel_stage,-1,__ATOMIC_RELEASE);
    return service;
}
