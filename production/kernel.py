"""Apply MP1 driver changes and lightweight startup measurements."""

from pathlib import Path
import os
import re
import sys

root = Path(sys.argv[1])

if os.environ.get("MP1_PROFILE_STARTUP") == "1":
    import subprocess
    subprocess.run([sys.executable, str(Path(__file__).parent / "startup-profile.py"), str(root)], check=True)


def patch(name, old, new):
    path = root / name
    source = path.read_text()
    if source.count(old) != 1:
        raise SystemExit(f"Expected one MP1 production anchor in {name}: {old}")
    path.write_text(source.replace(old, new, 1))


# RGA dmabuf import (T099 follow-up, 2026-12-03): rga_buf_init() sizes the RGA MMU table for the frame
# (sizeimage), but fill_descriptors() walked the whole imported scatterlist. Hantro decoder buffers are larger
# than the frame (motion-vector data after it), so importing them failed ("Failed to map video buffer to RGA")
# and GStreamer's v4l2convert fell back to a CPU copy of every frame. The check was also off by one (it wrote one
# entry past the table before failing). Map only the pages the RGA reads; the frame is at the buffer's start.
patch("drivers/media/platform/rockchip/rga/rga-buf.c",
      "\t\tif (n_desc > max_desc)\n\t\t\treturn -EINVAL;\n",
      "\t\tif (n_desc == max_desc)\n\t\t\tbreak;\n")
# Bound each plane by its own size, so a larger first plane cannot take the next plane's descriptors.
patch("drivers/media/platform/rockchip/rga/rga-buf.c",
      "\t\t\tn_desc = fill_descriptors(&rbuf->dma_desc[curr_desc],\n"
      "\t\t\t\t\t\t  rbuf->n_desc - curr_desc,\n",
      "\t\t\tn_desc = fill_descriptors(&rbuf->dma_desc[curr_desc],\n"
      "\t\t\t\t\t\t  min_t(size_t, rbuf->n_desc - curr_desc,\n"
      "\t\t\t\t\t\t\tDIV_ROUND_UP(f->pix.plane_fmt[i].sizeimage, PAGE_SIZE)),\n")


# RGA stride (T110): try_fmt always recomputed the minimum stride (width aligned to 4 bytes) and dropped the one the
# application asked for. Hantro decodes widths that are not a multiple of 16 (534, 644) into rows padded to 16
# pixels, so importing those frames failed ("Driver did not accept the new stride (wants 544, got 536)"). The RGA
# takes any 4-byte-aligned stride (vir_stride is in words); keep a larger aligned request for single-buffer formats.
patch("drivers/media/platform/rockchip/rga/rga.c",
      "\tconst struct rga_hw *hw = ctx->rga->hw;\n\tstruct v4l2_frmsize_stepwise frmsize = {\n",
      "\tconst struct rga_hw *hw = ctx->rga->hw;\n\tu32 requested_stride = pix_fmt->plane_fmt[0].bytesperline;\n"
      "\tconst struct v4l2_format_info *stride_info;\n\tstruct v4l2_frmsize_stepwise frmsize = {\n")
patch("drivers/media/platform/rockchip/rga/rga.c",
      "\tpix_fmt->field = V4L2_FIELD_NONE;\n\n\treturn 0;\n}\n\nstatic int vidioc_s_fmt",
      "\tpix_fmt->field = V4L2_FIELD_NONE;\n\n"
      "\tstride_info = v4l2_format_info(pix_fmt->pixelformat);\n"
      "\tif (stride_info && stride_info->mem_planes == 1 && stride_info->bpp[0] &&\n"
      "\t    requested_stride > pix_fmt->plane_fmt[0].bytesperline &&\n"
      "\t    !(requested_stride % hw->stride_alignment) &&\n"
      "\t    !((requested_stride * (stride_info->bpp_div[0] ?: 1)) % stride_info->bpp[0])) {\n"
      "\t\tstruct v4l2_pix_format_mplane wide = *pix_fmt;\n"
      "\t\tu32 padded = requested_stride * (stride_info->bpp_div[0] ?: 1) / stride_info->bpp[0];\n\n"
      "\t\t/* Size the padded rows like a frame that wide, keep the real width. */\n"
      "\t\tif (padded <= 8192 &&\n"
      "\t\t    !v4l2_fill_pixfmt_mp_aligned(&wide, wide.pixelformat, padded,\n"
      "\t\t\t\t\t\t wide.height, hw->stride_alignment) &&\n"
      "\t\t    wide.plane_fmt[0].bytesperline == requested_stride)\n"
      "\t\t\tpix_fmt->plane_fmt[0] = wide.plane_fmt[0];\n"
      "\t}\n\n\treturn 0;\n}\n\nstatic int vidioc_s_fmt")
