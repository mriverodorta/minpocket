"""Expose MinPocket startup measurements through a read-only proc file."""

from pathlib import Path
import os
import re
import sys


def patch(path, edits):
    source = path.read_text()
    for anchor, replacement in edits:
        if source.count(anchor) != 1:
            raise SystemExit(f"Expected one profiling anchor in {path}: {anchor}")
        source = source.replace(anchor, replacement, 1)
    path.write_text(source)


root = Path(sys.argv[1])
(root / "include/linux/minpocket-profile.h").write_text("""/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _LINUX_MINPOCKET_PROFILE_H
#define _LINUX_MINPOCKET_PROFILE_H

#include <linux/types.h>

void minpocket_profile_panel(u64 start, u64 end);

#endif
""")
patch(root / "init/main.c", [
    ("#include <linux/proc_fs.h>", """#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/minpocket-profile.h>"""),
    ("""asmlinkage __visible __init __no_sanitize_address __noreturn __no_stack_protector
void start_kernel(void)""", """static u64 minpocket_core, minpocket_setup, minpocket_calls, minpocket_rootfs;
static u64 minpocket_panel_start, minpocket_panel_end;
static DEFINE_SPINLOCK(minpocket_panel_lock);
static u64 minpocket_initcalls_start, minpocket_initcalls_end;
static unsigned int minpocket_initcall_count;
static struct {
	initcall_t fn;
	s64 usecs;
} minpocket_initcalls[1024];
static struct {
	initcall_t fn;
	s64 usecs;
} minpocket_slow[4];

void minpocket_profile_panel(u64 start, u64 end)
{
	spin_lock(&minpocket_panel_lock);
	if (!minpocket_panel_end) {
		minpocket_panel_start = start;
		minpocket_panel_end = end;
	}
	spin_unlock(&minpocket_panel_lock);
}

static int minpocket_profile_show(struct seq_file *out, void *unused)
{
	u64 panel_start, panel_end;

	spin_lock(&minpocket_panel_lock);
	panel_start = minpocket_panel_start;
	panel_end = minpocket_panel_end;
	spin_unlock(&minpocket_panel_lock);

	seq_printf(out, "%llu %llu %llu %llu %llu %llu\\n",
		   minpocket_core, minpocket_setup, minpocket_calls, minpocket_rootfs,
		   panel_start, panel_end);
	for (int i = 0; i < ARRAY_SIZE(minpocket_slow) && minpocket_slow[i].usecs; i++)
		seq_printf(out, "%ps %lld\\n", minpocket_slow[i].fn, minpocket_slow[i].usecs);
	if (minpocket_initcalls_end) {
		seq_printf(out, "basic_before_initcalls_us %llu\\n",
			   (minpocket_initcalls_start - minpocket_setup) / 1000);
		seq_printf(out, "initcall_loop_us %llu\\n",
			   (minpocket_initcalls_end - minpocket_initcalls_start) / 1000);
		seq_printf(out, "basic_after_initcalls_us %llu\\n",
			   (minpocket_calls - minpocket_initcalls_end) / 1000);
		for (unsigned int i = 0; i < minpocket_initcall_count; i++)
			seq_printf(out, "initcall %lld %ps\\n",
				   minpocket_initcalls[i].usecs, minpocket_initcalls[i].fn);
	}
	return 0;
}

asmlinkage __visible __init __no_sanitize_address __noreturn __no_stack_protector
void start_kernel(void)"""),
    ("\trest_init();", """	minpocket_core = ktime_get_boottime_ns();
	rest_init();"""),
    ("\tdo_basic_setup();", """	minpocket_setup = ktime_get_boottime_ns();
	do_basic_setup();
	minpocket_calls = ktime_get_boottime_ns();"""),
    ("\tdo_initcalls();", """	minpocket_initcalls_start = ktime_get_boottime_ns();
	do_initcalls();
	minpocket_initcalls_end = ktime_get_boottime_ns();"""),
    ("\twait_for_initramfs();", """	wait_for_initramfs();
	minpocket_rootfs = ktime_get_boottime_ns();
	proc_create_single("minpocket_boot_profile", 0400, NULL, minpocket_profile_show);"""),
    ("\tdo_trace_initcall_start(fn);\n\tret = fn();", """	do_trace_initcall_start(fn);
	ktime_t start = ktime_get();

	ret = fn();
	s64 elapsed = ktime_us_delta(ktime_get(), start);

	if (minpocket_initcalls_start && !minpocket_initcalls_end &&
	    minpocket_initcall_count < ARRAY_SIZE(minpocket_initcalls)) {
		minpocket_initcalls[minpocket_initcall_count].fn = fn;
		minpocket_initcalls[minpocket_initcall_count++].usecs = elapsed;
	}

	if (elapsed >= 2000) {
		for (int i = 0; i < ARRAY_SIZE(minpocket_slow); i++) {
			if (elapsed <= minpocket_slow[i].usecs)
				continue;
			memmove(&minpocket_slow[i + 1], &minpocket_slow[i],
				sizeof(minpocket_slow) - (i + 1) * sizeof(minpocket_slow[0]));
			minpocket_slow[i].fn = fn;
			minpocket_slow[i].usecs = elapsed;
			break;
		}
	}"""),
])

