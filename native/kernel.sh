#!/bin/sh
set -eu
project=$1
cp -a /cache/sources/linux-7.3.1 /build/sources/
python3 - "$project" <<'PY'
import os
from pathlib import Path
import sys

project = Path(sys.argv[1])
recipe = (project / "devices/miniloong/boot/build-kernel.sh").read_text()
recipe = recipe.replace('src=$(python3 /project/scripts/kernel-source.py source-dir)',
                        'src=/build/sources/linux-7.3.1')
recipe = recipe.replace('/project/', f'{project}/')
# Use the base board wiring. The devnet fragment enables USB gadget and SDIO Wi-Fi.
recipe = "\n".join(line for line in recipe.splitlines()
                   if 'devnet/board-tail.dtsi' not in line and 'devnet/kernel.config' not in line)
anchor = 'export ARCH=arm64' 
assert anchor in recipe
recipe = recipe.replace(anchor, 'cat /minpocket-native/kernel.config >> /out/mp1-kernel.requested.config\n' + anchor)
if os.environ.get("MP1_PRODUCTION") == "1":
    recipe = recipe.replace(anchor, 'cat /production/kernel.config >> /out/mp1-kernel.requested.config\n' + anchor)
    gpu = os.environ.get("MP1_GPU_DRIVER", "mali")
    if gpu not in ("mali", "panfrost"):
        raise SystemExit("MP1_GPU_DRIVER must be mali or panfrost")
    if gpu == "mali":
        recipe = recipe.replace(anchor, 'cat /production/mali/kernel.config >> /out/mp1-kernel.requested.config\n' + anchor)

    copy_dts = 'cp "$board/rk3566-miniloong-diag.dts" "$src/arch/arm64/boot/dts/rockchip/"'
    copy_panel = 'cp "$board/panel-miniloong-pocket1.c" "$src/drivers/gpu/drm/panel/"'
    fbdev = "'CONFIG_DRM_FBDEV_EMULATION=y',\n              'CONFIG_DRM_CLIENT_DEFAULT_FBDEV=y',"
    assert all(recipe.count(item) == 1 for item in (copy_dts, copy_panel, fbdev))
    recipe = recipe.replace(copy_dts, copy_dts +
                            '\ncat /production/mp1.dtsi >> "$src/arch/arm64/boot/dts/rockchip/rk3566-miniloong-diag.dts"')
    recipe = recipe.replace(copy_panel, copy_panel + '\npython3 /production/kernel.py "$src"')
    if gpu == "mali":
        recipe = recipe.replace(copy_panel, copy_panel + '\nsh /production/mali/import-kbase.sh "$src" "${MP1_MALI_VENDOR:?Set MP1_MALI_VENDOR to the pinned vendor source tree}"')
    # Role-controlled RK817 VBUS for the USB2 PHY. The qualified kernel 7b69ded6
    # carried it from the earlier platform source tree; apply it first, before the
    # Mali import, kernel.py and the private USB patch. The PHY driver is compiled
    # only when USB support is configured, so release kernels are unaffected.
    recipe = recipe.replace(copy_panel, copy_panel + '\npython3 "$board/boot/prepare-usb-vbus.py" "$src"')
    # Pinned shared Launchpad/RK3566 fixes (ADC joystick axis codes, dw-hdmi,
    # rtw88 regulatory with a running radio, RK356x CPU idle states). The
    # qualified kernel 7b69ded6 carried them from the earlier platform tree.
    # Inserted last, so it runs first, as in that tree. The script verifies
    # checksums and accepts an already-patched source.
    recipe = recipe.replace(copy_panel, copy_panel + f'\npython3 {project}/scripts/apply-common-kernel-patches.py --source "$src" --record /out/common-kernel-patches.json --soc rk3566')

    battery = 'cat "$board/boot/fuel-gauge.dtsi"'
    assert recipe.count(battery) == 1
    recipe = recipe.replace(battery, battery + ' /production/rk817-calibration.dtsi')
    recipe = recipe.replace(fbdev, "'# CONFIG_DRM_FBDEV_EMULATION is not set',")
    if os.environ.get("MP1_EMMC") == "1":
        # eMMC todo 3.2 (opt-in): eMMC host in normal images, HS400ES, probe deferred until released.
        if os.environ.get("MP1_DEV_EMMC_READ") == "1":
            raise SystemExit("MP1_EMMC=1 replaces MP1_DEV_EMMC_READ=1; set only one")
        recipe = recipe.replace(anchor, 'cat /production/emmc.config >> /out/mp1-kernel.requested.config\n' + anchor)
        recipe = recipe.replace(copy_dts, copy_dts + '\ncat /production/emmc.dtsi >> "$src/arch/arm64/boot/dts/rockchip/rk3566-miniloong-diag.dts"')
        contract = "              '# CONFIG_MMC_SDHCI is not set',\n"
        assert recipe.count(contract) == 1
        recipe = recipe.replace(contract, "")
    # Every production kernel: networking and the SDIO Wi-Fi radio, the deferred USB gadget for adb, `reboot maskrom`
    # and pstore. Wi-Fi, SSH and adb start only after the second refresh, and SSH/adb only with root-owned developer
    # keys on Data (native/services.c). No device-tree flag distinguishes development devices.
    recipe = recipe.replace(anchor, 'cat /production/network.config >> /out/mp1-kernel.requested.config\n' + anchor)
    recipe = recipe.replace(anchor, 'cat /production/usb/kernel.config >> /out/mp1-kernel.requested.config\n' + anchor)
    if os.environ.get("MP1_DEV_EMMC_READ") == "1":
        # Opt-in read access to the internal eMMC for backups.
        recipe = recipe.replace(anchor, 'cat /production/dev/emmc-read.config >> /out/mp1-kernel.requested.config\n' + anchor)
        recipe = recipe.replace(copy_dts, copy_dts + '\ncat /production/dev/emmc-read.dtsi >> "$src/arch/arm64/boot/dts/rockchip/rk3566-miniloong-diag.dts"')
        # The first-display contract keeps the eMMC host off for normal images only.
        contract = "              '# CONFIG_MMC_SDHCI is not set',\n"
        assert recipe.count(contract) == 1
        recipe = recipe.replace(contract, "")
    # MP1_DEV_MASKROM=0 / MP1_DEV_PSTORE=0 leave them out (on by default).
    if os.environ.get("MP1_DEV_MASKROM", "1") == "1":
        recipe = recipe.replace(anchor, 'cat /production/recovery/maskrom.config >> /out/mp1-kernel.requested.config\n' + anchor)
        recipe = recipe.replace(copy_dts, copy_dts + '\ncat /production/recovery/maskrom.dtsi >> "$src/arch/arm64/boot/dts/rockchip/rk3566-miniloong-diag.dts"')
        recipe = recipe.replace(copy_panel, copy_panel + '\npython3 /production/recovery/maskrom-kernel.py "$src"')
    if os.environ.get("MP1_DEV_PSTORE", "1") == "1":
        recipe = recipe.replace(anchor, 'cat /production/recovery/pstore.config >> /out/mp1-kernel.requested.config\n' + anchor)
        recipe = recipe.replace(copy_dts, copy_dts + '\ncat /production/recovery/pstore.dtsi >> "$src/arch/arm64/boot/dts/rockchip/rk3566-miniloong-diag.dts"')
    recipe = recipe.replace(copy_dts, copy_dts + """
sed -n '/Stock MP1 routes its internal SDIO radio/,$p' "$board/devnet/board-tail.dtsi" >> "$src/arch/arm64/boot/dts/rockchip/rk3566-miniloong-diag.dts"
cat /production/wifi.dtsi >> "$src/arch/arm64/boot/dts/rockchip/rk3566-miniloong-diag.dts"
""")
elif os.environ.get("MP1_PROFILE_LINUX") == "1":
    recipe = recipe.replace(anchor, 'printf "%s\\n" CONFIG_KALLSYMS=y >> /out/mp1-kernel.requested.config\n' + anchor)
    panel = 'cp "$board/panel-miniloong-pocket1.c" "$src/drivers/gpu/drm/panel/"'
    assert panel in recipe
    recipe = recipe.replace(panel, panel + '\npython3 /minpocket-native/kernel-profile.py "$src"')
