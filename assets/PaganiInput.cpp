// SPDX-License-Identifier: BSD-2-Clause-Patent
#include "OriginalHidDeviceABI.h"
#include "Mapping.h"
#include "Buttons.h"
#include <PaganiPeripherals.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOTimerEventSource.h>
#include <libkern/c++/OSString.h>
#include <kern/clock.h>
#include <pexpert/pexpert.h>
#include <SmmuTakeover.h>
#include <Rpmh.h>
extern "C" {
#include "S3910.h"
#include <GeniSpi.h>
}

// Persisted-log channel used by the boot probe; IOLog from this driver is not captured.
extern "C" void miro_log_append(const char *);

/* N564: one press of the volume-up key asks the board to paint itself.
 *
 * Five boots were spent waiting for a hold that is either on (screen frozen, unusable) or off (board suppressed, unreadable),
 * and every reading cost a reboot and five minutes. The key is already sampled every 8 ms - its level is bit 0 of PM8550
 * gpio6, and this driver has been reading it for the volume report - so the press edge is free. The console paints for a
 * couple of seconds after it, which is long enough for a photograph and short enough that the flash it causes is on demand
 * rather than continuous. */
extern "C" volatile unsigned miro_board_ping = 0;
// Sticky on-screen rows: four lines the poll tick repaints, for values that must survive
// long enough to be read off the screen.
extern "C" void boot_progress_iotest(const char *);
// Raw named-partition access from NativeUfs, used to leave a readable trace behind: the
// console scroll is gone before anyone looks, and this path needs no filesystem.
extern "C" int native_ufs_partition_lbas(const char *,uint64_t *,uint64_t *);
extern "C" int native_ufs_raw_open(const char *,uint64_t *,uint64_t *);
extern "C" int native_ufs_raw_write_at(uint64_t,uint32_t,const void *);
extern "C" int native_ufs_raw_write(uint64_t,uint32_t,const void *);
extern "C" int native_ufs_raw_sync(void);

#include "Reports.h"
#include "HidEvents.h"
#include "../BootProgress/PeripheralStatus.h"

// Stage7Probe paints the TOUCH row after start() returns, so it is the last writer and the
// driver's own observe() calls never survive on screen. It asks for the numbers instead:
// the stage field is 18 characters wide, which is exactly what the four values need.
// (The four "sticky" rows in poll() are not an option -- clear_line/line_raw return early
// once display_owned is set, which is why they never appeared.)
static char paganiTouchStage[20];
/* Published for the display path to paint while the volume keys are being located: the PON status
 * byte the power key proves is readable, the single GPIO this driver listens to, and the mask of
 * PMIC GPIO pins 1..8 that currently read low. */
extern "C" volatile unsigned pagani_btn_pon=0;
extern "C" volatile unsigned pagani_btn_gpio=1;
extern "C" volatile unsigned pagani_btn_scan=0;
/* Volume-up is PM8550 gpio6, and the vendor overlay names the peripheral unambiguously
 * (pinctrl@8800, pin 6 -> SPMI USID 0x18d, the value this driver already polls). What the overlay
 * does not say is which register inside that peripheral reports the pin level, and the offset used
 * so far (0x10) reads a constant. Four candidates are published instead, and one photograph taken
 * with the key held says which one moves: 0x08 rt-status, 0x09 latched, 0x0a polarity, 0x41 vin. */
extern "C" volatile unsigned pagani_btn_r08=0;
extern "C" volatile unsigned pagani_btn_r09=0;
extern "C" volatile unsigned pagani_btn_r0a=0;
extern "C" volatile unsigned pagani_btn_r41=0;
/* A live photo has to catch the key pressed, and that is luck: the volume pin idles at 1 and only
 * falls while the key is held. These latch the lowest value each register has shown since boot, so
 * pressing the key once and releasing it leaves the evidence on screen for any later photograph. */
extern "C" volatile unsigned pagani_btn_m08=0xff;
extern "C" volatile unsigned pagani_btn_m09=0xff;
extern "C" volatile unsigned pagani_btn_m0a=0xff;
extern "C" volatile unsigned pagani_btn_m41=0xff;
extern "C" volatile unsigned pagani_btn_low41=0;
/* The four candidate offsets all sat still while the key was held, yet the peripheral passed every
 * identity check (type 0x10, subtype 0x10..0x13, normal mode, enabled), so the level has to live at
 * some other offset inside the same block. Rather than guess again, the block is swept and the
 * kernel reports which offset has ever seen bit 0 both ways - that offset is the level register. */
extern "C" volatile unsigned pagani_btn_type=0;
extern "C" volatile unsigned pagani_btn_sub=0;
extern "C" volatile unsigned pagani_btn_both=0;
extern "C" volatile unsigned pagani_btn_off=0xffff;
/* Last non-zero key mask this driver computed and tried to send. Painting it separates the two halves
 * that look identical from the outside: a mask that appears means the level was read and a report was
 * built, so a silent volume HUD would be the report's fault; a mask that never appears means the level
 * never reached this point and the report was never the problem. */
extern "C" volatile unsigned pagani_btn_mask=0;
/* How many of the self-asserted volume reports handleReport accepted. Zero after many seconds means
 * the report never reached the HID stack (no driver bound, or the interface refused it); a growing
 * count with a still volume means the stack took the report and produced no event from it. */
extern "C" volatile unsigned pagani_btn_sent=0;
/* 1 once an IOHIDEventDriver is found as a child of this device. The reports are accepted either way
 * (handleReport succeeding only means the interface took them), so this is the flag that says whether
 * anything is actually listening and turning them into events. */
extern "C" volatile unsigned pagani_btn_attached=0;
/* N348: how many 62-byte digitizer reports this driver handed to the HID stack. The picture stops
 * after a handful of frames and a swipe does nothing, and those two look identical from outside:
 * a stalled compositor and a touch panel nobody reads. This counter is the one that separates them -
 * taps that do not move it mean the finger never reached the stack, and the compositor was idle, not
 * dead. It counts only the digitizer size, so the volume reports are not mixed in. */
extern "C" volatile unsigned pagani_touch_reports=0;
extern "C" const char *pagani_input_stage(unsigned device) {
    return device==PAGANI_TOUCH ? paganiTouchStage : 0;
}

static void dmaCache(void *bytes,size_t size,unsigned operation) {
    uint64_t ctr;__asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    uintptr_t line=4ULL<<((ctr>>16)&15),end=(uintptr_t)bytes+size;
    for (uintptr_t at=(uintptr_t)bytes&~(line-1);at<end;at+=line) {
        if (operation==0) __asm__ volatile("dc cvac, %0" :: "r"(at) : "memory");
        else if (operation==1) __asm__ volatile("dc civac, %0" :: "r"(at) : "memory");
        else __asm__ volatile("dc ivac, %0" :: "r"(at) : "memory");
    }
    __asm__ volatile("dsb sy" ::: "memory");
}
static void dmaClean(void *,void *p,size_t n) {dmaCache(p,n,0);}
static void dmaCleanInval(void *,void *p,size_t n) {dmaCache(p,n,1);}
static void dmaInval(void *,void *p,size_t n) {dmaCache(p,n,2);}

// Bring-up trace kept for the debug block (see traceFlush). File scope because a class-static
// array would need an out-of-line definition this single-file driver does not have.
// Capacitance-image pointer. A frame taken on the Android side with a finger down (fts_touch_point)
// compared against the idle baseline from this driver put eighteen nodes in a tight four-by-four
// blob, all about eleven hundred counts low, and they line up every forty entries -- so the image
// is 18 nodes one way and 40 the other, not 24x30. Those are also the only factorisation that
// gives a square pitch on a 1440x3200 window: 1440/18 is 80 and 3200/40 is 80. A finger lowers
// mutual capacitance, so touch is the negative direction. Threshold sits at a third of a finger's
// depth, well clear of the 120-count noise floor.
static constexpr unsigned PAGANI_TOUCH_ROWS=18,PAGANI_TOUCH_COLS=40;
static constexpr unsigned PAGANI_TOUCH_XSTEP=1440/PAGANI_TOUCH_ROWS,PAGANI_TOUCH_YSTEP=3200/PAGANI_TOUCH_COLS;
static constexpr unsigned PAGANI_TOUCH_DELTA=400;
/* The map read is bit-banged with IODelay() either side of every clock edge, so its cost is most of the touch latency:
 * 1504 bytes at two microseconds a half bit is tens of milliseconds, and the poll was only started every eighth tick on
 * top of that - a finger moved and the pointer learned about it a tenth of a second later. Both numbers are boot
 * arguments, so they can be walked down between boots instead of between builds:
 *   sheng-touch-bb=<us>     half-bit delay, 1 by default (0 clocks as fast as the MMIO write allows)
 *   sheng-touch-every=<n>   ticks between map reads, 2 by default (a tick is 8 ms while touching)
 * The defaults below are the values that were walked down on the panel and made the pointer track a finger instead of
 * trailing it. Both are still boot arguments so a part that does not tolerate them can be stepped back without a build. */
static unsigned paganiTouchBbDelay=1;
static unsigned paganiTouchEvery=2;
static uint64_t paganiTouchReadUs=0;
static unsigned paganiTouchReads=0,paganiTouchFails=0;
// The digitizer descriptor declares a logical range of 0..0x7fff. Pixels sent raw put every
// touch in the top-left corner of the screen, because 1439 out of 32767 is four percent.
static constexpr unsigned PAGANI_TOUCH_HID_MAX=0x7fff;
static char paganiTraceBuf[1024];
static unsigned paganiTraceLen;
// Report archive. The on-screen rows last about four seconds before the payload takes the
// display -- too short to touch in and far too short to read -- so every report is also
// appended here and flushed into logfs. One adb dd afterwards recovers the whole session and
// turns "which byte pair is the coordinate" into offline work.
// Record: 'R','P',len,attn,tick(4), then the report bytes.
static uint8_t paganiRptBuf[4096*4];
static unsigned paganiRptLen;
static unsigned paganiLastFrame=0xffffffffu;
static unsigned paganiFlushSlot=0;
static uint8_t paganiFull[3120];
static unsigned paganiDumpSlot=0;