first_frame = os.environ.get("MP1_TEST_FIRST_FRAME") == "1"
if first_frame:
    patch(root / "arch/arm64/kernel/head.S", [
        ("SYM_CODE_START(primary_entry)\n\tbl\trecord_mmu_state", """SYM_CODE_START(primary_entry)
	isb
	mrs	x22, cntvct_el0		// Keep the entry sample across the MMU switch.
	bl	record_mmu_state"""),
        ("\tstr_l\tx21, __fdt_pointer, x5", """	str_l	x22, minpocket_kernel_entry_ticks, x5
	str_l	x21, __fdt_pointer, x5"""),
    ])
    patch(root / "init/main.c", [
        ("static u64 minpocket_core", """u64 minpocket_kernel_entry_ticks;
static u64 minpocket_start_kernel_ticks, minpocket_time_init_ticks;

static inline u64 minpocket_counter(void)
{
	u64 ticks;

	asm volatile("isb; mrs %0, cntvct_el0" : "=r" (ticks));
	return ticks;
}

static u64 minpocket_core"""),
        ("\tset_task_stack_end_magic(&init_task);", """	minpocket_start_kernel_ticks = minpocket_counter();
	set_task_stack_end_magic(&init_task);"""),
        ("\ttime_init();", """	time_init();
	minpocket_time_init_ticks = minpocket_counter();"""),
        ("\tfor (int i = 0; i < ARRAY_SIZE(minpocket_slow) && minpocket_slow[i].usecs; i++)",
         """	seq_printf(out, "Linux early counter ticks entry=%llu start_kernel=%llu time_init_done=%llu\\n",
		   minpocket_kernel_entry_ticks, minpocket_start_kernel_ticks,
		   minpocket_time_init_ticks);
	for (int i = 0; i < ARRAY_SIZE(minpocket_slow) && minpocket_slow[i].usecs; i++)"""),
    ])
    profile = root / "include/linux/minpocket-profile.h"
    early_calls = {
        "init/main.c": ("main", [
            "setup_arch(&command_line)", "mm_core_init_early()", "setup_per_cpu_areas()",
            "random_init_early(command_line)", "setup_log_buf(0)", "vfs_caches_init_early()",
            "mm_core_init()", "ftrace_init()", "sched_init()", "workqueue_init_early()",
            "rcu_init()", "trace_init()", "init_IRQ()", "timekeeping_init()", "time_init()",
        ]),
        "arch/arm64/kernel/setup.c": ("arch", [
            "setup_machine_fdt(__fdt_pointer)", "arm64_memblock_init()", "paging_init()",
            "unflatten_device_tree()", "bootmem_init()", "request_standard_resources()",
            "smp_init_cpus()",
        ]),
        "mm/mm_init.c": ("memory", [
            "free_area_init()", "sparse_init()", "memmap_init()", "arch_mm_preinit()",
            "build_all_zonelists(NULL)", "memblock_free_all()", "mem_init()",
            "kmem_cache_init()", "vmalloc_init()",
        ]),
        "mm/memblock.c": ("memblock", [
            "free_unused_memmap()", "reset_all_zones_managed_pages()",
            "memblock_clear_hotplug(0, -1)", "memmap_init_reserved_pages()",
            "totalram_pages_add(pages)",
        ]),
    }
    steps = []
    for file, (group, calls) in early_calls.items():
        edits = []
        if file != "init/main.c":
            edits.append(("#include <linux/init.h>",
                          "#include <linux/init.h>\n#include <linux/minpocket-profile.h>"))
        for call in calls:
            name = call.split("(", 1)[0]
            step = f"MP_EARLY_{group.upper()}_{name.upper()}"
            steps.append((step, group, name))
            edits.append((f"\t{call};", f"\tMP_EARLY_TIME({step}, {call});"))
        patch(root / file, edits)

    steps.extend((
        ("MP_EARLY_MEMBLOCK_FREE_RANGES", "memblock", "release_free_ranges"),
        ("MP_EARLY_MEMBLOCK_PAGE_METADATA", "memblock", "page_metadata"),
        ("MP_EARLY_MEMBLOCK_BUDDY", "memblock", "buddy_insert"),
    ))
    patch(root / "mm/memblock.c", [
        ("""	for_each_free_mem_range(i, NUMA_NO_NODE, MEMBLOCK_NONE, &start, &end,
				NULL)
		count += __free_memory_core(start, end);

	return count;""", """	minpocket_memblock_active = true;
	MP_EARLY_TIME(MP_EARLY_MEMBLOCK_FREE_RANGES,
		      for_each_free_mem_range(i, NUMA_NO_NODE, MEMBLOCK_NONE, &start, &end,
					      NULL)
			      count += __free_memory_core(start, end));
	minpocket_memblock_active = false;
	minpocket_memblock_pages = count;

	return count;"""),
    ])
    patch(root / "mm/page_alloc.c", [
        ("#include <linux/mm.h>", "#include <linux/mm.h>\n#include <linux/minpocket-profile.h>"),
        ("""	unsigned int loop;

	/*
	 * When initializing the memmap""", """	unsigned int loop;
	bool profile = context == MEMINIT_EARLY && minpocket_memblock_active;
	u64 start = profile ? minpocket_counter() : 0;

	/*
	 * When initializing the memmap"""),
        ("""		atomic_long_add(nr_pages, &page_zone(page)->managed_pages);
	}

	if (page_contains_unaccepted(page, order))""", """		atomic_long_add(nr_pages, &page_zone(page)->managed_pages);
	}
	if (profile) {
		minpocket_early_ticks[MP_EARLY_MEMBLOCK_PAGE_METADATA] += minpocket_counter() - start;
		minpocket_memblock_chunks++;
	}

	if (page_contains_unaccepted(page, order))"""),
        ("\t__free_pages_ok(page, order, FPI_TO_TAIL);", """	start = profile ? minpocket_counter() : 0;
	__free_pages_ok(page, order, FPI_TO_TAIL);
	if (profile)
		minpocket_early_ticks[MP_EARLY_MEMBLOCK_BUDDY] += minpocket_counter() - start;"""),
    ])

    counter = """static inline u64 minpocket_counter(void)
{
	u64 ticks;

	asm volatile("isb; mrs %0, cntvct_el0" : "=r" (ticks));
	return ticks;
}"""
    step_enum = "\n".join(f"\t{step}," for step, _, _ in steps)
    step_names = "\n".join(f'\t[{step}] = "{group} {name}",' for step, group, name in steps)
    patch(root / "init/main.c", [
        (counter, """u64 minpocket_early_ticks[MP_EARLY_COUNT];
bool minpocket_memblock_active;
unsigned long minpocket_memblock_chunks, minpocket_memblock_pages;

static void minpocket_report_early(struct seq_file *out)
{
	static const char *const names[] = {
""" + step_names + """
	};
	u64 rate;

	asm volatile("mrs %0, cntfrq_el0" : "=r" (rate));
	if (!rate)
		return;

	for (int i = 0; i < ARRAY_SIZE(names); i++)
		seq_printf(out, "early init us %s %llu\\n", names[i],
			   minpocket_early_ticks[i] * 1000000 / rate);
	seq_printf(out, "Linux memblock release pages=%lu chunks=%lu\\n",
		   minpocket_memblock_pages, minpocket_memblock_chunks);
}"""),
        ("\t\t   minpocket_time_init_ticks);", """		   minpocket_time_init_ticks);
	minpocket_report_early(out);"""),
    ])
    patch(profile, [
        ("#endif", """enum minpocket_early_step {
""" + step_enum + """
	MP_EARLY_COUNT,
};

extern u64 minpocket_early_ticks[MP_EARLY_COUNT];
extern bool minpocket_memblock_active;
extern unsigned long minpocket_memblock_chunks, minpocket_memblock_pages;

""" + counter + r"""

#define MP_EARLY_TIME(step, call) do { \
	u64 __mp_early_start = minpocket_counter(); \
	call; \
	minpocket_early_ticks[step] = minpocket_counter() - __mp_early_start; \
} while (0)

int minpocket_register_rtc(void);
int minpocket_register_charger(void);

#endif"""),
    ])
    for path, driver, device in (
        ("drivers/rtc/rtc-rk808.c", "rk808_rtc_driver", "rtc"),
        ("drivers/power/supply/rk817_charger.c", "rk817_charger_driver", "charger"),
    ):
        patch(root / path, [
            (f"module_platform_driver({driver});", f"""#include <linux/minpocket-profile.h>

int minpocket_register_{device}(void)
{{
	return platform_driver_register(&{driver});
}}"""),
        ])
    patch(root / "arch/arm64/kernel/cpuinfo.c", [
        ("static int __init cpuinfo_regs_init", "static int __init __maybe_unused cpuinfo_regs_init"),
        ("device_initcall(cpuinfo_regs_init);\n", ""),
    ])
    patch(root / "init/main.c", [
        ("#include <linux/minpocket-profile.h>", """#include <linux/minpocket-profile.h>
#include <linux/i2c.h>
#include <linux/mfd/rk808.h>
#include <linux/regmap.h>
#include <linux/uaccess.h>"""),
        ("static int minpocket_profile_show", """static bool minpocket_charger_started;

static void minpocket_start_charger(void)
{
	if (!minpocket_charger_started) {
		ktime_t start = ktime_get();
		int ret = minpocket_register_charger();

		minpocket_charger_started = true;
		pr_info("MinPocket charger register %lld us ret=%d\\n",
			ktime_us_delta(ktime_get(), start), ret);
	}
}

static void minpocket_start_devices(const char *reason)
{
	static DEFINE_MUTEX(lock);
	static bool started;
	ktime_t start;
	int ret;

	mutex_lock(&lock);
	if (!started) {
		pr_info("MinPocket deferred devices: %s\\n", reason);
		minpocket_start_charger();
		start = ktime_get();
		ret = minpocket_register_rtc();
		pr_info("MinPocket RTC register %lld us ret=%d\\n",
			ktime_us_delta(ktime_get(), start), ret);
		started = true;
	}
	mutex_unlock(&lock);
}

static void minpocket_device_timeout(struct work_struct *work)
{
	minpocket_start_devices("refresh timeout");
}

static DECLARE_DELAYED_WORK(minpocket_device_work, minpocket_device_timeout);

static int __init minpocket_check_usb_power(void)
{
	struct device *dev = bus_find_device_by_name(&i2c_bus_type, NULL, "0-0020");
	struct rk808 *pmic = dev ? dev_get_drvdata(dev) : NULL;
	unsigned int state;

	if (!pmic || regmap_read(pmic->regmap, RK817_SYS_STS, &state) ||
	    (state & RK817_PLUG_IN_STS)) {
		pr_info("MinPocket charger guard: USB present or status unavailable\\n");
		minpocket_start_charger();
	} else {
		pr_info("MinPocket charger guard: running on battery\\n");
	}
	put_device(dev);
	schedule_delayed_work(&minpocket_device_work, msecs_to_jiffies(1000));
	return 0;
}
late_initcall(minpocket_check_usb_power);

static ssize_t minpocket_first_refresh(struct file *file,
				      const char __user *buf, size_t count,
				      loff_t *position)
{
	char signal;

	if (count != 1)
		return -EINVAL;
	if (get_user(signal, buf))
		return -EFAULT;
	if (signal != '1')
		return -EINVAL;

	cancel_delayed_work_sync(&minpocket_device_work);
	minpocket_start_devices("first refresh");
	return count;
}

static const struct proc_ops minpocket_refresh_ops = {
	.proc_write = minpocket_first_refresh,
};

static int minpocket_profile_show"""),
        ('\tproc_create_single("minpocket_boot_profile", 0400, NULL, minpocket_profile_show);',
         '\tproc_create_single("minpocket_boot_profile", 0400, NULL, minpocket_profile_show);\n'
         '\tproc_create("minpocket_first_refresh", 0200, NULL, &minpocket_refresh_ops);'),
    ])

