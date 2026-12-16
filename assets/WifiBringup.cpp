// SPDX-License-Identifier: BSD-2-Clause-Patent
// Copyright (c) 2026, UniXNU contributors. All rights reserved.
// Ported from UniXNU-sheng package/WifiProbe.cpp (commit 08cde20e): wifiThread, bringUp, endpointProbe; WifiBringup.h says what
// changed. Register facts: PaganiWifiTables.h (each with its source); no code of a GPL or vendor driver is used.
#include "WifiBringup.h"
#include "WifiUtil.h"

// The boot console's scrolling log (BootProgress.c): the one channel that survives a panel still covered by the log, so a
// short video of the screen answers a question the fixed rows cannot while they are hidden.
extern "C" void boot_progress_log(const char *text);
// N536: the chip's reference clock vote, exposed so the bring-up thread can drop it and restore it while CLKREQ# is sampled.
extern "C" int pagani_ref_clock_vote(uint32_t address, uint32_t data);

// N459: the panel's third row carries this build's sweep. A separate array rather than a slot in pagani_wifi_status - all
// thirty-two of those are spoken for - and extern "C" so BootProgress.c can read it without a mangled name.
extern "C" { volatile int32_t pagani_wifi_trace[12]; }   // N461: the first samples of the state field
extern "C" { volatile int32_t pagani_wifi_link[4]; }     // peak, transitions, samples at >=5, best bus answer
extern "C" { volatile int32_t pagani_wifi_hist[8]; }     // N462: 1.6 s of samples counted per state
extern "C" { volatile uint32_t pagani_wifi_parf[15]; }   // N467: our PARF block at the moment the wait gave up
// N540: words the panel has been asked for through status[] slots that later stages overwrite - a register readback
// turned into the link-state word between N539 and its own successor. One array nobody else writes.
extern "C" { volatile int32_t pagani_wifi_extra[10]; }
extern "C" { extern volatile int32_t pagani_wifi_smdbg[32]; }   // N669: the panel's lt= slot, borrowed for the BAR mask
// N644: the rail question split back apart. The digit above packs enable and voltage into one number and throws the
// mode away, and the mode is the half UniXNU's own WCN7850 page names as the one that decides it: "six PMU rails need a
// mode, a voltage and an enable request; with no mode request two of them do not come up and the link cannot train".
// en is 1/0 (read -1), mode the PMIC's MODE_CTL byte as read after the votes (0xee: that read failed, -1: rail unread).
extern "C" { volatile int32_t pagani_wifi_rail_en[8]; volatile int32_t pagani_wifi_rail_mode[8]; }
// N644: the 32 kHz answer as the sequence left it: 2 switched on now, 1 already on, 0 not switched, negative why not.
extern "C" { volatile int32_t pagani_wifi_sleep_rc = -99; }
// N647: the SID-6 supply map. Six of the seven rails this driver votes have a real ppid; ant-share's is the table's
// 0xfff placeholder, and Android names pm_v8g_s4 for it. Rather than trust one more name, every SMPS peripheral of that
// PMIC is read once and published: one digit per ppid from 0x6a0 up, -1 when the peripheral did not answer, otherwise
// (enabled ? 8 : 0) | mode - so an enabled HPM supply reads f, one that is off reads 0, and a rail this driver has never
// voted shows up as such instead of as a placeholder. Read here, in the bringup thread: the panel's heartbeat runs from
// the timer interrupt and may not touch SPMI (N645 panicked exactly that way, zalloc.c:6932).
extern "C" { volatile int32_t pagani_wifi_rail_probe[16]; }
// N648: ant-share's vote and what the rail reads afterwards: {rc of the vote, enabled 1/0/-1, mode, mV}. It is the only
// rail in the table whose storage was wrong, so it is the one whose refusal must not end the bring-up.
extern "C" { volatile int32_t pagani_wifi_ant[4] = {-99, -99, -99, -99}; }
// N652: the pipe-clock source sweep's own numbers, kept where nothing overwrites them. It has run on every boot that failed
// to train since N542, but its four counts were written into extra[4..7] and every one of those slots is reused later
// (DEV_SOL, the heartbeat rounds, three DBI words), so the measurement has never once reached the panel. The sweep asks
// one question: with the controller's pipe clock taken from source m, how often does the link state change in 300 ms?
// 0 means no clock behind that source; a handful means the crystal (a detect cycle every ~150 ms); tens mean a real pipe
// clock. Source 0 is the PHY's own output - the one the card's reference clock comes from - so m0 is the number to read.
extern "C" { volatile int32_t pagani_wifi_mux[4] = {-1, -1, -1, -1}; }
// N653: the two words that decide whether the controller has a pipe clock at all: GCC 0x52008 bit 4 is the pipe branch's
// vote and 0x6b054 bit 31 is its halt. N652 measured zero state changes on the PHY source and one on the crystal, i.e. the
// link state machine is not ticking under any source - so before blaming the PHY's output, check the gate: {vote bit before,
// halt bit before, vote bit after the vote, halt bit after}. A gate that opens and a state field that still does not step
// puts the fault in the PHY; a gate that will not open puts it here.
extern "C" { volatile int32_t pagani_wifi_gate[4] = {-1, -1, -1, -1}; }
// N654: the last link in the clock chain. N653 showed the pipe branch voted, un-halted and still not stepping, so the
// controller is not being clocked by the PHY at all - and a PHY with no reference clock of its own produces neither a pipe
// clock nor the reference clock the card is holding CLKREQ# low for. PARF 0x4c is where that source is selected (bit 12 =
// the pad, bit 16 = SSP_EN) and PARF 0x40 is the PHY control word next to it; both are read as whole words.
extern "C" { volatile uint32_t pagani_wifi_refclk[4] = {0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu}; }
// N658: the check the K90 port makes and this driver never has. mhi_pcie_power.c's clocks_on() polls six CBCRs - the six the
// branch votes above turn on - and treats any one still showing CLK_OFF as a hard failure, before the PHY is even started.
// This driver votes the same branches and then reads 0x6b000 + 4i, which is the BCR block, not those six. So {halted mask,
// aux RCG cfg, rchng RCG cfg}: bit i set = kCk[i] still reports CLK_OFF. A zero mask with a dead pipe output means every
// branch is running and the clock is stopped inside the PHY; a set bit names the branch that has to be fixed first.
extern "C" { volatile uint32_t pagani_wifi_ck[4] = {0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu}; }
// N659: every check so far asked whether a branch is gated, and a branch can be ungated with nothing behind it. Both RCGs
// that this bring-up programs are fed by GPLL0 (rchng is source 6 = GPLL0_OUT_EVEN, /3), and K90's own driver refuses to
// continue unless GPLL0_MODE bit 31 says locked - the one acceptance test in its clocks_on() that this port never ran. A
// PLL that is off leaves every pcie_0_* clock below it static while their CBCRs still read "not halted", which is exactly
// the picture on the panel: six clean branches, no clock, and a PIPE sweep that counts zero edges on all four sources.
constexpr uint32_t kGccRsccVote = 0x52010u;
extern "C" { volatile uint32_t pagani_wifi_gpll[4] = {0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu}; }
extern "C" { volatile int32_t pagani_wifi_crm[8]; }   // N547: qcom,pcie-crm-v2, read only
extern "C" { volatile uint32_t pagani_wifi_gcc[4]; }    // N471: halted-branch bitmap, 0x28 readback; N472: two branch readbacks

namespace pagani_wifi {
namespace {

constexpr unsigned kPinCount = sizeof kPins / sizeof kPins[0];
constexpr unsigned kRailCount = sizeof kRails / sizeof kRails[0];
constexpr unsigned kBranchCount = sizeof kBranches / sizeof kBranches[0];
/* N610: six seconds, from one and a half. Everything this port has measured says the endpoint never presents a receiver, and
 * the one untested way for that to still be our fault is time: a module whose own PMU is slow to finish starting would look
 * exactly like a module that never starts if the wait gives up first. Six seconds is four times the window every earlier
 * build used, costs four extra seconds of boot only while the link is down, and either moves the state field off Detect or
 * closes the question for good. */
constexpr uint32_t kLinkWaitMs = 6000;     // how long L0 is given, measured on the clock

// N174: one gate for the whole PHY window. Four builds in a row (N170-N173) cleared 0x440 and the phone hard-reset within a
// heartbeat, each time with a PHY read behind the write - the ready poll in the first, the heartbeat in the others. Whether the PHY's
// AHB slave is gone after power-up or only its reads are, is settled by writing the word and then never touching that window at all:
// every read of it returns 0, the controllers' own PARF/DBI/config accesses (different windows) are untouched, and the link attempt
// runs as usual. If the phone survives with the PHY powered up, the AHB is what a read kills; if it resets anyway, the block itself
// is not ready to be powered up and something upstream is still missing.
uint32_t rd(Bringup &b, unsigned win, uint32_t off)
{
    if (win == kWinPhy && b.opt.phyBlind) return 0;
    return b.hw->read(b.hw->ctx, win, off);
}
void wr(Bringup &b, unsigned win, uint32_t off, uint32_t value) {b.hw->write(b.hw->ctx, win, off, value);}
void setBits(Bringup &b, unsigned win, uint32_t off, uint32_t bits) {wr(b, win, off, rd(b, win, off) | bits);}
void clearBits(Bringup &b, unsigned win, uint32_t off, uint32_t bits) {wr(b, win, off, rd(b, win, off) & ~bits);}

/* N690: dev_sol has only ever been read at single instants. Accumulate it across the whole link stage instead. The pads are
 * spelled out by number (dev_sol 203, sw_ctrl 18, wlan_sw_ctrl 19, host_sol 202) because this has to sit above done(), which
 * samples at every step boundary, while pin() is defined further down. */
static int32_t gSolHighs = 0, gSolMask = 0;
/* N691: how long dev_sol took to come up after the reference clock's output driver was enabled, -1 if it never did. */
static int32_t gSolRiseMs = -1;
/* N692: the seven rails as the boot loader left them, before this driver votes: enabled mask and at-target mask. */
static int32_t gEntryOn = 0, gEntryMv = 0;
/* N694: dev_sol as found in the first half second of the kernel, before this driver writes anything. */
static int32_t gEntrySolHighs = 0, gEntrySolMask = 0;
/* N695: the PCIe CRM block as found, word 0 of each sub-block (offsets relative to kPcieCrm = 0x1d01000). */
static int32_t gCrmWords[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
/* N707: the diagnostic page. "pwpage=N" picks what rows 10-12 paint - sixteen readings per boot instead of two. */
extern "C" {
volatile int32_t pagani_wifi_diag[16];
/* N711: link stability - how many of 200 identity reads answered, and the LTSSM state after them. */
static int32_t gLinkOk = -1, gLinkLtssm = -1;
static int32_t gDbg0 = -1, gDbg1 = -1;   /* N713: DBI 0x728 / 0x72c */
static int32_t gTcsrBefore = -1;        /* TCSR branch word before the clock step */
/* N725: the PCIe block's own words at survey time, before any write. */
static int32_t gEntryLtssm = -1, gEntryElbi = -1, gEntryLinkStatus = -1, gEntryLinkCtrl = -1;
static int32_t gEntryTcsr = -1, gEntryParf2c4 = -1, gEntryParf1a8 = -1;
/* N730: PARF 0x2c48 around the last cestaWr call. */
static int32_t gCestaBefore = -1, gCestaWrote = -1, gCestaRead = -1;
/* N731: PHY 0x410/0x418/0x41c/0x420 before and after the TCSR branch is raised. */
static int32_t gPhyNoTcsr[4] = {-1, -1, -1, -1}, gPhyTcsr[4] = {-1, -1, -1, -1};
/* N732: PHY status before / with the TCSR branch off / restored, plus the branch word each time. */
static int32_t gTogBefore[4] = {-1, -1, -1, -1}, gTogOff[4] = {-1, -1, -1, -1}, gTogOn[4] = {-1, -1, -1, -1};
/* N738: the reference-clock select re-armed before every LTSSM restart. */
static int32_t gRefArmRead = -1, gRefArmCount = 0;
/* N739: link state when the identity was read, when BAR sizing gave up, and how many retries re-armed it. */
static int32_t gIdParf = -1, gIdElbi = -1, gBarParf = -1, gBarElbi = -1, gBarRetries = 0;
/* N742: link state just before the link step reports success. */
static int32_t gLinkEndParf = -1, gLinkEndElbi = -1;
/* N743: results of the three extra rail votes (PHY L1F/L3G, card S1D). */
static int32_t gExtraRc[3] = {-1, -1, -1}, gExtraAddr[3] = {0, 0, 0};
/* N744: K90-order PERST release + LTSSM enable, and the PERST pad read back after it. */
static int32_t gK90PerstSeen = -1;
/* N750: the second crystal-name lookup's return code. */
static int32_t gRefAltRc = -12345;
/* N755: link-active cycle counters. */
static int32_t gLaRises = 0, gLaFalls = 0, gLaHigh = 0, gLaFirstMs = -1, gLaLastMs = -1;
static int32_t gTogTcsr[3] = {-1, -1, -1};
volatile int32_t pagani_wifi_page = 1;
int pagani_wifi_diag_value(int i) {return (i >= 0 && i < 16) ? pagani_wifi_diag[i] : 0;}
extern "C" void pagani_wifi_diag_set(int i, int v) {if (i >= 0 && i < 16) pagani_wifi_diag[i] = v;}
void pagani_wifi_set_page(int p) {pagani_wifi_page = int32_t(p);}
}

static void diagFill(Bringup &b)
{
    const uint32_t devSol = 203u * kTlmmPinStride + 4u, hostSol = 202u * kTlmmPinStride + 4u;
    const uint32_t clkreq = 103u * kTlmmPinStride + 4u, wlanEn = 16u * kTlmmPinStride + 4u;
    const uint32_t swCtrl = 18u * kTlmmPinStride + 4u, wlanSwCtrl = 19u * kTlmmPinStride + 4u;
    switch (pagani_wifi_page) {
    case 2:   /* PARF / PHY / SM as the stage left them */
        pagani_wifi_diag[0]  = int32_t(rd(b, kWinParf, parf::kLtssm));
        pagani_wifi_diag[1]  = int32_t(rd(b, kWinParf, parf::kPhyCtrl));
        pagani_wifi_diag[2]  = int32_t(rd(b, kWinPhy, 0x414u));
        pagani_wifi_diag[3]  = int32_t(rd(b, kWinPhy, 0x440u));
        pagani_wifi_diag[4]  = int32_t(rd(b, kWinPhy, 0x444u));
        pagani_wifi_diag[5]  = int32_t(rd(b, kWinPhy, 0x04cu));
        pagani_wifi_diag[6]  = int32_t(rd(b, kWinPhy, 0x040u));
        pagani_wifi_diag[7]  = int32_t(rd(b, kWinPhy, 0x400u));
        pagani_wifi_diag[8]  = int32_t(rd(b, kWinSm, 0x1040u));
        pagani_wifi_diag[9]  = int32_t(rd(b, kWinSm, 0x1048u));
        pagani_wifi_diag[10] = int32_t(rd(b, kWinSm, 0x1090u));
        pagani_wifi_diag[11] = gLinkOk;       /* N717: halted-branch bitmap */
        pagani_wifi_diag[12] = gLinkLtssm;    /* N717: branches seen */
        pagani_wifi_diag[13] = gDbg0;         /* N717: LTSSM */
        pagani_wifi_diag[14] = gDbg1;         /* N717: pipe CBCR */
        pagani_wifi_diag[15] = int32_t(rd(b, kWinTlmm, clkreq));
        break;
    case 3:   /* the pads, right now */
        pagani_wifi_diag[0]  = int32_t(rd(b, kWinTlmm, wlanEn));
        pagani_wifi_diag[1]  = int32_t(rd(b, kWinTlmm, swCtrl));
        pagani_wifi_diag[2]  = int32_t(rd(b, kWinTlmm, wlanSwCtrl));
        pagani_wifi_diag[3]  = int32_t(rd(b, kWinTlmm, clkreq));
        pagani_wifi_diag[4]  = int32_t(rd(b, kWinTlmm, hostSol));
        pagani_wifi_diag[5]  = int32_t(rd(b, kWinTlmm, devSol));
        pagani_wifi_diag[6]  = int32_t(gEntryOn);
        pagani_wifi_diag[7]  = int32_t(gEntrySolMask);
        pagani_wifi_diag[8]  = int32_t(gEntrySolHighs);
        pagani_wifi_diag[9]  = int32_t(gSolRiseMs);
        pagani_wifi_diag[10] = int32_t(pagani_wifi_extra[1]);
        pagani_wifi_diag[11] = int32_t(pagani_wifi_extra[2]);
        pagani_wifi_diag[12] = int32_t(pagani_wifi_extra[6]);
        pagani_wifi_diag[13] = int32_t(pagani_wifi_extra[7]);
        pagani_wifi_diag[14] = int32_t(rd(b, kWinParf, parf::kLtssm));
        pagani_wifi_diag[15] = int32_t(rd(b, kWinPhy, 0x414u));
        break;
    case 8:   /* N739: link state at identity success, at BAR give-up, and the retry count */
        pagani_wifi_diag[0]  = gLaRises;    /* N755: LINK_ACTIVE rises */
        pagani_wifi_diag[1]  = gLaFalls;    /* falls */
        pagani_wifi_diag[2]  = gLaHigh;     /* milliseconds high */
        pagani_wifi_diag[3]  = gLaFirstMs;
        pagani_wifi_diag[4]  = gLaLastMs;
        pagani_wifi_diag[5]  = int32_t(b.refClockRc);
        pagani_wifi_diag[6]  = gK90PerstSeen;
        pagani_wifi_diag[7]  = int32_t(rd(b, kWinDbi, 0x080u));
        pagani_wifi_diag[8]  = int32_t(rd(b, kWinParf, parf::kLtssm));
        pagani_wifi_diag[9]  = int32_t(rd(b, kWinDbi, 0xf28u));
        pagani_wifi_diag[10] = gRefArmCount;
        pagani_wifi_diag[11] = gRefArmRead;
        pagani_wifi_diag[12] = int32_t(rd(b, kWinCfg, 0x04));
        pagani_wifi_diag[13] = int32_t(rd(b, kWinDbi, 0x080u));
        pagani_wifi_diag[14] = int32_t(rd(b, kWinParf, 0x4cu));
        pagani_wifi_diag[15] = int32_t(rd(b, kWinParf, 0x2c48u));
        break;
    case 7:   /* N728: Android's working-link invariants, read in this kernel */
        pagani_wifi_diag[0]  = b.refclkBefore;                     /* N733: PARF 0x4c before */
        pagani_wifi_diag[1]  = b.refclkAfter;                      /* after writing 0x1019 */
        pagani_wifi_diag[2]  = int32_t(rd(b, kWinParf, 0x4cu));    /* now */
        pagani_wifi_diag[3]  = int32_t(rd(b, kWinParf, 0x40u));
        pagani_wifi_diag[4]  = int32_t(rd(b, kWinParf, 0x54u));    /* Android 0x33aa33aa */
        pagani_wifi_diag[5]  = int32_t(rd(b, kWinParf, 0x58u));    /* Android 0x80000000 */
        pagani_wifi_diag[6]  = int32_t(rd(b, kWinParf, 0x5cu));
        pagani_wifi_diag[7]  = int32_t(rd(b, kWinParf, 0x60u));
        pagani_wifi_diag[8]  = int32_t(rd(b, kWinParf, 0x64u));
        pagani_wifi_diag[9]  = int32_t(rd(b, kWinPhy, 0x414u));
        pagani_wifi_diag[10] = int32_t(rd(b, kWinPhy, 0x418u));
        pagani_wifi_diag[11] = int32_t(rd(b, kWinPhy, 0x420u));
        pagani_wifi_diag[12] = int32_t(rd(b, kWinDbi, 0xf28u));
        pagani_wifi_diag[13] = int32_t(rd(b, kWinTlmm, 103u * kTlmmPinStride + 4u));
        pagani_wifi_diag[14] = int32_t(rd(b, kWinTlmm, 203u * kTlmmPinStride + 4u));
        pagani_wifi_diag[15] = int32_t(rd(b, kWinTlmm, 102u * kTlmmPinStride + 4u));
        pagani_wifi_diag[13] = int32_t(rd(b, kWinTlmm, 103u * kTlmmPinStride + 4u));
        pagani_wifi_diag[14] = int32_t(rd(b, kWinTlmm, 203u * kTlmmPinStride + 4u));
        pagani_wifi_diag[15] = int32_t(rd(b, kWinTlmm, 102u * kTlmmPinStride + 4u));
        break;
    case 6:   /* N723: ELBI/PARF state words over the 2 s after the single successful access */
        pagani_wifi_diag[0]  = gTcsrBefore;   /* N724: TCSR branch before this driver ran */
        pagani_wifi_diag[1]  = gDbg0;         /* ELBI 0xf28 first */
        pagani_wifi_diag[2]  = gLinkOk;       /* ELBI changes */
        pagani_wifi_diag[3]  = gLinkLtssm;    /* PARF changes */
        pagani_wifi_diag[4]  = int32_t(rd(b, kWinParf, 0x1b0u));
        pagani_wifi_diag[5]  = int32_t(rd(b, kWinDbi, 0xf28u));
        pagani_wifi_diag[6]  = int32_t(rd(b, kWinDbi, 0x088u));
        pagani_wifi_diag[7]  = int32_t(rd(b, kWinParf, 0x224u));
        pagani_wifi_diag[8]  = int32_t(rd(b, kWinParf, 0x1a8u));
        pagani_wifi_diag[9]  = int32_t(rd(b, kWinDbi, 0x080u));
        pagani_wifi_diag[10] = int32_t(rd(b, kWinDbi, 0x078u));
        pagani_wifi_diag[11] = int32_t(rd(b, kWinDbi, 0x0a0u));
        pagani_wifi_diag[12] = int32_t(rd(b, kWinDbi, 0x728u));
        pagani_wifi_diag[13] = int32_t(rd(b, kWinTlmm, 103u * kTlmmPinStride + 4u));
        pagani_wifi_diag[14] = int32_t(rd(b, kWinTlmm, 203u * kTlmmPinStride + 4u));
        pagani_wifi_diag[15] = int32_t(rd(b, kWinTlmm, 102u * kTlmmPinStride + 4u));
        break;
    case 5:   /* N720: the reference-clock path as it actually reads */
        pagani_wifi_diag[0]  = int32_t(rd(b, kWinTcsr, 0x008u));   /* the branch our driver calls pcie_0_clkref_en */
        pagani_wifi_diag[1]  = int32_t(rd(b, kWinTcsr, 0x000u));
        pagani_wifi_diag[2]  = int32_t(rd(b, kWinTcsr, 0x004u));
        pagani_wifi_diag[3]  = int32_t(rd(b, kWinTcsr, 0x00cu));
        pagani_wifi_diag[4]  = int32_t(rd(b, kWinTcsr2, 0x000u));  /* TCSR reference-clock window */
        pagani_wifi_diag[5]  = int32_t(rd(b, kWinTcsr2, 0x004u));
        pagani_wifi_diag[6]  = int32_t(rd(b, kWinTcsr2, 0x008u));
        pagani_wifi_diag[7]  = int32_t(rd(b, kWinTcsr2, 0x00cu));
        pagani_wifi_diag[8]  = int32_t(rd(b, kWinGcc, 0x6b084u));  /* aux RCG cmd */
        pagani_wifi_diag[9]  = int32_t(rd(b, kWinGcc, 0x6b088u));  /* aux RCG cfg */
        pagani_wifi_diag[10] = int32_t(rd(b, kWinGcc, 0x6b068u));  /* rchng RCG cmd */
        pagani_wifi_diag[11] = int32_t(rd(b, kWinGcc, 0x6b06cu));  /* rchng RCG cfg */
        pagani_wifi_diag[12] = int32_t(rd(b, kWinGcc, 0x6b080u));  /* pipe mux */
        pagani_wifi_diag[13] = int32_t(rd(b, kWinGcc, 0x6b054u));  /* pipe branch CBCR */
        pagani_wifi_diag[14] = int32_t(rd(b, kWinGcc, 0x52008u));  /* branch vote */
        pagani_wifi_diag[15] = int32_t(rd(b, kWinParf, 0x1b0u));   /* LTSSM as it stands */
        break;
    case 4:   /* N718: the PHY window, to compare against Android's own dump (0x410..0x44c) */
        pagani_wifi_diag[0]  = int32_t(rd(b, kWinPhy, 0x410u));
        pagani_wifi_diag[1]  = int32_t(rd(b, kWinPhy, 0x414u));
        pagani_wifi_diag[2]  = int32_t(rd(b, kWinPhy, 0x418u));
        pagani_wifi_diag[3]  = int32_t(rd(b, kWinPhy, 0x41cu));
        pagani_wifi_diag[4]  = int32_t(rd(b, kWinPhy, 0x420u));
        pagani_wifi_diag[5]  = int32_t(rd(b, kWinPhy, 0x424u));
        pagani_wifi_diag[6]  = int32_t(rd(b, kWinPhy, 0x428u));
        pagani_wifi_diag[7]  = int32_t(rd(b, kWinPhy, 0x42cu));
        pagani_wifi_diag[8]  = int32_t(rd(b, kWinPhy, 0x430u));
        pagani_wifi_diag[9]  = int32_t(rd(b, kWinPhy, 0x434u));
        pagani_wifi_diag[10] = int32_t(rd(b, kWinPhy, 0x438u));
        pagani_wifi_diag[11] = int32_t(rd(b, kWinPhy, 0x43cu));
        pagani_wifi_diag[12] = int32_t(rd(b, kWinPhy, 0x440u));
        pagani_wifi_diag[13] = int32_t(rd(b, kWinPhy, 0x444u));
        pagani_wifi_diag[14] = int32_t(rd(b, kWinPhy, 0x448u));
        pagani_wifi_diag[15] = int32_t(rd(b, kWinPhy, 0x44cu));
        break;
    default:  /* page 1: the CRM window */
        pagani_wifi_diag[0]  = int32_t(rd(b, kWinCrm, 0x378u));
        pagani_wifi_diag[1]  = int32_t(rd(b, kWinCrm, 0x1378u));
        pagani_wifi_diag[2]  = int32_t(rd(b, kWinCrm, 0x0000u));
        pagani_wifi_diag[3]  = int32_t(rd(b, kWinCrm, 0x0004u));
        pagani_wifi_diag[4]  = int32_t(rd(b, kWinCrm, 0x2000u));
        pagani_wifi_diag[5]  = int32_t(rd(b, kWinCrm, 0x2400u));
        pagani_wifi_diag[6]  = int32_t(rd(b, kWinCrm, 0x2800u));
        pagani_wifi_diag[7]  = int32_t(rd(b, kWinCrm, 0x4800u));
        pagani_wifi_diag[8]  = int32_t(rd(b, kWinCrm, 0x4f00u));
        pagani_wifi_diag[9]  = int32_t(rd(b, kWinCrm, 0x37cu));
        pagani_wifi_diag[10] = int32_t(rd(b, kWinCrm, 0x0370u));
        pagani_wifi_diag[11] = int32_t(rd(b, kWinCrm, 0x0374u));
        pagani_wifi_diag[12] = int32_t(rd(b, kWinCrm, 0x0b18u));
        pagani_wifi_diag[13] = int32_t(rd(b, kWinCrm, 0x0b1cu));
        pagani_wifi_diag[14] = int32_t(pagani_wifi_smdbg[30]);
        pagani_wifi_diag[15] = int32_t(pagani_wifi_extra[5]);
        break;
    }
}
static bool gCrmOk = false;
static void sampleSol(Bringup &b)      /* N690b */
{
    const uint32_t d = rd(b, kWinTlmm, 203u * kTlmmPinStride + 4u) & 1u;
    if (d) ++gSolHighs;
    gSolMask |= d;
    gSolMask |= (rd(b, kWinTlmm, 18u * kTlmmPinStride + 4u) & 1u) << 1;
    gSolMask |= (rd(b, kWinTlmm, 19u * kTlmmPinStride + 4u) & 1u) << 2;
    gSolMask |= (rd(b, kWinTlmm, 202u * kTlmmPinStride + 4u) & 1u) << 3;
}

void line(Bringup &b, const char *text)
{
    if (b.hw->log) b.hw->log(b.hw->ctx, text);
}

// Records a step; a step the options say to stop after ends the stage there.
int done(Bringup &b, int step)
{
    b.step = step;
    sampleSol(b);          /* N690: one sample at every step boundary */
    if (b.opt.stopAfter != step) return 0;
    letGo(b);
    return kErrStopped;
}
int failed(Bringup &b, int step, int error, const char *what)
{
    b.step = -step;
    b.error = error;
    char text[160];
    PwText t;
    pw_text_start(&t, text, sizeof text);
    pw_text_str(&t, "[wifi] FAIL");
    pw_text_kd(&t, "step", step);
    pw_text_kd(&t, "err", error);
    pw_text_char(&t, ' ');
    pw_text_str(&t, what);
    line(b, text);
    letGo(b);
    return error;
}

const Pin &pin(const char *name)
{
    for (const Pin &p : kPins) if (pw_streq(p.name, name)) return p;
    return kPins[0];
}
uint32_t pinCtl(const Pin &p) {return p.gpio * kTlmmPinStride;}
uint32_t pinIo(const Pin &p) {return p.gpio * kTlmmPinStride + 4;}
// N149: the pad as a plain input with the pad's own pull-down, configuration restored afterwards. With a pull-down, a line something
// drives high reads 1 and a line nobody drives reads 0, which an ordinary read cannot tell apart on this board.
uint32_t padDown(Bringup &b, const Pin &pad)
{
    const uint32_t saved = rd(b, kWinTlmm, pinCtl(pad));
    Pin probe = pad;
    probe.func = 0;
    wr(b, kWinTlmm, pinCtl(pad), pinConfig(-1, 0, 2, false));
    wr(b, kWinTlmm, pinIo(pad), 0);
    b.hw->udelay(b.hw->ctx, 300);
    const uint32_t level = rd(b, kWinTlmm, pinIo(pad)) & 1u;
    wr(b, kWinTlmm, pinCtl(pad), saved);
    b.hw->udelay(b.hw->ctx, 200);
    return level;
}

// Output level first, then the configuration, then the level again (sheng's setPin): the pad never drives the old level once enabled.
void setPin(Bringup &b, const Pin &p, uint32_t config, int level)
{
    // Both low bits of the pad's output word, not just bit 1. Two conventions exist for this register - the level in bit 0
    // (what mainline's msm_gpio_set writes) and the level in bit 1 - and this driver has always written 2 for high. Under the
    // first convention that is not a high, it is *bit 1* with bit 0 clear, i.e. every "high" pad of every build so far was
    // driven low: WLAN_EN never left its off state and PERST# never left its asserted state, so the endpoint was never enabled
    // and never saw a reset edge, which is a powered-off endpoint that still answers nothing on the bus. Writing 3 makes the
    // pad high under both conventions, so the next boot's pads say which convention this silicon follows.
    if (level >= 0) wr(b, kWinTlmm, pinIo(p), level ? 3u : 0u);
    wr(b, kWinTlmm, pinCtl(p), config);
    if (level >= 0) wr(b, kWinTlmm, pinIo(p), level ? 3u : 0u);
}

// N154: the card's three sign-of-life lines and CLKREQ#, each read three ways - as an ordinary pad, with the pad's pull-up and
// with its pull-down. The point is the pair, not the single level: a line nobody drives follows whichever pull is selected, so
// up=1/down=0 is floating, up=1/down=1 is something driving high, up=0/down=0 is something driving low. Called with the card's
// enable held low and again with it high, it says whether those lines belong to the card at all - which nothing in this series
// has ever established, because every one of them was read while the enable this driver believes in was already raised.
void cardLines(Bringup &b, uint32_t &up, uint32_t &down, uint32_t &clk)
{
    static const char *kNames[3] = {"sw_ctrl", "wlan_sw_ctrl", "dev_sol"};
    up = down = 0;
    for (unsigned i = 0; i < 3; ++i) {
        const Pin &pad = pin(kNames[i]);
        const uint32_t saved = rd(b, kWinTlmm, pinCtl(pad));
        Pin probe = pad;
        probe.func = 0;
        setPin(b, probe, pinConfig(1, 0, 2, false), -1);
        b.hw->udelay(b.hw->ctx, 200);
        up = up * 10 + (rd(b, kWinTlmm, pinIo(pad)) & 1u);
        setPin(b, probe, pinConfig(-1, 0, 2, false), -1);
        b.hw->udelay(b.hw->ctx, 200);
        down = down * 10 + (rd(b, kWinTlmm, pinIo(pad)) & 1u);
        wr(b, kWinTlmm, pinCtl(pad), saved);
        b.hw->udelay(b.hw->ctx, 200);
    }
    const Pin &clkPad = pin("clkreq");
    const uint32_t saved = rd(b, kWinTlmm, pinCtl(clkPad));
    Pin probe = clkPad;
    probe.func = 0;
    setPin(b, probe, pinConfig(1, 0, 2, false), -1);
    b.hw->udelay(b.hw->ctx, 200);
    const uint32_t cu = rd(b, kWinTlmm, pinIo(clkPad)) & 1u;
    setPin(b, probe, pinConfig(-1, 0, 2, false), -1);
    b.hw->udelay(b.hw->ctx, 200);
    const uint32_t cd = rd(b, kWinTlmm, pinIo(clkPad)) & 1u;
    wr(b, kWinTlmm, pinCtl(clkPad), saved);
    b.hw->udelay(b.hw->ctx, 200);
    clk = cu * 10 + cd;
}

uint32_t readHalts(Bringup &b)
{
    uint32_t off = 0;
    for (unsigned i = 0; i < kBranchCount; ++i) if (rd(b, kWinGcc, kBranches[i].haltReg) & kBranchOff) off |= 1u << i;
    return off;
}
unsigned branchIndex(const char *name)
{
    for (unsigned i = 0; i < kBranchCount; ++i) if (pw_streq(kBranches[i].name, name)) return i;
    return 0;
}
// The branches the controller's registers need running before a read of PARF or the DBI (a read of an unclocked block stalls the
// bus): sheng's kNeeded, by name.
uint32_t neededMask()
{
    return 1u << branchIndex("pcie_0_slv_axi") | 1u << branchIndex("pcie_0_mstr_axi") | 1u << branchIndex("pcie_0_cfg_ahb") |
           1u << branchIndex("pcie_0_aux");
}

bool waitClear(Bringup &b, unsigned win, uint32_t off, uint32_t mask, unsigned polls, unsigned stepUs, uint32_t *used = nullptr)
{
    unsigned i = 0;
    for (; i < polls && (rd(b, win, off) & mask); ++i) b.hw->udelay(b.hw->ctx, stepUs);
    if (used) *used = i;
    return !(rd(b, win, off) & mask);
}

void logRail(Bringup &b, const char *name, const char *when, uint16_t ppid, const RailResult &r)
{
    char text[160];
    PwText t;
    pw_text_start(&t, text, sizeof text);
    pw_text_str(&t, "[wifi] rail ");
    pw_text_str(&t, name);
    pw_text_char(&t, ' ');
    pw_text_str(&t, when);
    pw_text_kx(&t, "ppid", ppid);
    if (r.read) {
        pw_text_kx(&t, "status", r.status);
        pw_text_kx(&t, "en", r.enable);
        pw_text_kx(&t, "mode", r.mode);
        pw_text_kd(&t, "mv", r.millivolts);
    } else {
        pw_text_str(&t, " unread");
    }
    if (r.voted) pw_text_kd(&t, "voted", r.voted);
    if (r.skipped) pw_text_str(&t, " kept");
    if (r.address) pw_text_kx(&t, "addr", r.address);
    if (r.rc) pw_text_kd(&t, "rc", r.rc);
    line(b, text);
}
void railLine(Bringup &b, const char *when, unsigned i) {logRail(b, kRails[i].resource, when, kRails[i].ppid, b.rails[i]);}

void readPmic(Bringup &b, uint16_t ppid, RailResult &r)
{
    r.read = 0;
    if (!b.hw->pmic || !ppid) return;
    uint8_t status = 0, enable = 0, mode = 0;
    uint16_t mv = 0;
    if (b.hw->pmic(b.hw->ctx, ppid, &status, &enable, &mode, &mv)) return;
    r.read = 1;
    r.status = status;
    r.enable = enable;
    r.mode = mode;
    r.millivolts = mv;
}
void readRail(Bringup &b, unsigned i) {readPmic(b, kRails[i].ppid, b.rails[i]);}

// S7I: the UFS vccq parent (qcom,vccq-parent-supply), and in pagani-linux's description the input of L3B and L11B.
bool isSharedWithUfs(const Rail &rail) {return pw_streq(rail.resource, "smpi7");}
unsigned railOfUfs()
{
    for (unsigned i = 0; i < kRailCount; ++i) if (isSharedWithUfs(kRails[i])) return i;
    return 0;
}
// Sets the bits of a branch vote register, under the lock word: nothing is written when they all are set, and the read and the write
// stay as close as they can (0x52000 also carries the GPU's GPLL0 votes, and Sm8750GpuPower does not take the lock word for them).
void setVote(Bringup &b, uint32_t off, uint32_t bits)
{
    const uint32_t now = rd(b, kWinGcc, off);
    if ((now & bits) != bits) wr(b, kWinGcc, off, now | bits);
}


}  // namespace

void letGo(Bringup &b)
{
    if (!b.held) return;
    b.held = false;
    b.hw->quiet(b.hw->ctx, 0);
}

void guard(Bringup &b, const char *what)
{
    if (!b.hw->quiet) return;
    letGo(b);
    char text[80];
    PwText t;
    pw_text_start(&t, text, sizeof text);
    pw_text_str(&t, "[wifi] guard ");
    pw_text_str(&t, what);
    line(b, text);
    if (!b.opt.crumbMs) return;
    b.hw->msleep(b.hw->ctx, b.opt.crumbMs);
    b.held = true;
    b.hw->quiet(b.hw->ctx, 1);
    b.hw->msleep(b.hw->ctx, kQuietMs);
}

uint8_t bdfHash(uint16_t bdf)
{
    uint8_t crc = 0;
    const uint8_t bytes[2] = {uint8_t(bdf >> 8), uint8_t(bdf)};
    for (uint8_t byte : bytes) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) crc = (crc & 0x80) ? uint8_t((crc << 1) ^ kBdfHashPoly) : uint8_t(crc << 1);
    }
    return crc;
}