# Bytes per pixel came from stride / width, which is wrong once rows are padded; take it from the format.
patch("drivers/media/platform/rockchip/rga/rga-hw.c",
      "\tpixel_width = y_stride / frm->pix.width;\n",
      "\tpixel_width = format_info->bpp[0] / (format_info->bpp_div[0] ?: 1);\n")


# Avoid repeatedly loading the stable vmemmap base during RAM page setup.
# Keep this change separate from the qualified Panfrost fallback.
if os.environ.get("MP1_GPU_DRIVER", "mali") == "mali":
    import subprocess
    subprocess.run([sys.executable, str(Path(__file__).parent / "memory-init.py"),
                    str(root)], check=True)


pinctrl = "drivers/pinctrl/pinctrl-rockchip.c"
source = (root / pinctrl).read_text()
table = re.search(r"static const struct of_device_id rockchip_pinctrl_dt_match\[\] = \{\n.*?\n\};",
                  source, re.S)
if not table or table[0].count('"rockchip,rk3568-pinctrl"') != 1:
    raise SystemExit("Expected the RK3568 pin controller table")
patch(pinctrl, table[0], """static const struct of_device_id rockchip_pinctrl_dt_match[] = {
	{ .compatible = "rockchip,rk3568-pinctrl", .data = &rk3568_pin_ctrl },
	{},
};""")

patch("drivers/gpu/drm/panel/panel-miniloong-pocket1.c", """ gpiod_set_value_cansleep(ctx->enable_gpio, 1);
 msleep(120);
 gpiod_set_value_cansleep(ctx->reset_gpio, 1);
 msleep(120);
 gpiod_set_value_cansleep(ctx->reset_gpio, 0);
 msleep(120);""", """ gpiod_set_value_cansleep(ctx->enable_gpio, 1);
 fsleep(5000);
 gpiod_set_value_cansleep(ctx->reset_gpio, 1);
 fsleep(1000);
 gpiod_set_value_cansleep(ctx->reset_gpio, 0);
 fsleep(10000);""")

bridge = "drivers/gpu/drm/bridge/synopsys/dw-mipi-dsi.c"
patch(bridge, "\tdw_mipi_dsi_wait_for_two_frames(adjusted_mode);",
      "\tif (drm_mode_vrefresh(adjusted_mode) > 60)\n\t\tdw_mipi_dsi_wait_for_two_frames(adjusted_mode);")
patch("drivers/gpu/drm/rockchip/rockchip_drm_drv.c", "\tdrm_client_setup(drm_dev, NULL);",
      "\t/* MinPocket sets the panel mode from its DRM launcher. */")
import subprocess
subprocess.run([sys.executable, str(Path(__file__).parent / "display.py"), str(root)], check=True)
(root / "include/linux/minpocket-display.h").write_text(
    (Path(__file__).parent / "display-profile.h").read_text())
(root / "init/minpocket-display.c").write_text(
    (Path(__file__).parent / "display-profile.c").read_text())