panel = root / "drivers/gpu/drm/panel/panel-miniloong-pocket1.c"
if os.environ.get("MP1_PROFILE_DRIVERS") == "1":
    patch(root / "include/linux/minpocket-profile.h", [
        ("#endif\n", """enum minpocket_stage {
	MP_DRM_COMPONENTS, MP_DRM_CLIENT, MP_DSI_PRE_ENABLE,
	MP_I2C_ADAPTER, MP_I2C_CLIENT, MP_STAGE_COUNT
};

void minpocket_profile_stage(enum minpocket_stage stage, const char *name,
                            const char *driver, u64 start);

#endif
"""),
    ])
    start_kernel = "asmlinkage __visible __init __no_sanitize_address __noreturn __no_stack_protector\nvoid start_kernel(void)"
    patch(root / "init/main.c", [
        (start_kernel, """static DEFINE_SPINLOCK(minpocket_stage_lock);
static struct minpocket_stage_sample {
	u64 usecs;
	char name[48];
} minpocket_stages[MP_STAGE_COUNT];

void minpocket_profile_stage(enum minpocket_stage stage, const char *name,
                            const char *driver, u64 start)
{
	struct minpocket_stage_sample *sample = &minpocket_stages[stage];
	u64 elapsed = (ktime_get_ns() - start) / 1000;

	spin_lock(&minpocket_stage_lock);
	if (elapsed > sample->usecs) {
		sample->usecs = elapsed;
		if (name && driver)
			snprintf(sample->name, sizeof(sample->name), "%s/%s", name, driver);
		else if (name)
			strscpy(sample->name, name, sizeof(sample->name));
	}
	spin_unlock(&minpocket_stage_lock);
}

static int minpocket_driver_profile_show(struct seq_file *out, void *unused)
{
	struct minpocket_stage_sample snapshot[MP_STAGE_COUNT];

	spin_lock(&minpocket_stage_lock);
	memcpy(snapshot, minpocket_stages, sizeof(snapshot));
	spin_unlock(&minpocket_stage_lock);
	for (int i = 0; i < MP_STAGE_COUNT; i++)
		seq_printf(out, "%llu %s\\n", snapshot[i].usecs,
			   snapshot[i].name[0] ? snapshot[i].name : "-");
	return 0;
}

""" + start_kernel),
        ('\tproc_create_single("minpocket_boot_profile", 0400, NULL, minpocket_profile_show);',
         '\tproc_create_single("minpocket_boot_profile", 0400, NULL, minpocket_profile_show);\n'
         '\tproc_create_single("minpocket_driver_profile", 0400, NULL, minpocket_driver_profile_show);'),
    ])

    stages = {
        "drivers/gpu/drm/rockchip/rockchip_drm_drv.c": [
            ("MP_DRM_COMPONENTS", "\tret = component_bind_all(dev, drm_dev);", "NULL, NULL"),
            ("MP_DRM_CLIENT", "\tdrm_client_setup(drm_dev, NULL);", "NULL, NULL"),
        ],
        "drivers/gpu/drm/bridge/synopsys/dw-mipi-dsi.c": [
            ("MP_DSI_PRE_ENABLE", "\t/* Power up the dsi ctl into a command mode */\n"
             "\tdw_mipi_dsi_mode_set(dsi, &dsi->mode);\n"
             "\tif (dsi->slave)\n\t\tdw_mipi_dsi_mode_set(dsi->slave, &dsi->mode);", "NULL, NULL"),
        ],
        "drivers/i2c/busses/i2c-rk3x.c": [
            ("MP_I2C_ADAPTER", "\tret = i2c_add_adapter(&i2c->adap);", "dev_name(&pdev->dev), NULL"),
        ],
        "drivers/i2c/i2c-core-base.c": [
            ("MP_I2C_CLIENT", "\tif (driver->probe)\n\t\tstatus = driver->probe(client);\n"
             "\telse\n\t\tstatus = -EINVAL;", "dev_name(dev), driver->driver.name"),
        ],
    }
    for relative, calls in stages.items():
        path = root / relative
        first_include = next(line for line in path.read_text().splitlines() if line.startswith("#include "))
        edits = [(first_include, first_include + "\n#include <linux/minpocket-profile.h>\n#include <linux/ktime.h>")]
        for stage, call, names in calls:
            stamp = "minpocket_" + stage[3:].lower() + "_start"
            edits.append((call, f"\tu64 {stamp} = ktime_get_ns();\n{call}\n"
                          f"\tminpocket_profile_stage({stage}, {names}, {stamp});"))
        patch(path, edits)

    dsi_wait = "\tdw_mipi_dsi_wait_for_two_frames(adjusted_mode);"
    dsi = root / "drivers/gpu/drm/bridge/synopsys/dw-mipi-dsi.c"
    patch(dsi, [
        (dsi_wait, "\tktime_t wait_start = ktime_get();\n" + dsi_wait + """
	dev_info(dsi->dev, "MinPocket DSI two-frame delay %lld us\\n",
		 ktime_us_delta(ktime_get(), wait_start));"""),
    ])
    if first_frame:
        patch(dsi, [
            ("static void dw_mipi_dsi_wait_for_two_frames(",
             "static void __maybe_unused dw_mipi_dsi_wait_for_two_frames("),
            (dsi_wait, '\tdev_info(dsi->dev, "MinPocket DSI two-frame wait skipped\\n");'),
        ])

    if os.environ.get("MP1_TEST_DIRECT_DRM") == "1":
        patch(root / "drivers/gpu/drm/rockchip/rockchip_drm_drv.c", [
            ("\tdrm_client_setup(drm_dev, NULL);",
             "\t/* MinPocket PID 1 draws and commits the first frame. */"),
        ])

    fbdev = root / "drivers/gpu/drm/drm_fb_helper.c"
    modes = "\tdrm_client_modeset_probe(&fb_helper->client, width, height);"
    register = "\tret = register_framebuffer(info);"
    patch(fbdev, [
        ("#include <linux/console.h>", "#include <linux/console.h>\n#include <linux/ktime.h>"),
        (modes, "\tktime_t modes_start = ktime_get();\n" + modes +
         "\n\tktime_t modes_end = ktime_get();"),
        ("\tdrm_setup_crtcs_fb(fb_helper);\n\n\tfb_helper->deferred_setup = false;",
         "\tdrm_setup_crtcs_fb(fb_helper);\n\tktime_t fb_end = ktime_get();"
         "\n\n\tfb_helper->deferred_setup = false;"),
        (register, "\tktime_t register_start = ktime_get();\n" + register + """
	drm_info(dev, "MinPocket DRM fbdev us modes=%lld allocate=%lld register=%lld ret=%d\\n",
		 ktime_us_delta(modes_end, modes_start),
		 ktime_us_delta(fb_end, modes_end),
		 ktime_us_delta(ktime_get(), register_start), ret);"""),
    ])

    commit_start = """int drm_client_modeset_commit_locked(struct drm_client_dev *client)
{
	struct drm_device *dev = client->dev;
	int ret;"""
    commit_end = """	mutex_unlock(&client->modeset_mutex);

	return ret;
}
EXPORT_SYMBOL(drm_client_modeset_commit_locked);"""
    patch(root / "drivers/gpu/drm/drm_client_modeset.c", [
        ("#include <drm/drm_atomic.h>", "#include <linux/ktime.h>\n#include <drm/drm_atomic.h>"),
        (commit_start, commit_start + "\n\tktime_t started = ktime_get();"),
        (commit_end, commit_end.replace("\n\treturn ret;", """
	drm_info(dev, "MinPocket DRM client commit %lld us ret=%d\\n",
		 ktime_us_delta(ktime_get(), started), ret);
	return ret;""")),
    ])

    tail = """	drm_atomic_helper_commit_modeset_enables(dev, state);

	drm_atomic_helper_commit_planes(dev, state,
					DRM_PLANE_COMMIT_ACTIVE_ONLY);

	drm_atomic_helper_fake_vblank(state);

	drm_atomic_helper_commit_hw_done(state);

	drm_atomic_helper_wait_for_vblanks(dev, state);

	drm_atomic_helper_cleanup_planes(dev, state);
}
EXPORT_SYMBOL(drm_atomic_helper_commit_tail_rpm);"""
    patch(root / "drivers/gpu/drm/drm_atomic_helper.c", [
        (tail, """	ktime_t enables_start = ktime_get();
	drm_atomic_helper_commit_modeset_enables(dev, state);
	ktime_t planes_start = ktime_get();

	drm_atomic_helper_commit_planes(dev, state,
					DRM_PLANE_COMMIT_ACTIVE_ONLY);
	ktime_t planes_end = ktime_get();

	drm_atomic_helper_fake_vblank(state);
	drm_atomic_helper_commit_hw_done(state);

	ktime_t vblank_start = ktime_get();
	drm_atomic_helper_wait_for_vblanks(dev, state);
	ktime_t vblank_end = ktime_get();

	drm_atomic_helper_cleanup_planes(dev, state);
	drm_info(dev, "MinPocket DRM atomic tail us enable=%lld planes=%lld vblank=%lld cleanup=%lld\\n",
		 ktime_us_delta(planes_start, enables_start),
		 ktime_us_delta(planes_end, planes_start),
		 ktime_us_delta(vblank_end, vblank_start),
		 ktime_us_delta(ktime_get(), vblank_end));
}
EXPORT_SYMBOL(drm_atomic_helper_commit_tail_rpm);"""),
    ])