class PaganiInput : public IOHIDDevice {
    OSDeclareDefaultStructors(PaganiInput)
    IOWorkLoop *loop=nullptr;
    IOTimerEventSource *timer=nullptr;
    IOService *touchEvents=nullptr;
    bool touch=false,running=false,timerAdded=false;
    // Power-stage results, kept so the peripheral row can carry them after the fact: that row
    // is the only part of the display this driver can still repaint once the poll tick stops.
    uint32_t pwProbe=0,pwStatus=0,pwLevel=0,pwEnabled=0;
    // Clock state as read back after the votes, so the note rows can carry it off the screen.
    uint32_t gccVote=0,gccRef=0,gccRcg=0,gccCfg=0;
    // Loopback echo and the SE state left behind by it.
    uint32_t loopWord=0,seStatus=0,seIrq=0,seRxFifo=0;int loopStatus=0;
    int pwRc=0;
    PeripheralWindow core,cnfg,obs,gcc,se,wrapper,smmu,rsc,cmddb,pins[6],avdd;
    IOBufferMemoryDescriptor *dmaMemory=nullptr;
    bool dmaExposed=false,firstReadCaptured=false;
    geni_spi spi={};
    s3910 controller={};
    s3910_frame previous={};
    pagani_button_filter filter={};
    int pon=-1,gpio=-1;
    uint8_t lastButtons=0;
    uint32_t savedPins[6]={};
    uint32_t pinWrote[6]={};
    // bit0: the MISO pad reads 1 with an internal pull-up. bit1: it reads 1 with a pull-down.
    uint32_t misoPull=0;
    uint32_t avddValue=0;
    uint8_t bbChip=0;uint32_t bbWord=0;
    uint64_t bA3=0,bA3b=0,b90=0,gA3=0;
    // Number of reports actually pushed into the digitizer, plus the last raw report head, so
    // the screen separates "nothing arrived" from "arrived and was rejected by the decoder".
    unsigned touchFrames=0,rptPoints=0,rptProtocol=0;
    // Interrupt-line evidence. Without this the screen cannot distinguish "the part never
    // signalled" from "we never looked", which is the one thing every round so far lacked.
    unsigned attnLevel=1,attnLow=0,tickCount=0;
    // Pointer derived from the capacitance image itself. The IC report format never matched any
    // guess, but the 720-node mutual image at 0x01 is live, smooth and stable to about one percent,
    // so the pointer is taken from it directly: a slow baseline, the per-node deviation, and the
    // centroid of the strongest nodes. Polarity is decided by whichever direction is larger,
    // because it is not yet known whether this panel's counts rise or fall under a finger.
    uint16_t paganiBase[720]={};
    bool baseReady=false;
    unsigned peakIdx=0,peakDev=0,peakUp=0,peakX=0,peakY=0,peakNodes=0;
    bool mapPointer=false;
    // Four candidate report registers, read and shown together every poll: the one whose bytes
    // move under a finger is the report, and the screen answers that without another build.
    uint64_t cand[4]={};
    uint8_t rptSrc=0xff;
    // Which (register, opcode) pair produced a protocol-v2 header. Zero means none did, and the
    // live poll then keeps dumping the default pair so the screen still explains itself.
    uint8_t ftsOpcode=0,ftsRegister=0x01;
    uint64_t m80=0,mA0=0,m00=0;
    uint8_t id80=0,idA0=0;
    uint64_t rptRaw=0;
    uint32_t ftsBoot=0;
    bool ftsReady=false;
    uint8_t chipFirst=0xff,chipSecond=0xff;unsigned chipPass=0;
    uint32_t savedReset=0;
    uint64_t tlmm=PAGANI_TLMM_BASE;
    // Pad programming is back on: the base is the one that has always worked, and the enable
    // that was missing is now written in both places it could live.
    bool padPadWrites=true;
    bool bbEnabled=true;
    unsigned pinsConfigured=0;
    const char *phase="allocate";
    uint32_t sample=0;
    uint32_t touchBinding=0,touchUsage=0xffffffff,lastInputXY=0;
    uint64_t reports=0;
    int touchError=0;
    char touchPhase[24]={};
    // Trace the host can actually read back. The HUD shows one row and the console scroll is
    // gone before anyone looks at the screen, so every stage line is also kept in a small
    // buffer and written to the debug partition once the bring-up finishes.
    void traceAppend(const char *line) {
        unsigned n=__atomic_load_n(&paganiTraceLen,__ATOMIC_RELAXED),i=0;
        while (line[i] && n+1<sizeof(paganiTraceBuf)-1) paganiTraceBuf[n++]=line[i++];
        paganiTraceBuf[n++]='\n';
        __atomic_store_n(&paganiTraceLen,n,__ATOMIC_RELEASE);
    }
    void traceFlush() {
        uint64_t first=0,blocks=0;
        // Same window problem as the report archive: go through the geometry lookup and the
        // ungated write, or every trace line is silently dropped.
        if (!native_ufs_partition_lbas("logfs",&first,&blocks)) return;
        if (blocks<16) return;
        static uint8_t block[4096];
        for (unsigned i=0;i<sizeof(block);++i) block[i]=0;
        const char magic[8]={'M','I','R','P','B','0','1','\0'};
        for (unsigned i=0;i<8;++i) block[i]=(uint8_t)magic[i];
        unsigned n=__atomic_load_n(&paganiTraceLen,__ATOMIC_RELAXED);
        if (n>sizeof(block)-9) n=sizeof(block)-9;
        for (unsigned i=0;i<n;++i) block[8+i]=(uint8_t)paganiTraceBuf[i];
        // The second block of the partition: the first one carries whatever header the
        // partition already had, so this one is both easy to find and safe to spend.
        native_ufs_raw_write_at(first+1,1,block);
    }
    // Append one report to the archive and, once there is a screenful, push the whole buffer
    // into logfs blocks 4..7. The first blocks of that partition belong to the boot trace, so
    // these four are chosen to sit clear of it.
    void archiveReport(const uint8_t *b,unsigned len) {
        static const unsigned kRec=92;                 // 8-byte header + up to 84 bytes
        if (len>84) len=84;
        // The tick polls far faster than the part produces frames, so the same frame would be
        // archived three times over. The two bytes after the magic are the part's own frame
        // counter: identical counter means identical frame, and skipping it buys real coverage.
        unsigned frame=((unsigned)b[2]<<8)|b[3];
        if (frame==paganiLastFrame) return;
        paganiLastFrame=frame;
        if (paganiRptLen+kRec>sizeof(paganiRptBuf)) flushReports();
        uint8_t *p=paganiRptBuf+paganiRptLen;
        p[0]='R';p[1]='P';p[2]=(uint8_t)len;p[3]=(uint8_t)attnLevel;
        p[4]=(uint8_t)tickCount;p[5]=(uint8_t)(tickCount>>8);
        p[6]=(uint8_t)(attnLow&0xff);p[7]=(uint8_t)(attnLow>>8);
        for (unsigned i=0;i<len;++i) p[8+i]=b[i];
        paganiRptLen+=kRec;
    }
    void flushReports() {
        if (!paganiRptLen) return;
        // raw_open() is refused here: it needs the single log window, which the boot log took
        // at startup. Resolve the geometry read-only and write with the ungated absolute-LBA
        // path instead, into the tail of logfs so the boot trace at its head survives.
        // Four rotating slots: a batch that lands after the gesture (the long power press keeps
        // producing frames) can only push out the oldest of the last four, never the gesture.
        uint64_t first=0,blocks=0;
        if (native_ufs_partition_lbas("logfs",&first,&blocks) && blocks>=32) {
            uint64_t at=first+blocks-4ULL*(paganiFlushSlot+1);
            if (native_ufs_raw_write_at(at,4,paganiRptBuf)) native_ufs_raw_sync();
            paganiFlushSlot=(paganiFlushSlot+1)&3u;
        }
        paganiRptLen=0;
    }
    // One whole-map sweep: 240 bytes from register 0x00 covers 0x00..0xEF, which is the entire
    // 8-bit register space. The 84-byte read at 0x01 turned out to be a diagnostic block --
    // six small deltas, ten baselines around 15600, a frame counter and a timestamp -- so the
    // report is somewhere this window has not reached, and guessing register numbers has cost
    // enough boots. One image, whole map, both corners of a diagonal drag.
    void flushSweep(const uint8_t *b,unsigned len) {
        if (len>240) len=240;
        if (paganiRptLen+8+len>sizeof(paganiRptBuf)) flushReports();
        uint8_t *p=paganiRptBuf+paganiRptLen;
        p[0]='S';p[1]='W';p[2]=(uint8_t)len;p[3]=0;
        p[4]=(uint8_t)tickCount;p[5]=(uint8_t)(tickCount>>8);
        p[6]=(uint8_t)(attnLow&0xff);p[7]=(uint8_t)(attnLow>>8);
        for (unsigned i=0;i<len;++i) p[8+i]=b[i];
        paganiRptLen+=8+len;
    }
    // Whole touch buffer, one block per capture, sixty-four of them rotating. Android's own
    // driver exposes the same buffer through fts_touch_point and its first 1365 bytes are a
    // 64-byte header followed by 720 raw nodes at two bytes each -- the report lives past
    // offset 1504, which neither sysfs (one page per read) nor any earlier build ever reached.
    // 3120 bytes at 0x01 is the whole thing, so this records what the driver itself parses.
    void dumpFull(uint8_t *b,unsigned len) {
        uint64_t first=0,blocks=0;
        if (!native_ufs_partition_lbas("logfs",&first,&blocks) || blocks<128) return;
        static uint8_t block[4096];
        for (unsigned i=0;i<16;++i) block[i]=0;
        block[0]='D';block[1]='U';block[2]=(uint8_t)(len>>8);block[3]=(uint8_t)len;
        block[4]=(uint8_t)tickCount;block[5]=(uint8_t)(tickCount>>8);
        block[6]=(uint8_t)(attnLow&0xff);block[7]=(uint8_t)(attnLow>>8);
        for (unsigned i=0;i<len && i<4080;++i) block[16+i]=b[i];
        // Sit above the four sweep slots, which occupy the last sixteen blocks.
        uint64_t at=first+blocks-16ULL-1ULL-paganiDumpSlot;
        native_ufs_raw_write_at(at,1,block);
        native_ufs_raw_sync();
        paganiDumpSlot=(paganiDumpSlot+1)%64u;
    }
    void observe(const char *stage,int result=0) {
        phase=stage;
        boot_progress_peripheral(touch?PAGANI_TOUCH:PAGANI_KEYS,phase,result,sample,reports);
        // The HUD is the only place this lands otherwise: IOLog from this driver never
        // reaches the persisted log, so the bring-up trace is mirrored into the same
        // channel the Stage7Probe lines use. Skipped once reports start flowing.
        if (!__atomic_load_n(&running,__ATOMIC_RELAXED)) {
            char line[96];
            snprintf(line,sizeof line,"PB %s %.20s r=%x s=%x",touch?"touch":"keys",stage,
                     (unsigned)result,(unsigned)sample);
            miro_log_append(line);
            traceAppend(line);
        }
    }
    void observeTouch(int result) {
        snprintf(touchPhase,sizeof touchPhase,"T%u %02x %s",controller.version,controller.command,controller.stage);
        sample=controller.detail;observe(touchPhase,result);
    }
    int transferTouch(const uint8_t *tx,uint8_t *rx,size_t size) {
        spi.snap_valid=0;
        bool capture=rx && !firstReadCaptured;
        uint32_t pin=capture?(PeripheralWindow::read(&pins[5],4)&1):0;
        if (spi.use_dma) dmaExposed=true;
        int rc=geni_spi_transfer(&spi,tx,rx,size,0);
        // Preserve the driver's pre-cancel snapshot; live registers now describe recovery.
        if (rc && spi.snap_valid) boot_progress_touch_spi(spi.info.fw_revision,spi.info.if_disable,
            spi.snap_status,spi.snap_irq,spi.snap_txfs,spi.snap_rxfs);
        if (rc && spi.snap_valid && spi.use_dma) boot_progress_touch_dma(
            spi.snap_dma_tx,spi.snap_dma_rx,spi.snap_dma_txin,spi.snap_dma_rxin);
        if (!rc && capture) {
            uint32_t head=0;
            for (size_t i=0;i<size && i<4;++i) head|=(uint32_t)rx[i]<<(8*i);
            pin|=(PeripheralWindow::read(&pins[5],4)&1)<<1;
            pin|=(PeripheralWindow::read(&pins[4],4)&3)<<2;
            boot_progress_touch_read((uint32_t)size,head,pin,(uint32_t)spi.use_dma,
                spi.se.rd(spi.se.ctx,SE_GENI_STATUS),spi.last_tx_in,spi.last_rx_in,
                spi.se.rd(spi.se.ctx,SM8750_SPI_DELAY_COUNTERS));
            firstReadCaptured=true;
        }
        return rc;
    }
    static int readTouch(void *ctx,uint8_t *data,size_t size) {
        uint8_t dummy[S3910_PAYLOAD_MAX+7];
        if (!data || !size) return -22;
        if (size>sizeof dummy) return -90;
        // Synaptics reads clock 0xff on MOSI, as in the stock HBP SPI transport.
        memset(dummy,0xff,size);
        return static_cast<PaganiInput *>(ctx)->transferTouch(dummy,data,size);
    }
    static int writeTouch(void *ctx,const uint8_t *data,size_t size) {
        return static_cast<PaganiInput *>(ctx)->transferTouch(data,nullptr,size);
    }
    static void sleepTouch(void *,unsigned ms) {IOSleep(ms);}
    int setupDma() {
        constexpr size_t bytes=4096;
        static_assert(S3910_PAYLOAD_MAX+7<=bytes,"touch transfer fits DMA page");
        observe("DMA allocate");
        dmaMemory=IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task,
            static_cast<IOOptionBits>(kIODirectionInOut)|static_cast<IOOptionBits>(kIOMemoryPhysicallyContiguous)|
            static_cast<IOOptionBits>(kIOMemoryMapperNone),2*bytes,bytes);
        if (!dmaMemory) return -12;
        IOByteCount contiguous=0;
        uint64_t physical=dmaMemory->getPhysicalSegment(0,&contiguous,kIOMemoryMapperNone);
        auto virt=static_cast<uint8_t *>(dmaMemory->getBytesNoCopy());
        if (!virt || !physical || (physical&(bytes-1)) || contiguous<2*bytes) return -14;
        memset(virt,0,2*bytes);dmaCache(virt,2*bytes,1);
        observe("SMMU map");
        if (!smmu.map(PAGANI_TOUCH_SMMU,PAGANI_TOUCH_SMMU_SIZE)) return -12;
        auto read=[this](unsigned at) {return PeripheralWindow::read(&smmu,at);};
        auto write=[this](unsigned at,uint32_t value) {PeripheralWindow::write(&smmu,at,value);};
        // Refuse an existing translated/shared QUP stream; do not alter firmware bank 0.
        auto plan=planUfsSmmu(PAGANI_TOUCH_SMMU_SID,physical,2*bytes,read,PAGANI_TOUCH_SMMU_SIZE);
        sample=(plan.slot<<16)|plan.bank;observe(plan.error?"SMMU conflict":"SMMU configure");
        const char *error=configureUfsSmmu(plan,PAGANI_TOUCH_SMMU_SID,read,write);
        if (error) {
            IOLog("Pagani touch SMMU: %s slot=%u smr=%x s2cr=%x\n",error,plan.slot,plan.smr,plan.s2cr);
            boot_progress_touch_smmu(plan.slot,plan.bank,plan.smr,plan.s2cr);return -16;
        }
        observe("SMMU sync");unsigned polls=0;
        if (!syncUfsSmmu(read,write,[&] {IODelay(10);return ++polls>=10000;},sample)) return -110;
        spi.use_dma=1;
        spi.dma={nullptr,dmaClean,dmaCleanInval,dmaInval,virt,virt+bytes,physical,physical+bytes,bytes};
        return 0;
    }
    int setupButtons() {
        observe("SPMI map");
        if (!core.map(PAGANI_SPMI_CORE,0x3000) || !cnfg.map(PAGANI_SPMI_CNFG,0x4000) || !obs.map(PAGANI_SPMI_OBS,0x80000)) return -12;
        auto c=core.io(),f=cnfg.io();
        observe("SPMI channels");
        pon=spmi_find(&c,&f,PAGANI_PON_PPID,PAGANI_SPMI_EE);
        gpio=spmi_find(&c,&f,PAGANI_GPIO_PPID,PAGANI_SPMI_EE);
        sample=((uint32_t)pon<<16)|((uint32_t)gpio&0xffff);
        if (pon<0 || gpio<0) return -19;
        auto o=obs.io();uint8_t subtype=0,type=0,mode=0,enable=0;
        observe("PON subtype");
        int rc=spmi_read8(&o,PAGANI_SPMI_EE,pon,5,&subtype);sample=subtype;
        if (rc || subtype!=9) return rc?rc:-19;
        observe("GPIO type");rc=spmi_read8(&o,PAGANI_SPMI_EE,gpio,4,&type);sample=type;
        if (rc || type!=0x10) return rc?rc:-19;
        observe("GPIO subtype");rc=spmi_read8(&o,PAGANI_SPMI_EE,gpio,5,&subtype);sample=subtype;
        if (rc || subtype<0x10 || subtype>0x13) return rc?rc:-19;
        observe("GPIO mode");rc=spmi_read8(&o,PAGANI_SPMI_EE,gpio,0x40,&mode);sample=mode;
        if (rc || (mode&3)) return rc?rc:-19;
        observe("GPIO enable");rc=spmi_read8(&o,PAGANI_SPMI_EE,gpio,0x46,&enable);sample=enable;
        if (rc || !(enable&0x80)) return rc?rc:-19;
        return 0;
    }
    int setupTouchPower() {
        observe("power map");
        if (!rsc.map(PAGANI_TOUCH_RSC,PAGANI_TOUCH_RSC_SIZE) ||
            !cmddb.map(PAGANI_CMD_DB,PAGANI_CMD_DB_SIZE)) return -12;
        auto db=cmddb.io(),power=rsc.io();uint32_t addresses[2]={};
        observe("power VDD lookup");
        int rc=rpmh_vrm_address(&db,PAGANI_CMD_DB_SIZE,PAGANI_TOUCH_VDD,&addresses[0]);if (rc) return rc;
        observe("power VCC lookup");
        rc=rpmh_vrm_address(&db,PAGANI_CMD_DB_SIZE,PAGANI_TOUCH_VCC,&addresses[1]);if (rc) return rc;
        observe("power resource");
        if (addresses[0]!=PAGANI_TOUCH_VDD_VRM || addresses[1]!=PAGANI_TOUCH_VCC_VRM) {
            // cmd-db is the authority here; the header constants only guard against a wrong
            // resource name. Record the disagreement but keep the rails coming up.
            sample=addresses[0];observe("power VDD addr");
            sample=addresses[1];observe("power VCC addr");
        }
        // Only iovdd is a PMIC rail; the analog rail is the gpio-gated regulator below.
        const unsigned millivolts[]={PAGANI_TOUCH_VDD_MV,PAGANI_TOUCH_VCC_MV};
        for (unsigned i=0;i<1;++i) {
            sample=addresses[i];observe(i?"power VCC":"power VDD");
            // A refused slot cannot be explained without the raw block: bit16/24 of CONTROL and
            // the enable/wait words are invisible in a low-byte probe.
            for (unsigned t=0;t<3;++t) {
                unsigned b=0xd00+t*0x2a0;
                sample=(peripheral_read(&power,b+0x24)&0xffffu)|((peripheral_read(&power,b+0x28)&0xffffu)<<16);
                observe(t==0?"tcs pre0":t==1?"tcs pre1":"tcs pre2");
                sample=(peripheral_read(&power,b+0x2c)&0xffffu)|((peripheral_read(&power,b+0x20)&0xffffu)<<16);
                observe(t==0?"tcs preA0":t==1?"tcs preA1":"tcs preA2");
            }
            rpmh_result result={};rc=sm8750_rpmh_vrm_enable(&power,addresses[i],millivolts[i],&result);
            uint32_t level=0,enabled=0;
            pwProbe=result.probe;pwStatus=result.status;pwRc=rc;
            for (unsigned t=0;t<3;++t) {
                unsigned b=0xd00+t*0x2a0;
                sample=(peripheral_read(&power,b+0x24)&0xffffu)|((peripheral_read(&power,b+0x28)&0xffffu)<<16);
                observe(t==0?"tcs post0":t==1?"tcs post1":"tcs post2");
                sample=(peripheral_read(&power,b+0x2c)&0xffffu)|((peripheral_read(&power,b+0x20)&0xffffu)<<16);
                observe(t==0?"tcs postA0":t==1?"tcs postA1":"tcs postA2");
            }
            // The write-path self test and the slot that answered are the two values that
            // separate "the block ignores writes" from "the vote was refused".
            sample=result.probe;observe("power probe");
            // This used to go to the HUD only, so the failing slot and status were invisible
            // in the persisted log. Mirror them onto the same channel as the other probes.
            sample=result.hardware;observe("power hw",(int)result.tcs);
            sample=result.status;observe("power status",rc);
            sample=result.command[0];observe("power cmd0");
            sample=result.command[1];observe("power cmd1");
            sample=result.command[2];observe("power cmd2");
            // Read the two rail registers back whether or not the vote completed: they answer
            // "is the supply already up" independently of whether this request was accepted,
            // and that distinction decides whether the next move is RPMh or the pin.
            {
                int readBack=sm8750_rpmh_vrm_read(&power,addresses[i],0,&level);
                sample=level;observe("vrm level",readBack);
                readBack=sm8750_rpmh_vrm_read(&power,addresses[i],4,&enabled);
                sample=enabled;observe("vrm enable",readBack);
                result.voltage=level;result.enabled=enabled;
                pwLevel=level;pwEnabled=enabled;
            }
            // The scrolling log leaves the screen long before anyone can photograph it, so the
            // four values that decide the next move go into the sticky rows, which the poll
            // tick repaints every second.
            {
                char sticky[40];
                boot_progress_iotest(0);
                snprintf(sticky,sizeof sticky,"pwr probe=%08x",result.probe);boot_progress_iotest(sticky);
                snprintf(sticky,sizeof sticky,"pwr st=%08x rc=%d",result.status,rc);boot_progress_iotest(sticky);
                snprintf(sticky,sizeof sticky,"pwr lvl=%u en=%u",level,enabled);boot_progress_iotest(sticky);
            }
            if (rc) {
                boot_progress_touch_power(addresses[i],result.hardware,result.tcs,result.status,
                    result.command[0],result.command[1],result.command[2]);
                return rc;
            }
        }
        IOSleep(PAGANI_TOUCH_POWER_MS);return 0;
    }
    int setupTouch() {
        observe("GCC map");
        if (!gcc.map(PAGANI_GCC_BASE,0x60000)) return -12;
        // Control read: GCC is always present once the display is up, so a fault here
        // means the mapping primitive itself is broken rather than the SPI window.
        sample=PeripheralWindow::read(&gcc,0);
        observe("GCC read");
        // The vendor clock table settles this: gcc_qupv3_wrap1_s2_clk and
        // gcc_qupv3_wrap1_qspi_ref_clk are *voted* branches whose enable bits live in the
        // shared registers 0x52008 (bit24) and 0x52010 (bit29). The words at 0x1827c and
        // 0x188bc are their halt status, and with BRANCH_HALT_VOTED the CLK_OFF bit reads 1
        // forever, so writing or polling them can never work. The only real prerequisite is
        // the parent RCG 0x188c0, which idles at 0x80000000 in the vendor driver too.
        int rc=0;unsigned hz=19200000,select=0;
        uint32_t cfg=PeripheralWindow::read(&gcc,0x188c4);
        sample=cfg;observe("cfg0");gccCfg=cfg;
        // Leave the parent selection and divider alone. gcc-sm8750.c maps this RCG as
        // map5 = {TCXO 0, GPLL0_MAIN 1, GPLL7 2, GPLL0_EVEN 6}; Android runs it from GPLL0
        // at 120 MHz, and forcing sel=2 here would select GPLL7, which is not guaranteed to
        // be up in this environment. Only the root enable is asserted.
        PeripheralWindow::write(&gcc,0x188c0,0x3u);                   // ROOT_EN | UPDATE
        for (unsigned n=0;n<100 && (PeripheralWindow::read(&gcc,0x188c0)&1u);++n) IODelay(5);
        sample=PeripheralWindow::read(&gcc,0x188c0);observe("rcg");gccRcg=sample;
        // One register, three branches, and only one of them was being voted:
        //   bit20 gcc_qupv3_wrap_1_m_ahb_clk, bit21 gcc_qupv3_wrap_1_s_ahb_clk,
        //   bit24 gcc_qupv3_wrap1_s2_clk.
        // Without the two AHB branches the SE answers config reads over the slave path but no
        // byte ever moves through the FIFOs, which is exactly the "clean transfer, all-zero
        // data" this bring-up kept seeing. All three come from the vendor clock table.
        uint32_t votes=PeripheralWindow::read(&gcc,0x52008);
        PeripheralWindow::write(&gcc,0x52008,votes|0x01300000u);
        IODelay(20);
        sample=PeripheralWindow::read(&gcc,0x52008);observe("s2 on");gccVote=sample;
        votes=PeripheralWindow::read(&gcc,0x52010);
        PeripheralWindow::write(&gcc,0x52010,votes|0x20000000u);      // qspi_ref
        IODelay(20);
        sample=PeripheralWindow::read(&gcc,0x52010);observe("ref on");gccRef=sample;
        hz/=((PeripheralWindow::read(&gcc,0x1828c)&0xfu)+1);
        sample=hz;observe("SE touch");
        if (!wrapper.map(PAGANI_TOUCH_WRAPPER,0x1000)) return -12;
        // QUPV3_HW_VER lives in the wrapper, which shares the QUP power domain but not the
        // SE clock: readable wrapper + faulting SE means the SE clock is still off.
        sample=PeripheralWindow::read(&wrapper,0);
        observe("WRAP read");
        if (!se.map(PAGANI_TOUCH_SE,0x4000)) return -12;
        // Report where the SE window landed (r=high half, v=low half) before it is touched,
        // so a fault downstream still leaves the address on screen.
        sample=(uint32_t)(uintptr_t)se.base;
        observe("SE map",(int)(uint32_t)((uintptr_t)se.base>>32));
        spi.se={&se,PeripheralWindow::read,PeripheralWindow::write,PeripheralWindow::delay};
        spi.wrapper={&wrapper,PeripheralWindow::read,PeripheralWindow::write,PeripheralWindow::delay};
        // shortcut: retain boot firmware SPI microcode until cold firmware loading is implemented.
        observe("GENI firmware");rc=geni_spi_read_info(&spi);if (rc) return rc;
        sample=spi.info.geni_status;
        if (spi.info.protocol!=GENI_PROTO_SPI) return GENI_ERR_PROTO;
        if (spi.info.geni_status&(GENI_STATUS_M_ACTIVE|(1u<<12))) return -16;
        spi.poll_only=1;spi.poll_limit=20000;
        if (spi.info.fifo_disabled) {
            rc=setupDma();if (rc) return rc;
            // ArmCpu masks unused SPIs at distributor init; retain SE status generation for polling.
            spi.poll_only=2;
        }
        observe("SPI init");rc=geni_spi_init(&spi);if (rc) return rc;
        observe("SPI mode");rc=geni_spi_setup(&spi,0,0);if (rc) return rc;
        observe("SPI rate");rc=geni_spi_set_clock(&spi,PAGANI_TOUCH_HZ,hz,select);if (rc) return rc;
        auto serial=se.io();observe("SPI timing");
        rc=sm8750_spi_timing(&serial,PAGANI_TOUCH_CS_DELAY,PAGANI_TOUCH_WORD_DELAY,&sample);if (rc) return rc;
        // The RSC exposes no free ACTIVE TCS at this point (t=ffffffff in the PWR line), and
        // the rails are normally already up from the bootloader. Treat power as best effort
        // and let the controller handshake decide whether the supply is really missing.
        rc=setupTouchPower();
        if (rc) {sample=rc;observe("touch power");IOSleep(PAGANI_TOUCH_POWER_MS);}
        // Baseline and loopback first: neither touches a pad, so they describe the engine on
        // its own. The loopback feeds MISO from MOSI inside the SE, so a matching echo clears
        // the engine, its clock, the FIFOs and the DMA path in one measurement.
        uint8_t idle[4]={0xff,0xff,0xff,0xff},seen[4]={0};
        rc=geni_spi_transfer(&spi,idle,seen,4,0);
        sample=((uint32_t)seen[0]<<24)|((uint32_t)seen[1]<<16)|((uint32_t)seen[2]<<8)|seen[3];
        observe("SPI idle",rc);
        uint32_t idleWord=sample;
        uint8_t pattern[4]={0xa5,0x5a,0xc3,0x3c},echo[4]={0};
        uint32_t savedLoop=PeripheralWindow::read(&se,SE_SPI_LOOPBACK);
        PeripheralWindow::write(&se,SE_SPI_LOOPBACK,savedLoop|1u);
        int loopRc=geni_spi_transfer(&spi,pattern,echo,4,0);
        PeripheralWindow::write(&se,SE_SPI_LOOPBACK,savedLoop);
        loopWord=((uint32_t)echo[0]<<24)|((uint32_t)echo[1]<<16)|((uint32_t)echo[2]<<8)|echo[3];
        loopStatus=loopRc;
        seStatus=PeripheralWindow::read(&se,SE_GENI_STATUS);
        seIrq=PeripheralWindow::read(&se,SE_GENI_M_IRQ_STATUS);
        seRxFifo=PeripheralWindow::read(&se,SE_GENI_RX_FIFO_STATUS);
        // Everything left is on the pad side. The base is settled by measurement, not by the
        // DT: 0xf128000 holds what is written to it while 0xf029000 takes the board down, so
        // the window the live DT names is not the one this kernel can reach.
        //
        // What the pads never got was an output enable that actually sticks. Writing OUT=1
        // alone leaves the pad as an input: it reads back as 1 through its own pull-up, which
        // looks identical to a driven high, so AVDD appeared to be on. The enable goes into
        // the IO word here as well as into the config word, so one of the two lands whichever
        // layout this block has.
        const unsigned gpios[]=PAGANI_TOUCH_PINS;
        uint8_t chip=0xff,id[2]={0xff,0xff};
        unsigned attn=0;
        const uint32_t OE=1u<<9;
        for (unsigned pass=0;padPadWrites && pass<1 && chip!=0x36;++pass) {
            tlmm=PAGANI_TLMM_BASE;
            pinsConfigured=0;
            // avdd-supply is the fixed "touch_avdd_vreg" gated by TLMM gpio 114.
            if (!avdd.map(tlmm+0x1000ULL*PAGANI_TOUCH_AVDD_GPIO,0x1000)) continue;
            PeripheralWindow::write(&avdd,0,(3u<<6)|OE);
            PeripheralWindow::write(&avdd,4,OE|2u);
            IOSleep(PAGANI_TOUCH_AVDD_MS);
            sample=PeripheralWindow::read(&avdd,4);avddValue=sample;
            observe("AVDD on");
            for (unsigned i=0;i<6;++i) {
                if (!pins[i].map(tlmm+0x1000ULL*gpios[i],0x1000)) {pinsConfigured=0;break;}
                savedPins[i]=PeripheralWindow::read(&pins[i],0);
                // gpio40-43 = qup1_se2_l0..l3, drive 6, bias-disable; gpio161/162 = gpio,
                // pulled up. Index 1 is MISO (input); everything else here is an output.
                unsigned func=(i<4)?PAGANI_TOUCH_MUX_FUNC:0u;
                uint32_t pull=(i<4)?0u:3u;
                uint32_t drive=(i<4)?6u:3u;
                uint32_t cfg=(savedPins[i]&~0x3ffu)|(pull<<3)|(drive<<6)|func;
                // OE belongs only on the pads this driver drives itself: reset. MISO (index 1)
                // and the interrupt line (index 5) are inputs. Forcing OE on the IRQ pad is what
                // produced the earlier at=0 -- the pad was driving its own output low, so the
                // reading said nothing about the controller.
                if (i==4) cfg|=OE;
                PeripheralWindow::write(&pins[i],0,cfg);
                // CS and RESET idle high, CLK and MOSI low, inputs left alone.
                uint32_t level=(i==3||i==4)?2u:0u;
                PeripheralWindow::write(&pins[i],4,(i==4)?(OE|level):0u);
                pinWrote[i]=PeripheralWindow::read(&pins[i],0);++pinsConfigured;
            }
            if (pinsConfigured!=6) continue;
            sample=PeripheralWindow::read(&pins[5],4);attn=(unsigned)sample;
            observe("attn idle");
            // Does this pad obey the writes at all? Pull it up, then down, and sample the input
            // path with the controller idle. A pad that reads the same value both ways is not
            // the pad being written, and every reading taken from it is worthless.
            {
                uint32_t base=pinWrote[0]&~0x38u;
                PeripheralWindow::write(&pins[0],0,base|(3u<<3));
                misoPull=PeripheralWindow::read(&pins[0],4)&1u;
                PeripheralWindow::write(&pins[0],0,base|(2u<<3));
                misoPull|=(PeripheralWindow::read(&pins[0],4)&1u)<<1;
                PeripheralWindow::write(&pins[0],0,pinWrote[0]);
            }
            PeripheralWindow::write(&pins[4],4,OE);IOSleep(PAGANI_TOUCH_RESET_MS);
            PeripheralWindow::write(&pins[4],4,OE|2u);IOSleep(PAGANI_TOUCH_STARTUP_MS);
            // This panel is FocalTech, not the Synaptics part S3910.c models, so the identity
            // reads are boot ROM id then chip id.
            int idRc=ftsRead(0x90,id,2);
            sample=((uint32_t)id[0]<<8)|id[1];observe(pass?"FTS id alt":"FTS boot id",idRc);
            int chipRc=ftsRead(0xa3,&chip,1);
            sample=chip;observe(pass?"FTS chip alt":"FTS chip id",chipRc);
            if (chip==0x36) chipPass=pass+1;
            else if (pass==0) chipFirst=chip; else chipSecond=chip;
        }
        // The hand-toggled path is disabled while the pad base itself is under suspicion: it
        // was the only other new code in the build that started resetting, and it has to be
        // ruled out before anything it does can be trusted.
        if (bbEnabled) {
            bbSetup();
            uint8_t m[8];
            // The same register read with both candidate opcodes, plus the report register with
            // the opcode that already returned real data once. A protocol-v2 byte in buf[1] is
            // the referee: whichever pair shows 0x2n is the report.
            ftsReadOp(0xa3,0x80,&id80,1);
            ftsReadOp(0xa3,0xa0,&idA0,1);
            ftsReadOp(0x01,0x80,m,8);
            m80=0;for (unsigned i=0;i<8;++i) m80=(m80<<8)|m[i];
            ftsReadOp(0x01,0xa0,m,8);
            mA0=0;for (unsigned i=0;i<8;++i) mA0=(mA0<<8)|m[i];
            ftsReadOp(0x00,0x80,m,8);
            m00=0;for (unsigned i=0;i<8;++i) m00=(m00<<8)|m[i];
            if (((m80>>48)&0xf0u)==0x20u) {ftsOpcode=0x80;ftsRegister=0x01;}
            else if (((mA0>>48)&0xf0u)==0x20u) {ftsOpcode=0xa0;ftsRegister=0x01;}
            else if (((m00>>48)&0xf0u)==0x20u) {ftsOpcode=0x80;ftsRegister=0x00;}
            bbChip=id80?id80:idA0;
            ftsBoot=idA0;
            ftsReady=(id80==0x36 || idA0==0x36);
            const uint8_t c4[4]={0xa3,0xa0,0x00,0x01};
            bA3=bbStream(c4,4,8);
        }
        // The TOUCH row carries the two identity registers now: the part answering with 0x36 is
        // the whole point of the transport work, and the boot id says which mode it is in.
        snprintf(paganiTouchStage,sizeof paganiTouchStage,"F%02x%02x f=%u",
                 (unsigned)bbChip,(unsigned)(ftsBoot&0xffu),touchFrames);
        {
            char note[80];
            snprintf(note,sizeof note,"lvl=%08x en=%x",(unsigned)pwLevel,(unsigned)pwEnabled);
            boot_progress_note(0,note);
            snprintf(note,sizeof note,"bb a3=%02x 90=%08x",bbChip,(unsigned)bbWord);
            boot_progress_note(1,note);
            snprintf(note,sizeof note,"r00=%08x%08x",(unsigned)(m00>>32),(unsigned)m00);
            boot_progress_note(2,note);
            snprintf(note,sizeof note,"a3=%02x/%02x m=%02x%02x",id80,idA0,ftsRegister,(unsigned)(ftsOpcode?ftsOpcode:0xa0));
            boot_progress_note(3,note);
            snprintf(note,sizeof note,"idle=%08x at=%x rs=%x",(unsigned)idleWord,attn,(unsigned)savedReset);
            boot_progress_note(4,note);
            snprintf(note,sizeof note,"r08=%08x%08x",(unsigned)(m80>>32),(unsigned)m80);
            boot_progress_note(5,note);
            snprintf(note,sizeof note,"r16=%08x%08x",(unsigned)(mA0>>32),(unsigned)mA0);
            boot_progress_note(6,note);
            // Rows 2 and 5..9 are rewritten by pollFts() on every poll, so they are the live view.
            snprintf(note,sizeof note,"src=ff n=0 pv=0 f=%u",touchFrames);
            boot_progress_note(7,note);
            // Slot 8 is left empty: it used to carry a startup copy of the live pointer row, and
            // a stale "xy=0,0" sitting under the real one read as a second, contradictory state.
            snprintf(note,sizeof note,"lb=%08x lrc=%d",(unsigned)loopWord,loopStatus);
            boot_progress_note(9,note);
            snprintf(note,sizeof note,"p161=%x p162=%x",(unsigned)pinWrote[4],(unsigned)pinWrote[5]);
            boot_progress_note(10,note);
            snprintf(note,sizeof note,"miso=%x avdd=%x",(unsigned)misoPull,(unsigned)avddValue);
            boot_progress_note(11,note);
        }
        // Only claim the device when the part actually answered; otherwise leave start() failing
        // so nothing downstream binds a digitizer to a dead transport.
        return ftsReady?0:-12;
    }
    // Software SPI on the same four pads with the mux dropped back to plain GPIO. Nothing here
    // depends on GENI, its clocks, its DMA or the SMMU, so it separates "the controller is
    // silent" from "the engine never put a byte on the wire".
    // Pad order in PAGANI_TOUCH_PINS is {41,40,42,43,...}: MOSI, MISO, CLK, CS.
    void bbLevel(unsigned i,unsigned level) {PeripheralWindow::write(&pins[i],4,(1u<<9)|(level?2u:0u));}
    unsigned bbSample(unsigned i) {return PeripheralWindow::read(&pins[i],4)&1u;}
    void bbOut(uint8_t v) {
        for (unsigned b=0;b<8;++b) {
            bbLevel(0,(v>>7)&1u);v=(uint8_t)(v<<1);   // data settles while the clock is low
            IODelay(paganiTouchBbDelay);
            bbLevel(2,1);IODelay(paganiTouchBbDelay);
            bbLevel(2,0);
        }
    }
    uint8_t bbIn() {
        uint8_t v=0;
        for (unsigned b=0;b<8;++b) {
            IODelay(paganiTouchBbDelay);
            bbLevel(2,1);
            v=(uint8_t)((v<<1)|bbSample(1));            // sample on the rising edge, mode 0
            IODelay(paganiTouchBbDelay);
            bbLevel(2,0);
        }
        return v;
    }
    void bbSetup() {
        for (unsigned i=0;i<4;++i) {
            uint32_t oe=(i==1)?0u:(1u<<9);
            // MISO and CS keep a pull-up: the first is high-Z whenever the part is not driving
            // it, the second must not float low or the part sees a spurious chip select.
            uint32_t pull=(i==1||i==3)?(3u<<3):0u;
            PeripheralWindow::write(&pins[i],0,(savedPins[i]&~0x3ffu)|(6u<<6)|pull|oe);
            PeripheralWindow::write(&pins[i],4,oe|2u);
        }
        bbLevel(3,1);bbLevel(2,0);bbLevel(0,1);IODelay(2);
    }
    // Authoritative frame for this part, from the mainline focaltech_ft3683g driver:
    // {addr, 0xa0, len_hi, len_lo}, three dummy bytes, the payload, then a CRC-16 trailer. The
    // opcode is a parameter because the FT3683G's 0xa0 and this panel's older 0x80 disagree:
    // 0x80 on register 0x00 returned rx/tx counts, 0xa0 on 0x01 returned noise, and one of the
    // two has to be the report. Four combinations settle it in a single boot.
    int ftsReadOp(uint8_t reg,uint8_t op,uint8_t *out,unsigned len) {
        if (!out || len>3120) return -22;
        bbLevel(3,0);IODelay(paganiTouchBbDelay);
        bbOut(reg);bbOut(op);bbOut((uint8_t)(len>>8));bbOut((uint8_t)len);
        for (unsigned i=0;i<3;++i) bbIn();
        for (unsigned i=0;i<len;++i) out[i]=bbIn();
        bbIn();bbIn();                                  // CRC-16 trailer, still clocked out
        bbLevel(3,1);IODelay(paganiTouchBbDelay);
        return 0;
    }
    int ftsBbRead(uint8_t reg,uint8_t *out,unsigned len) {
        return ftsReadOp(reg,(uint8_t)(ftsOpcode?ftsOpcode:0xa0),out,len);
    }
    // One report pull over the wire path, decoded into the frame the HID packer already knows
    // how to turn into a 62-byte digitizer report.
    // Row four, repainted four times a second: the interrupt level right now, how many times it
    // has gone low since boot, and how many reports reached the digitizer.
    void noteAttn() {
        char note[80];
        snprintf(note,sizeof note,"at=%u low=%u f=%u t=%u",attnLevel,attnLow,touchFrames,tickCount/100);
        boot_progress_note(4,note);
    }
    bool decodeV2(const uint8_t *b,unsigned n,s3910_frame &f) {
        bool ok=false;
        for (unsigned i=0;i<n && i<S3910_CONTACTS;++i) {
            const uint8_t *p=b+4+8*i;
            unsigned ev=p[0]>>6u,slot=p[2]>>4u;
            if (slot>=S3910_CONTACTS || ev==1) continue;
            unsigned x=(((unsigned)p[0]&0x0fu)<<8)|p[1];
            unsigned y=(((unsigned)p[2]&0x0fu)<<8)|p[3];
            if (x>=1440 || y>=3200) continue;
            f.contact[slot].x=(uint16_t)x;f.contact[slot].y=(uint16_t)y;f.contact[slot].active=1;
            lastInputXY=((uint32_t)x<<16)|y;ok=true;
        }
        return ok;
    }
    // One capacitance frame turned into a pointer. 1504 bytes is the 64-byte header plus the
    // 720-node image; reading the image alone keeps wire time short enough to run at a few tens of
    // hertz, which is all a pointer needs. The image is the one part of this part's protocol that
    // has behaved since the pads came up, so the pointer is derived from it instead of from a
    // report format that has never once decoded.
    bool pollMap() {
        static uint8_t map[1504];
        static unsigned v[720];
        if (ftsReadOp(0x01,0x80,map,sizeof map)) return false;
        for (unsigned i=0;i<720;++i) {
            unsigned sample=((unsigned)map[64+2*i]<<8)|map[65+2*i];
            // A dead bus returns all ones or all zeros; either way there is no frame to read.
            if (sample==0 || sample==0xffffu) return false;
            v[i]=sample;
        }
        if (!baseReady) {
            for (unsigned i=0;i<720;++i) paganiBase[i]=(uint16_t)v[i];
            baseReady=true;
            return false;
        }
        unsigned best=0,bestIdx=0;int bestDelta=0;
        for (unsigned i=0;i<720;++i) {
            int delta=(int)v[i]-(int)paganiBase[i];
            unsigned magnitude=(unsigned)(delta<0?-delta:delta);
            if (magnitude>best) {best=magnitude;bestIdx=i;bestDelta=delta;}
        }
        peakIdx=bestIdx;peakDev=best;peakUp=bestDelta>0;
        // Counts rising above the baseline cannot be a finger on this panel -- a finger lowers
        // them -- so a rise is the fingerprint of a stale baseline: the finger pressed while the
        // baseline was frozen, lifted, and the true value came back higher than the frozen one.
        // Re-learn it at once. Waiting for the deviation to fall under the threshold first never
        // happens, which is how one node sat at 686 counts of nothing for the rest of the boot.
        if (best>=PAGANI_TOUCH_DELTA && peakUp) {
            for (unsigned i=0;i<720;++i)
                paganiBase[i]=(uint16_t)((int)paganiBase[i]+(((int)v[i]-(int)paganiBase[i])>>1));
            if (mapPointer) {mapPointer=false;releaseContacts();}
            peakNodes=0;peakX=0;peakY=0;
            return false;
        }
        if (best<PAGANI_TOUCH_DELTA) {
            // Idle: drift one sixty-fourth of the way towards the live frame. Slow enough that a
            // finger landing mid-update cannot be learned as the new baseline.
            for (unsigned i=0;i<720;++i)
                paganiBase[i]=(uint16_t)((int)paganiBase[i]+(((int)v[i]-(int)paganiBase[i])>>6));
            if (mapPointer) {mapPointer=false;releaseContacts();}
            peakNodes=0;peakX=0;peakY=0;
            return false;
        }
        // Centroid over every node carrying at least half the peak drop. Index runs along the long
        // axis, so a whole 40-node group is one x electrode and the row number is the column of
        // pixels: x from the row, y from the position inside the group.
        uint64_t wc=0,wr=0,wsum=0;unsigned nodes=0;
        for (unsigned i=0;i<720;++i) {
            // Only the falling case reaches here, so touch strength is just the drop.
            int delta=(int)paganiBase[i]-(int)v[i];
            if (delta<0 || (unsigned)delta*2<best) continue;
            wc+=(uint64_t)(i%PAGANI_TOUCH_COLS)*delta;
            wr+=(uint64_t)(i/PAGANI_TOUCH_COLS)*delta;
            wsum+=(uint64_t)delta;++nodes;
        }
        peakNodes=nodes;
        // A finger covers a few dozen nodes; a settling baseline moves the whole panel at once.
        // Ninety-two nodes at a third of a finger's depth is drift, not a touch, and must not be
        // shipped as a contact in the middle of the screen.
        if (!wsum || nodes>60) {
            // Every node fell together, which no finger does: one covers a few dozen of the 720
            // at most. What moves all of them is the part re-baselining itself -- a reset, a
            // scan-mode change, a power transition. Keeping the old baseline after that is worse
            // than useless: every node still looks like a touch, so every frame is thrown away as
            // drift and the pointer never comes back for the rest of the boot. On hardware that
            // was d=19432 with n=720, xy printing 0,0 while t stayed at the 39 reports it made
            // before the step.
            // Follow the step, half the distance per frame: the panel is tracked again within a
            // tenth of a second, and a real contact never reaches this branch, so it cannot be
            // learned into the baseline.
            if (nodes>60) {
                for (unsigned i=0;i<720;++i)
                    paganiBase[i]=(uint16_t)((int)paganiBase[i]+(((int)v[i]-(int)paganiBase[i])>>1));
                static unsigned rebaseLine;
                if (tickCount-rebaseLine>100) {
                    char line[64];
                    snprintf(line,sizeof line,"TB rebase d=%u n=%u",peakDev,nodes);
                    miro_log_append(line);
                    rebaseLine=tickCount;
                }
            }
            if (mapPointer) {mapPointer=false;releaseContacts();}
            return false;
        }
        unsigned xi=(unsigned)((wr+wsum/2)/wsum),yi=(unsigned)((wc+wsum/2)/wsum);
        unsigned x=xi*PAGANI_TOUCH_XSTEP+PAGANI_TOUCH_XSTEP/2;
        unsigned y=yi*PAGANI_TOUCH_YSTEP+PAGANI_TOUCH_YSTEP/2;
        // The centroid of an electrode group sits in the middle of that electrode, so the whole
        // outermost row reports 40 px inside the screen and a contact on it can never reach the
        // border. The system starts its edge gestures only inside that border -- the home swipe
        // from the bottom and the back swipe from the left edge -- so every such gesture failed
        // while taps, which need no edge, worked. Report the outermost electrodes as the edge
        // itself: the finger that produces them is on the edge by construction.
        if (xi==0) x=0;
        else if (xi+1>=PAGANI_TOUCH_ROWS) x=1439;
        if (yi==0) y=0;
        else if (yi+1>=PAGANI_TOUCH_COLS) y=3199;
        if (x>1439) x=1439;
        if (y>3199) y=3199;
        peakX=x;peakY=y;
        unsigned hidX=x*PAGANI_TOUCH_HID_MAX/1439u;
        unsigned hidY=y*PAGANI_TOUCH_HID_MAX/3199u;
        // A held finger repeated thirty times a second makes the system reprocess a move event
        // per poll and redraw for nothing, which is most of what "the interface is sluggish"
        // was. Sixty-four units of 0..0x7fff is about three pixels: below that, nothing moved.
        int movedX=(int)previous.contact[0].x-(int)hidX,movedY=(int)previous.contact[0].y-(int)hidY;
        if (movedX<0) movedX=-movedX;
        if (movedY<0) movedY=-movedY;
        if (mapPointer && previous.contact[0].active && movedX<=64 && movedY<=64) return true;
        s3910_frame frame={};
        frame.contact[0].x=(uint16_t)hidX;
        frame.contact[0].y=(uint16_t)hidY;
        frame.contact[0].active=1;
        uint8_t report[62];
        s3910_hid_report(&frame,&previous,report);
        if (send(report,sizeof report)) {previous=frame;mapPointer=true;++touchFrames;}
        return true;
    }
    void pollFts() {
        // 0x01..0x03 turned out to be consecutive windows of one live buffer -- reading 0x02
        // returns the same stream shifted by a byte -- so the report starts at 0x01 and the
        // earlier "read 0x02" hit was just the header landing one byte late. Pull 24 bytes from
        // the start and show them in three rows: with a vertical drag the row that sweeps is
        // the y axis, and the layout stops being a guess.
        uint8_t buf[84];
        ftsReadOp(0x01,0x80,buf,sizeof buf);
        // Archive it before anything interprets it: the layout question is answered offline
        // from these records, not from four rows that vanish with the display. Only frames
        // with a finger on the glass are kept -- the whole point is to have one uninterrupted
        // sweep of a gesture, and idle frames would flush it away.
        // Report archiving is off: the whole-map sweep covers this window and everything past
        // it, and the two would compete for the same 16 KiB.
        for (unsigned c=0;c<3;++c) {
            uint64_t w=0;
            for (unsigned i=0;i<8;++i) w=(w<<8)|buf[c*8+i];
            cand[c]=w;
        }
        s3910_frame frame={};
        rptSrc=0xff;rptPoints=0;rptProtocol=0;
        // The buffer that answered with a protocol-v2 nibble started one byte into this window,
        // which matches the 0x02 read that produced src=2 earlier. Keep decoding from there so
        // reports keep flowing while the dump above resolves the rest of the layout.
        unsigned protocol=(buf[2]>>4)&0x0fu, k=buf[2]&0x0fu;
        if (protocol==2 && k>=1 && k<=10) {
            if (decodeV2(buf+1,k,frame)) {rptSrc=2;rptPoints=k;rptProtocol=protocol;}
        }
        // Send only when something moved: the poll now runs on a timer as well, so an unchanged
        // frame would otherwise republish the same contact at 4 Hz.
        bool any=false,diff=false;
        for (unsigned i=0;i<S3910_CONTACTS;++i) {
            const auto &c=frame.contact[i],&p=previous.contact[i];
            any|=c.active!=0;
            if (c.active!=p.active) diff=true;
            else if (c.active && (c.x!=p.x || c.y!=p.y)) diff=true;
        }
        if (any && diff) {
            uint8_t report[62];s3910_hid_report(&frame,&previous,report);
            if (send(report,sizeof report)) {previous=frame;++touchFrames;}
        } else if (!any && !mapPointer) releaseContacts();
        // The pointer rows sit high in the band: the last two slots fall below the edge of a
        // full-screen page and get painted over, which is how the corner test lost its numbers.
        char note[80];
        snprintf(note,sizeof note,"pk=%u/%u d=%u n=%u",peakIdx/PAGANI_TOUCH_COLS,
                 peakIdx%PAGANI_TOUCH_COLS,peakDev,peakNodes);
        boot_progress_note(5,note);
        snprintf(note,sizeof note,"xy=%u,%u t=%u",peakX,peakY,touchFrames);
        boot_progress_note(6,note);
        snprintf(note,sizeof note,"src=%x f=%u sg=%c",rptSrc,touchFrames,peakUp?'+':'-');
        boot_progress_note(7,note);
        // The same three numbers the rows showed, once every few seconds, into the log: with the
        // rows turned off after handoff this is the only channel left to tell a working pointer
        // from a dead one without a photograph.
        {
            static unsigned lastLine;
            if (tickCount-lastLine>400) {
                char line[88];
                snprintf(line,sizeof line,"TM t=%u pk=%u/%u d=%u n=%u x=%u y=%u",
                         touchFrames,peakIdx/PAGANI_TOUCH_COLS,peakIdx%PAGANI_TOUCH_COLS,
                         peakDev,peakNodes,peakX,peakY);
                miro_log_append(line);
                lastLine=tickCount;
            }
        }
        snprintf(note,sizeof note,"lb=%08x lrc=%d",(unsigned)loopWord,loopStatus);
        boot_progress_note(9,note);
    }
    int bbRead(uint8_t reg,uint8_t *out,unsigned len) {
        bbLevel(3,0);IODelay(paganiTouchBbDelay);
        bbOut(reg);bbOut(0x80);bbOut((uint8_t)(len>>8));bbOut((uint8_t)len);
        for (unsigned i=0;i<len;++i) out[i]=bbIn();
        bbLevel(3,1);IODelay(paganiTouchBbDelay);
        return 0;
    }
    // Raw byte stream instead of a presumed response: send whatever prefix is asked for and
    // clock out `bytes` bytes as they arrive. If the controller answers at all, the identity
    // value shows up somewhere in here and the offset tells us the real frame length -- no
    // further guessing about how many dummy bytes this part wants.
    uint64_t bbStream(const uint8_t *cmd,unsigned n,unsigned bytes) {
        bbLevel(3,0);IODelay(paganiTouchBbDelay);
        for (unsigned i=0;i<n;++i) bbOut(cmd[i]);
        uint64_t v=0;
        for (unsigned i=0;i<bytes;++i) v=(v<<8)|bbIn();
        bbLevel(3,1);IODelay(paganiTouchBbDelay);
        return v;
    }
    uint64_t geniStream(const uint8_t *cmd,unsigned n,unsigned bytes) {
        uint8_t tx[32],rx[32];
        if (n+bytes>sizeof tx) return 0xdeadbeefu;
        memset(tx,0,sizeof tx);
        for (unsigned i=0;i<n;++i) tx[i]=cmd[i];
        memset(rx,0,sizeof rx);
        if (geni_spi_transfer(&spi,tx,rx,n+bytes,0)) return 0xdeadbeefu;
        uint64_t v=0;
        for (unsigned i=0;i<bytes;++i) v=(v<<8)|rx[n+i];
        return v;
    }
    // FocalTech SPI read: {reg, ctrl=0x80, len_hi, len_lo}, three dummy bytes, then data.
    // ctrl bit5 would append trailing CRC bytes, which this probe does not need.
    int ftsRead(uint8_t reg,uint8_t *out,unsigned len) {
        uint8_t tx[24],rx[24];
        if (!out || !len || len>16) return -22;
        memset(tx,0,sizeof tx);
        tx[0]=reg;tx[1]=0x80;tx[2]=(uint8_t)(len>>8);tx[3]=(uint8_t)len;
        int rc=geni_spi_transfer(&spi,tx,rx,4+3+len,0);
        if (!rc) memcpy(out,rx+7,len);
        return rc;
    }
    IOReturn bindTouchEvents() {
        if (touchEvents) return touchEvents->isInactive()?kIOReturnNotReady:kIOReturnSuccess;
        IOService *driver=pagani_hid::findDriver(this,4);
        if (!driver) return kIOReturnNotReady;
        touchBinding=1;
        touchUsage=(pagani_hid::number(driver,"PrimaryUsagePage")<<16)|pagani_hid::number(driver,"PrimaryUsage");
        if (*reinterpret_cast<uintptr_t **>(driver)==pagani_original_hid_driver_vtable) touchBinding|=2;
        if (touchUsage==0xd0004) touchBinding|=4;
        auto digitizer=OSDynamicCast(OSDictionary,driver->getProperty("Digitizer"));
        if (driver->getProperty("Built-In")==kOSBooleanTrue && driver->getProperty("DisplayIntegrated")==kOSBooleanTrue &&
            digitizer && digitizer->getObject("collectionDispatch")==kOSBooleanTrue) touchBinding|=8;
        if (touchBinding!=15 || !pagani_hid::installDispatch(driver)) {driver->release();return kIOReturnUnsupported;}
        touchBinding|=16;touchEvents=driver;return kIOReturnSuccess;
    }
    void showTouchEvents() {
        boot_progress_touch_hid(touchBinding,touchUsage,__atomic_load_n(&pagani_hid::events,__ATOMIC_RELAXED),
            __atomic_load_n(&pagani_hid::digitizers,__ATOMIC_RELAXED),__atomic_load_n(&pagani_hid::edges,__ATOMIC_RELAXED),
            lastInputXY,__atomic_load_n(&pagani_hid::lastXY,__ATOMIC_RELAXED),__atomic_load_n(&pagani_hid::lastMask,__ATOMIC_RELAXED));
    }
    bool send(const void *bytes,size_t size) {
        if (touch) {
            IOReturn rc=bindTouchEvents();
            if (rc) {observe(rc==kIOReturnNotReady?"HID wait":"HID bind",rc);return false;}
        }
        auto buffer=IOBufferMemoryDescriptor::withBytes(bytes,size,kIODirectionNone);
        IOReturn rc=buffer?handleReport(buffer,0,0):kIOReturnNoMemory;
        if (!rc) { ++reports; if (size==62) pagani_touch_reports=pagani_touch_reports+1u; }
        observe("HID report",rc);
        OSSafeReleaseNULL(buffer);return rc==kIOReturnSuccess;
    }
    void releaseContacts() {
        bool active=false;for (auto &c:previous.contact) active|=c.active!=0;
        if (!active) return;
        s3910_frame empty={};uint8_t report[62];s3910_hid_report(&empty,&previous,report);
        if (send(report,sizeof report)) previous=empty;
    }
    static void tick(OSObject *owner,IOTimerEventSource *) {
        auto self=static_cast<PaganiInput *>(owner);
        if (!__atomic_load_n(&self->running,__ATOMIC_ACQUIRE)) return;
        if (self->touch) {
            // The wire path owns the pads now. The interrupt line still gates the cheap path,
            // but a timer-driven poll runs regardless: without it a part that never asserts
            // would look exactly like a part we never asked.
            if (self->ftsReady) {
                unsigned lvl=PeripheralWindow::read(&self->pins[5],4)&1;
                self->attnLevel=lvl;
                bool force=(++self->tickCount%30)==0;
                // Five whole-map sweeps a second: 66 of them fill a slot, so a slot spans about
                // thirteen seconds and the four-slot ring keeps the last fifty -- long enough
                // that a gesture seconds before the power press is still inside it.
                // The image path runs at roughly thirty hertz, the whole-frame archive much
                // slower: 3120 bytes per read is close to twenty milliseconds of bit-banged wire
                // time, so it cannot be the thing the pointer waits on.
                if ((self->tickCount%1000)==0) {
                    self->ftsReadOp(0x01,0x80,paganiFull,sizeof paganiFull);
                    self->dumpFull(paganiFull,sizeof paganiFull);
                } else if ((self->tickCount%paganiTouchEvery)==0) {
                    uint64_t t0=0,t1=0,us=0;
                    absolutetime_to_nanoseconds(mach_absolute_time(),&t0);
                    const bool ok=self->pollMap();
                    absolutetime_to_nanoseconds(mach_absolute_time(),&t1);
                    us=(t1-t0)/1000ull;
                    paganiTouchReadUs+=us;++paganiTouchReads;
                    if(!ok)++paganiTouchFails;
                    /* A bus clocked past what the part tolerates answers with a frame that is all ones or all zeros, so
                     * every read fails and the pointer stops. Rather than leave the panel dead until the next boot, eight
                     * failures in a row put the delay back to the value that is known to work and say so. */
                    static unsigned runFail=0;
                    if(ok)runFail=0;
                    else if(++runFail>=8 && paganiTouchBbDelay<2) {
                        paganiTouchBbDelay=2;runFail=0;
                        miro_log_append("TB revert bb=2");
                    }
                    /* Every sixty reads: the mean read cost, and how many produced a frame. A read that starts failing is
                     * the first sign the bus was clocked past what the part tolerates, and it shows up here before the
                     * pointer stops moving. */
                    if((paganiTouchReads%60)==0) {
                        char tp[96];
                        snprintf(tp,sizeof tp,"TP n=%u f=%u us=%llu bb=%u ev=%u",
                                 paganiTouchReads,paganiTouchFails,
                                 (unsigned long long)(paganiTouchReadUs/(paganiTouchReads?paganiTouchReads:1)),
                                 paganiTouchBbDelay,paganiTouchEvery);
                        miro_log_append(tp);
                    }
                }
                if (!lvl) ++self->attnLow;
                else if (paganiRptLen>=150*92u) self->flushReports();
                if (force) {self->pollFts();self->noteAttn();}
            }
        } else {
            uint8_t p=0,g=1;auto io=self->obs.io();
            int rc=spmi_read8(&io,PAGANI_SPMI_EE,self->pon,0x10,&p);
            /* The four guessed offsets never moved, so stop guessing: sweep the whole gpio6 block every
             * eighth tick and remember, per offset, whether bit 0 has ever been seen 0 and ever been 1.
             * A register that has shown both is the pin level; 96 reads every ~128 ms is cheap enough. */
            {
                static uint8_t seen0[96],seen1[96];
                static unsigned tick=0;
                if (!(++tick&7u)) {
                    for (unsigned off=0;off<96u;++off) {
                        uint8_t v=0xff;
                        if (!spmi_read8(&io,PAGANI_SPMI_EE,self->gpio,(uint8_t)off,&v)) {
                            if (v&1u) seen1[off]=1;else seen0[off]=1;
                        }
                    }
                    unsigned both=0,first=0xffff;
                    for (unsigned off=0;off<96u;++off)
                        if (seen0[off]&&seen1[off]) {++both;if (first==0xffff) first=off;}
                    uint8_t t=0,st=0;
                    spmi_read8(&io,PAGANI_SPMI_EE,self->gpio,0x04,&t);
                    spmi_read8(&io,PAGANI_SPMI_EE,self->gpio,0x05,&st);
                    /* Feed the discovered offset into the ordinary key path as well, so a successful
                     * sweep does not just identify the register but starts reporting the key. */
                    if (first!=0xffff) {
                        uint8_t lv=1;
                        if (!spmi_read8(&io,PAGANI_SPMI_EE,self->gpio,(uint8_t)first,&lv)) g=lv&1u;
                    } else g=1;
                    __atomic_store_n(&pagani_btn_type,t,__ATOMIC_RELAXED);
                    __atomic_store_n(&pagani_btn_sub,st,__ATOMIC_RELAXED);
                    __atomic_store_n(&pagani_btn_both,both>999?999:both,__ATOMIC_RELAXED);
                    __atomic_store_n(&pagani_btn_off,first==0xffff?999u:first,__ATOMIC_RELAXED);
                    __atomic_store_n(&pagani_btn_pon,p,__ATOMIC_RELAXED);
                    __atomic_store_n(&pagani_btn_gpio,g,__ATOMIC_RELAXED);
                }
            }
            uint64_t ns=0;absolutetime_to_nanoseconds(mach_absolute_time(),&ns);
            /* Level of the volume key every tick, not just on sweep ticks: register 0x08 of the gpio6
             * block carries it in bit 0, and the sweep proved that bit both ways. Active low. */
            {
                uint8_t lv=1;
                if (!spmi_read8(&io,PAGANI_SPMI_EE,self->gpio,0x08,&lv)) g=lv&1u;
            }
            /* Report 2 bit 1 is Consumer 0x30, Volume Increment; the volume line is gpio6 bit 0, low
             * while the key is held. Power is deliberately not reported: the PON block acts on it in
             * hardware, and adding a report would only inject a stray volume step once audio exists.
             * Volume down is still unimplemented - the vendor overlay puts it on the PON resin
             * interrupt, which needs its own discovery pass. */
            /* Bit 1 is usage 0x30 (Power) and comes from the PON status bit; bit 2 is 0xE9 (Volume
             * Increment) and is the low level on PM8550 gpio6, which the vendor overlay wires to
             * KEY_VOLUMEUP. Reporting power here is not redundant: without it a press of the power
             * key does nothing, which is how this driver behaved while the mapping above was missing. */
            /* N564: the falling edge of the volume line is a request for the board. */
            {
                static unsigned wasDown = 0;
                const unsigned down = (g & 1u) ? 0u : 1u;
                if (down && !wasDown) __atomic_add_fetch(&miro_board_ping, 1u, __ATOMIC_RELAXED);
                wasDown = down;
            }
            uint8_t raw=0;
            if (p & PAGANI_PON_POWER) raw|=2u;
            if (!(g&1u)) raw|=4u;
            __atomic_store_n(&pagani_btn_mask,raw,__ATOMIC_RELAXED);
            uint8_t mask=pagani_buttons_filter(&self->filter,!rc,raw,ns/1000000);
            self->sample=((uint32_t)p<<8)|g;
            if (mask!=self->lastButtons) {uint8_t report[]={2,mask};if (self->send(report,2)) self->lastButtons=mask;}
            else self->observe("PMIC sample",rc);
        }
        // shortcut: poll the ATTN line and PMIC levels until GIC detach/lifetime support is available.
        self->timer->setTimeoutMS(self->touch?8:16);
    }
    void cleanup() {
        __atomic_store_n(&running,false,__ATOMIC_RELEASE);
        if (timer) {timer->cancelTimeout();if (timerAdded) loop->removeEventSource(timer);}
        timerAdded=false;OSSafeReleaseNULL(timer);OSSafeReleaseNULL(loop);
        OSSafeReleaseNULL(touchEvents);
        for (unsigned i=0;i<pinsConfigured;++i) {
            if (i==4) PeripheralWindow::write(&pins[i],4,savedReset);
            PeripheralWindow::write(&pins[i],0,savedPins[i]);
        }
        pinsConfigured=0;for (auto &pin:pins) pin.release();
        if (se.base && spi.use_dma) PeripheralWindow::write(&se,SE_IRQ_EN,0);
        // shortcut: retain the exposed 8 KiB until reboot; DMA reset completion is not yet qualified on this board.
        if (dmaExposed) dmaMemory=nullptr;
        OSSafeReleaseNULL(dmaMemory);
        core.release();cnfg.release();obs.release();se.release();wrapper.release();gcc.release();smmu.release();
        // Leave shared rail votes enabled; cleanup must not cut power to another consumer.
        rsc.release();cmddb.release();
    }