sd_host = "drivers/mmc/host/dw_mmc-rockchip.c"
# SD tuning (owner decision 2026-12-02, with rockchip,desired-num-phases = <36> in mp1.dtsi): the MMC core gives
# each tuning read a 150 ms data timeout, which this controller caps at ~112 ms plus 10 ms of software slack. A bad
# sample phase that never sends a start bit therefore cost ~122 ms per boot. A 64-byte tuning block arrives within
# microseconds at a working phase, so tuning reads get 2 ms.
patch("drivers/mmc/host/dw_mmc.c", "\tif (data) {\n\t\tdw_mci_set_data_timeout(host, data->timeout_ns);",
      """\tif (data) {
		unsigned int timeout_ns = data->timeout_ns;

		if (cmd->opcode == MMC_SEND_TUNING_BLOCK || cmd->opcode == MMC_SEND_TUNING_BLOCK_HS200)
			timeout_ns = min_t(unsigned int, timeout_ns, 2 * NSEC_PER_MSEC);
		dw_mci_set_data_timeout(host, timeout_ns);""")
patch(sd_host, "static int dw_mci_rockchip_probe(", """static bool minpocket_sd_ready;
module_param_named(minpocket_sd_ready, minpocket_sd_ready, bool, 0200);

static int dw_mci_rockchip_probe(""")
patch(sd_host, "\tif (!pdev->dev.of_node)",
      '\tif (of_property_read_bool(pdev->dev.of_node, "minipocket,defer-sd") &&\n'
      '\t    !READ_ONCE(minpocket_sd_ready))\n\t\treturn -ENODEV;\n\n'
      '\tif (!pdev->dev.of_node)')
if os.environ.get("MP1_EMMC") == "1":
    # eMMC todo 3.2 (opt-in): same deferral as the SD host. With minipocket,defer-emmc the eMMC host returns
    # -ENODEV at boot, so no eMMC work runs before Home; userspace sets the parameter and binds the device.
    emmc_host = "drivers/mmc/host/sdhci-of-dwcmshc.c"
    patch(emmc_host, "static int dwcmshc_probe(struct platform_device *pdev)\n{", """static bool minpocket_emmc_ready;
module_param_named(minpocket_emmc_ready, minpocket_emmc_ready, bool, 0200);

static int dwcmshc_probe(struct platform_device *pdev)
{""")
    patch(emmc_host, "\tpltfm_data = device_get_match_data(&pdev->dev);",
          '\tif (of_property_read_bool(pdev->dev.of_node, "minipocket,defer-emmc") &&\n'
          '\t    !READ_ONCE(minpocket_emmc_ready))\n\t\treturn -ENODEV;\n\n'
          '\tpltfm_data = device_get_match_data(&pdev->dev);')
(root / "init/minpocket-clock.c").write_text(
    (Path(__file__).parent / "boot-clock.c").read_text())
(root / "init/minpocket-boost.c").write_text(
    (Path(__file__).parent / "boot-boost.c").read_text())
makefile = root / "init/Makefile"
makefile.write_text(makefile.read_text() + "\nobj-y += minpocket-clock.o minpocket-display.o minpocket-boost.o\n")
# The UI CPU/GPU lease objects are appended after minpocket-late.o below. That
# link order matches the qualified kernel 7b69ded6 and keeps its layout.

# Wi-Fi starts after the second refresh (minpocket-services).
for filename, signature, probe_anchor in (
    ("drivers/mmc/host/dw_mmc-rockchip.c", "static int dw_mci_rockchip_probe(",
     "\tif (!pdev->dev.of_node)"),
    ("drivers/mmc/core/pwrseq_simple.c", "static int mmc_pwrseq_simple_probe(",
     "\tpwrseq = devm_kzalloc(dev, sizeof(*pwrseq), GFP_KERNEL);"),
):
    patch(filename, signature, """static bool minpocket_wifi_ready;
module_param_named(minpocket_wifi_ready, minpocket_wifi_ready, bool, 0200);

""" + signature)
    patch(filename, probe_anchor,
          '\tif (of_property_read_bool(pdev->dev.of_node, "minipocket,defer-wifi") &&\n'
          '\t    !READ_ONCE(minpocket_wifi_ready))\n\t\treturn -ENODEV;\n\n'
          + probe_anchor)