if os.environ.get("MP1_DEFER_RK817_CODEC") == "1":
    core = root / "drivers/mfd/rk8xx-core.c"
    table = core.read_text().split("rk817_pre_init_reg[] = {", 1)[1].split("};", 1)[0]
    codec_begin = "\t/* Codec specific registers */\n"
    codec_end = "\t{RK817_GPIO_INT_CFG"
    codec_init = table[table.index(codec_begin):table.index(codec_end)]
    register = r"\{ (RK817_CODEC_\w+), MASK_ALL, (0x[0-9a-f]+) \},"
    codec_registers = re.sub(register, r"{ \1, \2 },", codec_init)
    for row in codec_init.splitlines()[1:]:
        if not row.lstrip().startswith("/*") and not re.fullmatch(register, row.strip()):
            raise SystemExit(f"Unexpected RK817 codec register entry: {row}")
    patch(core, [(codec_init, "")])

    codec = root / "sound/soc/codecs/rk817_codec.c"
    probe = "static int rk817_platform_probe(struct platform_device *pdev)"
    register_component = "\tret = devm_snd_soc_register_component(&pdev->dev, &soc_codec_dev_rk817,"
    patch(codec, [
        (probe, """/* Program the codec when its driver loads. */
static const struct reg_sequence rk817_codec_defaults[] = {
""" + codec_registers.removeprefix(codec_begin) + """};

""" + probe),
        (register_component, """	for (size_t i = 0; i < ARRAY_SIZE(rk817_codec_defaults); i++) {
		const struct reg_sequence *entry = &rk817_codec_defaults[i];

		ret = regmap_update_bits(rk808->regmap, entry->reg, MASK_ALL, entry->def);
		if (ret) {
			dev_err_probe(&pdev->dev, ret, "Failed to initialize codec register %#x\\n",
				      entry->reg);
			goto err_clk;
		}
	}

""" + register_component),
    ])