uint32_t pinConfig(int pull, unsigned function, unsigned driveMa, bool output)
{
    const uint32_t pullBits = pull < 0 ? 1u : pull > 0 ? 3u : 0u;
    const uint32_t drive = driveMa >= 2 && driveMa <= 16 ? driveMa / 2 - 1 : 0u;
    return pullBits | (function & 0xfu) << 2 | (drive & 7u) << 6 | (output ? 1u << 9 : 0u);
}

uint32_t bcmVote(uint32_t kbps, uint32_t width, uint32_t buswidth, uint32_t unit)
{
    if (!kbps || !unit || !buswidth) return 0;
    const uint64_t scaled = (uint64_t(kbps) * width + buswidth - 1) / buswidth;
    const uint64_t vote = (scaled * 1000 + unit - 1) / unit;
    return vote < 1 ? 1 : vote > 0x3fff ? 0x3fff : uint32_t(vote);
}

// ---- stage 1: what the boot loaders left (reads only) ----
int survey(Bringup &b)
{
    /* N696: scan the CRM base sub-block word by word - is it clocked at all? gCrmWords[0] = non-zero count, [1] = first
     * non-zero offset (-1 if none). The first sixteen words of base and of crm_c go to the log. */
    {
        /* N704: the vendor probe's enable writes - 1 then 2 at base + 0x378 + 0x1000*drv, drv 0 and 1. */
        /* N722: crm-v2's probe enables a client with writel(1|2, base + 0x378 + 0x1000*drv_id); writing 1 then 2 leaves
         * only the second slot enabled. Write the vendor's word. */
        wr(b, kWinCrm, 0x378u, 3u);
        wr(b, kWinCrm, 0x1378u, 3u);
        b.hw->udelay(b.hw->ctx, 100);
        gCrmWords[0] = 0;
        gCrmWords[1] = -1;
        for (unsigned off = 0; off < 0x5000; off += 4) {   /* N706: the DT-defined half of the window; 0x5000+ is the tail that faulted */
            if (rd(b, kWinCrm, off) != 0) {
                ++gCrmWords[0];
                if (gCrmWords[1] < 0) gCrmWords[1] = int32_t(off);
            }
        }
        char text[220];
        PwText t;
        pw_text_start(&t, text, sizeof text);
        pw_text_str(&t, "[wifi] crm scan");
        pw_text_kd(&t, "nonzero", gCrmWords[0]);
        pw_text_kx(&t, "first", uint32_t(gCrmWords[1]));
        line(b, text);
        const uint32_t subs[5] = {0x0000u, 0x2000u, 0x2400u, 0x2800u, 0x4800u};
        for (unsigned s = 0; s < 5; ++s) {
            pw_text_start(&t, text, sizeof text);
            pw_text_str(&t, "[wifi] crm sub");
            pw_text_kx(&t, "at", subs[s]);
            for (unsigned i = 0; i < 8; ++i) pw_text_kx(&t, "", rd(b, kWinCrm, subs[s] + i * 4));
            line(b, text);
        }
    }
    /* N685: the card's own lines, read for half a second before this driver writes anything at all. Android reads dev_sol high from
     * early boot and its log says the endpoint is enumerated before cnss2 runs, so the question is whether the boot loaders on this
     * path already have the module running - in which case the bring-up below is what loses it. lt= dev_sol highs, v= OR of every
     * line seen high (bit0 dev_sol, bit1 sw_ctrl, bit2 wlan_sw_ctrl, bit3 host_sol, bit4 clkreq). */
    {
        const Pin &devSol = pin("dev_sol"), &sw = pin("sw_ctrl"), &wsw = pin("wlan_sw_ctrl");
        const Pin &hostSol = pin("host_sol"), &clkreq = pin("clkreq");
        unsigned highs = 0, mask = 0;
        for (unsigned i = 0; i < 5000; ++i) {
            const uint32_t d = rd(b, kWinTlmm, pinIo(devSol)) & 1u;
            if (d) ++highs;
            mask |= d;
            mask |= (rd(b, kWinTlmm, pinIo(sw)) & 1u) << 1;
            mask |= (rd(b, kWinTlmm, pinIo(wsw)) & 1u) << 2;
            mask |= (rd(b, kWinTlmm, pinIo(hostSol)) & 1u) << 3;
            mask |= (rd(b, kWinTlmm, pinIo(clkreq)) & 1u) << 4;
            b.hw->udelay(b.hw->ctx, 100);
        }
        gEntrySolHighs = int32_t(highs);      /* N694: kept for the stage 4 publish, which is the only one that survives */
        gEntrySolMask = int32_t(mask);
    }
    if (!b.hw || !b.hw->read || !b.hw->write || !b.hw->udelay || !b.hw->msleep || !b.hw->now_ms) return kErrArgument;
    b.vote52008 = rd(b, kWinGcc, 0x52008);
    b.vote52000 = rd(b, kWinGcc, 0x52000);
    b.gdsc = rd(b, kWinGcc, kGdscPcie0);
    b.phyGdsc = rd(b, kWinGcc, kGdscPcie0Phy);
    b.collapse = rd(b, kWinGcc, kGdscCollapseVote);
    b.halts = readHalts(b);
    /* N725: the block's own words before this driver touches anything. */
    gEntryLtssm = int32_t(rd(b, kWinParf, parf::kLtssm));
    gEntryParf2c4 = int32_t(rd(b, kWinParf, 0x2c4u));
    gEntryParf1a8 = int32_t(rd(b, kWinParf, 0x1a8u));
    gEntryTcsr = int32_t(rd(b, kWinTcsr, uint32_t(kTcsrPcie0ClkrefEn & 0xfff)));
    if (b.gdsc & kGdscPwrOn) {
        gEntryElbi = int32_t(rd(b, kWinDbi, 0xf28u));
        gEntryLinkStatus = int32_t(rd(b, kWinDbi, 0x088u));
        gEntryLinkCtrl = int32_t(rd(b, kWinDbi, 0x080u));
    }
    char text[200];
    PwText t;
    pw_text_start(&t, text, sizeof text);
    pw_text_str(&t, "[wifi] survey");
    pw_text_kx(&t, "v52008", b.vote52008);
    pw_text_kx(&t, "v52000", b.vote52000);
    pw_text_kx(&t, "gdsc", b.gdsc);
    pw_text_kx(&t, "phygdsc", b.phyGdsc);
    pw_text_kx(&t, "collapse", b.collapse);
    pw_text_kx(&t, "halts", b.halts);
    line(b, text);
    int rc = done(b, kStepSurveyClocks);
    if (rc) return rc;

    pw_text_start(&t, text, sizeof text);
    pw_text_str(&t, "[wifi] pins");
    for (unsigned i = 0; i < kPinCount; ++i) {
        b.pinCtl[i] = rd(b, kWinTlmm, pinCtl(kPins[i]));
        b.pinIo[i] = rd(b, kWinTlmm, pinIo(kPins[i]));
        pw_text_char(&t, ' ');
        pw_text_str(&t, kPins[i].name);
        pw_text_char(&t, '=');
        pw_text_hex(&t, b.pinCtl[i] & 0x3fff);
        pw_text_char(&t, '/');
        pw_text_udec(&t, b.pinIo[i] & 3);
    }
    line(b, text);
    if ((rc = done(b, kStepSurveyPins))) return rc;

    for (unsigned i = 0; i < kRailCount; ++i) {
        readRail(b, i);
        railLine(b, "now", i);
    }
    /* N692: the same read, as two masks for the panel: what was already enabled and what was already at the chip's set point. */
    for (unsigned i = 0; i < kRailCount; ++i) {
        const RailResult &r = b.rails[i];
        if (r.read && (r.enable & 0x80)) gEntryOn |= 1 << i;
        if (r.read && r.millivolts + 25 >= kRails[i].chosenMv) gEntryMv |= 1 << i;
    }
    // The PCIe PHY's LDOs are the UFS path's: never voted here, only looked at.
    for (unsigned i = 0; i < sizeof kPhyRails / sizeof kPhyRails[0]; ++i) {
        readPmic(b, kPhyRails[i].ppid, b.phyRails[i]);
        logRail(b, kPhyRails[i].resource, "phy", kPhyRails[i].ppid, b.phyRails[i]);
    }
    b.sleepClock = b.hw->sleep_clock ? b.hw->sleep_clock(b.hw->ctx, 0) : -1;
    pagani_wifi_sleep_rc = b.sleepClock;   // N644: the survey's own read, before anything is written
    pw_text_start(&t, text, sizeof text);
    pw_text_str(&t, "[wifi] sleep clock pin");
    pw_text_kd(&t, "on", b.sleepClock);
    line(b, text);
    if ((rc = done(b, kStepSurveyRails))) return rc;

    if ((b.gdsc & kGdscPwrOn) && !(b.halts & neededMask())) {
        guard(b, "controller");
        b.parfLtssm = rd(b, kWinParf, parf::kLtssm);
        b.parfPhyCtrl = rd(b, kWinParf, parf::kPhyCtrl);
        b.rootId = rd(b, kWinDbi, 0);
        b.rootLink = rd(b, kWinDbi, dbi::kLinkControlStatus);
        pw_text_start(&t, text, sizeof text);
        pw_text_str(&t, "[wifi] controller");
        pw_text_kx(&t, "ltssm", b.parfLtssm);
        pw_text_kx(&t, "phyctrl", b.parfPhyCtrl);
        pw_text_kx(&t, "root", b.rootId);
        pw_text_kx(&t, "link", b.rootLink);
        line(b, text);
        letGo(b);
    } else {
        line(b, "[wifi] controller not read: GDSC off or its clocks stopped");
    }
    return done(b, kStepSurveyController);
}

// N475: the pin readback from WifiPmic.c. Declared at file scope with C linkage: written inside a function, a C++
// extern declaration gets the enclosing namespace on the symbol and the link fails.
extern "C" { extern unsigned char pw_sleep_after[10]; }
// N489: the two reference-clock vote results; this is its definition (braced extern "C" defines, a bare one only declares).
extern "C" { volatile int32_t pagani_wifi_sweep[8]; }
// N505: the PHY sequence read back. [0] words that did not take, [1] first such offset, [2] what the table wanted,
// [3] what stood there, [4] PCS_STATUS1 as read, [5] how many 1 ms polls the ready wait needed, [6] 0x440 after the sequence.
extern "C" { volatile int32_t pagani_wifi_phy[8]; }
// N502: one digit per card rail, as the PMIC reports it after the votes: 0 unread or disabled, 1 enabled but below
// what the card asks for, 2 enabled at or above it. The row this used to be on went away with the display work; the
// question it answered never did, because a card whose ready line is low is a card that may simply be powered wrong.
extern "C" { volatile int32_t pagani_wifi_rails[8]; }
/* N687: which rails finished below the chip's own request, and the first offender's voltage, published at stage 4 entry. */
static int32_t gRailShort = 0, gRailShortMv = -1;
/* N688: ant-share's candidate ppid and voltage, resolved by scanning ldok6's register on every SPMI sid. */
static int32_t gAntPpid = -1, gAntMv = -1;