# Keep the RK817 counter and boot estimate used by the current MP1 image.
for number in (1, 2, 3, 4, 5, 7):
    with (Path(__file__).parent / f"patches/rk817/{number}.patch").open("rb") as mail:
        subprocess.run(["patch", "--batch", "--fuzz=0", "-p1"],
                       cwd=root, stdin=mail, check=True)

charger = "drivers/power/supply/rk817_charger.c"
patch(charger, "\tint ret, reg, tmp, off_cnt, bat_uv, boot_soc, table_soc;",
               "\tint ret, reg, tmp, off_cnt = -1, bat_uv, boot_soc, table_soc;")
patch(charger, """\t\tregmap_bulk_read(rk808->regmap, RK817_GAS_GAUGE_Q_PRES_H3,
\t\t\t\t bulk_reg, 4);
\t\ttmp = get_unaligned_be32(bulk_reg);""", """\t\tret = regmap_bulk_read(rk808->regmap, RK817_GAS_GAUGE_Q_PRES_H3,
\t\t\t\t       bulk_reg, sizeof(bulk_reg));
\t\ttmp = ret ? 0 : get_unaligned_be32(bulk_reg);""")
patch(charger, '\t\tdev_dbg(charger->dev,\n\t\t\t"boot: counter',
               '\t\tdev_info(charger->dev,\n\t\t\t"MinPocket RK817 v4: counter')
patch(charger, """\tret = rk817_initialize_coulomb_counter(charger, boot_charge_mah);
\tif (ret)""", """\tdev_info(charger->dev, "MinPocket RK817 v4: selected=%d reseed_mah=%u boot_uv=%d first_boot=%d\\n",
\t\t charger->soc, boot_charge_mah, charger->boot_voltage_uv, first_boot);
\tret = rk817_initialize_coulomb_counter(charger, boot_charge_mah);
\tif (ret)""")

subprocess.run([sys.executable, str(Path(__file__).parent / "rk817-boot-estimator.py"), str(root)], check=True)

patch(charger, "\t\tcharger->fcc_mah = val->intval / 1000;", """		if (charger->bat_charge_full_design_uah == 4000000 &&
		    charger->fcc_mah == 3853 && val->intval == 4000000) {
			if (!charger->plugged_in || charger->charge_status != CHARGE_FINISH)
				return -EBUSY;
			/* Reseed at Full, including when this cycle was already calibrated. */
			charger->soc_cal = 0;
		}
		charger->fcc_mah = val->intval / 1000;""")

if os.environ.get("MP1_RK817_OFF_DIAGNOSTIC") == "1":  # opt-in diagnostic, never in a published build
    mfd = "drivers/mfd/rk8xx-i2c.c"
    patch(mfd, "#include <linux/regmap.h>", "#include <linux/regmap.h>\n#include <linux/unaligned.h>\n#include <linux/slab.h>")
    probe = "static int rk8xx_i2c_probe(struct i2c_client *client)"
    helper = (Path(__file__).parent / "dev/rk817-snapshot.inc").read_text()
    patch(mfd, probe, helper + "\n" + probe)
    patch(mfd, "\treturn rk8xx_probe(&client->dev, data->variant, client->irq, regmap);", """	if (data->variant == RK817_ID &&
	    device_property_read_bool(&client->dev, "system-power-controller")) {
		char *snapshot __free(kfree) = kmalloc(PAGE_SIZE, GFP_KERNEL);
		int ret;

		if (snapshot) {
			ret = minpocket_rk817_snapshot(regmap, snapshot);
			if (ret >= 0)
				dev_info(&client->dev, "MinPocket RK817 early: %s", snapshot);
			else
				dev_warn(&client->dev, "MinPocket RK817 early read failed: %d\\n", ret);
		}
		ret = devm_device_add_group(&client->dev, &minpocket_rk817_group);
		if (ret)
			dev_warn(&client->dev, "MinPocket RK817 sysfs setup failed: %d\\n", ret);
	}

	return rk8xx_probe(&client->dev, data->variant, client->irq, regmap);""")