if os.environ.get("MP1_PROFILE_RK817") == "1":
    irq_setup = """	ret = devm_regmap_add_irq_chip(dev, rk808->regmap, irq,
				       IRQF_ONESHOT | dual_support, -1,
				       rk808->regmap_irq_chip, &rk808->irq_data);"""
    add_children = """	ret = devm_mfd_add_devices(dev, PLATFORM_DEVID_AUTO, cells, nr_cells, NULL, 0,
			      regmap_irq_get_domain(rk808->irq_data));"""
    patch(root / "drivers/mfd/rk8xx-core.c", [
        ("#include <linux/mfd/rk808.h>",
         "#include <linux/mfd/rk808.h>\n#include <linux/ktime.h>"),
        ("	int i;\n\n	rk808 = devm_kzalloc", """	int i;
	ktime_t started = ktime_get();
	ktime_t irq_start, irq_end, children_start, children_end;

	rk808 = devm_kzalloc"""),
        (irq_setup, "	irq_start = ktime_get();\n" + irq_setup + "\n	irq_end = ktime_get();"),
        (add_children, "	children_start = ktime_get();\n" + add_children +
         "\n	children_end = ktime_get();"),
        ("	return 0;\n}\nEXPORT_SYMBOL_GPL(rk8xx_probe);", """	if (variant == RK817_ID)
		dev_info(dev, "MinPocket RK817 core us setup=%lld irq=%lld registers=%lld children=%lld system_off=%lld total=%lld\\n",
			 ktime_us_delta(irq_start, started),
			 ktime_us_delta(irq_end, irq_start),
			 ktime_us_delta(children_start, irq_end),
			 ktime_us_delta(children_end, children_start),
			 ktime_us_delta(ktime_get(), children_end),
			 ktime_us_delta(ktime_get(), started));
	return 0;
}
EXPORT_SYMBOL_GPL(rk8xx_probe);"""),
    ])
    patch(root / "drivers/mfd/rk8xx-i2c.c", [
        ("#include <linux/i2c.h>", "#include <linux/i2c.h>\n#include <linux/ktime.h>"),
        ("	struct regmap *regmap;\n\n	data = device_get_match_data",
         "	struct regmap *regmap;\n	ktime_t started = ktime_get();\n\n	data = device_get_match_data"),
        ("	return rk8xx_probe(&client->dev, data->variant, client->irq, regmap);",
         """	if (data->variant == RK817_ID)
		dev_info(&client->dev, "MinPocket RK817 I2C regmap %lld us\\n",
			 ktime_us_delta(ktime_get(), started));
	return rk8xx_probe(&client->dev, data->variant, client->irq, regmap);"""),
    ])
    patch(root / "drivers/mfd/mfd-core.c", [
        ("#include <linux/mfd/core.h>", "#include <linux/mfd/core.h>\n#include <linux/ktime.h>"),
        ("	ret = platform_device_add(pdev);", """	ktime_t started = ktime_get();

	ret = platform_device_add(pdev);
	if (of_device_is_compatible(parent->of_node, "rockchip,rk817"))
		dev_info(parent, "MinPocket RK817 child %s %lld us ret=%d\\n",
			 cell->name, ktime_us_delta(ktime_get(), started), ret);"""),
    ])

