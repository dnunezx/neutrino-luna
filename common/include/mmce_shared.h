// LUNA PS2 shared saves. Compiled by both the Neutrino and integrated OPL
// launchers. The caller provides fileXio and mmce_wait_ms after final boot I/O.
#ifndef LUNA_MMCE_SHARED_H
#define LUNA_MMCE_SHARED_H
#include <stdio.h>
#include <string.h>
#include <io_common.h>
#include <debug.h>
#include <kernel.h>

// At this boundary the frontend has closed input or has already been replaced.
// Never continue into a fallback loader on an uncertain physical card.
static __attribute__((noreturn)) void shared_abort(const char *reason)
{
    init_scr();
    scr_clear();
    scr_printf("\n\n  LUNA - MMCE launch stopped\n\n  %s\n\n  Check the Boot Card before restarting.\n", reason);
    for (;;) SleepThread();
}

enum {
    MC_PING = 1, MC_STATUS = 2, MC_GET_CARD = 3, MC_SET_CARD = 4,
    MC_GET_CHANNEL = 5, MC_SET_CHANNEL = 6, MC_BOOT = 1u << 24
};

static int shared_query(int command)
{
    return fileXioDevctl("mmce0:", command, NULL, 0, NULL, 0);
}

static int shared_ready(int card, int channel)
{
    return shared_query(MC_STATUS) == 0 && shared_query(MC_GET_CARD) == card &&
           shared_query(MC_GET_CHANNEL) == channel && shared_query(MC_STATUS) == 0;
}

// sd2psXtd can stop responding while it flushes the previous card. A command
// ACK or an early idle sample alone does not imply the new card is mounted.
static int shared_select(int command, unsigned value, int card, int channel)
{
    if (fileXioDevctl("mmce0:", command, &value, sizeof(value), NULL, 0) < 0)
        return 0;
    int stable = 0;
    for (int poll = 0; poll < 100; ++poll) {
        mmce_wait_ms(100);
        int status = shared_query(MC_STATUS);
        if (status < 0 && poll >= 8) return 0;
        if (status == 0 && shared_ready(card, channel)) {
            if (++stable == 2) return 1;
        } else {
            stable = 0;
        }
    }
    return 0;
}

// sd2psXtd automatically creates absent images and replaces wrong-sized ones.
// GETSTAT is read-only. Require a supported power-of-two size before selection.
static int shared_image(const char *path)
{
    iox_stat_t st = {0};
    if (fileXioGetStat(path, &st) != 0 || st.hisize) return 0;
    unsigned size = st.size;
    return size >= (512u << 10) && size <= (1u << 30) && !(size & (size - 1));
}

static int shared_numbered_image(unsigned card, unsigned channel)
{
    char path[72];
    snprintf(path, sizeof(path), "mmce0:/MemoryCards/PS2/Card%u/Card%u-%u.mcd",
             card, card, channel);
    return shared_image(path);
}

// Card index zero is also used for named/GameID cards. Require the PS2
// firmware profile that makes a Boot Card return possible, and retail paths.
static int shared_profile(void)
{
    char ini[512] __attribute__((aligned(64)));
    int fd = fileXioOpen("mmce0:/.sd2psx/settings.ini", FIO_O_RDONLY, 0);
    if (fd < 0) return 0;
    int n = fileXioRead(fd, ini, sizeof(ini));
    if (fileXioClose(fd) < 0 || n <= 0 || n >= (int)sizeof(ini)) return 0;
    ini[n] = 0;
    int ps2 = 0, mask = 0;
    for (char *line = ini; *line;) {
        char *end = line + strcspn(line, "\r\n");
        if (*end) *end++ = 0;
        if (*line == '[') ps2 = !strcmp(line, "[PS2]");
        else if (ps2) {
            if (!strncmp(line, "Autoboot=", 9)) {
                if (strcmp(line + 9, "ON")) return 0;
                mask |= 1;
            } else if (!strncmp(line, "GameID=", 7)) {
                if (strcmp(line + 7, "OFF")) return 0;
                mask |= 2;
            } else if (!strncmp(line, "Variant=", 8)) {
                if (strcmp(line + 8, "RETAIL")) return 0;
                mask |= 4;
            }
        }
        line = end;
    }
    return mask == 7;
}

static const char *shared_switch(unsigned card, unsigned channel)
{
    if (!card || card >= 65535 || !channel || channel > 255)
        return "Invalid shared card or channel. Check Storage.";
    int ping = shared_query(MC_PING);
    if (ping < 0 || (ping >> 16) != 1 || shared_query(MC_STATUS) != 0)
        return "MMCE slot 1 is missing or busy.";
    int boot = shared_query(MC_GET_CHANNEL);
    if (boot < 1 || boot > 255 || !shared_ready(0, boot))
        return "Select the Boot Card in slot 1 before launching.";
    if (!shared_profile())
        return "Check sd2psXtd PS2 settings. Autoboot ON, GameID OFF, RETAIL.";
    char path[72];
    snprintf(path, sizeof(path), "mmce0:/MemoryCards/PS2/BOOT/BootCard-%d.mcd", boot);
    if (!shared_image(path) && !(boot == 1 && shared_image("mmce0:/MemoryCards/PS2/BOOT/BootCard.mcd")))
        return "Cannot verify the Boot Card image.";
    // The pinned MMCEMAN selects channel 1 on SET_CARD. Command 0x0a
    // configures driver timings in this build, so never use it for selection.
    if (!shared_numbered_image(card, 1) || (channel != 1 && !shared_numbered_image(card, channel)))
        return "Check the shared image and channel 1. Both must already exist.";
    if (!shared_ready(0, boot)) return "Boot Card changed during launch.";
    if (shared_select(MC_SET_CARD, card, card, 1) &&
        (channel == 1 || shared_select(MC_SET_CHANNEL, channel, card, channel)))
        return NULL;

    // A lost ACK does not prove the device ignored the switch.
    for (int retry = 0; retry < 3; ++retry) {
        mmce_wait_ms(250);
        if (shared_select(MC_SET_CARD, MC_BOOT, 0, boot))
            return "Shared card switch failed. Boot Card restored.";
    }
    return "Boot Card restore unverified. Check slot 1 before restarting.";
}
#endif