// ---- stage 2: power ----
int powerOn(Bringup &b)
{
    int rc = survey(b);
    if (rc) return rc;
    char text[160];
    PwText t;

    // From the sleep clock pin's first write through the votes: S7I carries the UFS rail.
    guard(b, "rails");

    // N155's rail drop is gone: voting these four rails to zero on a running SoC is not something an execution environment that
    // did not bring them up may do - that boot reset the phone. The same cold card is reached without touching a rail, by powering
    // the phone off before this kernel is booted: at PMIC power-on the card's rails are down, and this driver is then the first
    // thing to raise them, which is the order cnss2 always has.

    // The 32 kHz sleep clock the PMU needs (PMK8550 gpio3, func1): Android's PMIC pin control sets it; sheng found it unset.
    // Not switched (another EE owns the pin, or it is not the GPIO kind expected) is only reported: the boot loader may have left
    // it running, and the link step says whether the PMU came up.
    // N484: the switch-on is moved to the last moment before PERST# is released, at the bottom of this file's link step.
    // N480/N481/N482 showed what happens when it happens here: with the module awake the wrapper block cannot even be read -
    // the read comes back zero and the phone resets about ten seconds later, a bus hang and the watchdog behind it. The block is
    // reachable while the module is still quiet, and the module only needs its clock before the link starts, so everything the
    // sequence configures below now runs with the module asleep, exactly as it did in every build that survived.
    if (false && b.opt.sleepClock && b.hw->sleep_clock) {
        const int on = b.hw->sleep_clock(b.hw->ctx, 1);
        b.sleepClock = on;
        pw_text_start(&t, text, sizeof text);
        pw_text_str(&t, on == 2 ? "[wifi] sleep clock pin switched on" : on == 1 ? "[wifi] sleep clock pin already on" :
                                                                         "[wifi] WARN sleep clock pin not switched on");
        pw_text_kd(&t, "rc", on);
        pw_text_kx(&t, "40", pw_sleep_after[2]);
        pw_text_kx(&t, "41", pw_sleep_after[3]);
        pw_text_kx(&t, "46", pw_sleep_after[8]);
        line(b, text);
    }
    if ((rc = done(b, kStepSleepClock))) return rc;

    /* N693 (disabled in N694 so the boot loader's own state can be read): N692 found four rails already enabled and at their set point
     * when this driver starts (io, io12, ant-share, rfa1): on this
     * boot path the module is handed a partially live supply and never sees a power cycle, so its PMU may be latched in a state no
     * amount of clocking or resetting clears. Bring every rail that is not shared with UFS down - enable clear, mode 0, 0 mV - hold
     * it 300 ms, and let the vote loop below bring them all up again in cnss2's order. That is the one thing Android gets from its
     * boot loader and this path does not. */
    if (false) {
        for (unsigned i = 0; i < kRailCount; ++i) {
            if (isSharedWithUfs(kRails[i])) continue;
            uint32_t address = 0;
            (void)b.hw->vrm(b.hw->ctx, kRails[i].resource, 4, 0, &address);
            (void)b.hw->vrm(b.hw->ctx, kRails[i].resource, 8, 0, &address);
            (void)b.hw->vrm(b.hw->ctx, kRails[i].resource, 0, 0, &address);
        }
        b.hw->msleep(b.hw->ctx, 300);
    }
    // The seven rails, in cnss2's order, each with three requests as sheng learned (mode, voltage, enable). No rail ever gets a lower
    // voltage than its PMIC reports, none a disable. A set point above the cnss range is left alone: it is not ours to lower and, read
    // wrong, not a value to send. S7I feeds UFS: nothing at all is sent, on any rail, when its state cannot be read (unless
    // pagani-wifi-s7i=1), so that the chip's load never lands on a rail nobody has looked at. Once read, it gets its voltage only when
    // below what peach needs and its enable only when off, but always the mode: the devicetree leaves S7I in its low mode (qcom,init-mode
    // 1, HPM from 200 mA, which only UFS's own 210 mA load vote reaches; cnss2 votes no load), this kernel votes no load at all, and
    // peach's RF and PCIe supplies on a rail left in a low mode would sag the UFS rail with them. The mode only ever goes up.
    if (!b.hw->vrm) return failed(b, kStepRails, kErrRail, "no RPMh");
    const unsigned ufs = railOfUfs();
    /* N219: this sequence has only ever run 15 s into the boot. Asked to start at 2.5 s the way the vendor does, its very
     * first PMIC read comes back unread and the whole bring-up stops there (step 202, error 3). The rail is not broken -
     * the arbiter is simply not answering that early. Poll for it instead of treating the first silence as a verdict. */
    readRail(b, ufs);
    for (unsigned w = 0; w < 300 && !b.rails[ufs].read; ++w) {
        b.hw->msleep(b.hw->ctx, 10);
        readRail(b, ufs);
    }
    const RailResult ufsBefore = b.rails[ufs];
    if (!ufsBefore.read && !b.opt.s7iVote) {
        railLine(b, "unread", ufs);
        return failed(b, kStepRails, kErrRailRead, "S7I not read: no rail voted");
    }
    for (unsigned order = 1; order <= kRailCount; ++order) {
        unsigned i = 0;
        while (i < kRailCount && kRails[i].order != order) ++i;
        if (i == kRailCount) continue;
        const Rail &rail = kRails[i];
        RailResult &r = b.rails[i];
        readRail(b, i);
        uint32_t mv = rail.chosenMv;
        bool setVoltage = true, setEnable = true;
        if (r.read && r.millivolts > mv) {
            if (r.millivolts <= rail.maxMv) mv = r.millivolts;
            else setVoltage = false;
        }
        if (isSharedWithUfs(rail) && r.read) {
            if (r.millivolts >= rail.chosenMv) setVoltage = false;
            if (r.enable & 0x80) setEnable = false;
        }
        uint32_t address = 0;
        /* N649: N648 voted this rail and the phone reset before the panel was ever drawn, so the vote is withdrawn. The
         * read stays: the ppid is real now, so what the rail was before anybody touched it reaches the panel, and the next
         * attempt can be made from that instead of from a placeholder. -77 marks "not voted, by design". */
        rc = b.hw->vrm(b.hw->ctx, rail.resource, 8, 7, &address);
        if (!rc && setVoltage) rc = b.hw->vrm(b.hw->ctx, rail.resource, 0, mv, &address);
        if (!rc && setEnable) rc = b.hw->vrm(b.hw->ctx, rail.resource, 4, 1, &address);
        r.address = address;
        r.rc = rc;
        r.voted = setVoltage ? uint16_t(mv) : 0;
        r.skipped = !setVoltage;
        if (rc) {
            railLine(b, "vote failed", i);
            /* N648: ant-share is the only rail whose name this driver had wrong, so its vote is the only one that has
             * never been attempted. A refusal is recorded and the bring-up continues: refusing to vote it is precisely the
             * state every build before this one was in, and stopping the whole power step there would hide it behind 202. */
            return failed(b, kStepRails, kErrRail, rail.resource);
        }
    }
    /* N743: the three resources K90's working bring-up votes and this table does not - the PHY's L1F/L3G and the card's S1D. */
    if (false) {   /* N770: disabled - two of these rails also feed the display path; test without them */
        static const struct { const char *res; uint16_t mv; } kExtra[3] = {
            {"ldof1", 880}, {"ldog3", 1200}, {"smpd1", 976}
        };
        for (unsigned i = 0; i < 3; ++i) {
            uint32_t address = 0;
            int xrc = b.hw->vrm(b.hw->ctx, kExtra[i].res, 8, 7, &address);
            if (!xrc) xrc = b.hw->vrm(b.hw->ctx, kExtra[i].res, 0, kExtra[i].mv, &address);
            if (!xrc) xrc = b.hw->vrm(b.hw->ctx, kExtra[i].res, 4, 1, &address);
            gExtraRc[i] = xrc;
            gExtraAddr[i] = int32_t(address);
        }
    }
    b.hw->msleep(b.hw->ctx, 5);
    for (unsigned i = 0; i < kRailCount; ++i) {
        readRail(b, i);
        railLine(b, "after", i);
        const RailResult &r = b.rails[i];
        int32_t digit = 0;
        if (r.read && (r.enable & 0x80)) digit = (r.millivolts + 20 >= kRails[i].chosenMv) ? 2 : 1;
        pagani_wifi_rails[i] = digit;
        pagani_wifi_rail_en[i] = r.read ? ((r.enable & 0x80) ? 1 : 0) : -1;
        pagani_wifi_rail_mode[i] = r.read ? int32_t(r.mode) : -1;
        /* N687: the chip's own table is the reference; more than 25 mV under it (or an unreadable rail) is a shortfall. */
        if (!r.read || r.millivolts + 25 < kRails[i].chosenMv) {
            gRailShort |= 1 << i;
            if (gRailShortMv < 0) gRailShortMv = r.read ? int32_t(r.millivolts) : -1;
        }
    }
    for (unsigned i = kRailCount; i < 8; ++i) { pagani_wifi_rails[i] = -1; pagani_wifi_rail_en[i] = -1; pagani_wifi_rail_mode[i] = -1; }
    {   // N648: ant-share as it stands after its own vote - the confirmation the map's digit can only hint at.
        RailResult ant;
        readPmic(b, 0x6a4u, ant);
        pagani_wifi_ant[1] = ant.read ? int32_t((ant.enable & 0x80) ? 1 : 0) : -1;
        pagani_wifi_ant[2] = ant.read ? int32_t(ant.mode) : -1;
        pagani_wifi_ant[3] = ant.read ? int32_t(ant.millivolts) : -1;
    }
    // N647: the SID-6 map (see the declaration). 0x6a1 is the known-good control: it is rfa1's own ppid, so it must
    // read f here or the scan's numbers mean nothing.
    for (unsigned i = 0; i < 16; ++i) {
        RailResult probe;
        readPmic(b, uint16_t(0x6a0u + i), probe);
        pagani_wifi_rail_probe[i] = probe.read ? int32_t(((probe.enable & 0x80) ? 8 : 0) | (probe.mode & 7)) : -1;
    }
    /* N688: ant-share is the one rail whose ppid this table never resolved (0xfff). Every real ppid in the table follows
     * (SID << 8) | 0xc0 | index - ldof1 0x5c1, ldof2 0x5c2, ldof3 0x5c3, ldog3 0x6c3, ldoi3 0x8c3 - so ldok6 is
     * (SID << 8) | 0xc6 on whichever PMIC "pmr_nalojr" is. Read that register on all sixteen sids: the first enabled one is
     * the answer, and one sitting at 1776-1800 mV is preferred. */
    for (unsigned sid = 0; sid < 16 && gAntPpid < 0; ++sid) {
        RailResult probe;
        readPmic(b, uint16_t((sid << 8) | 0xc6u), probe);
        if (probe.read && (probe.enable & 0x80)) {
            gAntPpid = int32_t((sid << 8) | 0xc6u);
            gAntMv = int32_t(probe.millivolts);
        }
    }
    // Nothing goes on with S7I lower or off than it was: WLAN_EN stays low and the chip draws nothing from it.
    const RailResult &ufsAfter = b.rails[ufs];
    if (ufsBefore.read && ufsAfter.read && (ufsAfter.millivolts < ufsBefore.millivolts || ((ufsBefore.enable & 0x80) && !(ufsAfter.enable & 0x80))))
        return failed(b, kStepRails, kErrRail, "S7I dropped");
    if (ufsAfter.read && ufsAfter.millivolts < kRails[ufs].chosenMv) line(b, "[wifi] WARN S7I below what peach needs");
    // N142: the PHY's own two supplies are voted, not just looked at.
    //
    // Every register the host side owns is now byte-identical to a live working Android on this phone (N141: PORT_LINK_CTRL
    // 0x00030120, LINK_WIDTH_SPEED_CONTROL 0x00110190, Link Control 0x004b) and the link still never leaves detect, so the
    // difference is not in the port logic. The K90 bring-up of this same WCN7850 on this same SoC votes two rails that this
    // driver has only ever read: the PHY's L1F at 880 mV and L3G at 1200 mV, from qcom pcie-phy's own supply list. They are shared
    // with the UFS PHY, and this driver assumed NativeUfs keeps them alive - which it does, but at whatever voltage and mode UFS
    // happens to want, not at what the PCIe PHY's analog side wants. A PHY whose PLL locks (0x414 bit 6 clear, which this board
    // reports) can still have a marginal receiver-detect comparator on an under-driven analog rail: detect.active for ever with a
    // ready PHY is exactly that symptom. Only raise, never lower, and only enable: both are in use by UFS.
    static const struct {const char *resource; uint32_t mv;} kPhyVote[] = {{"ldof1", 880u}, {"ldog3", 1200u}};
    for (unsigned i = 0; i < sizeof kPhyVote / sizeof kPhyVote[0]; ++i) {
        uint32_t mv = kPhyVote[i].mv;
        for (unsigned j = 0; j < sizeof kPhyRails / sizeof kPhyRails[0]; ++j)
            if (pw_streq(kPhyRails[j].resource, kPhyVote[i].resource) && b.phyRails[j].read &&
                b.phyRails[j].millivolts > mv)
                mv = b.phyRails[j].millivolts;
        uint32_t address = 0;
        int vrc = b.hw->vrm(b.hw->ctx, kPhyVote[i].resource, 8, 7, &address);
        if (!vrc) vrc = b.hw->vrm(b.hw->ctx, kPhyVote[i].resource, 0, mv, &address);
        if (!vrc) vrc = b.hw->vrm(b.hw->ctx, kPhyVote[i].resource, 4, 1, &address);
        pw_text_start(&t, text, sizeof text);
        pw_text_str(&t, vrc ? "[wifi] WARN phy rail " : "[wifi] phy rail ");
        pw_text_str(&t, kPhyVote[i].resource);
        pw_text_kd(&t, "mv", int64_t(mv));
        pw_text_kd(&t, "rc", int64_t(vrc));
        line(b, text);
    }
    if ((rc = done(b, kStepRails))) return rc;

    // The chip's reference clock, with the rails and before WLAN_EN: the cnss node's only clock is rpmhcc 6 ("rf_clk"), and
    // an endpoint whose clock is not running ignores PERST# and never lets the LTSSM leave detect. One clock command, no
    // voltage; not fatal here, because the link step is what says whether it was the difference.
    if (b.hw->ref_clock) {
        unsigned slave = 0;
        uint32_t address = 0;
        // Two console lines bracket the one command that used to be blamed for a stall: if only the first one ever appears,
        // the command is where it stopped, and the next reading does not have to guess.
        boot_progress_log("PW clk vote");
        rc = b.hw->ref_clock(b.hw->ctx, kRefClock, &slave, &address);
        b.refClockSlave = slave;
        b.refClockAddress = address;
        b.refClockRc = rc;
        // N489: the same vote under the name this board's device tree uses.
        unsigned altSlave = 0;
        uint32_t altAddress = 0;
        int altRc = b.hw->ref_clock(b.hw->ctx, kRefClockAlt, &altSlave, &altAddress);
        gRefAltRc = altRc;
        if (rc && !altRc) {
            b.refClockSlave = altSlave;
            b.refClockAddress = altAddress;
            b.refClockRc = 0;
            rc = 0;
        }
        pagani_wifi_sweep[0] = rc;
        pagani_wifi_sweep[1] = altRc;
        {
            char cline[48];
            PwText c;
            pw_text_start(&c, cline, sizeof cline);
            pw_text_str(&c, "PW clk rc=");
            pw_text_dec(&c, rc);
            pw_text_str(&c, " sl=");
            pw_text_udec(&c, slave);
            boot_progress_log(cline);
        }
        pw_text_start(&t, text, sizeof text);
        pw_text_str(&t, "[wifi] ref clock ");
        pw_text_str(&t, kRefClock);
        pw_text_kd(&t, "slave", int64_t(slave));
        pw_text_kx(&t, "addr", address);
        pw_text_kd(&t, "rc", rc);
        line(b, text);
        if (rc) line(b, "[wifi] WARN reference clock not voted: the link will say if it was needed");
        rc = 0;
    }
    if ((rc = done(b, kStepRefClock))) return rc;


    // The endpoint's DMA crosses the PCIe NoC: its bus clock manager (SN4) at the cnss "high" level (avg/peak of path 0).
    if (b.hw->bcm) {
        const BwLevel &level = kBusBw[4];
        rc = b.hw->bcm(b.hw->ctx, kPcieNocBcm, level.avg0, level.peak0, 8, &b.busVote);
        pw_text_start(&t, text, sizeof text);
        pw_text_str(&t, "[wifi] bus vote ");
        pw_text_str(&t, kPcieNocBcm);
        pw_text_kx(&t, "data", b.busVote);
        pw_text_kd(&t, "rc", rc);
        line(b, text);
        if (rc) return failed(b, kStepBus, kErrBus, "PCIe NoC vote");
    }
    if ((rc = done(b, kStepBus))) return rc;

    if (b.opt.pdc && b.hw->pdc) {
        for (const char *message : kPdcInit) {
            rc = b.hw->pdc(b.hw->ctx, message);
            if (rc) return failed(b, kStepPdc, kErrPdc, message);
            ++b.pdcSent;
        }
        if (b.opt.pdc >= 2)
            for (const char *message : kPdcOlCprPagani) {
                rc = b.hw->pdc(b.hw->ctx, message);
                if (rc) return failed(b, kStepPdc, kErrPdc, message);
                ++b.pdcSent;
            }
    }
    if ((rc = done(b, kStepPdc))) return rc;

    // The chip's load lands on S7I with WLAN_EN; the GDSCs, the TCSR page (read for the first time) and the clocks come with it.
    guard(b, "wlan_en");

    // PERST# held low, CLKREQ# to its PCIe function, WLAN_EN low long enough for whatever an earlier start left to stop, then high
    // and the PMU's power-up time (pwrseq 50 ms; sheng waited 150 ms low and 60 ms high).
    const Pin &perst = pin("perst"), &clkreq = pin("clkreq"), &wlanEn = pin("wlan_en");
    setPin(b, perst, pinConfig(perst.pull, 0, perst.driveMa, true), 0);
    b.perstAssertedMs = b.hw->now_ms(b.hw->ctx);
    /* N710: the boot loader left CLKREQ# as the module drives it - do not reconfigure the pad. */
    (void)clkreq;
    setPin(b, wlanEn, pinConfig(-1, 0, 2, true), 0);
    b.hw->msleep(b.hw->ctx, 150);
    // Both pads read back while both are driven low. A 1 here is a pad that is not driving - the endpoint was then never
    // enabled and never reset, and no amount of controller work can produce a receiver termination.
    b.padWlanLow = rd(b, kWinTlmm, pinIo(wlanEn)) & 1u;
    b.padPerstLow = rd(b, kWinTlmm, pinIo(perst)) & 1u;
    // WLAN_EN is deliberately left LOW here and raised further down, once the PHY reports ready. The K90 bring-up - the only
    // cold-boot bring-up of this chip family known to reach L0 - holds the card's enable low until the root complex is whole:
    // supplies, power domains, clocks, resets, PARF, the PHY table and PHY ready; only then does it raise the enable, wait 50 ms
    // and, after the root port's header, release PERST#. This driver raised it here instead, tens of milliseconds before the
    // reference-clock gate (TCSR) and before the PHY existed, so the endpoint sat powered with nothing to clock it for that whole
    // time - and the pads say it stayed there: CLKREQ# held low on every heartbeat, asking for a clock its own start-up never
    // waited for.
    pw_text_start(&t, text, sizeof text);
    pw_text_str(&t, "[wifi] wlan_en");
    // N193: raised here, before the power domains, clocks, resets and PHY - which is where the one open-source port of this exact
    // chip that has Wi-Fi working on a device puts it (UniXNU-sheng, Xiaomi Pad 6S Pro, SM8550, WCN7850 on PCIe0, network part
    // device-verified; package/WifiProbe.cpp bringUp(): rails, 20 ms, PERST# low, CLKREQ#, WLAN_EN low 150 ms, WLAN_EN high,
    // 60 ms, and only then the GDSCs). This driver raises the enable on the other side instead, after the PHY reports ready, on the
    // reading that the card should not be powered while nothing can clock it. Both orders appear in working systems, so it is one
    // variable and says which this board wants: PERST# stays asserted throughout either way, which is what the spec asks of a
    // device whose power is ramping. The raise below stays as it is; writing the same level twice costs nothing.
    /* N504: 16 mA with the pad pulled up, not 2 mA with it pulled down. Every earlier build took the enable high through the same
     * literal it used for the low state, so the one pin that switches the card's PMU on was driven at a quarter of the strength
     * this board and this driver's own pin table ask for, with the bias inverted (kPins' "wlan_en_active" is output high, 16 mA,
     * pull-up; Android's gpio16 reads exactly that). The pad readback cannot see this - it reports the level the pad is at, which
     * is 1 either way - and a card whose enable is a weak high with a pull-down fighting it is the shape of everything this
     * series has measured: an enable that reads high, a card that never finishes starting, and a CLKREQ# that stays asserted. */
    /* N746: hold the enable low until the PHY is ready, the way K90's bring-up does; the link step raises it. */
    setPin(b, wlanEn, pinConfig(1, 0, 16, true), 0);
    b.hw->msleep(b.hw->ctx, 10);
    // N546: HOST_SOL - the one line of this module's handshake that no build of this driver has ever driven.
    //
    // The devicetree names it (wlan-host-sol-gpio = <&tlmm 202 0>), the pin table carries it, and the accessor exists - but nothing
    // in this tree ever writes that pad.  A running Android drives it: gpio202 reads "out low 4mA" on the working phone, and the
    // vendor's own note on the same line is "cnss drives 0 after power-on".  Its twin, gpio203, is the module's answer.
    //
    // That is the one asymmetry left in the evidence.  The card drives sw_ctrl and wlan_sw_ctrl high - its PMU is powered and
    // running enough to report state - while dev_sol is held low on every build, which on the chip's own documentation is a device
    // that reports a fault rather than one that has finished starting.  A module waiting for the host half of a sign-of-life
    // handshake that this kernel never sends would sit exactly there: powered, reporting, and never bringing its PCIe side up -
    // no receiver termination, a CLKREQ# held low for ever, and a state machine that loops in detect no matter what the host side
    // is told to do.
    {
        const Pin &sol = pin("host_sol");
        setPin(b, sol, pinConfig(-1, 0, 4, true), 0);
        b.hw->udelay(b.hw->ctx, 200);
        const uint32_t cfg = rd(b, kWinTlmm, pinCtl(sol));
        const uint32_t io = rd(b, kWinTlmm, pinIo(sol));
        b.hostSolPad = (cfg & 0x3ffu) | ((io & 3u) << 16);
        b.hw->msleep(b.hw->ctx, 50);
    }
    // N544: the three pads Android drives only while Wi-Fi is up, and that this driver has never touched. A snapshot of
    // /sys/kernel/debug/gpio taken with the radio off and again with it connected differs in exactly three software-driven
    // outputs - gpio150 and gpio151 low to high, gpio154 high to low, all plain outputs at 2 mA with no bias - besides the two
    // switch-control inputs the module itself drives (gpio18, gpio19). None of the three appears in any devicetree node, which is
    // why every scan of this board's pin lists missed them: they are driven by code with hardcoded numbers. That is the one side
    // of this link still unexplained - the card holds CLKREQ# low asking for a reference clock, and nothing Android's clock tree
    // or this driver's registers can see is supplying it - so a pad that Xiaomi's own code raises when the radio powers up is
    // the first candidate with any evidence behind it.
    {
        static const Pin kAux150 = {"aux150", 150, 0, 2, 0, false, false, kDevice};
        static const Pin kAux151 = {"aux151", 151, 0, 2, 0, false, false, kDevice};
        static const Pin kAux154 = {"aux154", 154, 0, 2, 0, false, false, kDevice};
        setPin(b, kAux150, pinConfig(0, 0, 2, true), 1);
        setPin(b, kAux151, pinConfig(0, 0, 2, true), 1);
        setPin(b, kAux154, pinConfig(0, 0, 2, true), 0);
    }
    pw_text_kx(&t, "ctl", rd(b, kWinTlmm, pinCtl(wlanEn)));
    pw_text_kx(&t, "io", rd(b, kWinTlmm, pinIo(wlanEn)));
    pw_text_kx(&t, "perst", rd(b, kWinTlmm, pinCtl(perst)));
    pw_text_kx(&t, "clkreq", rd(b, kWinTlmm, pinCtl(clkreq)));
    line(b, text);
    /* N690: the module's PMU is switched on right here - watch dev_sol at 100 us for 500 ms, the window it would raise it in. */
    for (unsigned i = 0; i < 5000; ++i) {
        sampleSol(b);
        b.hw->udelay(b.hw->ctx, 100);
    }
    if ((rc = done(b, kStepWlanEn))) return rc;

    // Both GDSCs are votable: a set bit in the collapse vote register keeps one collapsed (PCIe0 bit 0, its PHY bit 2).
    // N183: the bisect put the ~90 s hard reset on this step and on nothing before it - N179 (survey) and N180 (stop at the carrier
    // enable) hold for minutes, N182 (stop here) resets. So the two domains are split: pagani-wifi-gdscphy=0 brings up only the
    // controller's domain. If the reset survives that, the PHY's domain is the one whose parent rail (VDD_MXA, pm_v6f_s6_level, held
    // at level 0x180 by a proxy consumer on Android) is not being supplied here.
    // N184: the rails those two domains hang off, voted before either is switched on. On Android this is genpd's job - enabling a
    // GDSC there votes its parent supply (cx.lvl for the controller's domain, mx.lvl for the PHY's) through the RPMh regulator
    // framework. This driver wrote the GDSC enable directly, so the parent was never voted here: the domain's own status bit reads
    // powered while the rail behind it is whatever the last consumer left it at, and the SoC resets about two minutes later.
    b.railVote = b.hw->rails ? b.hw->rails(b.hw->ctx) : -1;
    const uint32_t collapseMask = b.opt.gdscPhy ? (kCollapsePcie0 | kCollapsePcie0Phy) : kCollapsePcie0;
    clearBits(b, kWinGcc, kGdscCollapseVote, collapseMask);
    unsigned tries = 0;
    while (tries++ < 100 && (!(rd(b, kWinGcc, kGdscPcie0) & kGdscPwrOn) ||
                             (b.opt.gdscPhy && !(rd(b, kWinGcc, kGdscPcie0Phy) & kGdscPwrOn))))
        b.hw->udelay(b.hw->ctx, 10);
    b.gdsc = rd(b, kWinGcc, kGdscPcie0);
    b.phyGdsc = rd(b, kWinGcc, kGdscPcie0Phy);
    if (!(b.gdsc & kGdscPwrOn) || (b.opt.gdscPhy && !(b.phyGdsc & kGdscPwrOn)))
        return failed(b, kStepGdsc, kErrGdsc, "GDSC not on");
    if ((rc = done(b, kStepGdsc))) return rc;

    // Sources first (an RCG takes a new CFG on CMD bit 0), the pipe mux parked on TCXO until the PHY runs, then the branch votes
    // (under the shared lock word), then the PHY reference clock from TCSR.
    // N541: through the root, the way the only implementation of this block that has run on this silicon does it. GCC refuses a
    // write to an RCG's CFG half while its root is disabled, so the old two-line form (write CFG, raise UPDATE) either landed or
    // was dropped silently - and since both of this driver's entries were 0, a readback could not tell the two apart either.
    // rcg_set() in the K90 bring-up does: raise ROOT_EN, wait for ROOT_OFF to clear, write CFG, raise UPDATE, wait for it to
    // clear, drop ROOT_EN. That is what N540's rc=/au= readback was for; both read 000, and 000 is what was written.
    setBits(b, kWinGcc, kAuxRcg, 1u << 1);
    (void)waitClear(b, kWinGcc, kAuxRcg, 1u << 31, 100, 10);
    wr(b, kWinGcc, kAuxRcg + 4, kAuxCfg19p2MHz);
    setBits(b, kWinGcc, kAuxRcg, 1u);
    (void)waitClear(b, kWinGcc, kAuxRcg, 1u, 100, 10);
    clearBits(b, kWinGcc, kAuxRcg, 1u << 1);   /* N769: drop the root again, as K90's rcg_set does */
    // N541: 100 MHz from GPLL0 even, /3 - 0x605, the word the K90 bring-up writes, and the rate every mainline revision of this
    // PHY asks for on this silicon. This driver has been writing 0 here instead, on a measurement that said 100 MHz was worse
    // (mx = 0 against mx = 1). That measurement was made through the two-line form below, where the CFG write is dropped while the
    // root is disabled: with 0 written there, the RCG never took any value at all, so the two runs differed in nothing and the
    // difference that was measured came from somewhere else. The rchng clock is the PHY's own rate-change clock - the thing its
    // sequencer runs on - so it is the one clock whose absence would leave a serdes configured to the last bit and still not
    // producing a PIPE clock, which is exactly what the pipe mux x PHY reading (pp = -1) says.
    setBits(b, kWinGcc, kRchngRcg, 1u << 1);
    (void)waitClear(b, kWinGcc, kRchngRcg, 1u << 31, 100, 10);
    wr(b, kWinGcc, kRchngRcg + 4, kRchngCfg100MHz);
    setBits(b, kWinGcc, kRchngRcg, 1u);
    (void)waitClear(b, kWinGcc, kRchngRcg, 1u, 100, 10);
    clearBits(b, kWinGcc, kRchngRcg, 1u << 1);   /* N769: drop the root again, as K90's rcg_set does */
    // The roots are off here (no branch votes them yet): sheng never looked at the result of these two updates, and Linux's ops for these
    // RCGs do not even ask for one while the clock is off. An update still pending now is judged after the branch votes.
    (void)waitClear(b, kWinGcc, kAuxRcg, 1u, 100, 10);
    (void)waitClear(b, kWinGcc, kRchngRcg, 1u, 100, 10);
    wr(b, kWinGcc, kPipeMux, (rd(b, kWinGcc, kPipeMux) & ~3u) | kPipeMuxXo);
    if (b.hw->vote_lock && b.hw->vote_lock(b.hw->ctx, 1)) return failed(b, kStepClocks, kErrLock, "GCC vote lock busy");
    setVote(b, kGccRsccVote, kVote52010Bits);
    setVote(b, 0x52008, kVote52008Bits);
    setVote(b, 0x52000, kVote52000Bits);
    if (b.hw->vote_lock) b.hw->vote_lock(b.hw->ctx, 0);
    /* N549: this bit is *cleared* now, not set - the opposite of every build so far, and on evidence rather than on a guess.
     *
     * The write below has always been justified by "the controller must drive the reference clock out to the endpoint". A working
     * Android reads the endpoint's own Link Status as Slot Clock Configuration = 1 and Common Clock Configuration = 1, which says
     * what the endpoint expects, not who generates the clock. Two measurements then say the PHY is not the generator: a live link
     * on this phone leaves PHY 0x440 at 3 - the word this driver now matches exactly - and the one wire that can report the
     * endpoint's own side, its CLKREQ#, stays low for ever, i.e. the card never sees a clock at all.
     *
     * On this platform the board carries the 100 MHz and the PHY takes it in through its reference pad (0x4c bit 12, "use pad",
     * set on both sides). tcsr_pcie_0_clkref_en is the buffer on that pad, and if it drives the pad then raising it here does not
     * feed the PHY - it fights the board's oscillator with a buffer fed from the 19.2 MHz crystal, and the PHY ends up with no
     * valid reference. That is the exact shape of this board's failure: a PHY that reports ready, is programmed word for word
     * like the working one, and still reads bit 1 of 0x414 where the working port reads 0.
     *
     * Android never turns this on either: with Wi-Fi associated at 2882 Mbps its clock tree reads tcsr_pcie_0_clkref_en at
     * enable count 0. This build does what that system does and leaves the pad alone. If 0x414 comes back 0x84 (the working
     * word) and the card lets go of CLKREQ#, this is the fault; if 0x414 stays 0x86, the pad's buffer is not in this path and the
     * search moves to whatever else feeds the PHY's reference. */
    /* N550: N549 cleared this bit and the machine reset inside six seconds - the same signature as clearing 0x440 bit 1.
     * That is the answer it was built to get, and it is the opposite of what it was expected to say: removing this buffer does
     * not starve the endpoint, it takes the reference away from the PHY itself, which then stops answering on AXI. So the pad
     * buffer IS on the PHY's reference path and belongs enabled, exactly as every build before N549 had it. */
    gTcsrBefore = int32_t(rd(b, kWinTcsr, uint32_t(kTcsrPcie0ClkrefEn & 0xfff)));
    static const uint32_t kPhyStat[4] = {0x410u, 0x418u, 0x41cu, 0x420u};
    for (unsigned i = 0; i < 4; ++i) gPhyNoTcsr[i] = int32_t(rd(b, kWinPhy, kPhyStat[i]));
    setBits(b, kWinTcsr, uint32_t(kTcsrPcie0ClkrefEn & 0xfff), kTcsrClkrefEnBit);
    b.hw->udelay(b.hw->ctx, 1000);
    for (unsigned i = 0; i < 4; ++i) gPhyTcsr[i] = int32_t(rd(b, kWinPhy, kPhyStat[i]));
    // Read back: this bit is what lets the controller drive the reference clock out to the endpoint, and an endpoint without one
    // can neither terminate its receiver nor be detected - it only pulls CLKREQ# low, which is exactly what the pads show.
    b.tcsrRd = rd(b, kWinTcsr, uint32_t(kTcsrPcie0ClkrefEn & 0xfff));
    b.hw->udelay(b.hw->ctx, 200);
    b.halts = readHalts(b);
    b.vote52008 = rd(b, kWinGcc, 0x52008);
    b.vote52000 = rd(b, kWinGcc, 0x52000);
    pw_text_start(&t, text, sizeof text);
    pw_text_str(&t, "[wifi] clocks");
    pw_text_kx(&t, "v52008", b.vote52008);
    pw_text_kx(&t, "v52000", b.vote52000);
    pw_text_kx(&t, "halts", b.halts);
    line(b, text);
    // A branch with hardware gating may read CLK_OFF while idle; the others must run (the pipe clock waits for the PHY).
    uint32_t mustRun = 0;
    for (unsigned i = 0; i < kBranchCount; ++i)
        if (!kBranches[i].hwGated && !pw_streq(kBranches[i].name, "pcie_0_pipe")) mustRun |= 1u << i;
    if ((b.vote52008 & kVote52008Bits) != kVote52008Bits || (b.vote52000 & kVote52000Bits) != kVote52000Bits)
        return failed(b, kStepClocks, kErrBranch, "a branch vote did not stick");
    if (!waitClear(b, kWinGcc, kAuxRcg, 1u, 100, 10) || !waitClear(b, kWinGcc, kRchngRcg, 1u, 100, 10))
        return failed(b, kStepClocks, kErrRcg, "RCG update did not finish");
    if (b.halts & mustRun) return failed(b, kStepClocks, kErrBranch, "a branch did not start");
    if ((rc = done(b, kStepClocks))) return rc;

    // The controller's and the PHY's block resets.
    //
    // N191: as a pair, not one after the other. The devicetree lists both under a single `resets`, and mainline's group for this
    // controller (qcom_pcie_init_2_9_0) drives that array with reset_control_assert() and reset_control_deassert() on the whole
    // array at once: both asserted together, 2 ms held, both released together, 2 ms - "delay periods before and after reset
    // deassert are working values from downstream Codeaurora kernel". This driver had always walked the two in a loop instead,
    // one millisecond each, which means the core was released and clocked for two milliseconds before the PHY's block was even
    // asserted, and the PHY came out of reset into a block that had already moved on. Every build up to N190 did that.
    const uint32_t resets[2] = {kBcrPcie0, kBcrPcie0Phy};
    for (uint32_t bcr : resets) setBits(b, kWinGcc, bcr, 1u);
    b.hw->udelay(b.hw->ctx, 2000);
    for (uint32_t bcr : resets) clearBits(b, kWinGcc, bcr, 1u);
    b.hw->udelay(b.hw->ctx, 2000);
    b.rstPair = (rd(b, kWinGcc, kBcrPcie0) & 1u) | ((rd(b, kWinGcc, kBcrPcie0Phy) & 1u) << 1);
    // The three resets the vendor's node lists besides that pair, and never touches: pcie_0_link_down_reset holds the link
    // state machine itself, so a block left in it reads exactly like this one does - clocked, powered, and unreachable, with the
    // LTSSM parked in detect and no error anywhere. Zero is deasserted, so this can only help; the value is published because
    // whether it was ever asserted is the question.
    clearBits(b, kWinGcc, kBcrPcie0LinkDown, 1u);
    clearBits(b, kWinGcc, kBcrPcie0NocsrComPhy, 1u);
    clearBits(b, kWinGcc, kBcrPcie0PhyNocsrComPhy, 1u);
    // And the PHY's own block, which none of the five above reaches: the whole-PHY reset, its config AHB gate, and the analog
    // common (COM) block. Only the COM one is pulsed again later, the way the vendor does it; here all three are read first,
    // because a value of 1 says the PHY has been sitting in that reset since before this kernel started - which would explain a
    // PHY that takes every configuration write and never reports ready.
    b.phyBcrBlk = rd(b, kWinGcc, kBcrPciePhy);
    b.phyBcrCfgAhb = rd(b, kWinGcc, kBcrPciePhyCfgAhb);
    b.phyBcrCom = rd(b, kWinGcc, kBcrPciePhyCom);
    clearBits(b, kWinGcc, kBcrPciePhy, 1u);
    clearBits(b, kWinGcc, kBcrPciePhyCfgAhb, 1u);
    clearBits(b, kWinGcc, kBcrPciePhyCom, 1u);
    b.hw->udelay(b.hw->ctx, 1000);
    pw_text_start(&t, text, sizeof text);
    pw_text_str(&t, "[wifi] phy bcr");
    pw_text_kx(&t, "blk", b.phyBcrBlk);
    pw_text_kx(&t, "ahb", b.phyBcrCfgAhb);
    pw_text_kx(&t, "com", b.phyBcrCom);
    pw_text_kx(&t, "rst", b.rstPair);
    line(b, text);
    b.rstLinkDown = rd(b, kWinGcc, kBcrPcie0LinkDown) & 1u;
    rc = done(b, kStepResets);
    if (rc) {letGo(b); return rc;}

    // Cesta's link state machine, once the block is clocked and out of reset (the vendor loads it in probe; here it is
    // the last thing before the caller releases PERST#). Three writes, exactly as pci-msm-drv.ko does them: the sequence,
    // the branch words, then bit 0 of the start register — read, set, write, read back. Nothing polls it: the link step's
    // LTSSM says whether it took, and a state machine that was never started reads detect for the whole second.
    if (b.opt.cesta) {
        for (unsigned i = 0; i < kSmSeqCount; ++i) wr(b, kWinSm, 4u * i, kSmSeq[i]);
        for (unsigned i = 0; i < kSmBranchCount; ++i) wr(b, kWinSm, kSmBranchOffset + 4u * i, kSmBranchSeq[i]);
        // N455: the three words the vendor's pcie_sm_regs override names. Its help text calls them the power control and
        // mask registers and the numbers on this phone's own command line are 0x1040, 0x1048 and 0x3000 with 1 as the
        // value; nothing here had ever written them, and two of them read zero. Set bit 0 of each and read it back.
        if (b.opt.smPwr && b.opt.cesta) {
            static const uint32_t pwr[3] = { 0x1040u, 0x1048u, 0x3000u };
            PwText c;
            char ctext[72];
            pw_text_start(&c, ctext, sizeof ctext);
            pw_text_str(&c, "PW smpwr");
            for (unsigned i = 0; i < 3; ++i) {
                const uint32_t was = rd(b, kWinSm, pwr[i]);
                wr(b, kWinSm, pwr[i], was | 1u);
                pw_text_char(&c, ' ');
                pw_text_hex(&c, was);
                pw_text_char(&c, '/');
                pw_text_hex(&c, rd(b, kWinSm, pwr[i]));
            }
            boot_progress_log(ctext);
        }
        const uint32_t before = rd(b, kWinSm, kSmStartOffset);
        // Loaded but deliberately left stopped. No build has ever seen the sequencer's start bit do anything for the link, and the
        // one cold-boot bring-up of this controller that reaches L0 does not touch this block at all. A hardware sequencer of the
        // power-up sequence running underneath software that drives PERST# and the LTSSM by hand can hold the link state machine
        // exactly where this one sits - at detect, with every register that should say so reading the value software wrote.
        // N137: the start bit is raised, not cleared. Every build so far loaded the sequencer's thirteen words and then held it
        // stopped, on the reading that a hardware sequencer driving PERST#/LTSSM underneath software could hold the link state
        // machine at detect. The vendor's own driver raises this bit in probe and leaves it raised, and N136 settled the two things
        // that were being blamed instead: the wrapper now serves the endpoint's clock request for the whole attempt (0x2c48 reads
        // 0x80000009 all the way through) and the endpoint still gets two real PERST# edges over that served clock - neither moved
        // the state machine off detect.active. What is left of the vendor's bring-up that this driver does not do is this bit.
        wr(b, kWinSm, kSmStartOffset, before | kSmStartBit);
        const uint32_t after = rd(b, kWinSm, kSmStartOffset);
        b.smStart = before;
        b.smStarted = after;
        pw_text_start(&t, text, sizeof text);
        pw_text_str(&t, "[wifi] cesta sm");
        pw_text_kx(&t, "start_before", before);
        pw_text_kx(&t, "start_after", after);
        pw_text_kd(&t, "seq", int64_t(kSmSeqCount));
        line(b, text);
        // Also into the console log: whether the sequencer's start bit stuck is the one thing that decides if the link step
        // has any chance, and it is read here long before the screen is free of the log.
        {
            PwText c;
            char ctext[56];
            pw_text_start(&c, ctext, sizeof ctext);
            pw_text_str(&c, "PW sm=");
            pw_text_hex(&c, before);
            pw_text_char(&c, '/');
            pw_text_hex(&c, after);
            boot_progress_log(ctext);
        }
    } else {
        boot_progress_log("PW cesta off: sequencer neither loaded nor started");
    }
    if ((rc = done(b, kStepCestaSm))) {letGo(b); return rc;}
    letGo(b);
    return rc;
}

