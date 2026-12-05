/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_LIBRARY_PATHS_H
#define MP_LIBRARY_PATHS_H

#include <fcntl.h>
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define MP_DATA_ROOT "/media/Data"
#define MP_DATA_SYSTEM "/System"
#define MP_DATA_LIBRARY MP_DATA_SYSTEM "/Library"
#define MP_DATA_CACHE MP_DATA_SYSTEM "/Cache"
#define MP_DATA_APPDATA MP_DATA_SYSTEM "/AppData"
#define MP_DATA_SETTINGS MP_DATA_SYSTEM "/Settings"
#define MP_DATA_DIAGNOSTICS MP_DATA_SYSTEM "/Diagnostics"
#define MP_DATA_PRIVATE MP_DATA_SYSTEM "/.minpocket"
#define MP_DATA_LAYOUT_READY "/run/minpocket-data-layout.ready"
#define MP_SD2_ROOT "/media/SD2"
/* Layout v2: the exFAT games partition (Roms and Bios are bound into MP_DATA_ROOT). */
#ifndef MP_GAMES_ROOT
#define MP_GAMES_ROOT "/media/Games"
#endif
#define MP_SAVE_ROOT MP_DATA_ROOT "/Saves"
#define MP_STATE_ROOT MP_DATA_ROOT "/States"
#define MP_SD2_ROM_PREFIX "SD2/"
#define MP_RETROARCH_ID "org.minpocket.retroarch"