if os.environ.get("MP1_TEST_PANEL_FAST") == "1":
    power_reset = """ gpiod_set_value_cansleep(ctx->enable_gpio, 1);
 msleep(120);
 gpiod_set_value_cansleep(ctx->reset_gpio, 1);
 msleep(120);
 gpiod_set_value_cansleep(ctx->reset_gpio, 0);
 msleep(120);"""
    fast_power_reset = """ gpiod_set_value_cansleep(ctx->enable_gpio, 1);
 msleep(10);
 gpiod_set_value_cansleep(ctx->reset_gpio, 1);
 msleep(10);
 gpiod_set_value_cansleep(ctx->reset_gpio, 0);
 msleep(20);"""
    patch(panel, [(power_reset, fast_power_reset)])
    if os.environ.get("MP1_TEST_PANEL_SHORT_RESET") == "1":
        short_power_reset = """ gpiod_set_value_cansleep(ctx->enable_gpio, 1);
 fsleep(5000);
 gpiod_set_value_cansleep(ctx->reset_gpio, 1);
 fsleep(1000);
 gpiod_set_value_cansleep(ctx->reset_gpio, 0);
 fsleep(10000);"""
        patch(panel, [(fast_power_reset, short_power_reset)])
        print("MinPocket panel experiment: power wait 5 ms, reset pulse 1 ms, post-reset wait 10 ms")
    else:
        print("MinPocket panel experiment: power wait 10 ms, reset pulse 10 ms, post-reset wait 20 ms")