// ---- stage 3: the link ----
namespace {
// Polls both link-state registers for `ms`, folding the peaks into b, and reports whether either says L0. Shared by the real
// wait and by the sweeps that try one input at a time after it fails.
// Reads PARF's LTSSM state field for `us` microseconds with no sleeping to speak of, and returns every value it saw ORed
// together. A parked machine yields 0; a stepping one cannot, because detect.quiet (0) and detect.active (1) alternate every
// 12 ms, and one of those samples is enough to set bit 1 for ever.
uint32_t ltssmSweep(Bringup &b, uint32_t us)
{
    uint32_t seen = 0;
    for (uint32_t waited = 0; waited < us; waited += 50) {
        seen |= rd(b, kWinParf, parf::kLtssm) & parf::kLtssmStateMask;
        b.hw->udelay(b.hw->ctx, 50);
    }
    return seen;
}

// N150: twenty milliseconds of the state field, sampled every fifty microseconds, folded into one word:
// bits 5:0 the states seen, bits 15:8 the number of changes between samples, bits 23:16 how many samples were not zero.
// The mask alone cannot tell a port that cycles through detect from one that is parked in it; the change count can.
uint32_t ltssmWindow(Bringup &b)
{
    uint32_t mask = 0, changes = 0, nonzero = 0, last = 0xff;
    for (unsigned i = 0; i < 400; ++i) {
        const uint32_t st = rd(b, kWinParf, parf::kLtssm) & parf::kLtssmStateMask;
        mask |= st;
        if (st) ++nonzero;
        if (last != 0xff && st != last) ++changes;
        last = st;
        b.hw->udelay(b.hw->ctx, 50);
    }
    b.winMask = mask;
    b.winChanges = changes;
    b.winNonzero = nonzero;
    return mask;
}

// One type 0 configuration read to bus 1 through the outbound window: the vendor/device word at offset 0. Nothing is written to
// the endpoint and a link that is down answers all ones, so this is the only reading in the sequence that the card itself has to
// produce. 0x0001xxxx is the retry status a device presents before it is ready.
uint32_t cfgProbeBus1(Bringup &b)
{
    wr(b, kWinAtu, atu::kLowerBase, uint32_t(kConfig));
    wr(b, kWinAtu, atu::kUpperBase, uint32_t(kConfig >> 32));
    wr(b, kWinAtu, atu::kLimit, uint32_t(kConfig + 0xfffff));
    wr(b, kWinAtu, atu::kUpperLimit, uint32_t((kConfig + 0xfffff) >> 32));
    wr(b, kWinAtu, atu::kLowerTarget, 1u << 24);
    wr(b, kWinAtu, atu::kUpperTarget, 0);
    wr(b, kWinAtu, atu::kCtrl1, atu::kTypeCfg0);
    wr(b, kWinAtu, atu::kCtrl2, atu::kEnable);
    for (unsigned i = 0; i < 5 && !(rd(b, kWinAtu, atu::kCtrl2) & atu::kEnable); ++i) b.hw->udelay(b.hw->ctx, 10);
    uint32_t value = 0xffffffffu;
    for (unsigned i = 0; i < 20; ++i) {
        value = rd(b, kWinCfg, 0);
        if (value != 0xffffffffu && (value & 0xffffu) != 0x0001u) break;
        b.hw->msleep(b.hw->ctx, 20);
    }
    return value;
}

// Restarts the state machine from a stop: the run gate down, a millisecond, the gate up. Used by each candidate below so they all
// start from the same place.
// N194: one writer for the wrapper's clock-request word, so that a build can be told to write nothing at all to it.
void cestaWr(Bringup &b, uint32_t value)
{
    if (b.opt.cesta == 2) return;
    wr(b, kWinParf, parf::kCestaConfig, value);
    gCestaWrote = int32_t(value);
}

void restartLtssm(Bringup &b)
{
    // N194: enable, never disable. The one open-source bring-up of this chip that has Wi-Fi working on a real device writes this
    // word exactly once in its whole sequence - PARF_LTSSM |= 1 << 8 - and never takes the enable back down (UniXNU-sheng,
    // package/WifiProbe.cpp, f[kParfLtssm / 4] |= 1u << 8). This driver has always written 0 first: for one millisecond the port's
    // state machine is closed again under a PHY that is already running, which is not something a working sequence ever does.
    /* N738: re-arm the PHY's reference-clock select (Android's 0x1019) immediately before every LTSSM restart. */
    wr(b, kWinParf, parf::kPhyRefclk, 0x1019u);
    ++gRefArmCount;
    gRefArmRead = int32_t(rd(b, kWinParf, parf::kPhyRefclk));
    setBits(b, kWinParf, parf::kLtssm, parf::kLtssmEnable);
    b.hw->udelay(b.hw->ctx, 1000);
}

bool pollLink(Bringup &b, uint32_t ms, uint32_t *stateOut, uint32_t *esOut)
{
    /* N740: arm the PHY's reference-clock select (Android's 0x1019) right before the state machine is enabled and polled. */
    wr(b, kWinParf, parf::kPhyRefclk, 0x1019u);
    ++gRefArmCount;
    gRefArmRead = int32_t(rd(b, kWinParf, parf::kPhyRefclk));
    const uint64_t start = b.hw->now_ms(b.hw->ctx);
    uint32_t state = 0, es = 0;
    for (;;) {
        b.parfLtssm = rd(b, kWinParf, parf::kLtssm);
        b.elbi = rd(b, kWinDbi, elbi::kStatus);
        state = b.parfLtssm & parf::kLtssmStateMask;
        es = (b.elbi >> elbi::kLtssmShift) & elbi::kLtssmMask;
        if (state > b.ltssmMax) b.ltssmMax = state;
        if (es > b.elbiLtssmMax) b.elbiLtssmMax = es;
        ++b.linkPolls;
        if (stateOut) *stateOut = state;
        if (esOut) *esOut = es;
        if (state == parf::kLtssmStateL0 || es == elbi::kLtssmL0) return true;
        if (uint32_t(b.hw->now_ms(b.hw->ctx) - start) >= ms) return false;
        b.hw->msleep(b.hw->ctx, 1);
    }
}

/* N788: the endpoint drops its link while the firmware is being sourced, so nothing at BAR0 answers any more. Poll the state
 * machine for a while and report whether the link came back. */
int relinkIdle(Bringup &b)
{
    if (dbiLinkStatusWord(b) & (1u << 29)) return 1;
    wr(b, kWinParf, parf::kLtssm, rd(b, kWinParf, parf::kLtssm) | parf::kLtssmEnable);
    for (unsigned i = 0; i < 20; ++i) {
        if (pollLink(b, 100, nullptr, nullptr)) return 1;
    }
    return 0;
}
}  // namespace


int relinkUp(Bringup &b) {return relinkIdle(b);}