/* Shared by Data setup and library indexing. Never replace existing entries. */
static inline int mp_library_prepare_user_directories(int root)
{
    const char *folders[] = {"Bios", "Palettes", "Roms", "Saves", "States"};
    for (size_t i = 0; i < sizeof folders / sizeof folders[0]; ++i) {
        if (mkdirat(root, folders[i], 0770) && errno != EEXIST)
            return -1;
        int fd = openat(root, folders[i], O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (fd < 0) return -1;
        close(fd);
    }
    int roms = openat(root, "Roms", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (roms < 0) return -1;
    const char *systems[] = {"gb", "gbc", "gba", "nes", "snes", "psx"};
    int result = 0;
    for (size_t i = 0; i < sizeof systems / sizeof systems[0]; ++i) {
        if (mkdirat(roms, systems[i], 0770) && errno != EEXIST) {
            result = -1;
            break;
        }
        int fd = openat(roms, systems[i], O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (fd < 0) {
            result = -1;
            break;
        }
        close(fd);
    }
    close(roms);
    /* Shared emulator palettes (owner request 2026-12-02): Palettes/gb (Gambatte custom palettes,
     * <game>.pal or default.pal) and Palettes/nes (FCEUmm nes.pal). */
    int palettes = result ? -1 : openat(root, "Palettes", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (palettes >= 0) {
        const char *palette_systems[] = {"gb", "nes"};
        for (size_t i = 0; i < sizeof palette_systems / sizeof palette_systems[0]; ++i)
            if (mkdirat(palettes, palette_systems[i], 0770) && errno != EEXIST) result = -1;
        close(palettes);
    } else if (!result) result = -1;
    return result;
}

static inline int mp_library_rom_directory(const char *name, size_t length)
{
    return (length == 4 && !strncasecmp(name, "Roms", length)) ||
           (length == 5 && !strncasecmp(name, "Games", length));
}

static inline int mp_library_is_gba(const char *relative)
{
    const char *extension = relative ? strrchr(relative, '.') : NULL;
    return extension && !strcasecmp(extension, ".gba");
}

/* Qualified system defaults. */
static inline const char *mp_library_default_core(const char *relative)
{
    const char *extension = relative ? strrchr(relative, '.') : NULL;
    if (!extension) return NULL;
    if (!strcasecmp(extension, ".gba")) return "mgba";
    if (!strcasecmp(extension, ".gbc")) return "gambatte";
    if (!strcasecmp(extension, ".gb")) return "gambatte";
    if (!strcasecmp(extension, ".nes")) return "fceumm";
    if (!strcasecmp(extension, ".sfc") || !strcasecmp(extension, ".smc"))
        return "mednafen_supafaust";
    /* Archive and disc extensions need the catalog's system folder. */
    int archive = !strcasecmp(extension, ".zip");
    int disc = !strcasecmp(extension, ".cue") || !strcasecmp(extension, ".chd") ||
        !strcasecmp(extension, ".m3u") || !strcasecmp(extension, ".pbp") ||
        !strcasecmp(extension, ".iso") || !strcasecmp(extension, ".img") ||
        !strcasecmp(extension, ".bin");
    if (archive || disc) {
        const char *part = relative;
        while (*part) {
            const char *end = strchr(part, '/');
            if (!end) break;
            const char *tag = NULL, *limit = end;
            for (const char *p = part; p < end; ++p) if (*p == '(') tag = p;
            const char *first = tag && end > part && end[-1] == ')' ? tag + 1 : part;
            if (first != part) --limit;
            char name[256]; size_t n = 0;
            for (const char *p = first; p < limit && n + 1 < sizeof name; ++p)
                if (isalnum((unsigned char)*p)) name[n++] = (char)tolower((unsigned char)*p);
            name[n] = 0;
            if (archive && (!strcmp(name,"gba") || !strcmp(name,"gameboyadvance") || !strcmp(name,"nintendogameboyadvance")))
                return "mgba";
            if (archive && (!strcmp(name,"gbc") || !strcmp(name,"gameboycolor") || !strcmp(name,"nintendogameboycolor")))
                return "gambatte";
            if (archive && (!strcmp(name,"gb") || !strcmp(name,"gameboy") || !strcmp(name,"nintendogameboy")))
                return "gambatte";
            if (archive && (!strcmp(name,"nes") || !strcmp(name,"fc") || !strcmp(name,"famicom") ||
                            !strcmp(name,"nintendoentertainmentsystem") || !strcmp(name,"nintendofamicom")))
                return "fceumm";
            if (archive && (!strcmp(name,"snes") || !strcmp(name,"sfc") || !strcmp(name,"supernintendo") || !strcmp(name,"superfamicom")))
                return "mednafen_supafaust";
            if (!strcmp(name,"ps") || !strcmp(name,"ps1") || !strcmp(name,"psx") ||
                !strcmp(name,"playstation") || !strcmp(name,"sonyplaystation"))
                return "pcsx_rearmed";
            part = end + 1;
        }
    }
    return NULL;
}

static inline int mp_library_is_sd2(const char *relative)
{
    return !strncmp(relative, MP_SD2_ROM_PREFIX, sizeof MP_SD2_ROM_PREFIX - 1);
}

static inline int mp_library_sd2_volume(const char *name)
{
    static const char hex[] = "0123456789abcdef";
    if (strspn(name, hex) != 32 || strncmp(name + 32, "-p", 2))
        return 0;
    const char *part = name + 34;
    size_t digits = strspn(part, "0123456789");
    return digits && digits < 11 && !part[digits];
}

/* A catalog path never names an arbitrary file on either volume. */
static inline int mp_library_open_rom(const char *primary, const char *secondary,
                                      const char *relative)
{
    if (!relative || strlen(relative) >= 512)
        return -1;
    const char *root = primary;
    char volume[64] = "";
    if (mp_library_is_sd2(relative)) {
        relative += sizeof MP_SD2_ROM_PREFIX - 1;
        const char *slash = strchr(relative, '/');
        if (!secondary || !slash || slash == relative ||
            (size_t)(slash - relative) >= sizeof volume)
            return -1;
        memcpy(volume, relative, slash - relative);
        if (!mp_library_sd2_volume(volume))
            return -1;
        relative = slash + 1;
        root = secondary;
    }
    const char *slash = strchr(relative, '/');
    if (!slash || !mp_library_rom_directory(relative, slash - relative))
        return -1;

    int dir = open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (dir >= 0 && volume[0]) {
        int fd = openat(dir, volume, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        close(dir);
        dir = fd;
    }
    while (dir >= 0) {
        slash = strchr(relative, '/');
        size_t len = slash ? (size_t)(slash - relative) : strlen(relative);
        if (!len || len > 255 || relative[0] == '.') {
            close(dir);
            return -1;
        }
        char name[256];
        memcpy(name, relative, len);
        name[len] = 0;
        int fd = openat(dir, name, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW |
                                   (slash ? O_DIRECTORY : 0));
        close(dir);
        if (!slash) {
            struct stat st;
            if (fd >= 0 && (fstat(fd, &st) || !S_ISREG(st.st_mode))) {
                close(fd);
                return -1;
            }
            return fd;
        }
        dir = fd;
        relative = slash + 1;
    }
    return -1;
}

#endif