# RTL8723DS can report ready with a different eFuse address during probe.
efuse = "drivers/net/wireless/realtek/rtw88/efuse.c"
patch(efuse, "static int rtw_dump_physical_efuse_map(", """#define MP1_EFUSE_ADDRESS_RETRIES 3
#define MP1_EFUSE_RETRY_TIMEOUT_US 250

static int mp1_efuse_retry_read(struct rtw_dev *rtwdev, u32 request, u32 *sample)
{
	u32 expected = BIT_EF_FLAG | (request & BITS_EF_ADDR);
	int attempt, ret;

	for (attempt = 1; attempt <= MP1_EFUSE_ADDRESS_RETRIES; attempt++) {
		rtw_write32(rtwdev, REG_EFUSE_CTRL, request);
		ret = read_poll_timeout(rtw_read32, *sample,
					(*sample & (BIT_EF_FLAG | BITS_EF_ADDR)) == expected,
					5, MP1_EFUSE_RETRY_TIMEOUT_US, true,
					rtwdev, REG_EFUSE_CTRL);
		if (!ret)
			return attempt;
	}

	return -ETIMEDOUT;
}

static int rtw_dump_physical_efuse_map(""")
patch(efuse, "\tu32 cnt;", """	u32 cnt;
	bool check_address = chip->id == RTW_CHIP_TYPE_8723D &&
			     rtw_hci_type(rtwdev) == RTW_HCI_TYPE_SDIO;
	unsigned int recovered = 0, retries = 0;""")
patch(efuse, "\tfor (addr = 0; addr < size; addr++) {", """	for (addr = 0; addr < size; addr++) {
		u32 request;
""")
patch(efuse, "\t\trtw_write32(rtwdev, REG_EFUSE_CTRL, efuse_ctl & (~BIT_EF_FLAG));", """		request = efuse_ctl & ~BIT_EF_FLAG;
		rtw_write32(rtwdev, REG_EFUSE_CTRL, request);""")
patch(efuse, "\t\t*(map + addr) = (u8)(efuse_ctl & BIT_MASK_EF_DATA);", """		if (check_address &&
		    (efuse_ctl & BITS_EF_ADDR) != (request & BITS_EF_ADDR)) {
			int attempts = mp1_efuse_retry_read(rtwdev, request, &efuse_ctl);

			if (attempts < 0) {
				dev_err(rtwdev->dev, "eFuse read failed after retries at address %#x\\n", addr);
				rtw_chip_efuse_grant_off(rtwdev);
				return attempts;
			}

			recovered++;
			retries += attempts;
		}

		*(map + addr) = (u8)(efuse_ctl & BIT_MASK_EF_DATA);""")
patch(efuse, "\trtw_chip_efuse_grant_off(rtwdev);\n\n\treturn 0;", """	rtw_chip_efuse_grant_off(rtwdev);

	if (recovered)
		dev_info(rtwdev->dev, "eFuse recovered %u address mismatches in %u retries\\n",
			 recovered, retries);

	return 0;""")


# Keep codec defaults out of PMIC discovery. The deferred codec probe owns them.
core = "drivers/mfd/rk8xx-core.c"
table = (root / core).read_text().split("rk817_pre_init_reg[] = {", 1)[1].split("};", 1)[0]
codec_begin = "\t/* Codec specific registers */\n"
codec_end = "\t{RK817_GPIO_INT_CFG"
codec_init = table[table.index(codec_begin):table.index(codec_end)]
register = r"\{ (RK817_CODEC_\w+), MASK_ALL, (0x[0-9a-f]+) \},"
codec_registers = re.sub(register, r"{ \1, \2 },", codec_init)
for row in codec_init.splitlines()[1:]:
    if not row.lstrip().startswith("/*") and not re.fullmatch(register, row.strip()):
        raise SystemExit(f"Unexpected RK817 codec register entry: {row}")
