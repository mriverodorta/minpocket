/* SPDX-License-Identifier: GPL-2.0-only */
#include "../library-paths.h"
#include <assert.h>
int main(void)
{
    assert(!strcmp(mp_library_default_core("Roms/gba/Cart.GBA"), "mgba"));
    assert(!strcmp(mp_library_default_core("Games/snes/Cart.SFC"), "mednafen_supafaust"));
    assert(!strcmp(mp_library_default_core("SD2/0123456789abcdef0123456789abcdef-p1/Roms/snes/Cart.smc"), "mednafen_supafaust"));
    assert(!strcmp(mp_library_default_core("Roms/psx/Disc.chd"), "pcsx_rearmed"));
    assert(!strcmp(mp_library_default_core("Roms/psx/Set.m3u"), "pcsx_rearmed"));
    assert(!strcmp(mp_library_default_core("Roms/Sony PlayStation (PS)/Disc.bin"), "pcsx_rearmed"));
    assert(!mp_library_default_core("Roms/genesis/Cart.bin"));
    assert(!mp_library_default_core("Roms/segacd/Disc.chd"));
    assert(!strcmp(mp_library_default_core("Roms/Game Boy Advance (GBA)/Cart.zip"), "mgba"));
    assert(!strcmp(mp_library_default_core("Roms/Super Nintendo/Cart.zip"), "mednafen_supafaust"));
    assert(!mp_library_default_core("Roms/unclassified/Cart.zip"));
    assert(!strcmp(mp_library_default_core("Roms/gbc/Cart.GBC"), "gambatte"));
    assert(!strcmp(mp_library_default_core("Games/Game Boy Color/Cart.zip"), "gambatte"));
    assert(!strcmp(mp_library_default_core("Roms/Nintendo Game Boy Color (GBC)/Cart.zip"), "gambatte"));
    assert(!strcmp(mp_library_default_core("SD2/0123456789abcdef0123456789abcdef-p1/Roms/gbc/Cart.gbc"), "gambatte"));
    assert(!strcmp(mp_library_default_core("Roms/gb/Cart.GB"), "gambatte"));
    assert(!strcmp(mp_library_default_core("Games/Game Boy/Cart.zip"), "gambatte"));
    assert(!strcmp(mp_library_default_core("Roms/Nintendo Game Boy (GB)/Cart.zip"), "gambatte"));
    assert(!strcmp(mp_library_default_core("SD2/0123456789abcdef0123456789abcdef-p1/Roms/gb/Cart.gb"), "gambatte"));
    assert(!mp_library_default_core("Roms/unknown/Cart.zip"));
    assert(!strcmp(mp_library_default_core("Roms/nes/Cart.NES"), "fceumm"));
    assert(!strcmp(mp_library_default_core("Games/Famicom/Cart.zip"), "fceumm"));
    assert(!strcmp(mp_library_default_core("Roms/Nintendo Entertainment System (NES)/Cart.ZIP"), "fceumm"));
    assert(!strcmp(mp_library_default_core("SD2/0123456789abcdef0123456789abcdef-p1/Roms/nes/Cart.nes"), "fceumm"));
    assert(!mp_library_default_core("Roms/fds/Disk.fds"));
    assert(!mp_library_default_core(NULL));
    return 0;
}