int linkUp(Bringup &b)
{
    int rc = powerOn(b);
    if (rc) return rc;
    char text[160];
    PwText t;

    // The first access to the wrapper and the PHY since the boot loaders (a read of a block that is not clocked stalls the bus).
    guard(b, "parf");

    // The SM8550 model of the wrapper (mainline pcie-qcom ops 1_9_0, the same offsets in pci-msm): root complex, the PHY out of its
    // test power-down, where the DBI and the iATU are, the slave address space, then the power-management bits.
    // N481: cesta=9 writes nothing at all. It reads one word back from the wrapper, puts the value on the panel and stops.
    // N480 proved the thread reaches its stop point after a write and the phone resets anyway; if a plain read of the same block
    // behaves the same way, the block is not reachable while the chip is awake - a clock or power question, not a register one -
    // and if the read comes back as a sane word, it is the write path the hardware objects to.
    if (b.opt.cesta == 9) {
        pagani_wifi_parf[0] = rd(b, kWinParf, parf::kDeviceType);
        return failed(b, kStepParf, kErrStopped, "stop point: read only");
    }
    wr(b, kWinParf, parf::kDeviceType, parf::kDeviceTypeRc);
    // N480: cesta=8 ends the run right after this first write to the wrapper - the very first thing this driver does to the
    // block. Power-on is proven harmless on its own (N476), so if the phone still resets here, the block cannot be reached at
    // all while the chip is awake, and the question becomes why its clock or its power disappeared, not which word was written.
    if (b.opt.cesta == 8) return failed(b, kStepParf, kErrStopped, "stop point: first PARF write only");
    // N175: the vendor writes this word outright rather than clearing one bit of it: msm_pcie_enable_link's first PARF access is
    // 0x40 <- 0x900 (bits 11 and 8, PHY_TEST_PWR_DOWN already clear). A read-modify-write keeps whatever the boot left in the other
    // bits, which for a word the vendor always writes whole is a difference this driver cannot see and the hardware can.
    // N188: the vendor writes this word whole. msm_pcie_enable_link's first PARF access is 0x40 <- 0x900 (bits 11 and 8; the test
    // power-down bit already clear). N175 made this change together with four others and the phone reset - which turned out to be the
    // PHY power domain coming up too early in the boot, now fixed by pagani-wifi-delay, so the vendor's literals were never actually
    // tested. This build tests them with a stable domain.
    // N479: cesta=7 writes every other word in this block and leaves this one alone. The block as a whole resets the phone now
    // that the 32 kHz clock has woken the chip, and this is its only electrically active write - it is what takes the PHY out of
    // test power-down. Either the reset is this write, or it is one of the plain words below and the PHY bit is innocent.
    if (b.opt.cesta != 7) wr(b, kWinParf, parf::kPhyCtrl, 0x00000900u);
    wr(b, kWinParf, parf::kDbiBase, uint32_t(kDbi));
    wr(b, kWinParf, parf::kDbiBaseHi, uint32_t(kDbi >> 32));
    wr(b, kWinParf, parf::kAtuBase, uint32_t(kAtu));
    wr(b, kWinParf, parf::kAtuBaseHi, uint32_t(kAtu >> 32));
    wr(b, kWinParf, parf::kSlvAddrSpace, 0);
    wr(b, kWinParf, parf::kSlvAddrSpaceHi, 0x80000000u);
    // These three are qcom_pcie_post_init_2_9_0's own writes, in its order. The clock/reset control
    // one is the important one: written as BYPASS alone, PARF's master AXI and AHB clocks stay gated.
    wr(b, kWinParf, parf::kMhiClockResetCtrl, parf::kMhiClockResetRc);
    wr(b, kWinParf, parf::kSysCtrl, parf::kSysCtrlRc);
    wr(b, kWinParf, parf::kQ2aFlush, 0);
    // Mask everything the controller can raise, as msm_pcie_enable_link does before it starts the link: no handler is
    // installed here, so an unmasked link event is an interrupt nobody clears.
    wr(b, kWinParf, parf::kIntAllMask, parf::kIntAllMaskRc);
    // N191: the one word in this block the vendor writes and this driver only ever edited. msm_pcie_enable_link's second MMIO
    // access is `0x20 <- 0`, whole; here it has always been "clear bit 5 of whatever was there", so any other bit the bootloader
    // left in the power-control word has survived every build. Read it before and after, and read the state word beside it, so
    // the next build either knows the rest of the word was already zero or knows exactly which bits are not.
    b.pmCtrlBefore = rd(b, kWinParf, parf::kPmCtrl);
    clearBits(b, kWinParf, parf::kPmCtrl, 1u << 5);
    b.pmCtrlAfter = rd(b, kWinParf, parf::kPmCtrl);
    b.pmStts = rd(b, kWinParf, parf::kPmStts);
    // msm_pcie_parf_cesta_config: the clock-request handshake, which is the one wrapper setting the model above lacks.
    // The endpoint holds CLKREQ# low, which is it asking for its reference clock. The vendor's Android build answers that with
    // 0x80000009 - bit 0 (CESTA_CLKREQ_SEL) and bit 3 - but it can only do so because cnss2 has already wired the RSC end of the
    // handshake before the root complex is powered up. Nothing in this kernel talks to the RSC, so selecting CESTA here leaves the
    // endpoint's request with nobody to answer it and its reference clock never switched on: the endpoint then waits for a clock it
    // has asked for, which is exactly what the pads show - CLKREQ# held low, and nothing on the link moving. The K90 bring-up, which
    // also brings this controller up from a cold boot with no cnss2, clears bit 0 and lets the TCSR gate drive the clock instead.
    // N136: bit 0 stays raised. N135 raised it only after the link had already failed, and the one measurement that came back
    // moved for the first time in this whole series - the endpoint-side LTSSM peak went from 0 to 1 (mx=0 -> mx=1) - which says the
    // wrapper started taking the endpoint's clock request, but only once the single PERST# edge of that boot was already spent. The
    // vendor's word is 0x80000009 and bit 0 is exactly the part of it this driver has always stripped; that strip is what is being
    // undone here, so the endpoint is served its reference clock from the moment the wrapper exists, through the whole PHY sequence
    // and through the PERST# release instead of after it.
    // N163: with the sequencer left alone (pagani-wifi-cesta), the wrapper's clock-request override follows the only cold-boot
    // bring-up of this silicon that reaches L0: the sequencer's own bit 0 cleared, bit 3 (the endpoint's request) kept.
    // N194: pagani-wifi-cesta=2 leaves this word exactly as the boot left it, which is what the port that works on this chip does -
    // it never writes 0x2c48 in its whole bring-up. Settings 0 and 1 both write it (clear bit 0, or raise the mask), so neither has
    // ever tested "the boot's own value is already right".
    // N466: Android with the link in L0 reads this word as 0x80000009 - bit 31 raised and the low byte 0x9, so the
    // clock-request bit this driver has always stripped is SET on a working port. The paragraph above records exactly what
    // stripping it costs: the wrapper stops taking the endpoint's clock request, the reference clock the endpoint keeps asking
    // for never arrives, it never runs receiver detection, and the LTSSM sits in detect. Option 3 writes Android's whole word.
    if (b.opt.cesta == 3) wr(b, kWinParf, parf::kCestaConfig, 0x80000009u);
    else if (b.opt.cesta == 2) { }
    else if (b.opt.cesta) {
        /* N749: K90's working write: CESTA_CLKREQ_SEL off (bit 0 cleared), bit 3 left as it is. */
        clearBits(b, kWinParf, parf::kCestaConfig, 1u);
    }
    else wr(b, kWinParf, parf::kCestaConfig, rd(b, kWinParf, parf::kCestaConfig) & ~1u);
    // PARF 0x2c4 is left completely alone until the very end of this sequence. The trace does raise it to 0x169 at the same instant
    // the PHY leaves test power-down, but 0x168 - the word the link runs with - already carries every bit that 0x169 adds except bit 0,
    // so the earlier write buys nothing and would sit in front of every DBI access below, where a state bit the port does not want
    // could stall the bus.
    b.clkreqCtl = rd(b, kWinParf, parf::kCestaConfig);
    b.mhiClk = rd(b, kWinParf, parf::kMhiClockResetCtrl);
    b.sysCtrl = rd(b, kWinParf, parf::kSysCtrl);
    if ((rc = done(b, kStepParf))) return rc;
    // N478: a stop point for the bisect, chosen by the cesta digit so the 1000-byte command line does not grow. With the
    // 32 kHz clock finally running the full link step resets the phone, and it does so even when no PHY read is allowed, so
    // the trigger is either the PHY block's own writes or something after them. cesta=5 ends the run here, with the whole
    // PARF block already written, and answers whether that half is safe on a chip that is now awake.
    if (b.opt.cesta == 5 || b.opt.cesta == 7) return failed(b, kStepParf, kErrStopped, "stop point: PARF written, no PHY access");

    /* N635: the two groups of writes the Xiaomi 15 loader (dada) makes between its wrapper setup and the state-machine
     * enable, and that no build of this driver has ever made.
     *
     *   0xf166004 bit 1, then 0xf166000 [9:0] = 0x200   the PHY's reference clock domain. This is not the pad buffer at
     *                                                  0x0f204008 that N549/N550 fought over - it is a second, separate
     *                                                  TCSR block, and a PHY whose reference never leaves that domain
     *                                                  cannot leave Detect however right the wrapper is.
     *   0x2c48 |= 9                                     the wrapper word between the two: on this board it has only
     *                                                  ever been read (`0x2c48` in the boot log), never written, and it
     *                                                  is the one offset in the whole PARF block this driver's table
     *                                                  does not carry.
     *
     * The order is the loader's: reference domain, then the wrapper word, then the enable below. pagani-wifi-tcsr=0
     * leaves both out.
     */
    if (b.opt.tcsr2) {
        rd(b, kWinTcsr2, 0x000);
        setBits(b, kWinTcsr2, 0x004, 0x00000002u);
        wr(b, kWinTcsr2, 0x000, (rd(b, kWinTcsr2, 0x000) & ~0x3ffu) | 0x200u);
        setBits(b, kWinParf, 0x2c48u, 0x00000009u);
        b.hw->udelay(b.hw->ctx, 100);
    }

    // The running devicetree's qcom,phy-sequence, written the way the vendor's own working enable writes it. That sequence was
    // traced on this phone in Android (every MMIO word of one disable/enable cycle, values included) and it is 129 writes: one
    // 0x440 = 0 about a hundred milliseconds earlier, in the power step before PERST# is even released, then the 128 entries of
    // this table in order, starting with the 0x440 = 3 they open with and ending with 0x400 = 0 and 0x444 = 3. Nothing writes
    // 0x440 again afterwards, and the PHY then reads 0x414 = 0x41 and, a millisecond later, 0x86 - bit 6 clear, ready.
    //
    // This build used to split the table and put a 0x440 = 0 between the halves, on the reading that 0x440 = 0 is what powers the
    // PHY up. The trace says that is backwards: with 0x440 left at 0 the PHY reads 0x40 for ever, bit 6 set, which is exactly the
    // state this board has been stuck in. So the power-up write goes first, on its own, and the table is then written whole.
    // No test-power-down write and no settling wait here any more. The table's own first entry is 0x440 = 3, and the one
    // cold-boot bring-up of this silicon that is known to reach L0 writes that table and nothing else - no 0x440 = 0 before it and
    // no gap. The 110 ms wait tried on the vendor trace's gap measured exactly nothing (mx stayed 0), so both are gone.
    // N223: the vendor writes fourteen PARF words *before* the PHY sequence, and this driver wrote only one of them
    // (0x1a8, and after the PHY instead of before it). Captured live from msm_pcie_enable_link on this phone, in order and
    // as literal whole words: 0x1000=4, 0x20=0, 0x40=0x900, 0x0=0x365e, 0x174=0x13, 0x22c=0 then 0x7f80d202,
    // 0x350=0x40000000, 0x354=0, 0x634=0x40001000, 0x638=0, 0x358=0, 0x35c=0x80000000, 0x1a8=0x80000014.
    // Seven of those words (0x174, 0x22c x2, 0x350, 0x354, 0x634, 0x638) had never been written by any build of this
    // driver. The block sits in front of the PHY on the working machine, so it sits in front of it here too.
    {
        static const struct {uint16_t parf; uint32_t val;} kParfHead[] = {
            {0x1000, 0x00000004u}, {0x0020, 0x00000000u}, {0x0040, 0x00000900u}, {0x0000, 0x0000365eu},
            {0x0174, 0x00000013u}, {0x022c, 0x00000000u}, {0x022c, 0x7f80d202u}, {0x0350, 0x40000000u},
            {0x0354, 0x00000000u}, {0x0634, 0x40001000u}, {0x0638, 0x00000000u}, {0x0358, 0x00000000u},
            {0x035c, 0x80000000u}, {0x01a8, 0x80000014u},
        };
        for (unsigned i = 0; i < sizeof kParfHead / sizeof kParfHead[0]; ++i)
            wr(b, kWinParf, kParfHead[i].parf, kParfHead[i].val);
    }
    // N474: the one thing never tried is not writing this table at all. Every build so far reprograms the whole PHY from the device
    // tree's qcom,phy-sequence before touching anything else; the K90 bring-up on this same silicon lets an earlier stage own the PHY
    // and its kernel only starts and polls it. If the boot chain already left this PHY configured, rewriting the table re-runs every
    // divider and driver setting underneath a block that is already running - and a PHY can end up reporting PLL locked and pipe
    // running while its analog output is no longer what the working system had. Under cesta=3 the table is skipped, everything else
    // in this stage still runs, and PCS_STATUS1 is on the board: a PHY that then never comes ready never needed us to leave it alone.
    if (b.opt.cesta != 3)
        for (unsigned i = 0; i < phy::kSequenceCount; ++i) wr(b, kWinPhy, phy::kSequence[i].offset, phy::kSequence[i].value);
    // N160: the whole table read back. The sequence is the vendor's own, but whether this PHY *took* it has only ever been
    // checked on two words (0x164 and the status word). A PHY whose configuration silently did not land looks exactly like this
    // board: status ready, pipe clock running, and a transmitter that never presents a common mode the endpoint's receiver
    // detection can see. Offsets the table writes twice are skipped - only the last value is the one that has to stand there.
    {
        unsigned bad = 0;
        uint32_t off = 0, want = 0, got = 0;
        // N475: the PHY-sequence skip now answers to cesta=4. N474's run of it reset the phone, and the sequence itself
        // is not in question - only whether the endpoint can be reached at all.
        if (b.opt.cesta == 4 || b.opt.phyBlind) {
            b.phyBad = 0; b.phyBadOffset = 0; b.phyBadWant = 0; b.phyBadGot = 0;
            for (unsigned i = 0; i < 7; ++i) pagani_wifi_phy[i] = -1;
            goto phyreadbackdone;
        }
        for (unsigned i = 0; i < phy::kSequenceCount; ++i) {
            bool last = true;
            for (unsigned j = i + 1; j < phy::kSequenceCount; ++j)
                if (phy::kSequence[j].offset == phy::kSequence[i].offset) {last = false; break;}
            if (!last) continue;
            const uint32_t now = rd(b, kWinPhy, phy::kSequence[i].offset);
            if (now == phy::kSequence[i].value) continue;
            if (!bad) {off = phy::kSequence[i].offset; want = phy::kSequence[i].value; got = now;}
            ++bad;
        }
        b.phyBad = bad;
        b.phyBadOffset = off;
        b.phyBadWant = want;
        b.phyBadGot = got;
        // N505: on the panel. A PHY that silently refused its configuration and one that took it look identical from PARF,
        // and this number is the only thing that separates them.
        pagani_wifi_phy[0] = int32_t(bad);
        pagani_wifi_phy[1] = int32_t(off);
        pagani_wifi_phy[2] = int32_t(want);
        pagani_wifi_phy[3] = int32_t(got);
        // N523: these two are deliberately not read here. N522 read PCS_STATUS1 and 0x440 at this exact point - the sequence has
        // just been written, the pipe mux has not been switched yet - and the phone reset. Every earlier build read them further
        // down, after the pipe mux and the vote, which is where they are read now; the panel takes those values instead.
        pagani_wifi_phy[4] = 0;
        pagani_wifi_phy[5] = 0;
        pagani_wifi_phy[6] = 0;
        pw_text_start(&t, text, sizeof text);
        pw_text_str(&t, "[wifi] phy readback bad=");
        pw_text_udec(&t, bad);
        pw_text_kx(&t, " off", off);
        pw_text_kx(&t, " want", want);
        pw_text_kx(&t, " got", got);
        line(b, text);
    phyreadbackdone:;
    }
    // The order the K90 bring-up uses - it reaches L0 on this same silicon, and it is the one ordering difference left between the two
    // drivers: the whole table first, then the pipe mux, then the pipe branch vote, then PHY_SW_RESET = 0 and START_CONTROL = 3 once
    // more. The branch is fed by the PHY's own pipe output, so voting it in (which this driver did, in the clock step, long before the
    // PHY was ever started) leaves the gate enabled with a dead source - the one state a clock gate does not recover from on its own.
    wr(b, kWinGcc, kPipeMux, (rd(b, kWinGcc, kPipeMux) & ~3u) | kPipeMuxPhy);
    setVote(b, 0x52008, kVote52008Pipe);
    /* N719: Android's working link has PHY 0x418=0x50, 0x41c=0x02, 0x420=0x3d, 0x424=0x00; write the same four words here
     * and let page 4 show what the block makes of them. */
    wr(b, kWinPhy, 0x418u, 0x50u);
    wr(b, kWinPhy, 0x41cu, 0x02u);
    wr(b, kWinPhy, 0x420u, 0x3du);
    wr(b, kWinPhy, 0x424u, 0x00u);
    // N170: the vendor's power-up of the PHY's reference-clock driver, the one write this sequence has always been missing.
    //
    // The device tree of this very phone says qcom,phy-power-down-offset = <0x440>, and the first entry of its own phy-sequence writes
    // 0x440 = 0x03: bit 0 SW_PWRDN, bit 1 REFCLK_DRV_DSBL. That entry is the "hold the PHY down while it is configured" step, and the
    // vendor driver clears the word afterwards - 0x440 = 0 - as the last act before it polls PHYSTATUS. Every build of this driver
    // copied the sequence and never wrote the clear, so the heartbeat has read pdn = 3 on every boot: the PHY has been configured,
    // clocked, out of reset and reported ready, with its **reference-clock driver disabled** for the whole life of the port. That is
    // the one thing that fits a card which pulls CLKREQ# low (it wants a clock), answers nothing on the bus (it has no clock) and
    // never presents a receiver termination (its PCIe side never comes out of its own start-up).
    //
    // N134 wrote this word after the link attempt and reset the phone, which is why it was written off as untouchable; the vendor
    // writes it here, before PERST# is released and before the LTSSM is enabled, and that is where it goes now.
    b.phyPdn = rd(b, kWinPhy, phy::kPowerDownControl);
    if (b.opt.phyPowerUp) {
        // N514: 7 releases only SW_PWRDN and deliberately leaves REFCLK_DRV_DSBL (bit 1) asserted. N490 wrote exactly this word
        // and was the only build that took the PHY out of power-down without the phone resetting; every build that cleared both
        // bits (N507 onward) survives only as long as nothing touches the wrapper afterwards. If the fault is the PHY trying to
        // drive a reference clock into a network nothing is feeding, keeping bit 1 set should let the rest of the sequence run.
        // N519: with the pad as the source, the output driver cannot be enabled at all - every build that cleared REFCLK_DRV_DSBL
        // reset the phone, whatever the moment. mainline's qcom_pcie_phy_refclk does the opposite of what this board's boot left in
        // 0x4c: it *clears* the pad-source bit and raises SSP_EN, i.e. the PHY derives its reference clock internally. N166 tried
        // that corner and the detect pulses stopped - but in that build the PHY was still held in power-down, so nothing was being
        // clocked to begin with. Now the PLL is known to lock (PCS_STATUS1 read 0x86, the value Android shows with the link up), so
        // the source is switched first and only then is the output driver released.
        if (b.opt.phyPowerUp == 10) wr(b, kWinParf, parf::kPhyRefclk, 0x00011009u);
        wr(b, kWinPhy, phy::kPowerDownControl, (b.opt.phyPowerUp == 7 || b.opt.phyPowerUp == 8 || b.opt.phyPowerUp == 9 || b.opt.phyPowerUp == 12) ? 1u : 0u);
        // N520: 11 releases both bits and then waits before touching anything again. Comparing the two outcomes that differ only in
        // what happened *after* the clear: N507 cleared both bits, slept 5 ms and stopped, and the phone stayed up; N512 cleared the
        // same two bits and touched the wrapper 1.2 ms later, and the phone reset. So the clear is survivable and what follows it
        // is not, at that distance. This build keeps the interval the vendor's own power-up allows itself before it polls PHYSTATUS.
        b.hw->msleep(b.hw->ctx, b.opt.phyPowerUp == 11 ? 50 : 1);
        // N173: the vendor's "one more reset" now actually happens, and in the vendor's place: after the PHY is taken out of
        // power-down and before anything polls PHYSTATUS. N170, N171 and N172 all wrote the clear and all hard-reset the phone
        // within a heartbeat, with bootreason "bootloader" and nothing in pstore. Every one of them then read the PHY window (the
        // ready poll in N170, the heartbeat in N171/N172), so the block answered no AHB transaction once it was out of power-down -
        // which is exactly what a PHY whose common reset has not been pulsed does: the analog side starts, the register block's
        // reset is never re-armed, and every access hangs the AXI port the whole SoC shares.
        setBits(b, kWinGcc, kBcrPciePhyCom, 1u);
        b.hw->msleep(b.hw->ctx, 1);
        clearBits(b, kWinGcc, kBcrPciePhyCom, 1u);
        b.hw->msleep(b.hw->ctx, 2);
    }
    // N172: the two start writes now come *after* the power-up, which is the vendor's order - the port's own sequence is: reset,
    // table, out of power-down, wait for PHYSTATUS, and only then PIPE start. N170/N171 had them the other way round: START_CONTROL
    // was set while SW_PWRDN was still asserted and the PHY then dropped out of power-down underneath a running PIPE. Both builds
    // hard-reset the phone, with bootreason "bootloader" and nothing in pstore - the signature of the AXI slave locking up, i.e. the
    // PHY block being asked for something it cannot answer, not a software fault.
    // N533: the vendor's last act before it polls PHYSTATUS is one more pulse on the PHY's analog common reset - assert for a
    // millisecond, release, and only then poll. Every build of this driver has released that reset with the other block resets
    // and never pulsed it again, so the serdes PLL has never been started from a defined edge: the register block is programmed,
    // the sequence is in, and the block still sits idle. N532 measured exactly that - with the pipe mux on the PHY the state
    // field did not move once in five seconds, while the same build with the mux on XO stepped it to Detect.Active. A controller
    // that steps on XO and freezes on the PHY is a controller whose PIPE clock never arrives, i.e. a PLL that never started.
    setBits(b, kWinGcc, kBcrPciePhyCom, 1u);
    b.hw->msleep(b.hw->ctx, 1);
    clearBits(b, kWinGcc, kBcrPciePhyCom, 1u);
    b.hw->msleep(b.hw->ctx, 10);
    wr(b, kWinPhy, phy::kSwReset, 0);
    wr(b, kWinPhy, phy::kStartControl, phy::kStartBoth);
    if (b.opt.phyStop || b.opt.phyPowerUp == 2) {
        b.hw->msleep(b.hw->ctx, 5);
        return failed(b, kStepPhy, kErrPhy, "0x440 cleared before start, stopped before any further PHY access");
    }
    b.hw->udelay(b.hw->ctx, 1200);
    b.phyPdnAfter = rd(b, kWinPhy, phy::kPowerDownControl);
    // The vendor's last act before it polls PHYSTATUS is one more reset: assert, a millisecond, release (reset framework, so it is
    // not in the MMIO trace). It is the global pcie_phy_com_reset, GCC 0x6f010. This build releases it with the other block resets
    // and reads it back, but does not pulse it here: the two changes that follow are the ones the trace proves, and a PHY whose
    // analog block is reset in the middle of its own configuration would be a third variable. Its state is on the heartbeat.
    b.phyComAfter = rd(b, kWinGcc, kBcrPciePhyCom);
    // PCS_STATUS1's bit 6 stays set until the PHY is up, and coming out of power-down takes milliseconds: the ten this used to
    // allow was the whole budget the powered-down PHY needed to look "ready", so it passed by never having to wait at all.
    const bool ready = waitClear(b, kWinPhy, phy::kPcsStatus1, phy::kPhyStatus, 3000, 1000, &b.phyPolls);
    b.pcsStatus = rd(b, kWinPhy, phy::kPcsStatus1);
    // N516: the first PHY read in any build that had the PHY out of power-down with REFCLK_DRV_DSBL left asserted - the only
    // configuration that has not reset the phone. N505 read PCS_STATUS1 as 0x41 with the block still held down; if bit 6 has now
    // fallen, the PLL locked, the reference clock really does reach the PHY, and the remaining fault is on the endpoint side of the
    // link. If it is still set, the clock reaches TCSR but not the PHY's PLL, and the pad routing is where to look next.
    if (b.opt.phyPowerUp == 8) return failed(b, kStepPhy, kErrStopped, "PHY PCS status read after power-up, stopped");
    // N170: phyPdn keeps the word the sequence left (3) rather than the one this driver then wrote, so the heartbeat shows the pair.
    if (!b.opt.phyPowerUp) b.phyPdn = rd(b, kWinPhy, phy::kPowerDownControl);
    const uint32_t pipe = rd(b, kWinGcc, kBranches[branchIndex("pcie_0_pipe")].haltReg);
    b.pipeCbcr = pipe;
    b.cbcrAuxReady = rd(b, kWinGcc, 0x6b044);
    b.cbcrRchngReady = rd(b, kWinGcc, 0x6b064);
    b.cbcrPipeReady = pipe;
    b.phyStart = rd(b, kWinPhy, phy::kStartControl);
    pw_text_start(&t, text, sizeof text);
    pw_text_str(&t, "[wifi] phy");
    pw_text_kx(&t, "pcs_status1", b.pcsStatus);
    pw_text_kd(&t, "polls", b.phyPolls);
    pw_text_kx(&t, "pipe_cbcr", pipe);
    line(b, text);
    // A PHY that never comes ready is a reading, not a reason to stop: the link attempt below is harmless either way, and its
    // LTSSM result says whether the analog side came up far enough to detect a receiver.
    if (!ready) boot_progress_log("PW phy slow");
    // N166: arm the controller's reference clock before anything is asked of the endpoint. mainline's qcom_pcie_init clears the
    // pad-source bit (this board drives no pad into the PHY) and raises SSP_EN, then sleeps a millisecond for clock acquisition -
    // the same three lines, in the same place in the sequence: after the PHY is up, before the card's enable and PERST#.
    // N199: 0x4c has two bits that matter and only two of the four combinations have ever been on this phone. The boot leaves
    // 0x1019 - USE_PAD set, SSP_EN clear - and the state machine does emit detect pulses with it, so that corner works but is not
    // enough. N166 tried mainline's corner (USE_PAD clear, SSP_EN set) and the pulses stopped altogether: the word demonstrably
    // moves the PHY. The third corner, USE_PAD kept and SSP_EN raised, has never been tried, and it is the one that would matter
    // if SSP_EN is what turns the PHY's reference-clock output driver on while the source stays on the pad this board feeds.
    b.refclkBefore = rd(b, kWinParf, parf::kPhyRefclk);
    /* N733: Android's working link has 0x1019 in this register - the PHY's reference clock taken from the pad, output driver
     * enabled. Write that exact word on every build. */
    wr(b, kWinParf, parf::kPhyRefclk, 0x1019u);
    b.hw->udelay(b.hw->ctx, 1200);
    b.refclkAfter = rd(b, kWinParf, parf::kPhyRefclk);
    // N509: N507 proved the power-up itself is safe and N508 proved the run dies somewhere after it. This stop sits between
    // the two: the PHY is out of power-down and started, and the very next thing done is one PARF read. If the phone stays
    // up, the reference-clock path is answerable with the PHY powered and the fault is further down (SID / PERST / LTSSM);
    // if it resets here, a powered PHY is what makes PARF stop answering.
    if (b.opt.phyPowerUp == 3) return failed(b, kStepPhy, kErrStopped, "refclk read, stopped");
    if ((rc = done(b, kStepPhy))) return rc;
    // N494: the N490 write is gone. It wrote 0x440 = 1 on the reading that bit 1 was the reference-clock driver being disabled,
    // but the bits are the other way round: bit 0 is SW_PWRDN and bit 1 is REFCLK_DRV_DSBL, so 1 re-asserted power-down on the
    // PHY kept 0x440 = 3 means "held down while being configured", and it was the only build to leave the PHY that way after the
    // sequence - and the only one whose LTSSM stopped reaching Detect.Active (mx went 1 to 0 and stayed there through N491-N493).

    // N478: the second stop point - cesta=6 ends the run once the PHY sequence is written and read back.
    if (b.opt.cesta == 6) return failed(b, kStepPhy, kErrStopped, "stop point: PHY written, no SID");

    // The card's enable, raised now that the root complex is whole and the PHY is out of reset. Fifty milliseconds is the chip's
    // own PMU power-up time and is what pwrseq-qcom-wcn and the K90 bring-up both wait for; PERST# is released later in this
    // stage, after the root port's header is written, which is the same order those two use.
    {
        const Pin &en = pin("wlan_en");
        // N152: the chip's BT_EN high before its own enable. Android's Bluetooth stack is what raises it, and on the one
        // bring-up of this chip that reaches L0 it goes high here, one step before the card's enable, after which the WLAN
        // half always runs with it high.
        b.btEn = b.hw->bt_en ? b.hw->bt_en(b.hw->ctx, 1) : -1;
        setPin(b, en, pinConfig(en.pull, 0, en.driveMa, true), 1);
    b.wlanEnMs = b.hw->now_ms(b.hw->ctx);
        b.hw->msleep(b.hw->ctx, kPmuPowerUpDelayMs + 10 > 50 ? kPmuPowerUpDelayMs + 10 : 50);
    }


    // N524: this table is back where every build before N511 had it. N511 moved it ahead of the pipe mux on the theory that a
    // powered PHY holds the AXI port - but that theory rested on N510, and N510 also cleared 0x440, which Android reads as 3 with
    // the link in L0 and is therefore the *normal* value, not a PHY being held down. So the write that hung the bus was never this
    // table. Every build from N511 on carried the move, and N522/N523 reset with the PHY untouched and nothing else changed, which
    // points straight at it.
    // Which stream the endpoint's requests carry: the hash table of requester IDs (BDF << 16 | stream offset << 8 | next), used once
    // the bypass bit is off. The root port (requester 0) hashes to entry 0 with offset 0, which the zeroed table already says.
    /* N752: K90 never programs SID; leave the table and the bypass bit as the boot left them. */
    b.sidHash = bdfHash(kEndpointRid);
    b.sidCfg = rd(b, kWinParf, parf::kBdfToSidCfg);
    if ((rc = done(b, kStepSid))) return rc;

    // The first access to the controller's own registers, then the link: nothing sleeps between PERST#, the LTSSM and L0.
    guard(b, "dbi");

    // The root port: bus numbers 0/1/1, memory space and bus master, the target link speed (pagani-wifi-gen; Gen3 needs cx/mx at
    // NOM, which nothing here votes).
    /* N747: K90's root_port_setup(), whole, before this driver's own words. */
    wr(b, kWinDbi, 0x8bcu, rd(b, kWinDbi, 0x8bcu) | 1u);
    wr(b, kWinDbi, 0x010u, 4u);
    wr(b, kWinDbi, 0x014u, 0u);
    wr(b, kWinDbi, 0x03cu, (rd(b, kWinDbi, 0x03cu) & 0xffff00ffu) | 0x100u);
    wr(b, kWinDbi, 0x018u, (rd(b, kWinDbi, 0x018u) & 0xff000000u) | 0x00ff0100u);
    wr(b, kWinDbi, 0x004u, rd(b, kWinDbi, 0x004u) | 0x107u);
    wr(b, kWinDbi, 0x010u, 0u);
    wr(b, kWinDbi, 0x008u, (rd(b, kWinDbi, 0x008u) & 0x0000ffffu) | (0x0604u << 16));
    wr(b, kWinDbi, 0x0a0u, (rd(b, kWinDbi, 0x0a0u) & ~0xfu) | 1u);
    wr(b, kWinDbi, 0x8bcu, rd(b, kWinDbi, 0x8bcu) & ~1u);
    wr(b, kWinDbi, dbi::kBusNumbers, 0x00010100u);
    setBits(b, kWinDbi, dbi::kCommand, 0x6u);
    // Link Control: RCB and Common Clock Configuration, and ASPM left off. This is the register every build so far skipped while it
    // reprogrammed everything around it, and a running Android has 0x004b in it - the LTSSM reads bit 6 while it computes its N_FTS,
    // and both ends of this link are clocked from the same reference, so training with the bit clear is training against the wrong
    // assumption. Measured on this phone: Link Control = 0x0008, i.e. the bit was never set.
    wr(b, kWinDbi, dbi::kLinkControlStatus,
       (rd(b, kWinDbi, dbi::kLinkControlStatus) & 0xffff0000u) | dbi::kLinkControlRc);
    // Gen2, which is what a running Android reports for this link (target_link_speed 0x2, current_link_speed 0x2, width 1).
    /* N754: Gen1 for the first attempt, the speed K90's working bring-up caps the link at. */
    wr(b, kWinDbi, dbi::kLinkControl2, (rd(b, kWinDbi, dbi::kLinkControl2) & ~0xfu) | 1u);
    b.rootId = rd(b, kWinDbi, 0);
    // DWC's port link control, read first and then set the way mainline's dw_pcie_setup_rc sets it: bit 0 (DLL_LINK_EN) raised,
    // bit 1 (LINK_DISABLE) cleared. No build of this driver has ever written this register, and its bit 0 is the one thing left
    // that can hold a state machine in detect with every other condition satisfied - PHY ready, pipe clock running, LTSSM enabled
    // and reading back 0x100. The pre-write value goes on the heartbeat so the boot after this one says whether it was already
    // set (then this changes nothing) or clear (then this is the reason).
    // The value read back on the previous boot was 0x30120, and its bits 23:16 are 0x3 - DWC's PortLinkMode field set to *two*
    // lanes. This board only has one wired: a running Android reports current_link_width 1 (link_width_max 2, so the controller
    // supports two, the board only routes one). A root complex told to train two lanes runs receiver detection on the second lane
    // too, finds nothing there, and drops back out of detect-active over and over - which is exactly the mx=1-and-back pattern, and
    // no amount of PHY, clock or power work can fix it. dw_pcie_setup_rc does this same thing: clear the whole mode field and set
    // the count the hardware actually has. Gen2 is kept, because that is what this link runs at today.
    b.portLinkCtrl = rd(b, kWinDbi, dbi::kPortLinkCtrl);
    // N141: the literal a working Android has in this register, read live on this phone over adb with the link up and the card
    // associated: 0x00030120. Bits 23:16 are 3 - DWC's PortLinkMode for *two* lanes - and bit 0 is clear, which settles both of
    // the guesses this driver has been acting on. The N132 build read 0x30120, concluded from "current_link_width 1" that the
    // board only routes one lane, and forced the mode field to 1; the working port says the controller was right the first time,
    // and the PHY's own 128-word sequence programs lane 2 (0x1800/0x1a00 blocks) which a one-lane port would never need. Bit 0 is
    // DLL_LINK_EN and it is *clear* on the working port, so raising it - which N140 does - was never the enable this driver took
    // it for. The whole word goes in as the working system has it, no read-modify-write.
    wr(b, kWinDbi, dbi::kPortLinkCtrl, dbi::kPortLinkCtrlRc);   /* N754: N753's one lane made it worse; back to Android's literal */
    if ((rc = done(b, kStepRootPort))) return rc;

    // PERST# low for at least 100 ms in all; then LTSSM enabled; then PERST# released 100 ms later,
    // which is the order K90's SM8750 bring-up used to reach L0 in 90 ms.
    const uint64_t lowFor = b.hw->now_ms(b.hw->ctx) - b.perstAssertedMs;
    if (lowFor < 100) b.hw->msleep(b.hw->ctx, unsigned(100 - lowFor));
    b.perstLowMs = uint32_t(b.hw->now_ms(b.hw->ctx) - b.perstAssertedMs);
    // T_PVPERL, measured from the right event. PCIe requires PERST# to be held for 100 ms after the card's supplies are valid, and
    // on this board the supplies become valid when the enable rises - not when PERST# was first driven low, which is what the
    // check above measures and which is satisfied by minutes of unrelated work. Released ~50 ms after the enable, a module whose
    // PMU is still starting has nothing to initialise its own PCIe side from, and a module that never initialises presents no
    // receiver termination: the state machine then reaches detect.active (1), never polling (2), and repeats that 12 ms cycle for
    // ever, which is exactly and only what this board does. 150 ms leaves the specification's own margin.
    const uint64_t sinceEnable = b.hw->now_ms(b.hw->ctx) - b.wlanEnMs;
    if (sinceEnable < 150) b.hw->msleep(b.hw->ctx, unsigned(150 - sinceEnable));
    b.enToPerstMs = uint32_t(b.hw->now_ms(b.hw->ctx) - b.wlanEnMs);
    // Two literal writes msm_pcie_enable_link makes just before the enable, with values that come from no table: 0x358 <- 0 and
    // 0x35c <- bit 31 set, the latter read-modify-written and read back. They sit between the link configuration and the enable in
    // the vendor's sequence, so they are repeated here rather than guessed at.
    wr(b, kWinParf, 0x358, 0);
    setBits(b, kWinParf, 0x35c, 1u << 31);
    // N470: PARF 0x2b0 is the clock-request override word, and this driver has never written it on the main path - its only write
    // sits in the post-mortem sweep, after the one link attempt of the boot has already failed. Android, with the link in L0, reads
    // 0x20 there; this build reads 0x10, the reset default. The two differ by exactly one bit in the field that decides what the
    // wrapper does with the endpoint's CLKREQ# - the same clock request whose non-service is the standing explanation for an
    // endpoint that never presents receiver termination. Written here, before the PHY is started, so the whole start-up sees it.
    wr(b, kWinParf, parf::kClkreqOverride, 0x20u);
    // The vendor's enable_link writes exactly one enable here: PARF + 0x1a8, bit 31. The LTSSM bit is not this one - it is
    // PARF + 0x1b0 <- 0x100, written later, once PERST# is released (see below), and the trace has it as a literal write of the
    // whole word. An earlier build wrote bit 8 of 0x1b0 by read-modify-write instead and a later one dropped it entirely.
    // N175: the vendor's literal for this word is 0x80000014 (bit 31 plus bits 4 and 2), written whole from msm_pcie_enable_link,
    // not a single bit set into whatever was there.
    // N188: the vendor's literal: 0x80000014 (bit 31 plus bits 4 and 2), written whole rather than one bit set into whatever was there.
    wr(b, kWinParf, parf::kAxiMstrWrAddrHalt, 0x80000014u);
    b.parfLtssm = rd(b, kWinParf, parf::kLtssm);
    b.elbi = rd(b, kWinDbi, elbi::kStatus);
    b.pipeCbcr = rd(b, kWinGcc, kBranches[branchIndex("pcie_0_pipe")].haltReg);
    b.phyStart = rd(b, kWinPhy, phy::kStartControl);
    b.hw->msleep(b.hw->ctx, 100);
    const Pin &perst = pin("perst");
    // N162 moved this release after the port's fourteen words and measured it: the state machine then never even reached
    // detect-active (mx went from 1 to 0), so the release goes back here. What N162 proves is that those DBI words are not
    // harmless in front of the release either - the difference between the two orders is real, just not in this direction.
    b.clkreqBefore = rd(b, kWinTlmm, pinIo(pin("clkreq"))) & 1u;
    // N469: the vendor holds this endpoint in reset for seconds while the rails, the pipe clock and the reference clock are all up.
    // Its own log shows PERST# asserted at 2.329 s, re-asserted at 2.497 s and only released at 5.905 s for the bring-up the WLAN
    // driver actually uses, and from "PHY is ready" to the release it still leaves 10 ms. This sequence released it about a
    // millisecond after the PHY reported ready. If the module samples its reference clock while held in reset to calibrate its own
    // PCIe PLL, one millisecond is not enough for that calibration to finish, and the module then never presents receiver
    // termination - which is the whole failure. 300 ms of extra reset, with everything already up, repeats the condition the
    // vendor's working instance gives it.
    // N531: 300 ms was read off "from PHY is ready to the release it still leaves 10 ms", not off the reset itself. The vendor's own
    // log for the instance that works puts PERST# down at 2.329 s and up at 5.905 s - 3.58 s of reset, with the module's supplies,
    // its 32 kHz and its own clock all up for the whole of it. If the module calibrates its PCIe side inside that window, 300 ms
    // leaves it unfinished, and an unfinished PCIe side presents no receiver termination: exactly cp=0, the endpoint absent from
    // the bus while every controller-side register says the port is running.
    b.hw->msleep(b.hw->ctx, 100);   /* N746: K90 holds PERST# only until 100 ms after the enable */
    // N494: the WL_EN pulse from N491 is gone too. Twenty milliseconds low and back high changed nothing (ck stayed 0.0 and the
    // link never moved), and keeping it only adds a way for the module to end up in a state no earlier build saw.
    // N484: the module's 32 kHz clock, switched on now and not at power-on. Two milliseconds for the pad to settle, then the
    // reset comes off with the module already clocked.
    // N486: 500 ms, not 2. The module's PMU only starts once this clock arrives, and the vendor holds the module in reset for
    // seconds after its supplies are valid - its own log re-asserts PERST# at 2.497 s and does not release it until 5.905 s. Two
    // milliseconds of clock before the release leaves a module whose PMU has not finished starting with nothing to initialise its
    // PCIe side from, so it presents no receiver termination and the state machine never leaves Detect. That also explains why the
    // 300 ms hold of N469 changed nothing: in that build the pin was never actually switched on, so there was no clock to hold it for.
    if (b.opt.sleepClock && b.hw->sleep_clock) {
        b.sleepClock = b.hw->sleep_clock(b.hw->ctx, 1);
        pagani_wifi_sleep_rc = b.sleepClock;
        b.hw->msleep(b.hw->ctx, 500);
        // N494: the N492/N493 pad probe is not called any more - 0x45 read 128 in every configuration, so it does not
        // report the pad and no count from it can be believed.
    }
    /* N691: the module cannot make its own 100 MHz reference clock, and the PHY's driver for it is disabled (REFCLK_DRV_DSBL,
     * 0x440 bit 1). Android's module is started by the boot loader before Linux ever runs, so on this path the driver is the first
     * thing that could enable it. Clear the disable while the module is still held in reset and wait up to three seconds for dev_sol:
     * lt= carries the milliseconds it took (-1 if it never rose), and a rise here means the PMU was waiting for exactly this. */
    {
        const uint32_t pd = rd(b, kWinPhy, phy::kPowerDownControl);
        /* N716: leave REFCLK_DRV_DSBL (bit 1) exactly as the boot loader left it - Android's live link has it asserted. */
        (void)pd;
        b.hw->udelay(b.hw->ctx, 2000);
        const uint64_t start = b.hw->now_ms(b.hw->ctx);
        while (gSolRiseMs < 0 && b.hw->now_ms(b.hw->ctx) - start < 3000) {
            if (rd(b, kWinTlmm, 203u * kTlmmPinStride + 4u) & 1u) gSolRiseMs = int32_t(b.hw->now_ms(b.hw->ctx) - start);
            else b.hw->udelay(b.hw->ctx, 1000);
        }
        if (gSolRiseMs < 0 && (rd(b, kWinTlmm, 203u * kTlmmPinStride + 4u) & 1u)) gSolRiseMs = 3000;
    }
    setPin(b, perst, pinConfig(perst.pull, 0, perst.driveMa, true), 1);
    // N518: REFCLK_DRV_DSBL is cleared here, not at power-up - the one variable N507/N510/N511/N512/N514/N517 have not covered.
    // Every build that cleared bit 1 in the same breath as SW_PWRDN locked the bus; every build that kept it ran the whole sequence
    // and left the card asking for a clock it never received. If the block only tolerates the output driver being enabled once its
    // PLL is locked and the endpoint is out of reset, then this is the moment for it and nowhere earlier.
    if (b.opt.phyPowerUp == 9) {
        wr(b, kWinPhy, phy::kPowerDownControl, 0);
        b.hw->udelay(b.hw->ctx, 2000);
    }
    b.hw->udelay(b.hw->ctx, 1000);
    // N168: read the pad back after the release. The low read (padPerstLow) proves the pin drives; this one proves it drives *high*,
    // which is the only edge that matters - a pin whose output enable never took, or whose pad is on a different net than the card's
    // PERST#, reads 0 here while every controller-side register still says the link is being trained.
    b.padPerstHigh = rd(b, kWinTlmm, pinIo(perst)) & 1u;
    // Then the state machine is let go with exactly the seven words the trace shows between "PHY is ready" and the link training
    // 17 ms later, in the trace's order and as whole words - no read-modify-write anywhere. The previous build read 0x8bc and 0x714
    // back and ORed a bit into each; if either read came back 0xffffffff (what DBI gives while the port is not answering) that write
    // put all ones into the port logic, which is the most likely reason the phone reset. PARF 0x2c4 appears here for the first time
    // in any build, and its 0x068 -> 0x168 pair is the run gate the state machine sits behind.
    //
    // The DBI half is fenced off by a read the port answered a moment ago (its own vendor ID, read into rootId above): if that now
    // comes back as all ones the port has stopped answering, and writing four words into it would land somewhere uncontrolled.
    const uint32_t dbiProbe = rd(b, kWinDbi, 0);
    if (dbiProbe != 0xffffffffu) {
        // The vendor's whole pre-training block, in its own order and as literal words: fourteen writes inside 1.4 ms of the
        // PHY reporting ready, all of them before the state machine has trained anything. Four of these had never been written
        // by any build of this driver. 0x80c carries LINK_WIDTH_SPEED_CONTROL, whose lane-count field mainline's
        // dw_pcie_setup_rc also programs and which this driver only ever set in PORT_LINK_CTRL (0x710) - a root complex whose
        // two width fields disagree is a root complex training a width it was not told about. 0x154 is the core preset word
        // that needs the read-only window (0x8bc bit 0) open to be writable at all, which is why the vendor brackets it.
        // N165: the third field marks the five equalisation words (and the two read-only-window writes that bracket the core
        // preset) so that pagani-wifi-eq=0 can leave them out while everything else stays byte for byte the vendor's block.
        static const struct {uint16_t off; uint32_t val; uint8_t eq;} kPreLink[] = {
            {0x8bc, 0x0005bf41u, 0},   // DBI read-only window open
            {0x008, 0x06040000u, 0},   // class code: bridge, PCIe root port
            {0x8bc, 0x0005bf40u, 0},   // window closed
            // N175: the vendor's PARF 0x2c4 pair, in the vendor's position - straight after the class code and before the DWC
            // words. Captured live from msm_pcie_enable_link with the vendor's own MMIO tracepoint: 0x68, then 0x168. N153 held the
            // word at each value across a reset edge and found no difference, which is why it was dropped; what was never tried is
            // the pair in this order, in this place, with the rest of the block as the vendor writes it.
            // N188: the vendor's PARF 0x2c4 pair (0x68 then 0x168), in the vendor's position: right after the class code and before
            // the DWC words, exactly as msm_pcie_enable_link writes it.
            {0x2c4, 0x00000068u, 0},
            {0x2c4, 0x00000168u, 0},
            {0x714, 0x08000020u, 0},   // DWC link-control-2 mirror: hardware speed change off
            // N175: 0x00130190, not 0x00110190. That is what msm_pcie_enable_link writes on this phone; bit 17 clears itself once
            // the port has taken the word, which is why a read of a running link shows 0x110190 and why N141 "corrected" the literal.
            // N188: 0x00130190, the vendor's literal. Bit 17 clears itself once the port takes the word, which is why a read of a
            // running link shows 0x110190 and why N141 "corrected" it.
            {0x80c, 0x00130190u, 0},   // LINK_WIDTH_SPEED_CONTROL
            {0x890, 0x00002001u, 1},
            {0x8a8, 0x0c000060u, 1},
            {0x890, 0x00002000u, 1},
            {0x8ac, 0x000155a0u, 1},
            {0x8bc, 0x0005bf41u, 1},   // window opened again for the read-only word below
            {0x154, 0x55555555u, 1},   // core preset, the word a running Android reports as core_preset
            {0x8bc, 0x0005bf40u, 1},
            // N175: 0x00010041 - link control 2 with target speed Gen1, the vendor's own value at this point. This driver wrote
            // 0x00010042 (Gen2) here while its own pagani-wifi-gen argument said Gen1, so the port was told two different speeds by
            // two different registers. The vendor raises the speed later, after the link is up.
            // N177: link control 2 with target speed Gen1, which is what msm_pcie_enable_link writes here (0x00010041). This driver
            // wrote 0x00010042 - target speed Gen2 - while its own pagani-wifi-gen argument was set to 1, so 0x80c and this word were
            // telling the port two different speeds at the same instant. One variable: this word only.
            {0x0a0, 0x00010041u, 0},
            {0x078, 0x00105810u, 0},   // device control: payload and read-request sizes
        };
        for (unsigned i = 0; i < sizeof kPreLink / sizeof kPreLink[0]; ++i) {
            if (kPreLink[i].eq && !b.opt.eqPreset) continue;
            wr(b, kWinDbi, kPreLink[i].off, kPreLink[i].val);
        }
        if (!b.opt.eqPreset) boot_progress_log("PW eq off: five equalisation words not written");
    } else {
        boot_progress_log("PW dbi mute");
    }
    // PARF 0x2c4's 0x068 -> 0x168 pair is gone. It is the last vendor-only step in this stage: the K90 bring-up, which reaches L0
    // on this silicon from a cold boot, never writes this register, and neither build that wrote it ever moved the state machine.
    // N143: the vendor's run-gate word, written where the vendor writes it - before the state machine is let go, not after it
    // has already failed.
    //
    // PARF 0x2c4 is the wrapper's PERST gate and bit 8 is the one the vendor's trace raises between "PHY is ready" and the link:
    // 0x068 while the reset is still asserted, 0x168 for the word the link actually runs with. An earlier build wrote the
    // 0x068 -> 0x168 pair only in the post-mortem sweep, i.e. after the one link attempt of that boot was already spent, and N132
    // then removed it altogether on the grounds that K90 never writes the register. K90 also never had a port whose LTSSM sits in
    // detect.active with every visible register matching a working system, which is what this build is. The write goes in here,
    // with the gate still down, in the vendor's own order.
    // N143's pair of writes to PARF 0x2c4 is gone: N153 held the word at 0x68 and at 0x168 across a real reset edge each, and the
    // endpoint answered 0xffffffff both times, so the gate word was never what held it. The readback stays on the heartbeat
    // because its untouched value has never been seen either.
    // N225: the state machine is frozen, not cycling. The panel's fifth word is the LOWEST state a seven-second
    // window saw, sampled every 10 ms, and it reads 1 - the field never once came back to 0 the way a clocked
    // Detect.Quiet/Detect.Active loop does. A machine in that condition is not "looking for a peer and failing",
    // it is not ticking. The PHY is not the reason any more either: PHY 0x414 reads 0x86 here, bit for bit what
    // Android reads on a working link, so the PLL is locked and the PHY says it is ready.
    //
    // What is left is the enable itself. Writing 0x100 on top of an enable that some earlier step already
    // raised does nothing to the state machine - it is the same word it already holds - so if the LTSSM was
    // ever let go while PERST# was still asserted, it stays latched where it was let go and every later
    // "enable" is a no-op. Take the enable down, hold it down for a millisecond while the PHY stays powered,
    // and raise it again: that is the one way to make the machine start from Detect.Quiet no matter who
    // enabled it first.
    // N470: and once more here, in case anything between the PHY start and this point rewrote the field.
    wr(b, kWinParf, parf::kClkreqOverride, 0x20u);
    // N471: PARF 0x28 reads 0xa93f on Android with the link in L0 and 0x4802 here. It has no name in this driver and has never been
    // written; the low block around it (0x20 PM control, 0x24 PM status) is the power-management face of the wrapper, so a word in
    // that group that a working port carries and this one does not is the last unexplained control difference left. Written as
    // Android's literal, whole.
    wr(b, kWinParf, 0x28, 0xa93fu);
    // N539: the vendor's own pair, in the vendor's own place. Its trace writes 0x068 and then 0x168 to PARF 0x2c4 two steps
    // before it raises 0x1b0's enable, and this driver has never written either of them - N526 read the word back as 0x068
    // because 0x068 is simply what the boot leaves in it. The device tree calls bit 8 the LTSSM run gate: a gate that was never
    // raised holds the state machine where it is, no matter what the enable word says, and that is precisely the shape of every
    // reading this port has produced - an enable that reads 0x100 and a machine that never leaves detect.
    wr(b, kWinParf, parf::kPerstGate, parf::kPerstGateClear);
    b.hw->udelay(b.hw->ctx, 100);
    wr(b, kWinParf, parf::kPerstGate, parf::kPerstGateRun);
    b.hw->udelay(b.hw->ctx, 100);
    /* N751: K90 never takes PARF_LTSSM down; it only raises the enable. Keep the other bits. */
    b.hw->udelay(b.hw->ctx, 1000);
    // N657: N655/N656 closed the reference-clock path from this side - PARF 0x4c bit 12 said the PHY takes that clock from a
    // pad, TCSR 0x0f204008 read 1 (enable on, nothing halted), and no clock ever arrives at it. N656 cleared bit 12 only after
    // the link wait had already been spent, so this is the first build that trains with the internal reference instead: the
    // clear goes here, one step before the state machine is let go.
    {
        const uint32_t refWord = rd(b, kWinParf, 0x4cu);
        /* N741: Android trains this port with 0x1019 - pad select set - so keep it. */
        (void)refWord;
        wr(b, kWinParf, 0x4cu, 0x1019u);
        pagani_wifi_refclk[0] = refWord;
        pagani_wifi_refclk[3] = rd(b, kWinParf, 0x4cu);
    }
    wr(b, kWinParf, parf::kLtssm, rd(b, kWinParf, parf::kLtssm) | parf::kLtssmEnable);   /* N751: RMW like K90 */
    b.parfLtssm = rd(b, kWinParf, parf::kLtssm);
    b.perstGate = rd(b, kWinParf, parf::kPerstGate);
    // N540: what the vendor's 0x068 -> 0x168 pair actually did to the register, and what the two root generators read
    // back as after this driver programmed them. Both questions have been answered from console text and from the clock
    // tree until now: a value of 0 in the CFG half of an RCG means either "programmed to 0" or "the write was refused",
    // and GCC refuses CFG writes while the root is disabled, so the two cannot be told apart afterwards without this.
    pagani_wifi_extra[0] = int32_t(b.perstGate & 0x1ffu);
    pagani_wifi_extra[1] = int32_t(rd(b, kWinGcc, kRchngRcg + 4) & 0xfffu);
    pagani_wifi_extra[2] = int32_t(rd(b, kWinGcc, kAuxRcg + 4) & 0xfffu);
    pagani_wifi_extra[3] = int32_t(rd(b, kWinGcc, kPipeMux) & 3u);   // N543: the pipe clock source as it reads back
    /* N551: a window mix-up, found by expanding the devicetree's reg property. The node declares parf 0x1c00000, phy 0x1c06000 and
     * dm_core 0x40000000, and the vendor's debugfs "phy" selector does not resolve to 0x1c06000 at all - it lands on 0x40000000,
     * which is dm_core, the word this driver calls DBI. So the dump that has been treated as "this PHY on a working phone" -
     * 0x414 = 0x84, 0x440 = 3, 0x444 = 3 - is three DBI words, while s1 on the panel is the serdes word at 0x1c06414. Those have
     * been compared against each other for a dozen builds. The devicetree names the two offsets that matter and puts them in DBI
     * space: qcom,phy-status-offset = 0x414 and qcom,phy-power-down-offset = 0x440. Read them where they actually live. */
    pagani_wifi_extra[7] = int32_t(rd(b, kWinDbi, 0x444) & 0xffffu);
    pagani_wifi_extra[8] = int32_t(rd(b, kWinDbi, 0x414) & 0xffffu);
    pagani_wifi_extra[9] = int32_t(rd(b, kWinDbi, 0x440) & 0xffffu);
    // N550: every clock this path needs has now been programmed except one - the pipe clock's own root generator. Aux and rchng
    // only began accepting their CFG words once the root-enable dance was added, and the pipe RCG has never had it: this driver
    // writes the mux at 0x6b080 and nothing else. Its offset is not known, so the neighbourhood is scanned for words with bit 31
    // set, which is an RCG with its root disabled - a clock that is gated at the source and never reaches the controller. That is
    // exactly the shape of every reading on this port: a state field frozen while the enable word reads back correct.
    {
        // N551: N550's scan came back 00000 - every root generator in 0x6b050..0x6b09c is enabled - so it is dropped here.
        pagani_wifi_extra[4] = 0;
        pagani_wifi_extra[5] = int32_t(rd(b, kWinGcc, 0x6b074));
        pagani_wifi_extra[6] = int32_t(rd(b, kWinGcc, 0x6b078));
    }
    // N190: the tail of the vendor's own sequence - the four writes msm_pcie_enable_link makes right after it enables the state
    // machine, which this driver has never made at all. Captured from the live trace, in its order: link control 2 again (Gen1), the
    // port's debug word 0x70c, the auxiliary clock frequency word 0xb40 = 0x14, device control 0x03c = 0x000300ff, and a second copy
    // of 0x078 with bit 4 set (0x10581f rather than 0x105810). They are the only registers in the vendor's 167 that this driver does
    // not write somewhere already; everything before them was verified against the device tree and the trace and matches.
    // place where our word and a working port's word disagree.
    wr(b, kWinDbi, dbi::kLinkControl2, 0x00010041u);   // N500: N499's 0x42 dropped the LTSSM peak 1 -> 0
    wr(b, kWinDbi, 0x70c, 0x9b909000u);
    wr(b, kWinDbi, dbi::kAuxClkFreq, 0x00000014u);
    wr(b, kWinDbi, 0x03c, 0x000300ffu);
    wr(b, kWinDbi, 0x078, 0x0010581fu);
    // N140's DLL_LINK_EN re-assert is gone: the live Android dump (N141) shows bit 0 *clear* on a working port, so raising it
    // was never the enable this driver took it for, and doing it here would only fight the literal written at the root-port step.
    if ((rc = done(b, kStepPerst))) return rc;

    // N521: the reference-clock output driver is released here, and nowhere earlier. The Android endpoint says, in its own
    // configuration space, that it takes its reference clock from this side: Link Status bit 12 (Slot Clock Configuration) is 1
    // and Link Control bit 6 (Common Clock Configuration) is 1. So the card has no crystal of its own and this driver has to send
    // it a clock - and the one write that starts that clock is exactly the write that has reset this phone in every build that
    // made it. The three-way split says where: after 0x440 = 0 a PARF *read* is safe (N509 held), a PARF *write* resets (N510,
    // N511, whatever the order) and a DBI write resets (N512). This point is past every one of those - the SID table, the root
    // port header, PERST#, the state machine's enable and the vendor's five tail writes are all done - and what follows is one
    // GCC mux write and then nothing but PARF reads. If the reset was the write behind the clear, this is the only place the
    // clear can be made and the link still have a chance to train.
    if (b.opt.phyPowerUp == 12) {
        wr(b, kWinPhy, phy::kPowerDownControl, 0);
        b.hw->msleep(b.hw->ctx, 5);
    }

    // The state to watch is PARF_LTSSM's own six-bit field (mainline's qcom_pcie_get_ltssm reads it).
    // The DBI port-debug words this used to poll are not that register on this controller and read
    // zero whether the link is training or not.
    //
    // Experiment, one boot: the pipe clock's branch reads un-halted but that only says the branch is enabled, not that a
    // clock is arriving. With the mux on the PHY, a PHY that never came out of its calibration leaves the controller's pipe
    // clock dead, and a state machine with no clock sits in detect and looks exactly like this. Switching the source to the
    // crystal makes the state machine run on a clock that certainly exists: if the state then moves off detect - even to a
    // state that can never train - the dead pipe clock is proven, and the PHY's own reference clock is the thing to fix.
    // The pipe clock's source stays on the PHY. The crystal experiment that parked it here answered its question (a state machine
    // on a clock that certainly exists did not move either, so a dead pipe clock was never the reason) and would only hide a PHY
    // that now comes up: with a real pipe clock the link can train, with the crystal it cannot.
    //
    // N527: the source is parked on the crystal for this one boot, and the point is not training - it is the run gate. N526 read
    // PARF 0x2c4 back as 0x068 where Android holds 0x168: bit 8, the LTSSM run gate, would not stay set. Either the hardware
    // refuses it while the PIPE clock is not arriving, or the word never took at all. On the crystal the controller is fed a
    // clock that certainly exists, so if bit 8 then sets and the state field starts moving, the missing piece is the PHY's PIPE
    // output - not the gate. If 0x068 is still what reads back, the gate has nothing to do with any clock and the register itself
    // is where the answer is.
    wr(b, kWinGcc, kPipeMux, (rd(b, kWinGcc, kPipeMux) & ~3u) | kPipeMuxPhy);
    /* N745: K90's whole final section, with the module re-armed so it sees the same timing the working bring-up gives it. */
    {
        const Pin &kp = pin("perst"), &ew = pin("wlan_en");
        const uint32_t kcfg = pinConfig(kp.pull, 0, kp.driveMa, true);
        const uint32_t ecfg = pinConfig(ew.pull, 0, ew.driveMa, true);
        setPin(b, kp, kcfg, 0);
        setPin(b, ew, ecfg, 0);
        b.hw->msleep(b.hw->ctx, 50);
        setPin(b, ew, ecfg, 1);
        b.hw->msleep(b.hw->ctx, 100);
        setPin(b, kp, kcfg, 1);
        b.hw->udelay(b.hw->ctx, 1000);
        wr(b, kWinParf, parf::kLtssm, rd(b, kWinParf, parf::kLtssm) | parf::kLtssmEnable);
        gK90PerstSeen = int32_t((rd(b, kWinTlmm, pinIo(kp)) & 1u) | ((rd(b, kWinTlmm, pinIo(ew)) & 1u) << 1));
    }
    const uint64_t start = b.hw->now_ms(b.hw->ctx);
    uint32_t state = 0, es = 0;
    // One round, as before: a build that re-pulsed PERST# and restarted the state machine three times measured *worse* - mx went
    // back to 0, so not even the one receiver detection that the previous build got came through. Whatever is wrong here, tearing
    // the link down and rebuilding it is not the cure.
    bool up = pollLink(b, kLinkWaitMs, &state, &es);
    b.linkTries = 1;
    b.linkMs = uint32_t(b.hw->now_ms(b.hw->ctx) - start);
    // The pipe-clock-source sweep that used to sit here is gone: writing those candidate sources to the GCC mux is the only
    // write this stage added over the build that boots and holds, and every build since has restarted instead. The mux stays
    // at the documented PHY source, set once above with the PHY sequence.
    // When the wait found nothing, one measurement says what "nothing" is. The history below is the difference between a state
    // machine that is stepping and losing, and one that is not stepping at all: a training parameter can only be wrong in the
    // first case, and a missing clock or a held reset only exists in the second. The crystal source is tried in the middle
    // because it is a clock that certainly exists, so if the history stays 0 there too, the clock is not the missing piece.
    // One request across the link, before anything is concluded from registers: only the endpoint can answer it. If it answers
    // with a real header the link is up and the state field this driver has been reading is not what it was taken for.
    /* N755: characterise the train-and-lose cycle: LINK_ACTIVE sampled every millisecond for half a second. */
    {
        bool last = false;
        for (unsigned i = 0; i < 500; ++i) {
            const bool now = (rd(b, kWinDbi, dbi::kLinkControlStatus) & (1u << 29)) != 0;
            if (now) {
                if (!last) {
                    ++gLaRises;
                    if (gLaFirstMs < 0) gLaFirstMs = int32_t(i);
                    gLaLastMs = int32_t(i);
                }
                ++gLaHigh;
            } else if (last) {
                ++gLaFalls;
            }
            last = now;
            b.hw->msleep(b.hw->ctx, 1);
        }
    }
    b.cfgProbe = cfgProbeBus1(b);
    if (b.cfgProbe == kEndpointVendorDevice) {up = true; b.endpointId = b.cfgProbe;}
    if (!up) {
        // N542: the pipe mux encoding, measured rather than assumed. Everything this port has concluded about the controller's
        // PIPE clock rests on one borrowed line from another SoC's driver - "0x6b080 [1:0], 0 is the PHY's pipe clock" - and on a
        // single reading taken through it (mux 0 freezes the state field, mux 2 lets it step). Four values, four numbers: for each
        // one the field is sampled once a millisecond for 300 ms and the state changes counted. No changes means no clock behind
        // that selection; changes mean a clock, and their number says how fast it is. This costs one boot and replaces the guess.
        pagani_wifi_refclk[0] = rd(b, kWinParf, 0x4cu);
        pagani_wifi_refclk[1] = rd(b, kWinParf, parf::kPhyCtrl);
        // N655: the last link. PARF 0x4c bit 12 said the PHY takes its reference clock from a pad, so the clock has to arrive
        // there from outside: TCSR 0x0f204008 is the gate for it (bit 0 the enable this driver already sets, bit 31 that
        // buffer's own halt status), and 0x0f204000 next door is read with it for context.
        {
            static const uint32_t kCk[6] = {0x6b020u, 0x6b040u, 0x6b044u, 0x6b01cu, 0x6b064u, 0x10058u};
            uint32_t halted = 0;
            for (unsigned i = 0; i < 6; ++i) if (rd(b, kWinGcc, kCk[i]) & 0x80000000u) halted |= 1u << i;
            pagani_wifi_ck[0] = halted;
            pagani_wifi_ck[1] = rd(b, kWinGcc, kAuxRcg + 4) & 0xfffu;
            pagani_wifi_ck[2] = rd(b, kWinGcc, kRchngRcg + 4) & 0xfffu;
            pagani_wifi_gpll[0] = rd(b, kWinGcc, 0x000u);          // GPLL0_MODE: bit 31 is the lock
            pagani_wifi_gpll[1] = rd(b, kWinPhy, phy::kPcsStatus1) & 0xfffu;
            pagani_wifi_gpll[2] = rd(b, kWinGcc, kGccRsccVote) & 0xfffffu;
            pagani_wifi_gpll[3] = rd(b, kWinGcc, 0x6b054u);        // the PIPE branch's own CBCR
        }
        pagani_wifi_refclk[2] = rd(b, kWinTcsr, uint32_t(kTcsrPcie0ClkrefEn & 0xfff));
        pagani_wifi_refclk[3] = rd(b, kWinTcsr, 0x000u);
        // N656: the one lever left on this side. PARF 0x4c bit 12 was set - the PHY takes its reference clock from the pad -
        // and TCSR 0x0f204008 reads 1 (enable on, nothing halted), so the SoC-side gate is open and the clock is simply not
        // arriving at it. Clearing bit 12 asks the PHY to use its internal reference instead of that pad: if a PHY PLL then
        // locks and the state field starts stepping (X0 in the sweep below), the PHY was never the fault and the only break is
        // the external clock; if nothing changes, the pad path is the PHY's only input and the fault is outside this SoC.
        wr(b, kWinParf, 0x4cu, pagani_wifi_refclk[0] & ~0x1000u);
        b.hw->udelay(b.hw->ctx, 2000);
        pagani_wifi_refclk[3] = rd(b, kWinParf, 0x4cu);
        pagani_wifi_gate[0] = int32_t((rd(b, kWinGcc, 0x52008) >> 4) & 1u);
        pagani_wifi_gate[1] = int32_t((rd(b, kWinGcc, 0x6b054) >> 31) & 1u);
        setVote(b, 0x52008, 1u << 4);          // N653: ask for the pipe branch, the one the count below depends on
        b.hw->udelay(b.hw->ctx, 2000);
        pagani_wifi_gate[2] = int32_t((rd(b, kWinGcc, 0x52008) >> 4) & 1u);
        pagani_wifi_gate[3] = int32_t((rd(b, kWinGcc, 0x6b054) >> 31) & 1u);
        for (unsigned m = 0; m < 4; ++m) {
            wr(b, kWinGcc, kPipeMux, (rd(b, kWinGcc, kPipeMux) & ~3u) | m);
            b.hw->udelay(b.hw->ctx, 2000);
            uint32_t chg = 0;
            uint32_t last = rd(b, kWinParf, parf::kLtssm) & parf::kLtssmStateMask;
            for (unsigned t = 0; t < 300; ++t) {
                const uint32_t v = rd(b, kWinParf, parf::kLtssm) & parf::kLtssmStateMask;
                if (v != last) { ++chg; last = v; }
                b.hw->udelay(b.hw->ctx, 1000);
            }
            pagani_wifi_extra[4 + m] = int32_t(chg > 99 ? 99 : chg);
            pagani_wifi_mux[m] = int32_t(chg > 99 ? 99 : chg);   // N652: and somewhere nothing else writes
        }
        wr(b, kWinGcc, kPipeMux, (rd(b, kWinGcc, kPipeMux) & ~3u) | kPipeMuxPhy);
        b.hw->udelay(b.hw->ctx, 1000);
        // N462: no restart, no writes - just a histogram of what the field does while the sequence's own enable stands.
        // N461 read 5 in the first sample and 0 for the rest of the second; that 5 came in the same breath as the
        // disable/enable dance, which is the only thing any build has seen move this field. Parked in Detect.Quiet and cycling
        // through Detect -> Polling -> Configuration -> timeout look identical through a peak and a transition count, and they
        // mean opposite things: a peer that never answers, or a configuration step that fails. 1.6 s at one read per 200 us,
        // counted per state, answers it with numbers.
        {
            static const uint32_t kStates[8] = {0, 1, 2, 4, 5, 6, 7, 0x11};
            uint32_t cnt[8] = {0, 0, 0, 0, 0, 0, 0, 0};
            uint32_t peak = 0, last = 0xffffffffu, chg = 0;
            for (unsigned t = 0; t < 8000; ++t) {
                const uint32_t v = rd(b, kWinParf, parf::kLtssm) & parf::kLtssmStateMask;
                if (t < 12) pagani_wifi_trace[t] = int32_t(v);
                if (last != 0xffffffffu && v != last) ++chg;
                last = v;
                if (v > peak) peak = v;
                for (unsigned i = 0; i < 8; ++i) if (v == kStates[i]) ++cnt[i];
                b.hw->udelay(b.hw->ctx, 200);
            }
            for (unsigned i = 0; i < 8; ++i) pagani_wifi_hist[i] = int32_t(cnt[i]);
            pagani_wifi_link[0] = int32_t(peak);
            pagani_wifi_link[1] = int32_t(chg);
            pagani_wifi_link[2] = int32_t(0);
            pagani_wifi_link[3] = int32_t(0);
        }
        // Three candidate configurations, each checked with that same bus read instead of a register, because a register has been
        // wrong about this link before. In order: the reset line driven the other way (if this board's PERST# is inverted at the
        // pin, every release so far was a reset), the vendor's clock-request handshake put back into PARF 0x2c48 so the endpoint's
        // own request is what turns its reference clock on, and the run gate of 0x2c4 raised under it. Whatever the outcome, the
        // One window of the state field, taken before any of the experiments below so that nothing this build does afterwards can
        // colour it. Twenty milliseconds spans the detect cycle twice over, so a port that keeps failing receiver detection has to
        // show both states in it, and a port parked in one state has to show exactly one, with no changes between samples.
        b.win19 = ltssmWindow(b);
        b.win100 = ltssmWindow(b);
        // N542: the rchng re-programme that used to sit here is gone. It wrote 19.2 MHz back with the two-line form, which GCC
        // drops while the root is disabled - harmless only by accident, and a trap now that N541 programmes this RCG properly.
        b.hw->udelay(b.hw->ctx, 500);
        restartLtssm(b);
        b.hw->msleep(b.hw->ctx, 20);
        // driver's own settings are restored afterwards.
        const Pin &perstPad = pin("perst");
        const uint32_t perstCfg = pinConfig(perstPad.pull, 0, perstPad.driveMa, true);
        setPin(b, perstPad, perstCfg, 0);
        b.hw->msleep(b.hw->ctx, 150);
        restartLtssm(b);
        b.hw->msleep(b.hw->ctx, 200);
        b.mxPerstLow = cfgProbeBus1(b);
        setPin(b, perstPad, perstCfg, 1);
        b.hw->msleep(b.hw->ctx, 100);
        // N169: the release, measured. Round one above probes with PERST# still low, so nothing can answer it; the release right after
        // it has never been probed at all. This is the one instant a working Android trains its link in - 16 ms after the release -
        // and the state machine here is already running with the port configured, so a non-zero read means the endpoint answered
        // configuration space the moment it was let out of reset.
        b.mxRelease = cfgProbeBus1(b);
        b.winRelease = ltssmWindow(b);

        cestaWr(b, 0x80000009u);
        restartLtssm(b);
        b.hw->msleep(b.hw->ctx, 200);
        b.mxHandshake = cfgProbeBus1(b);

        wr(b, kWinParf, parf::kPerstGate, parf::kPerstGateRun);
        b.hw->msleep(b.hw->ctx, 200);
        b.mxGate = cfgProbeBus1(b);

        cestaWr(b, 0x80000009u);   /* N729: bit 0 serves the endpoint's clock request - never clear it */
        wr(b, kWinParf, parf::kPerstGate, parf::kPerstGateRun);
        // The one clock this controller needs and does not have: of the twelve branches, the reference-change clock is the only one
        // that matters to the PHY and the only one whose CLK_OFF bit is still set. Both it and the auxiliary clock are the same kind
        // of root clock, and the auxiliary one runs, so the two configurations side by side say whether this one is missing its
        // root enable. If it is, raising that bit and restarting the state machine is the whole fix, and the bus read answers.
        b.rcgCfgBefore = rd(b, kWinGcc, kRchngRcg + 4);
        b.auxCfg = rd(b, kWinGcc, kAuxRcg + 4);
        wr(b, kWinGcc, kRchngRcg + 4, b.rcgCfgBefore | (1u << 21));
        b.hw->udelay(b.hw->ctx, 200);
        b.rcgCfgAfter = rd(b, kWinGcc, kRchngRcg + 4);
        // The vote word itself, and the branch's own halt bit before and after raising that vote again. This is the only way to tell
        // a root clock that is not enabled from one whose enable is somewhere this driver has not looked.
        b.vote52000Now = rd(b, kWinGcc, 0x52000);
        b.rchngHaltBefore = (rd(b, kWinGcc, 0x6b064) >> 31) & 1u;
        setVote(b, 0x52000, 1u << 22);
        b.hw->udelay(b.hw->ctx, 500);
        b.rchngHaltAfter = (rd(b, kWinGcc, 0x6b064) >> 31) & 1u;
        b.haltsAfter = readHalts(b);
        restartLtssm(b);
        b.hw->msleep(b.hw->ctx, 200);
        b.mxCfg = cfgProbeBus1(b);
        b.sweepPhy = ltssmSweep(b, 400000);
        wr(b, kWinGcc, kPipeMux, (rd(b, kWinGcc, kPipeMux) & ~3u) | kPipeMuxXo);
        b.sweepXo = ltssmSweep(b, 400000);
        wr(b, kWinGcc, kPipeMux, (rd(b, kWinGcc, kPipeMux) & ~3u) | kPipeMuxPhy);
        b.sweepPhy2 = ltssmSweep(b, 200000);
    }
    // N135: a reset edge the endpoint actually sees, given after its clock request is being served.
    //
    // Two facts decide this build. First, every "high" this driver ever wrote to PERST# before N133 was a low (the pad now reads
    // 1, so the line really moved for the first time in this build), which means the one PERST# edge this board has ever had is the
    // single release inside the normal sequence - a second, deliberate edge over an already-running PHY has never happened, and
    // three "retries" in an older build pulsed a line that never went high at all. Second, PARF 0x2c48 bit 0 is the bit that makes
    // the wrapper serve the endpoint's clock request; it is cleared at the wrapper step, so at the moment of that single edge the
    // endpoint was not being served its reference clock. An endpoint that is powered, asking for a clock, but never sees a reset
    // edge after the clock exists presents no receiver termination - which is exactly detect.active for ever.
    //
    // So: serve the clock request first (a PARF bit, nothing that can stop the pipe clock), give the endpoint 20 ms with it, then
    // drive PERST# low for 10 ms and release it, and ask the question with a bus read. Two rounds, because a cold reset of a PMU
    // that is mid-start needs one more edge than a warm one. No PHY register is touched here: the N134 build changed the PHY's
    // power word under a running link and rebooted the phone, because that word stops the pipe clock under an open bus read.
    if (!up) {
        // Bits 3 and 0 raised, every other bit of the register kept: a whole-word write of the mask outright would clear whatever
        // else the wrapper step left there.
        const uint32_t kClkreqOn = (rd(b, kWinParf, parf::kCestaConfig) & ~parf::kCestaConfigBits) | parf::kCestaConfigBits;
        const Pin &perstPad = pin("perst");
        const uint32_t perstCfg = pinConfig(perstPad.pull, 0, perstPad.driveMa, true);
        char rt[80];
        PwText q;
        uint32_t probe = 0, probe1 = 0, probe2 = 0;
        cestaWr(b, kClkreqOn);
        b.hw->msleep(b.hw->ctx, 20);
        pw_text_start(&q, rt, sizeof rt);
        pw_text_str(&q, "PWS clkreq y=");
        pw_text_hex(&q, rd(b, kWinParf, parf::kCestaConfig));
        pw_text_str(&q, " l=");
        pw_text_hex(&q, rd(b, kWinParf, parf::kLtssm));
        boot_progress_log(rt);

        // N147: the two questions every register comparison so far has left open.
        //
        // First, whether PARF 0x2b0 can be written at all. N146 wrote the working system's 0x20 into it and the heartbeat read 0x10
        // back, so either the field is status rather than control, or something between the write and the heartbeat undid it. Write
        // it here and read it back on the very next instruction: 0x20 means the write works and a later step eats it, 0x10 means the
        // hardware owns those bits and the whole comparison was moot.
        {
            wr(b, kWinParf, parf::kClkreqOverride, 0x20u);
            pw_text_start(&q, rt, sizeof rt);
            pw_text_str(&q, "PV1 k=");
            pw_text_hex(&q, rd(b, kWinParf, parf::kClkreqOverride));
            pw_text_str(&q, " l=");
            pw_text_hex(&q, rd(b, kWinParf, parf::kLtssm));
            boot_progress_log(rt);
        }
        // Second, the polarity of PERST#. Every build so far has treated a low pad as "reset asserted", which is what the devicetree
        // flags and the vendor driver both say, and every build has therefore been testing with the line high. Nothing has ever
        // tried the other reading. If this board or its level shifter inverts the line, then the endpoint has been held in reset for
        // this entire series while the driver believed it was released - and a reset endpoint answers with exactly what this port
        // answers: a card that pulls CLKREQ# low (its clock request does not depend on its own reset) and no receiver termination.
        // Hold the pad low and leave it there: if the state machine leaves detect, the line has been inverted all along.
        setPin(b, perstPad, perstCfg, 0);
        restartLtssm(b);
        b.hw->msleep(b.hw->ctx, 300);
        pw_text_start(&q, rt, sizeof rt);
        pw_text_str(&q, "PV2 low l=");
        pw_text_hex(&q, rd(b, kWinParf, parf::kLtssm));
        pw_text_str(&q, " p=");
        pw_text_udec(&q, linkPads(b));
        boot_progress_log(rt);
        // And back the other way, this time re-opening the state machine's own gate after the edge rather than before it, which is the
        // one ordering none of the retries used: enable, wait, release, then enable again.
        setPin(b, perstPad, perstCfg, 1);
        wr(b, kWinParf, parf::kLtssm, parf::kLtssmEnable);
        b.hw->msleep(b.hw->ctx, 300);
        pw_text_start(&q, rt, sizeof rt);
        pw_text_str(&q, "PV3 high l=");
        pw_text_hex(&q, rd(b, kWinParf, parf::kLtssm));
        pw_text_str(&q, " p=");
        pw_text_udec(&q, linkPads(b));
        boot_progress_log(rt);

        // N149: two questions the chip itself can answer, both read off the card's own lines rather than the controller's.
        //
        // First: does moving PERST# change anything at the card? CLKREQ# is the one line the card drives low on every boot, so it is
        // the only observable. Read it with the pad pulled down while the reset line is asserted and again while it is released. If
        // the two differ, the reset input is wired and reaches the card, and the fault is downstream of it - the reference clock it
        // is waiting for. If they are identical, that line is not doing anything to this card at all, and every reset experiment
        // this series has run was moving a wire the card cannot see.
        setPin(b, perstPad, perstCfg, 0);
        b.hw->msleep(b.hw->ctx, 60);
        b.pvClkLow = padDown(b, pin("clkreq"));
        setPin(b, perstPad, perstCfg, 1);
        b.hw->msleep(b.hw->ctx, 60);
        b.pvClkHigh = padDown(b, pin("clkreq"));
        // Second: the whole card power cycled, with the root complex already fully configured underneath it - a cold card against a
        // warm controller, which is the ordering the vendor's own driver never has to think about because it powers the card once.
        {
            const Pin &en = pin("wlan_en");
            setPin(b, en, pinConfig(en.pull, 0, en.driveMa, true), 0);
            b.hw->msleep(b.hw->ctx, 200);
            setPin(b, en, pinConfig(en.pull, 0, en.driveMa, true), 1);
            b.hw->msleep(b.hw->ctx, 60);
        }
        setPin(b, perstPad, perstCfg, 0);
        b.hw->msleep(b.hw->ctx, 20);
        restartLtssm(b);
        setPin(b, perstPad, perstCfg, 1);
        b.hw->msleep(b.hw->ctx, 400);
        b.pvSwAfterCycle = padDown(b, pin("sw_ctrl")) * 10 + padDown(b, pin("wlan_sw_ctrl"));
        b.pvLtAfterCycle = rd(b, kWinParf, parf::kLtssm);

        for (unsigned round = 1; round <= 2 && !up; ++round) {
            setPin(b, perstPad, perstCfg, 0);
            b.hw->msleep(b.hw->ctx, 10);
            restartLtssm(b);
            b.hw->msleep(b.hw->ctx, 10);
            setPin(b, perstPad, perstCfg, 1);
            b.hw->msleep(b.hw->ctx, 300);
            probe = cfgProbeBus1(b);
            if (round == 1) probe1 = probe; else probe2 = probe;
            pw_text_start(&q, rt, sizeof rt);
            pw_text_str(&q, round == 1 ? "PWT1 r=" : "PWT2 r=");
            pw_text_hex(&q, probe);
            pw_text_str(&q, " p=");
            pw_text_udec(&q, linkPads(b));
            pw_text_str(&q, " l=");
            pw_text_hex(&q, rd(b, kWinParf, parf::kLtssm));
            boot_progress_log(rt);
            if (probe == kEndpointVendorDevice) {up = true; b.endpointId = probe;}
        }
        // The two answers are latched into the fields PWN already prints, so a video of the heartbeat is enough even when the
        // console has scrolled past these lines: mxPerstLow is round one, mxHandshake round two, and both are non-zero only if a
        // reset edge over a served clock made the endpoint answer. 0x2c48 is deliberately left raised this time.
        b.mxPerstLow = probe1;
        b.mxHandshake = probe2;
        if (up) b.linkStatus = rd(b, kWinDbi, dbi::kLinkControlStatus);
        else b.clkreqCtl = rd(b, kWinParf, parf::kCestaConfig);
    }
    b.linkStatus = rd(b, kWinDbi, dbi::kLinkControlStatus);
    if (!up) {   /* N756: the diagnostics below power-cycle the card; never run them on a link that worked. */
    // The three pads the endpoint needs, one digit each, read from the pad itself once the whole sequence has run: an
    // enable or a reset that another execution environment owns never moved, and a chip that never pulled CLKREQ# low
    // has not asked for its reference clock at all.
    const Pin &wlanEnPad = pin("wlan_en"), &perstPad = pin("perst"), &clkreqPad = pin("clkreq");
    b.pads = (rd(b, kWinTlmm, pinIo(wlanEnPad)) & 1u) * 100u + (rd(b, kWinTlmm, pinIo(perstPad)) & 1u) * 10u +
             (rd(b, kWinTlmm, pinIo(clkreqPad)) & 1u);
    // The same line read with the pin taken away from its function for a moment. While gpio103 carries pcie0_clk_req_n its value
    // goes to PARF and the GPIO block is not the reader, so 0 there says nothing; as a plain input with the pull-up this board
    // selects, only the endpoint can pull it down. The configuration is put back exactly as it was read, and nothing is driven.
    {
        const uint32_t saved = rd(b, kWinTlmm, pinCtl(clkreqPad));
        Pin probe = clkreqPad;
        probe.func = 0;
        probe.pull = 1;
        setPin(b, probe, pinConfig(1, 0, 2, false), -1);
        b.hw->udelay(b.hw->ctx, 200);
        b.clkreqSelf = rd(b, kWinTlmm, pinIo(clkreqPad)) & 1u;
        // The same line again with the pad pulled down: 0 both ways means something is holding CLKREQ# low against the pad's own
        // pull-up, which is the card asking for its reference clock.
        setPin(b, probe, pinConfig(-1, 0, 2, false), -1);
        b.hw->udelay(b.hw->ctx, 200);
        b.clkreqSelfDown = rd(b, kWinTlmm, pinIo(clkreqPad)) & 1u;
        wr(b, kWinTlmm, pinCtl(clkreqPad), saved);
        b.hw->udelay(b.hw->ctx, 200);
    }
    // N535: the TCSR reference-clock gate, A/B'd with the card itself as the sensor. This whole thread of work rests on one
    // reading the endpoint gives freely: CLKREQ# held low, which on this bus means "give me a reference clock", while Android
    // reads the same line high with its link up. So the clock the card wants is not arriving here, and the question is which of
    // the gates between the crystal and that pad is the one that matters. Clear this gate, let the line settle, restore it and
    // sample after each: a line that moves proves the gate is on the card's clock path and the fault is above it.
    {
        const uint32_t gate = uint32_t(kTcsrPcie0ClkrefEn & 0xfff);
        clearBits(b, kWinTcsr, gate, kTcsrClkrefEnBit);
        b.hw->msleep(b.hw->ctx, 200);
        b.gateOff = rd(b, kWinTlmm, pinIo(clkreqPad)) & 1u;
        setBits(b, kWinTcsr, gate, kTcsrClkrefEnBit);
        b.hw->msleep(b.hw->ctx, 200);
        b.gateOn = rd(b, kWinTlmm, pinIo(clkreqPad)) & 1u;
        b.tcsrRd = rd(b, kWinTcsr, gate);
    }
    // N536: the same A/B on the chip's own reference clock. N535 settled the TCSR gate - CLKREQ# did not move when it was
    // cleared and restored - so the gate that feeds this card is not that one. The other candidate is the clock this driver
    // votes for and has never been able to verify: rf_clk1, the cnss node's only clock, 76.8 MHz in Android's own clock tree.
    // An accepted vote means the RSC took the command, not that a clock is running, so drop the vote, sample the line the card
    // uses to ask for a clock, restore it and sample again.
    if (b.refClockAddress != 0) {
        (void)pagani_ref_clock_vote(b.refClockAddress, 0);
        b.hw->msleep(b.hw->ctx, 200);
        b.refCkOff = rd(b, kWinTlmm, pinIo(clkreqPad)) & 1u;
        (void)pagani_ref_clock_vote(b.refClockAddress, 1);
        b.hw->msleep(b.hw->ctx, 200);
        b.refCkOn = rd(b, kWinTlmm, pinIo(clkreqPad)) & 1u;
    }
    // N537: the sensor itself. Every reading in this thread rests on one claim - that the card holds CLKREQ# low because it is
    // alive and asking for a clock - and that claim has never been tested against the card being off. N535 and N536 both said
    // "no reaction", which is only meaningful if the line really follows the card. Take WLAN_EN away, let the module's own
    // rails collapse for 300 ms and sample the same line: if it stays low with the card unpowered, nothing on the card is
    // driving it and the "it is asking" reading was worth nothing.
    {
        // N538: N537 read the line in function mode, where pcie0_clk_req_n goes to PARF and the GPIO input path is not the
        // reader - the comment above the original probe says so, and a 0 there says nothing at all, which is exactly what N537
        // got. So take the proper probe: the pin as a plain input with this board's pull-up, which only something on the far
        // side can pull down. Once with the module enabled, once with WLAN_EN taken away for 300 ms, then put everything back.
        const Pin &kl = pin("clkreq");
        Pin probe = kl;
        probe.func = 0;
        probe.pull = 1;
        const uint32_t savedCtl = rd(b, kWinTlmm, pinCtl(kl));
        setPin(b, probe, pinConfig(1, 0, 2, false), -1);
        b.hw->udelay(b.hw->ctx, 200);
        b.ckEnOn = rd(b, kWinTlmm, pinIo(kl)) & 1u;
        const Pin &en = pin("wlan_en");
        setPin(b, en, pinConfig(en.pull, 0, en.driveMa, true), 0);
        b.hw->msleep(b.hw->ctx, 300);
        b.ckEnOff = rd(b, kWinTlmm, pinIo(kl)) & 1u;
        setPin(b, en, pinConfig(1, 0, 16, true), 1);
        b.hw->msleep(b.hw->ctx, 50);
        wr(b, kWinTlmm, pinCtl(kl), savedCtl);
        b.hw->udelay(b.hw->ctx, 200);
    }
    // The three pins the card itself drives - and now each of them read twice, once with the pad pulled up and once with it pulled
    // down, which is the difference N148 turns on.
    //
    // With a pull-up, a line nobody drives reads 1, which is also what a line the card is holding high reads: that ambiguity is why
    // this driver has been able to report "the card's PMU came up, sw_ctrl is 1" on every boot while nothing on the card ever moved.
    // With a pull-down the same line reads 0 unless something is actively driving it high. So the pair separates three states that
    // looked identical before: driven high (up=1, down=1), driven low (up=0, down=0), and floating (up=1, down=0). A card whose
    // digital side is not running at all leaves its sign-of-life lines floating, and that is a different fault from a card that is
    // running and simply never terminates on PCIe.
    {
        const char *names[3] = {"sw_ctrl", "wlan_sw_ctrl", "dev_sol"};
        uint32_t up = 0, down = 0;
        for (unsigned i = 0; i < 3; ++i) {
            const Pin &pad = pin(names[i]);
            const uint32_t saved = rd(b, kWinTlmm, pinCtl(pad));
            Pin probe = pad;
            probe.func = 0;
            setPin(b, probe, pinConfig(1, 0, 2, false), -1);
            b.hw->udelay(b.hw->ctx, 200);
            up = up * 10 + (rd(b, kWinTlmm, pinIo(pad)) & 1u);
            setPin(b, probe, pinConfig(-1, 0, 2, false), -1);
            b.hw->udelay(b.hw->ctx, 200);
            down = down * 10 + (rd(b, kWinTlmm, pinIo(pad)) & 1u);
            wr(b, kWinTlmm, pinCtl(pad), saved);
            b.hw->udelay(b.hw->ctx, 200);
        }
        b.solPads = up;
        b.solPadsDown = down;
    }
    // N457: whether PERST# reaches the card at all, which no register on this side can answer - the pad reading high only says the
    // pad drives. The card's own sign-of-life line does answer it: on Android, with the link up, dev_sol reads high. Drive the reset
    // low, sample it, release, sample again. Follows = the reset arrives and the module is alive behind it. Stays low = either the
    // line is not the card's reset or nothing on the card is running to report it.
    {
        const Pin &devSol = pin("dev_sol"), &perstNow = pin("perst");
        const uint32_t cfg = pinConfig(perstNow.pull, 0, perstNow.driveMa, true);
        setPin(b, perstNow, cfg, 0);
        b.hw->msleep(b.hw->ctx, 30);
        b.devSolLow = rd(b, kWinTlmm, pinIo(devSol)) & 1u;
        setPin(b, perstNow, cfg, 1);
        b.hw->msleep(b.hw->ctx, 60);
        b.devSolHigh = rd(b, kWinTlmm, pinIo(devSol)) & 1u;
    }
    // N502: the same line against the other control this driver owns. Android reads dev_sol high with the card running and the
    // link up, and this board reads it low through every build - but "low" alone does not say whether the card is refusing to
    // start or simply never saw the enable. So: sample it, take the enable away for 200 ms, sample it again, put it back, and
    // sample once more after 300 ms. A line that moves with the enable is a card that is running and being held by a start-up
    // condition this sequence gets wrong; a line that never moves is not answering this driver at all.
    {
        const Pin &devSol = pin("dev_sol"), &en = pin("wlan_en");
        const uint32_t enCfg = pinConfig(-1, 0, 2, true);
        pagani_wifi_sweep[2] = rd(b, kWinTlmm, pinIo(devSol)) & 1u;
        setPin(b, en, enCfg, 0);
        b.hw->msleep(b.hw->ctx, 200);
        pagani_wifi_sweep[3] = rd(b, kWinTlmm, pinIo(devSol)) & 1u;
        setPin(b, en, enCfg, 1);
        b.hw->msleep(b.hw->ctx, 300);
        pagani_wifi_sweep[4] = rd(b, kWinTlmm, pinIo(devSol)) & 1u;
    }
    // The PHY's power state and the Cesta start register as they stand after the wait, so one line answers whether the PHY is
    // really up and whether the state machine was ever released.
    b.phyPcs = rd(b, kWinPhy, phy::kPcsStatus1);
    b.phyPdn = rd(b, kWinPhy, phy::kPowerDownControl);
    b.smGate = rd(b, kWinSm, kSmStartOffset);
    /* N637: the PCS state at the moment the wait gave up, on the panel - 0x86 is the vendor's own "ready" reading
     * (bit 6 clear), 0x41/0x40 the never-ready one. Taken here because this is a read this driver already makes. */
    pagani_wifi_phy[4] = int32_t(b.phyPcs & 0xffu);
    pagani_wifi_phy[5] = int32_t(b.smGate & 0xfffu);
    pw_text_start(&t, text, sizeof text);
    pw_text_str(&t, "[wifi] link");
    pw_text_kx(&t, "ltssm", b.parfLtssm);
    pw_text_kx(&t, "elbi", b.elbi);
    pw_text_kx(&t, "sysctrl", b.sysCtrl);
    pw_text_kx(&t, "mhiclk", b.mhiClk);
    pw_text_kd(&t, "gen", (b.linkStatus >> 16) & 0xf);
    pw_text_kd(&t, "width", (b.linkStatus >> 20) & 0x3f);
    pw_text_kd(&t, "ms", b.linkMs);
    pw_text_kd(&t, "perst_low_ms", b.perstLowMs);
    line(b, text);
    // The same reading into the console's own log, so a video of the log is enough while the panel still shows it: the state
    // PARF reports, the state the endpoint-side block reports (the vendor's own source for it), their peaks, how many times the
    // wait polled (a handful means the CPU never got a slot, which is what an unhandled endpoint looks like) and the three pads.
    {
        PwText c;
        char ctext[80];
        pw_text_start(&c, ctext, sizeof ctext);
        pw_text_str(&c, "PW lt=");
        pw_text_hex(&c, state);
        pw_text_str(&c, " el=");
        pw_text_hex(&c, es);
        pw_text_str(&c, " max=");
        pw_text_hex(&c, b.elbiLtssmMax);
        pw_text_str(&c, " n=");
        pw_text_udec(&c, b.linkPolls);
        pw_text_str(&c, " pad=");
        pw_text_udec(&c, b.pads);
        boot_progress_log(ctext);
    }
    // N467: Android's L0 dump gives the whole PARF block a known-good word each, so the failing side needs the same
    // fifteen words at the same moment rather than one guess per build. PARF is safe to read (only the PHY window and
    // the Cesta sequencer reset the phone when read), so the block is sampled once, here, right where the wait gave
    // up: 2c48 4c 40 | 00 24 1a8 | 174 230 2c4 | 350 354 358 | 35c 634.
    {
        // N468: the same dump, aimed at the low block Android just gave: 00 10 14 | 18 1c 28 | 2c 34 38 | 3c 44 48 |
        // 50 2b0 24. 0x28 (0xa93f), 0x34 (0x151520), 0x38 (0x7979), 0x10 (0x73), 0x14/0x18 (0x10000), 0x1c (0x101010)
        // are non-zero on a working port and this driver has never written any of them.
        static const uint16_t kOff[15] = {0x00, 0x10, 0x14, 0x18, 0x1c, 0x28, 0x2c, 0x34, 0x38,
                                          0x3c, 0x44, 0x48, 0x50, 0x2b0, 0x24};
        for (unsigned i = 0; i < 15; ++i) pagani_wifi_parf[i] = rd(b, kWinParf, kOff[i]);
        // N471: every branch of the PCIe clock block as one halted-bitmap, plus the two words that have no explanation yet. Bit i is
        // the CBCR's CLK_OFF for offset 0x6b000 + 4*i, so a set bit is a branch whose clock is not running.
        uint32_t halted = 0;
        for (unsigned i = 0; i < 24; ++i) {
            if (rd(b, kWinGcc, 0x6b000u + 4u * i) & (1u << 31)) halted |= 1u << i;
        }
        pagani_wifi_gcc[0] = halted;
        pagani_wifi_gcc[1] = rd(b, kWinParf, 0x28);
    }
    }
    gLinkEndParf = int32_t(rd(b, kWinParf, parf::kLtssm));   /* N742: link state when this step reports success */
    gLinkEndElbi = int32_t(rd(b, kWinDbi, 0xf28u));
    if (!up) return failed(b, kStepLinkUp, kErrLink, "no L0 within the wait");
    // A trained link is a line in the log too, because with the link step stopped here on purpose the screen may never get far
    // enough to paint anything.
    boot_progress_log("PW LINK UP");
    if ((rc = done(b, kStepLinkUp))) return rc;

    // The first request that leaves the SoC.
    guard(b, "config");
    /* N1009/N1010: the round stops after this line with nothing more in the window; find out whether the SoC's own iATU
     * block (a plain register window, no PCIe request) is what stalls, or the first access that leaves the SoC.
     * The guard above turns the quiet holding on, which suppresses every following trace line: let go of it first. */
    letGo(b);
    line(b, "[wifi] n1010 quiet released");
    line(b, "[wifi] n1009 atu enter");

    // Outbound iATU region 0 (unrolled, at the iATU base) turns the 1 MiB configuration window into type 0 accesses to bus 1.
    wr(b, kWinAtu, atu::kLowerBase, uint32_t(kConfig));
    wr(b, kWinAtu, atu::kUpperBase, uint32_t(kConfig >> 32));
    wr(b, kWinAtu, atu::kLimit, uint32_t(kConfig + 0xfffff));
    wr(b, kWinAtu, atu::kUpperLimit, uint32_t((kConfig + 0xfffff) >> 32));
    wr(b, kWinAtu, atu::kLowerTarget, 1u << 24);
    wr(b, kWinAtu, atu::kUpperTarget, 0);
    wr(b, kWinAtu, atu::kCtrl1, atu::kTypeCfg0);
    wr(b, kWinAtu, atu::kCtrl2, atu::kEnable);
    line(b, "[wifi] n1009 atu wrote");
    for (unsigned i = 0; i < 5 && !(rd(b, kWinAtu, atu::kCtrl2) & atu::kEnable); ++i) b.hw->udelay(b.hw->ctx, 10);
    {
        char at[96];
        PwText aq;
        pw_text_start(&aq, at, sizeof at);
        pw_text_str(&aq, "[wifi] n1009 atu ctrl2");
        pw_text_hex(&aq, rd(b, kWinAtu, atu::kCtrl2));
        line(b, at);
    }
    if (!(rd(b, kWinAtu, atu::kCtrl2) & atu::kEnable)) return failed(b, kStepEndpointId, kErrAtu, "iATU region 0 not enabled");
    // N664: on the N663 boot the endpoint answered 17cb:110e once, in the retry probe that made this step reachable - and then
    // this read saw all ones. The reason is the order of the link stage: the probe runs first, and every A/B diagnostic after it
    // (the dev_sol PERST# pulse, the two WLAN_EN take-aways, the CLKREQ# pulls, the TCSR and rf_clk drops) powers or resets the
    // card again, so by the time the first configuration request leaves the SoC the card is back in training. Repeat the exact
    // recipe that worked - PERST# released over a restarted state machine, then 300 ms - here, in front of the request, and
    // give the identity two seconds; a second edge for a card whose PMU is still settling.
    {
        const Pin &perstPad = pin("perst");
        const uint32_t perstCfg = pinConfig(perstPad.pull, 0, perstPad.driveMa, true);
        for (unsigned round = 0; round < 2 && b.endpointId != kEndpointVendorDevice; ++round) {
            if (round) {
                setPin(b, perstPad, perstCfg, 0);
                b.hw->msleep(b.hw->ctx, 10);
                restartLtssm(b);
                b.hw->msleep(b.hw->ctx, 10);
            }
            setPin(b, perstPad, perstCfg, 1);
            b.hw->msleep(b.hw->ctx, 300);
            /* N1005: a configuration read with the link down is the one access that can stall the SoC (the boot before this
             * printed "guard config" and nothing else). Sample PARF's LTSSM first and only issue the read in L0; log the
             * state of the first attempts so a hung round's log says whether the link ever trained. */
            letGo(b);
            {
                char nt[96];
                PwText nt2;
                pw_text_start(&nt2, nt, sizeof nt);
                pw_text_str(&nt2, "[wifi] n1005 round");
                pw_text_udec(&nt2, round);
                line(b, nt);
            }
            unsigned cfgTries = 0, cfgSkips = 0;
            uint32_t lastLtssm = 0;
            for (unsigned i = 0; i < 200; ++i) {
                lastLtssm = rd(b, kWinParf, parf::kLtssm);
                const uint32_t state = lastLtssm & 0x3fu;
                if (i < 3 || (state == 0x10u && cfgTries < 3)) {
                    char lt[96];
                    PwText lq;
                    pw_text_start(&lq, lt, sizeof lt);
                    pw_text_str(&lq, "[wifi] n1005 ltssm poll");
                    pw_text_udec(&lq, i);
                    pw_text_str(&lq, " st");
                    pw_text_hex(&lq, state);
                    pw_text_str(&lq, " tries");
                    pw_text_udec(&lq, cfgTries);
                    pw_text_str(&lq, " skip");
                    pw_text_udec(&lq, cfgSkips);
                    line(b, lt);
                }
                if (state != 0x10u) {   /* not L0: never touch configuration space here */
                    ++cfgSkips;
                    b.hw->msleep(b.hw->ctx, 10);
                    continue;
                }
                b.endpointId = rd(b, kWinCfg, 0);
                ++cfgTries;
                if (b.endpointId == kEndpointVendorDevice) break;
                b.hw->msleep(b.hw->ctx, 10);
            }
            {
                char cs[96];
                PwText cq;
                pw_text_start(&cq, cs, sizeof cs);
                pw_text_str(&cq, "[wifi] n1005 cfg done tries");
                pw_text_udec(&cq, cfgTries);
                pw_text_str(&cq, " skip");
                pw_text_udec(&cq, cfgSkips);
                pw_text_str(&cq, " lt");
                pw_text_hex(&cq, lastLtssm);
                line(b, cs);
            }
        }
    }
    pw_text_start(&t, text, sizeof text);
    pw_text_str(&t, "[wifi] endpoint");
    pw_text_kx(&t, "id", b.endpointId);
    pw_text_kx(&t, "class", rd(b, kWinCfg, 8));
    pw_text_kx(&t, "subsys", rd(b, kWinCfg, 0x2c));
    line(b, text);
    if (b.endpointId != kEndpointVendorDevice) return failed(b, kStepEndpointId, kErrEndpoint, "not 17cb:110e");
    {   /* N732: does the PHY's status move when the TCSR branch is toggled on a running block? */
        static const uint32_t kStat[4] = {0x410u, 0x418u, 0x41cu, 0x420u};
        const uint32_t gate = uint32_t(kTcsrPcie0ClkrefEn & 0xfff);
        for (unsigned i = 0; i < 4; ++i) gTogBefore[i] = int32_t(rd(b, kWinPhy, kStat[i]));
        gTogTcsr[0] = int32_t(rd(b, kWinTcsr, gate));
        clearBits(b, kWinTcsr, gate, kTcsrClkrefEnBit);
        b.hw->udelay(b.hw->ctx, 500);
        for (unsigned i = 0; i < 4; ++i) gTogOff[i] = int32_t(rd(b, kWinPhy, kStat[i]));
        gTogTcsr[1] = int32_t(rd(b, kWinTcsr, gate));
        setBits(b, kWinTcsr, gate, kTcsrClkrefEnBit);
        b.hw->udelay(b.hw->ctx, 500);
        for (unsigned i = 0; i < 4; ++i) gTogOn[i] = int32_t(rd(b, kWinPhy, kStat[i]));
        gTogTcsr[2] = int32_t(rd(b, kWinTcsr, gate));
        gLinkOk = int32_t((rd(b, kWinDbi, 0xf28u) >> 12) & 0x3fu);
        gLinkLtssm = int32_t(rd(b, kWinParf, parf::kLtssm));
    }
    /* N680: this read is the only PCIe access that has ever succeeded from this SoC - everything after the link stage returns finds
     * config space dead (N677: 0 of 2000 reads over a second, and the reset edge repeated in stage 4 changes nothing). The window is
     * this one; size and place BAR0 in it now, while the endpoint is answering, and let stage 4 only map the result. */
    if (!b.barBytes) {
        const uint32_t saved = rd(b, kWinCfg, 0x10);
        uint32_t mask = 0;
        for (unsigned attempt = 0; attempt < 20 && !mask; ++attempt) {
            wr(b, kWinCfg, 0x10, 0xffffffffu);
            mask = rd(b, kWinCfg, 0x10);
            if (mask == 0xffffffffu) mask = 0;          /* a dead window: all ones is not a size mask, try again */
        }
        wr(b, kWinCfg, 0x10, saved);
        /* N686: no publish here any more - the panel keeps the numbers N685 took at kernel entry. */
        (void)mask;
        (void)saved;
        const uint32_t bytes = mask ? ~(mask & ~0xfu) + 1 : 0;
        if (mask && !(mask & 1u) && bytes && bytes <= kMemBytes) {
            const uint64_t address = (kMemBase + bytes - 1) & ~uint64_t(bytes - 1);
            if (address + bytes <= kMemBase + kMemBytes) {
                wr(b, kWinCfg, 0x10, uint32_t(address) | (mask & 0xfu));
                if ((mask & 6u) == 4u) wr(b, kWinCfg, 0x14, 0);
                wr(b, kWinCfg, 0x04, (rd(b, kWinCfg, 0x04) & 0xffffu) | 0x6u);
                b.barMask = mask;
                b.barValue = rd(b, kWinCfg, 0x10);
                b.command = rd(b, kWinCfg, 0x04);
                b.barAddress = address;
                b.barBytes = bytes;
            }
        }
    }
    gIdParf = int32_t(rd(b, kWinParf, parf::kLtssm));   /* N739: link state when the identity was read */
    gIdElbi = int32_t(rd(b, kWinDbi, 0xf28u));
    rc = done(b, kStepEndpointId);
    letGo(b);
    return rc;
}