if os.environ.get("MP1_TEST_SD_UHS") == "1" and os.environ.get("MP1_TEST_FIRST_FRAME") != "1":
    recipe = recipe.replace(anchor, 'printf "%s\\n" CONFIG_DEBUG_FS=y >> /out/mp1-kernel.requested.config\n' + anchor)
identity = 'export ARCH=arm64 KBUILD_BUILD_USER=miniloong KBUILD_BUILD_HOST=first-display'
stamp = "export KBUILD_BUILD_TIMESTAMP='2026-11-03 00:00:00 UTC' KBUILD_BUILD_VERSION=1"
build_cmd = 'make -C "$src" O="$build" -j8 Image rockchip/rk3566-miniloong-diag.dtb'
assert all(recipe.count(item) == 1 for item in (identity, stamp, build_cmd))
# Same Debian GCC either way; the triplet name is recorded in CONFIG_CC_VERSION_TEXT.
reproduce = os.environ.get("MP1_KERNEL_REPRODUCE", "")
if reproduce == "7b69ded6":
    # Opt-in byte-exact rebuild of the qualified kernel (localdev/usb-debug-20261128/
    # kernel-r6/Image-usb-on). Its incremental build directory produced build #5 on
    # 2026-11-28 with a built-in initramfs generated earlier, at epoch 1795026889.
    recipe = recipe.replace(identity, 'export ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- '
                            'KBUILD_BUILD_USER=root KBUILD_BUILD_HOST=9007a0e0483a')
    recipe = recipe.replace(stamp, """mkdir -p /tmp/mp1-repro-bin
printf '#!/bin/sh\\nif [ "$#" = 0 ]; then printf "%%s\\\\n" "Sat Nov 28 16:53:02 UTC 2026"; else exec /usr/bin/date "$@"; fi\\n' > /tmp/mp1-repro-bin/date
chmod 755 /tmp/mp1-repro-bin/date
export PATH=/tmp/mp1-repro-bin:$PATH
unset KBUILD_BUILD_TIMESTAMP KBUILD_BUILD_VERSION""")
    recipe = recipe.replace(build_cmd, """KBUILD_BUILD_TIMESTAMP=@1795026889 make -C "$src" O="$build" -j8 usr/
sed -i 's/ -d "@1795026889"//; s/ -d @1795026889//' "$build/usr/.initramfs_data.cpio.cmd"
echo 4 > "$build/.version"
""" + build_cmd)
elif reproduce:
    raise SystemExit("Unknown MP1_KERNEL_REPRODUCE target")