if os.environ.get("MP1_TEST_PANEL_RESET_60") == "1":
    reset_pulse = """ gpiod_set_value_cansleep(ctx->reset_gpio, 1);
 msleep(120);
 gpiod_set_value_cansleep(ctx->reset_gpio, 0);"""
    patch(panel, [(reset_pulse, reset_pulse.replace("msleep(120)", "msleep(60)"))])
    print("MinPocket panel experiment: reset asserted for 60 ms")

if os.environ.get("MP1_TEST_PANEL_POWER_60") == "1":
    power_wait = """ gpiod_set_value_cansleep(ctx->enable_gpio, 1);
 msleep(120);
 gpiod_set_value_cansleep(ctx->reset_gpio, 1);"""
    patch(panel, [(power_wait, power_wait.replace("msleep(120)", "msleep(60)"))])
    print("MinPocket panel experiment: wait 60 ms after enabling panel power")

patch(panel, [
    ("#include <linux/module.h>",
     "#include <linux/module.h>\n#include <linux/minpocket-profile.h>\n#include <linux/timekeeping.h>"),
    (" int ret;\n gpiod_set_value_cansleep(ctx->enable_gpio, 1);", """ int ret;
 u64 start = ktime_get_boottime_ns();
 gpiod_set_value_cansleep(ctx->enable_gpio, 1);"""),
    (''' ret = miniloong_write_seq(ctx, "panel-init-sequence");
 if (ret) {''', ''' u64 commands_start = ktime_get_boottime_ns();
 ret = miniloong_write_seq(ctx, "panel-init-sequence");
 if (!ret) {
  u64 end = ktime_get_boottime_ns();

  minpocket_profile_panel(start, end);
  dev_info(panel->dev, "MinPocket panel us power_reset=%llu commands=%llu\\n",
           (commands_start - start) / 1000, (end - commands_start) / 1000);
 }
 if (ret) {'''),
])