// ---- stage 4: the MEM window and BAR0 ----
int endpoint(Bringup &b)
{
    if (!b.hw) return kErrArgument;
    /* N697: lt= the word at CRM base + 0x37c (the only non-zero one in that sub-block), v= how many words of the whole mapped
     * window (0x1d01000..0x1d07000) read non-zero. */
    pagani_wifi_smdbg[30] = int32_t(gCrmWords[0]);
    pagani_wifi_extra[5] = int32_t(gCrmWords[1]);
    diagFill(b);   /* N707: rows 10-12 */
    /* N676: N675 measured PARF 0x1b0 = 0x905 here - LTSSM enabled, state 0x05 (configuration), not L0 - while the step before this
     * stage had just read the endpoint's identity (17cb:110e). The link reaches L0 for a moment and falls back into configuration, so
     * config space answers in windows, and N670/N671's three reset-and-recycle rounds changed nothing. Wait for it instead: the
     * identity must read the same three times in a row (30 ms of stability), and the BAR sizing below retries while it comes back
     * all ones. */
    // region 1: memory, the CPU window to the same PCI addresses; the root port forwards the window to bus 1
    const uint32_t r1 = atu::kRegionStride;
    wr(b, kWinAtu, r1 + atu::kLowerBase, uint32_t(kMemBase));
    wr(b, kWinAtu, r1 + atu::kUpperBase, uint32_t(kMemBase >> 32));
    wr(b, kWinAtu, r1 + atu::kLimit, uint32_t(kMemBase + kMemBytes - 1));
    wr(b, kWinAtu, r1 + atu::kUpperLimit, uint32_t((kMemBase + kMemBytes - 1) >> 32));
    wr(b, kWinAtu, r1 + atu::kLowerTarget, uint32_t(kMemBase));
    wr(b, kWinAtu, r1 + atu::kUpperTarget, uint32_t(kMemBase >> 32));
    wr(b, kWinAtu, r1 + atu::kCtrl1, atu::kTypeMem);
    wr(b, kWinAtu, r1 + atu::kCtrl2, atu::kEnable);
    for (unsigned i = 0; i < 5 && !(rd(b, kWinAtu, r1 + atu::kCtrl2) & atu::kEnable); ++i) b.hw->udelay(b.hw->ctx, 10);
    if (!(rd(b, kWinAtu, r1 + atu::kCtrl2) & atu::kEnable)) return failed(b, kStepMemWindow, kErrAtu, "iATU region 1 not enabled");
    // type 1 header memory base (bits 15:4 = address bits 31:20) and limit (31:20)
    wr(b, kWinDbi, dbi::kMemBaseLimit,
       uint32_t(((kMemBase + kMemBytes - 1) & 0xfff00000u) | ((kMemBase >> 16) & 0xfff0u)));
    int rc = done(b, kStepMemWindow);
    if (rc) return rc;

    /* N680: sized and placed inside the link stage's own window, the only one there has ever been; nothing left to do here. */
    if (b.barBytes) return done(b, kStepBar);
    // BAR0: size it, put it at the first address of the window aligned to its size, memory decoding and bus mastering on.
    /* N676: while the link is unsteady a config read comes back all ones; size the BAR again rather than failing on one bad window. */
    uint32_t saved = 0xffffffffu;
    b.barMask = 0xffffffffu;
    for (unsigned attempt = 0; attempt < 100 && b.barMask == 0xffffffffu; ++attempt) {
        if (attempt) b.hw->msleep(b.hw->ctx, 10);
        saved = rd(b, kWinCfg, 0x10);
        wr(b, kWinCfg, 0x10, 0xffffffffu);
        b.barMask = rd(b, kWinCfg, 0x10);
        wr(b, kWinCfg, 0x10, saved);
        if (b.barMask == 0xffffffffu) {
            /* N739: the endpoint stopped answering. Re-arm the clock select and the state machine before the next try. */
            wr(b, kWinParf, parf::kPhyRefclk, 0x1019u);
            setBits(b, kWinParf, parf::kLtssm, parf::kLtssmEnable);
            ++gBarRetries;
        }
    }
    gBarParf = int32_t(rd(b, kWinParf, parf::kLtssm));   /* N739: link state when the sizing gave up */
    gBarElbi = int32_t(rd(b, kWinDbi, 0xf28u));
    /* N669: one code (-402/-14) covers three different faults, so the two numbers the panel already carries are borrowed here: lt= is
     * the sizing mask (0xffffffff means the endpoint stopped answering config space after the memory window - a dropped link, not a
     * BAR; 0xffe00004 is the phone's own 2 MiB 64-bit BAR0) and v= is the value read back after the address was written. */
    /* N674: the two probe values below are what the panel's lt=/v= show now; the mask is kept in the log only. */
    const uint32_t size = ~(b.barMask & ~0xfu) + 1;
    if (!(b.barMask & ~0xfu) || !size || size > kMemBytes || (b.barMask & 1u))
        return failed(b, kStepBar, kErrBar, "BAR0 not a memory BAR of a size the window holds");
    const uint64_t address = (kMemBase + size - 1) & ~uint64_t(size - 1);
    if (address + size > kMemBase + kMemBytes) return failed(b, kStepBar, kErrBar, "BAR0 does not fit the window");
    wr(b, kWinCfg, 0x10, uint32_t(address) | (b.barMask & 0xfu));
    if ((b.barMask & 6u) == 4u) wr(b, kWinCfg, 0x14, 0);
    wr(b, kWinCfg, 0x04, (rd(b, kWinCfg, 0x04) & 0xffffu) | 0x6u);
    b.barValue = rd(b, kWinCfg, 0x10);
    b.command = rd(b, kWinCfg, 0x04);
    (void)b.barValue;
    b.barAddress = address;
    b.barBytes = size;
    char text[160];
    PwText t;
    pw_text_start(&t, text, sizeof text);
    pw_text_str(&t, "[wifi] bar0");
    pw_text_kx(&t, "mask", b.barMask);
    pw_text_kx(&t, "value", b.barValue);
    pw_text_kx(&t, "bytes", size);
    pw_text_kx(&t, "command", b.command);
    line(b, text);
    if ((b.barValue & ~0xfu) != uint32_t(address)) return failed(b, kStepBar, kErrBar, "BAR0 did not take its address");
    return done(b, kStepBar);
}