patch(core, codec_init, "")
codec = "sound/soc/codecs/rk817_codec.c"
probe = "static int rk817_platform_probe(struct platform_device *pdev)"
patch(codec, probe, """/* Program the codec when its driver loads. */
static const struct reg_sequence rk817_codec_defaults[] = {
""" + codec_registers.removeprefix(codec_begin) + """};

""" + probe)
register_component = "\tret = devm_snd_soc_register_component(&pdev->dev, &soc_codec_dev_rk817,"
patch(codec, register_component, """
\tfor (size_t i = 0; i < ARRAY_SIZE(rk817_codec_defaults); i++) {
\t\tconst struct reg_sequence *entry = &rk817_codec_defaults[i];

\t\tret = regmap_update_bits(rk808->regmap, entry->reg, MASK_ALL, entry->def);
\t\tif (ret) {
\t\t\tdev_err_probe(&pdev->dev, ret, "Failed to initialize codec register %#x\\n",
\t\t\t\t      entry->reg);
\t\t\tgoto err_clk;
\t\t}
\t}

""" + register_component)

# The watchdog driver was deferred already, but its core still created a worker
# and registered its class during boot. Keep both parts on the post-frame path.
patch("drivers/watchdog/watchdog_core.c", "static int __init watchdog_deferred_registration(void)",
      "static int watchdog_deferred_registration(void)")
patch("drivers/watchdog/watchdog_core.c", "static int __init watchdog_init(void)",
      "int minpocket_register_watchdog_core(void)")
patch("drivers/watchdog/watchdog_core.c", "subsys_initcall_sync(watchdog_init);", "")
patch("drivers/watchdog/watchdog_dev.c", "int __init watchdog_dev_init(void)",
      "int watchdog_dev_init(void)")
patch("drivers/watchdog/watchdog_core.h", "extern int __init watchdog_dev_init(void);",
      "extern int watchdog_dev_init(void);")

# CPU capabilities are captured during CPU bring-up. Only the diagnostic
# /sys/devices/system/cpu/cpu*/regs objects and hotplug callbacks move here.
patch("arch/arm64/kernel/cpuinfo.c", "static int __init cpuinfo_regs_init(void)",
      "#include <linux/minpocket-late.h>\n\nint minpocket_register_cpuinfo(void)")
patch("arch/arm64/kernel/cpuinfo.c", "device_initcall(cpuinfo_regs_init);", "")

# compute_batch_value reads the global online-CPU count. Running it through
# every already-online CPU repeats the same calculation and serializes boot
# behind CPU-hotplug workers. Compute it once while hotplug is locked, then
# retain the original callback for every subsequent online/offline transition.
patch("lib/percpu_counter.c", """\tret = cpuhp_setup_state(CPUHP_AP_ONLINE_DYN, "lib/percpu_cnt:online",
\t\t\t\tcompute_batch_value, NULL);""", """\tcpus_read_lock();
\tcompute_batch_value(0);
\tret = cpuhp_setup_state_nocalls_cpuslocked(CPUHP_AP_ONLINE_DYN,
\t\t\t\t"lib/percpu_cnt:online", compute_batch_value, NULL);
\tcpus_read_unlock();""")

# Register the same built-in drivers after the launcher confirms its second frame.
gpu_driver = os.environ.get("MP1_GPU_DRIVER", "mali")
if gpu_driver not in ("mali", "panfrost"):
    raise SystemExit("MP1_GPU_DRIVER must be mali or panfrost")

late_drivers = (
    ("drivers/watchdog/dw_wdt.c", "dw_wdt_driver", "watchdog"),
    ("drivers/rtc/rtc-rk808.c", "rk808_rtc_driver", "rtc"),
    ("drivers/power/supply/rk817_charger.c", "rk817_charger_driver", "charger"),
    ("drivers/gpu/drm/panfrost/panfrost_drv.c", "panfrost_driver", "gpu"),
    ("drivers/iio/adc/rockchip_saradc.c", "rockchip_saradc_driver", "saradc"),
    ("drivers/input/joystick/adc-joystick.c", "adc_joystick_driver", "joystick"),
    ("sound/soc/codecs/rk817_codec.c", "rk817_codec_driver", "codec"),
    ("sound/soc/rockchip/rockchip_i2s_tdm.c", "rockchip_i2s_tdm_driver", "i2s"),
    ("sound/soc/codecs/simple-amplifier.c", "simple_amp_driver", "amplifier"),
    ("sound/soc/generic/simple-card.c", "simple_card", "audio_card"),
)
prototypes = ["int minpocket_register_watchdog_core(void);\n",
              "int minpocket_register_cpuinfo(void);\n",
              "int minpocket_register_loop(void);\n",
              "int minpocket_register_gpio_keys(void);\n"]
