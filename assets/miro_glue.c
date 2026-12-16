/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Copyright (c) 2026, UniXNU contributors. All rights reserved.
 * Glue between the ported K90 kernel Wi-Fi layer (MiroMhi/) and this board's PaganiWifi component:
 * logging, firmware files, BAR/DMA accessors, and the staged entry the board calls at stage 6. */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <libkern/libkern.h>
#include <pexpert/pexpert.h>
#include "PaganiWifi.h"
#include "miro_mhi_private.h"

/* PaganiWifi.cpp exports the log line writer so every line reaches the UFS log window. */
extern void miro_trace_line(const char *line);

int annibale_wifi_say(const char *format, ...)
{
    char line[512];
    va_list ap;
    va_start(ap, format);
    const int n = vsnprintf(line, sizeof line, format, ap);
    va_end(ap);
    if (n > 0) {
        if ((size_t)n >= sizeof line) line[sizeof line - 2] = 0;
        miro_trace_line(line);
    }
    return n;
}

int mhi_pcie_say(const char *format, ...)
{
    char line[512];
    va_list ap;
    va_start(ap, format);
    const int n = vsnprintf(line, sizeof line, format, ap);
    va_end(ap);
    if (n > 0) {
        if ((size_t)n >= sizeof line) line[sizeof line - 2] = 0;
        miro_trace_line(line);
    }
    return n;
}

void mhi_pcie_pause(const char *what)
{
    if (what) { mhi_pcie_say("pcie: pause: %s\n", what); }
}

/* the card's event rings are polled here (the reference's own thread reads them), so no MSI is armed */
void mhi_pcie_msi_init(uint64_t sink)
{
	(void)sink;   /* isolated: the driver stack programs MSI itself; the kernel MHI path must not touch 0x820+ here */
}

/* The board's WifiBringup stage already planned the card's streams (0x1400/0x1401) as pass-through. */
int miro_smmu_streams_ready(void)
{
    return 1;
}

/* The firmware files the ported WLFW code asks for, by Linux's names, from this component's reader. */
const uint8_t *annibale_image_file(const char *dir, const char *name, uint64_t *size, int *disk_out)
{
    (void)dir;
    if (disk_out) *disk_out = 0;
    if (!name) return NULL;
    const char *local = name;
    if (!__builtin_strcmp(name, "amss20.bin") || !__builtin_strcmp(name, "amss.bin")) local = "amss.bin";
    else if (!__builtin_strcmp(name, "bdwlan.elf") || !__builtin_strcmp(name, "board.bin")) local = "board.bin";
    else if (!__builtin_strcmp(name, "regdb.bin")) local = "regdb.bin";
    else if (!__builtin_strcmp(name, "m3.bin")) local = "m3.bin";
    else if (!__builtin_strcmp(name, "tmel_peach_20.elf")) local = "tmel_peach_20.elf";
    else if (!__builtin_strcmp(name, "aux_ucode20.elf") || !__builtin_strcmp(name, "aux_ucode.bin")) local = "aux_ucode.bin";
    else if (!__builtin_strcmp(name, "qdss_trace_config_v2.cfg")) local = "qdss_trace_config_v2.cfg";
    const uint8_t *data = NULL;
    size_t bytes = 0;
    if (pagani_wifi_file(local, &data, &bytes) || data == NULL) return NULL;
    if (size) *size = bytes;
    return data;
}

/* Port entry: boot the firmware to mission mode (step 7); the isolation switch adds the QRTR
 * channels (step 8) and the WLFW QMI handshake (step 9). pagani-wifi-kmhi=1, 2 or 3. */
int miro_kernel_mhi_start(void)
{
    struct mhi_pcie_card card;
    card.parf = (vm_offset_t)miro_window_parf();
    card.dm_core = (vm_offset_t)miro_window_dbi();
    card.conf = (vm_offset_t)miro_window_cfg();
    card.bar0 = 0;
    mhi_pcie_say("kmhi: entry parf=%#llx dbi=%#llx conf=%#llx bar0=%#llx\n",
        (unsigned long long)card.parf, (unsigned long long)card.dm_core,
        (unsigned long long)card.conf, (unsigned long long)miro_bar0_va());
    if (!mhi_pcie_firmware(&card)) {
        mhi_pcie_say("kmhi: firmware boot failed\n");
        return -5;
    }
    mhi_pcie_say("kmhi: firmware is in mission mode (stage 1 done)\n");
    mhi_pcie_wake();   /* the card stays awake from mission mode on (Linux ath12k holds this doorbell) */
    int stage = 1;
    (void)PE_parse_boot_argn("pagani-wifi-kmhi", &stage, sizeof(stage));
    if (stage < 2) {
        mhi_pcie_say("kmhi: stopping after step 7 (pagani-wifi-kmhi=%d)\n", stage);
        return 0;
    }
    if (!mhi_pcie_ipcr()) {
        mhi_pcie_say("kmhi: the QRTR channels did not start\n");
        return -6;
    }
    mhi_pcie_say("kmhi: QRTR channels up (stage 2 done)\n");
    if (stage < 3) {
        mhi_pcie_say("kmhi: stopping after step 8 (pagani-wifi-kmhi=%d)\n", stage);
        return 0;
    }
    mhi_pcie_wlfw();
    mhi_pcie_wake();
    mhi_pcie_say("kmhi: WLFW handshake started (stage 3)\n");
    return 0;
}

/* Stubs for the phone features the ported files mention but this port does not run yet. */
void annibale_bt_start(void) {}
void annibale_bt_ios_early(void) {}
void annibale_bt_hci(void) {}
void annibale_lx_start(void) {}
void annibale_goodix(void) {}
void annibale_buttons(void) {}
void annibale_torch(void) {}
void annibale_audio(void) {}
void annibale_input(void) {}