public:
    void selectTouch() {touch=true;}
    IOWorkLoop *getWorkLoop() const override {return loop;}
    OSString *newTransportString() const override {return OSString::withCString(touch?"SPI":"SPMI");}
    OSString *newProductString() const override {return OSString::withCString(touch?"Pagani S3910":"Pagani buttons");}
    IOReturn newReportDescriptor(IOMemoryDescriptor **out) const override {
        if (!out) return kIOReturnBadArgument;
        *out=IOBufferMemoryDescriptor::withBytes(touch?touchDescriptor:buttonsDescriptor,
            touch?sizeof touchDescriptor:sizeof buttonsDescriptor,kIODirectionNone);
        return *out?kIOReturnSuccess:kIOReturnNoMemory;
    }
    bool start(IOService *provider) override {
        observe("work loop");
        loop=IOWorkLoop::workLoop();if (!loop) {observe(phase,kIOReturnNoMemory);return false;}
        setProperty("HIDDefaultBehavior",true);setProperty("Built-In",true);
        if (touch) {
            setProperty("DisplayIntegrated",true);setProperty("DigitizerCollectionDispatch",true);
            PE_Video video={};
            if (PE_current_console(&video) || video.v_rotate || video.v_width<=2*PAGANI_TOUCH_EDGE_PIXELS ||
                video.v_height<=2*PAGANI_TOUCH_EDGE_PIXELS || !pagani_hid::installPersonality()) {
                observe("HID identity",kIOReturnUnsupported);cleanup();return false;
            }
            pagani_hid::edgeX=PAGANI_TOUCH_EDGE_PIXELS*PAGANI_TOUCH_HID_MAX/video.v_width;
            pagani_hid::edgeY=PAGANI_TOUCH_EDGE_PIXELS*PAGANI_TOUCH_HID_MAX/video.v_height;
        } else if (!pagani_hid::installButtonPersonality()) {
            observe("button identity",kIOReturnUnsupported);cleanup();return false;
        }
        int rc=touch?setupTouch():setupButtons();
        // Before anything else can fail: the block is the only record of this attempt that
        // survives the boot.
        traceFlush();
        if (rc) {observe(phase,rc);IOLog("Pagani %s %s failed: %d\n",touch?"touch":"buttons",phase,rc);cleanup();return false;}
        observe("HID start");
        if (!IOHIDDevice::start(provider)) {observe(phase,kIOReturnError);cleanup();return false;}
        timer=IOTimerEventSource::timerEventSource(this,tick);
        timerAdded=timer && loop->addEventSource(timer)==kIOReturnSuccess;
        if (!timerAdded) {observe("timer",kIOReturnNoResources);IOHIDDevice::stop(provider);cleanup();return false;}
        observe("ready");
        {unsigned v=0;if(PE_parse_boot_argn("sheng-touch-bb",&v,sizeof v))paganiTouchBbDelay=v;
         if(PE_parse_boot_argn("sheng-touch-every",&v,sizeof v)&&v>=1&&v<=64)paganiTouchEvery=v;
         char tb[96];snprintf(tb,sizeof tb,"TB bb=%u every=%u",paganiTouchBbDelay,paganiTouchEvery);miro_log_append(tb);}
        __atomic_store_n(&running,true,__ATOMIC_RELEASE);timer->setTimeoutMS(1);return true;
    }
    void stop(IOService *provider) override {
        __atomic_store_n(&running,false,__ATOMIC_RELEASE);
        if (timer) {timer->cancelTimeout();if (timerAdded) {loop->removeEventSource(timer);timerAdded=false;}}
        if (touch) releaseContacts();else {uint8_t report[]={2,0};send(report,2);}
        IOHIDDevice::stop(provider);cleanup();
    }
    void free() override {cleanup();IOHIDDevice::free();}
};
OSDefineMetaClassAndStructors(PaganiInput,IOHIDDevice)
extern "C" IOService *pagani_input_allocate(bool touch) {
    auto device=new PaganiInput;if (device && touch) device->selectTouch();return device;
}