else:
    recipe = recipe.replace(identity, 'export ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- '
                            'KBUILD_BUILD_USER=minpocket KBUILD_BUILD_HOST=mp1')
Path('/tmp/minpocket-kernel.sh').write_text(recipe)
PY
MP1_DEVNET=1 MP1_FUEL_GAUGE=1 MP1_PLATFORM=0 sh /tmp/minpocket-kernel.sh
if [ "${MP1_DEFER_RK817_CODEC:-0}" = 1 ]; then
    # Compile the modified codec even though the benchmark Image omits sound.
    make -C /build/sources/linux-7.3.1 O=/build/mp1-fuel-gauge-kernel ARCH=arm64 \
        sound/soc/codecs/rk817_codec.o
fi
if [ "${MP1_PROFILE_LINUX:-0}" = 1 ] && [ "${MP1_PRODUCTION:-0}" != 1 ]; then
    grep -qx 'CONFIG_KALLSYMS=y' linux.config
fi
if [ "${MP1_EMMC:-0}" = 1 ]; then
    for option in MMC_SDHCI MMC_SDHCI_PLTFM MMC_SDHCI_OF_DWCMSHC MMC_BLOCK; do
        grep -qx "CONFIG_${option}=y" linux.config
    done
fi
if [ "${MP1_TEST_SD_UHS:-0}" = 1 ]; then
    for option in MMC_BLOCK ROCKCHIP_IODOMAIN; do
        grep -qx "CONFIG_${option}=y" linux.config
    done