// N208: PERST# driven from outside the sequence, for the one question the heartbeat can still ask the card.
void perstDrive(Bringup &b, int level)
{
    const Pin &p = pin("perst");
    setPin(b, p, pinConfig(p.pull, 0, p.driveMa, true), level ? 1 : 0);
}

/* N1030: hardware reset for the driver recovery path: assert PERST#, drop the enable, then run the power and link
 * stages again so ath12k can start MHI on a fresh endpoint. Called from PaganiWifi.cpp's miro_wifi_hw_reset(). */
int hwReset(Bringup &b)
{
    perstDrive(b, 0);
    setPin(b, pin("wlan_en"), pinConfig(-1, 0, 2, true), 0);
    b.hw->msleep(b.hw->ctx, 200);
    int rc = powerOn(b);
    if (rc) return rc;
    rc = linkUp(b);
    if (rc) return rc;
    /* N1033: PERST# cleared the endpoint`s BAR0 - size and program it again */
    b.barBytes = 0;
    return endpoint(b);
}

uint32_t linkPads(Bringup &b)
{
    const Pin &wlanEnPad = pin("wlan_en"), &perstPad = pin("perst"), &clkreqPad = pin("clkreq");
    return (rd(b, kWinTlmm, pinIo(wlanEnPad)) & 1u) * 100u + (rd(b, kWinTlmm, pinIo(perstPad)) & 1u) * 10u +
           (rd(b, kWinTlmm, pinIo(clkreqPad)) & 1u);
}