# The board idle driver is only needed once the display is running.
cpuidle = "drivers/cpuidle/cpuidle-psci.c"
patch(cpuidle, "static int __init psci_idle_init(void)",
      "#include <linux/minpocket-late.h>\n\nint minpocket_register_cpu_idle(void)")
patch(cpuidle, "device_initcall(psci_idle_init);", "")
prototypes.append("int minpocket_register_cpu_idle(void);\n")
# Publish built-in parameter and version files after frame two. The module
# kset and kernel command-line parameter parsing stay available during boot.
params = "kernel/params.c"
for old, new in (
    ("static __init_or_module int add_sysfs_param(", "static int add_sysfs_param("),
    ("struct module_kobject * __init_or_module\nlookup_or_create_module_kobject(",
     "struct module_kobject *lookup_or_create_module_kobject("),
    ("static void __init kernel_add_sysfs_param(", "static void kernel_add_sysfs_param("),
    ("static void __init param_sysfs_builtin(", "static void param_sysfs_builtin("),
    ("static void __init version_sysfs_builtin(", "static void version_sysfs_builtin("),
    ("static int __init param_sysfs_builtin_init(void)",
     "#include <linux/minpocket-late.h>\n\nint minpocket_publish_module_params(void)"),
    ("late_initcall(param_sysfs_builtin_init);", ""),
):
    patch(params, old, new)
prototypes.append("int minpocket_publish_module_params(void);\n")
gpio_keys = "drivers/input/keyboard/gpio_keys.c"
patch(gpio_keys, "static int __init gpio_keys_init(void)",
      "#include <linux/minpocket-late.h>\n\nint minpocket_register_gpio_keys(void)")
patch(gpio_keys, "late_initcall(gpio_keys_init);", "")
patch("drivers/block/loop.c", "static int __init loop_init(void)",
      "#include <linux/minpocket-late.h>\n\nint minpocket_register_loop(void)")
patch("drivers/block/loop.c", "module_init(loop_init);", "")
if gpu_driver == "mali":
    late_drivers = tuple(item for item in late_drivers if item[2] != "gpu")
    prototypes.append("int minpocket_register_gpu(void);\n")

for filename, driver, name in late_drivers:
    function = f"minpocket_register_{name}"
    prototypes.append(f"int {function}(void);\n")
    patch(filename, f"module_platform_driver({driver});",
          f"#include <linux/minpocket-late.h>\n\n"
          f"int {function}(void)\n{{\n\treturn platform_driver_register(&{driver});\n}}")
(root / "include/linux/minpocket-late.h").write_text("".join(prototypes))
(root / "init/minpocket-late.c").write_text(
    (Path(__file__).parent / "dev/late-drivers.c").read_text())
makefile = root / "init/Makefile"
makefile.write_text(makefile.read_text() + "\nobj-y += minpocket-late.o\n")

# Temporary UI CPU/GPU leases (production/build.sh enables both by default).
if os.environ.get("MP1_UI_CPU_LEASE") == "1":
    (root / "init/minpocket-ui-boost.c").write_text(
        (Path(__file__).parent / "ui-boost.c").read_text())
    makefile.write_text(makefile.read_text() + "\nobj-y += minpocket-ui-boost.o\n")
if os.environ.get("MP1_UI_GPU_LEASE") == "1":
    (root / "init/minpocket-gpu-boost.c").write_text(
        (Path(__file__).parent / "gpu-boost.c").read_text())
    makefile.write_text(makefile.read_text() + "\nobj-y += minpocket-gpu-boost.o\n")

# USB debugging: the controller starts only when minpocket-services finds root-owned adb keys on Data.
subprocess.run([sys.executable, str(Path(__file__).parent / "usb/kernel.py"), str(root)], check=True)