fi
if [ "${MP1_TEST_FIRST_FRAME:-0}" = 1 ]; then
    grep -qx '# CONFIG_DEBUG_FS is not set' linux.config
    grep -qx 'CONFIG_CHARGER_RK817=y' linux.config
    grep -qx 'CONFIG_RTC_DRV_RK808=y' linux.config
elif [ "${MP1_TEST_SD_UHS:-0}" = 1 ]; then
    grep -qx 'CONFIG_DEBUG_FS=y' linux.config
fi
forbidden="CONFIG_MODULES"
if [ "${MP1_PRODUCTION:-0}" = 1 ]; then
    for option in CPU_FREQ CPUFREQ_DT CPU_FREQ_DEFAULT_GOV_SCHEDUTIL CPU_FREQ_THERMAL FILE_LOCKING EXFAT_FS EXT4_FS VFAT_FS NLS_CODEPAGE_437 NLS_ISO8859_1 JOYSTICK_ADC SND_SOC_RK817 SND_SOC_ROCKCHIP_I2S_TDM SND_SIMPLE_CARD SND_SOC_SIMPLE_AMPLIFIER RTC_INTF_DEV NET UNIX CGROUPS MEMCG CGROUP_SCHED CFS_BANDWIDTH CGROUP_PIDS BLK_CGROUP BLK_DEV_THROTTLING WATCHDOG DW_WATCHDOG RD_ZSTD; do
        if ! grep -qx "CONFIG_${option}=y" linux.config; then
            echo "Missing MP1 production driver: CONFIG_$option" >&2
            exit 1
        fi
    done
    case "${MP1_GPU_DRIVER:-mali}" in
        mali) gpu_options="MALI_BIFROST MALI_BIFROST_DEVFREQ SYNC_FILE DMABUF_HEAPS_SYSTEM SPARSEMEM_VMEMMAP" ;;
        panfrost) gpu_options="DRM_PANFROST" ;;
        *) echo 'Unknown GPU driver' >&2; exit 1 ;;
    esac
    for option in $gpu_options; do
        grep -qx "CONFIG_${option}=y" linux.config
    done
    for option in SUSPEND NO_HZ_IDLE CPU_IDLE ARM_PSCI_CPUIDLE; do
        grep -qx "CONFIG_${option}=y" linux.config
    done
    grep -qx '# CONFIG_VT is not set' linux.config
    grep -qx '# CONFIG_KALLSYMS is not set' linux.config
else
    forbidden="$forbidden CONFIG_SOUND CONFIG_DRM_PANFROST"
fi
if [ "${MP1_PRODUCTION:-0}" = 1 ]; then
    for option in BINFMT_SCRIPT NET INET UNIX98_PTYS RTW88_8723DS PWRSEQ_SIMPLE EXT4_FS TMPFS USB_CONFIGFS_F_FS; do
        if ! grep -qx "CONFIG_${option}=y" linux.config; then
            echo "Missing MP1 network/USB feature: CONFIG_$option" >&2
            exit 1
        fi
    done
else
    forbidden="$forbidden CONFIG_NET"
fi
for option in $forbidden; do
    if grep -Eq "^${option}=[ym]" linux.config; then
        echo "Unexpected kernel feature: $option" >&2
        exit 1
    fi
done