uint32_t phyStatusWord(Bringup &b) {return rd(b, kWinPhy, phy::kPcsStatus1);}
// The two words whose disagreement would be a silent, self-inflicted training failure: PORT_LINK_CTRL's lane field and
// LINK_WIDTH_SPEED_CONTROL's. Both should say one lane after this build.
uint32_t dbiWidthWord(Bringup &b) {return rd(b, kWinDbi, 0x80c);}
uint32_t dbiPortLinkWord(Bringup &b) {return rd(b, kWinDbi, 0x710);}
uint32_t dbiLinkStatusWord(Bringup &b) {return rd(b, kWinDbi, 0x80);}

uint32_t phyResetBits(Bringup &b)
{
    return (rd(b, kWinGcc, kBcrPciePhy) & 1u) | ((rd(b, kWinGcc, kBcrPciePhyCom) & 1u) << 1);
}

uint32_t phyResetBoot(Bringup &b) {return (b.phyBcrBlk & 1u) | ((b.phyBcrCom & 1u) << 1);}

uint32_t phyConfigWord(Bringup &b) {return rd(b, kWinPhy, 0x164);}
uint32_t clkreqPadSelf(Bringup &b) {return b.clkreqSelf;}
uint32_t cardClkreqDown(Bringup &b) {return b.clkreqSelfDown;}
// Three digits: WLAN_EN as it read while driven low, PERST# as it read while driven low, and CLKREQ# as it read while PERST#
// was still asserted. 000/0xx is a working set of pads; a leading 1 with both driven low means the pad is not driving.
uint32_t pinEdgeWord(Bringup &b) {return b.padWlanLow * 100u + b.padPerstLow * 10u + b.clkreqBefore;}
uint32_t cardSolPads(Bringup &b) {return b.solPads;}
uint32_t cardSolPadsDown(Bringup &b) {return b.solPadsDown;}
uint32_t pvClkLowWord(Bringup &b) {return b.pvClkLow;}
uint32_t pvClkHighWord(Bringup &b) {return b.pvClkHigh;}
uint32_t pvSwAfterCycleWord(Bringup &b) {return b.pvSwAfterCycle;}
uint32_t pvLtAfterCycleWord(Bringup &b) {return b.pvLtAfterCycle;}
uint32_t pv7ProbeWord(Bringup &b) {return b.pv7Probe;}
uint32_t pv7LtssmWord(Bringup &b) {return b.pv7Ltssm;}
uint32_t pv8ProbeWord(Bringup &b) {return b.pv8Probe;}
uint32_t pv8LtssmWord(Bringup &b) {return b.pv8Ltssm;}
uint32_t pv9OnUpWord(Bringup &b) {return b.pv9OnUp;}
uint32_t pv9OnDownWord(Bringup &b) {return b.pv9OnDown;}
uint32_t pv9OnClkWord(Bringup &b) {return b.pv9OnClk;}
uint32_t pv9OffUpWord(Bringup &b) {return b.pv9OffUp;}
uint32_t pv9OffDownWord(Bringup &b) {return b.pv9OffDown;}
uint32_t pv9OffClkWord(Bringup &b) {return b.pv9OffClk;}
uint32_t hostSolWord(Bringup &b) {return b.hostSolPad;}
// Every branch's CLK_OFF bit as the clock controller reports it now, one bit per kBranches entry. The branches the clock framework
// checks by vote report it truthfully, so a bit set here is a clock that is not running - and the reference clock the endpoint needs
// is one of them (pcie_0_phy_rchng).
uint32_t branchHalts(Bringup &b) {return readHalts(b);}

uint32_t gccVoteWord(Bringup &b) {return rd(b, kWinGcc, 0x52008);}
uint32_t gccPipeMuxWord(Bringup &b) {return rd(b, kWinGcc, kPipeMux);}
uint32_t parfLtssmWord(Bringup &b) {return rd(b, kWinParf, parf::kLtssm);}
// N161: the reference-clock gate read whole, live. Mainline's tcsrcc-sm8750.c declares this very bit as a clk *branch*
// (tcsr_pcie_0_clkref_en, halt_reg 0x0, halt_check BRANCH_HALT_DELAY) - so bit 0 enables it and **bit 31 is its own CLK_OFF**,
// the branch's halt status in the same word. This driver has only ever looked at bits 1:0, and an enabled gate whose source is
// not running reads back exactly like a working one on those two bits while driving nothing at all into the endpoint. That is
// the last thing that can be true of this link: every register on the host side matches a working Android, the PHY takes all
// 128 words, the card pulls CLKREQ# low asking for the clock, and the endpoint never presents a receiver termination.
uint32_t tcsrClkrefWord(Bringup &b) {return rd(b, kWinTcsr, uint32_t(kTcsrPcie0ClkrefEn & 0xfff));}
// The same word's neighbours as the control: UFS's clkref branch (0x1000) and USB3's (0x3000) are driven for the whole boot on
// this phone, so their bit 31 says what a running branch of this controller reads and their bit 0 says what an enabled one reads.
uint32_t tcsrClkrefAt(Bringup &b, uint32_t offset) {return rd(b, kWinTcsr, offset);}
uint32_t cestaCfgWord(Bringup &b) {return rd(b, kWinParf, parf::kCestaConfig);}
uint32_t parfAny(Bringup &b, uint32_t off) {return rd(b, kWinParf, off);}
uint32_t ltssmWindowWord(Bringup &b) {return ltssmWindow(b);}
uint32_t win19Word(Bringup &b) {return b.win19;}
uint32_t win100Word(Bringup &b) {return b.win100;}
uint32_t gccWord(Bringup &b, uint32_t off) {return rd(b, kWinGcc, off);}
uint32_t btEnWord(Bringup &b) {return uint32_t(b.btEn);}
uint32_t winMaskWord(Bringup &b) {return b.winMask;}
uint32_t winChangesWord(Bringup &b) {return b.winChanges;}
uint32_t winNonzeroWord(Bringup &b) {return b.winNonzero;}
uint32_t cbcrReadyWord(Bringup &b, unsigned which)
{
    return which == 0 ? b.cbcrAuxReady : which == 1 ? b.cbcrRchngReady : b.cbcrPipeReady;
}
uint32_t smDbgWord(Bringup &b, uint32_t off) {return rd(b, kWinSm, off);}
uint32_t clkreqOvrWord(Bringup &b) {return rd(b, kWinParf, parf::kClkreqOverride);}
uint32_t rchngCfgWord(Bringup &b) {return rd(b, kWinGcc, kRchngRcg + 4);}
uint32_t gpll0Word(Bringup &b) {return rd(b, kWinGcc, 0);}
uint32_t dbiLinkWord(Bringup &b) {return rd(b, kWinDbi, dbi::kLinkControlStatus);}
uint32_t dbiDebug0Word(Bringup &b) {return rd(b, kWinDbi, dbi::kPortDebug0);}
uint32_t dbiDebug1Word(Bringup &b) {return rd(b, kWinDbi, dbi::kPortDebug1);}
// N139: a second and third opinion on the link, from registers that are not the two this driver has been reading. PARF's own
// interrupt status latches every event the controller raised - a link-up, a link-down, a bandwidth change - and it is cleared by
// nothing here, so a status that is no longer zero is proof the state machine did something even if its state field reads detect.
// PARF 0x230 is the wrapper's status word and DWC's PORT_DEBUG1 bit 4 is the datapath's own "link up". PARF says detect.active and
// the endpoint-side block says 0; if either of these two disagrees with both, the state field has been misread all along.
uint32_t dbiWord(Bringup &b, uint32_t off) {return rd(b, kWinDbi, off);}
uint32_t parfIntWord(Bringup &b) {return rd(b, kWinParf, parf::kIntAllStatus);}
uint32_t parfStatWord(Bringup &b) {return rd(b, kWinParf, parf::kStatus);}

}  // namespace pagani_wifi
