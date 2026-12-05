"""Adapt the imported Bifrost driver in an isolated Linux source tree."""
from pathlib import Path
import sys
import re

driver = Path(sys.argv[1]) / "drivers/gpu/arm/bifrost"


def replace(name, old, new):
    path = driver / name
    source = path.read_text()
    if source.count(old) != 1:
        raise SystemExit(f"Unexpected source anchor in {name}: {old}")
    path.write_text(source.replace(old, new, 1))


replace("mali_kbase_mem.h", "#define _KBASE_MEM_H_", "#define _KBASE_MEM_H_\n\n#include <linux/vmalloc.h>")

migration = driver / "mali_kbase_mem_migrate.c"
source = migration.read_text()
if "KBASE_EXPORT_TEST_API(kbase_is_page_migration_enabled);" not in source:
    raise SystemExit("Unexpected migration implementation")

# The vendor driver calls removed page-migration helpers even when its
# optional migration feature is disabled. Only compile its disabled path.
migration.write_text(source[:source.index("#include <linux/migrate.h>")] + '''
#include <mali_kbase.h>
#include <mali_kbase_mem_migrate.h>

#if IS_ENABLED(CONFIG_PAGE_MIGRATION_SUPPORT)
#error GPU page migration needs a port to the current kernel migration API
#endif

const int kbase_page_migration_enabled;
KBASE_EXPORT_TEST_API(kbase_page_migration_enabled);

bool kbase_alloc_page_metadata(struct kbase_device *kbdev, struct page *p,
                               dma_addr_t dma_addr, u8 group_id)
{
    return false;
}

void kbase_free_page_later(struct kbase_device *kbdev, struct page *p)
{
}

void kbase_mem_migrate_init(struct kbase_device *kbdev)
{
}

void kbase_mem_migrate_term(struct kbase_device *kbdev)
{
}

bool kbase_is_page_migration_enabled(void)
{
    return false;
}
KBASE_EXPORT_TEST_API(kbase_is_page_migration_enabled);
''')

# Keep each timer's original callback, clock and mode.
timer = re.compile(
    r"hrtimer_init(_on_stack)?\(&([\w.>\-]+),\s*(\w+),\s*(\w+)\);\s*\2\.function = (\w+);"
)
for path in driver.rglob("*.c"):
    original = path.read_text()
    updated = timer.sub(
        lambda m: f"hrtimer_setup{m[1] or ''}(&{m[2]}, {m[5]}, {m[3]}, {m[4]});",
        original,
    )
    for old, new in {"del_timer_sync": "timer_delete_sync", "del_timer": "timer_delete"}.items():
        updated = re.sub(rf"\b{old}\(", f"{new}(", updated)
    updated = re.sub(r"\s*\.llseek = no_llseek,", "", updated)
    if updated != original:
        path.write_text(updated)

replace("device/mali_kbase_device.c", """	if (kbdev->dev->dma_parms)
		err = dma_set_max_seg_size(kbdev->dev, UINT_MAX);
	if (err)
		goto dma_set_mask_failed;""", """	if (kbdev->dev->dma_parms)
		dma_set_max_seg_size(kbdev->dev, UINT_MAX);""")
replace("mali_kbase_fence.h", "return dma_fence_signal(katom->dma_fence.fence);",
        "dma_fence_signal(katom->dma_fence.fence);\n\treturn 0;")
fences = driver / "mali_kbase_fence_ops.c"
source = fences.read_text()
source, count = re.subn(
    r"static void kbase_fence_fence_value_str\([^\n]+\n\{.*?\n\}\n\n",
    "", source, count=1, flags=re.S,
)
if count != 1:
    raise SystemExit("Unexpected fence debug callback")
source = re.sub(r"\n\s*\.fence_value_str = kbase_fence_fence_value_str,?", "", source)
fences.write_text(source)

core = "mali_kbase_core_linux.c"
replace(core, "\n\tfilp->f_mode |= FMODE_UNSIGNED_OFFSET;", "")
replace(core, """static const struct file_operations kbase_fops = {
	.owner""", """static const struct file_operations kbase_fops = {
	.fop_flags = FOP_UNSIGNED_OFFSET,
	.owner""")
replace(core, """static int kbase_platform_device_remove""", """static void kbase_platform_device_remove""")
replace(core, """	if (!kbdev)
		return -ENODEV;

	kbase_device_term(kbdev);
	dev_set_drvdata(kbdev->dev, NULL);
	kbase_device_free(kbdev);

	return 0;""", """	if (!kbdev)
		return;

	kbase_device_term(kbdev);
	dev_set_drvdata(kbdev->dev, NULL);
	kbase_device_free(kbdev);""")
replace(core, 'static const char *const regulator_names[] = { "mali", "mem" };',
        'static const char *const regulator_names[] = { "mali", NULL };')
replace(core, "i < ARRAY_SIZE(regulator_names);", "regulator_names[i];")

core_path = driver / core
source = core_path.read_text()
start = source.index("/* Any error in parsing the OPP table")
end = source.index("clocks_probe_defer:", start)
source = source[:start] + """/* Use the mainline OPP table for the RK3566 GPU clock and regulator. */
	kbdev->token = -1;
	if (kbdev->nr_regulators > 0) {
		kbdev->token = dev_pm_opp_set_regulators(kbdev->dev, regulator_names);
		if (kbdev->token < 0) {
			err = kbdev->token;
			goto release_clocks;
		}
	}
	err = dev_pm_opp_of_add_table(kbdev->dev);
	if (!err)
		return 0;
	if (kbdev->token >= 0)
		dev_pm_opp_put_regulators(kbdev->token);

release_clocks:
	while (i > 0) {
		clk_unprepare(kbdev->clocks[--i]);
		clk_put(kbdev->clocks[i]);
		kbdev->clocks[i] = NULL;
	}

""" + source[end:]
start = source.index("#if defined(CONFIG_PM_OPP)", source.index("void power_control_term("))
end = source.index("\n\tfor (i = 0;", start)
source = source[:start] + """	dev_pm_opp_of_remove_table(kbdev->dev);
	if (kbdev->token >= 0)
		dev_pm_opp_put_regulators(kbdev->token);
""" + source[end:]
source = source.replace("""#ifdef CONFIG_ARCH_ROCKCHIP
	kbase_platform_rk_enable_regulator(kbdev);
#endif

""", "")
source = source.replace("""	if (kbdev->devfreq && !kbdev->model_data &&
	    !kbdev->dfc_power.dyn_power_coeff)""", """	if (kbdev->devfreq)""")
core_path.write_text(source)

devfreq = driver / "backend/gpu/mali_kbase_devfreq.c"
source = devfreq.read_text()
start = source.index("int kbase_devfreq_opp_helper(")
end = source.index("static int kbase_devfreq_target(", start)
source = source[:start] + source[end:]
start = source.index("static unsigned long kbase_devfreq_get_static_power(")
end = source.index("int kbase_devfreq_init(", start)
source = source[:start] + source[end:]
source = source.replace("\tstruct devfreq_cooling_power *kbase_dcp = &kbdev->dfc_power;\n", "")
source = source.replace("\tstruct device_node *model_node;\n", "")
source = source.replace("\tif (!mali_mdevp.is_checked)\n\t\treturn -EINVAL;\n\n", "")
source = re.sub(r"^\s*rockchip_monitor_volt_adjust_(?:lock|unlock)\(kbdev->mdev_info\);\n",
                "\n", source, flags=re.M)
start = source.index("static struct monitor_dev_profile mali_mdevp")
end = source.index("};", start) + len("};")
source = source[:start] + source[end:]
start = source.index("\tmali_mdevp.data =")
end = source.index("\n\treturn 0;", start)
source = source[:start] + """#if IS_ENABLED(CONFIG_DEVFREQ_THERMAL)
	/* Mainline reads the GPU energy model from its device-tree OPP table. */
	kbdev->devfreq_cooling =
		of_devfreq_cooling_register(kbdev->dev->of_node, kbdev->devfreq);
	if (IS_ERR(kbdev->devfreq_cooling)) {
		err = PTR_ERR(kbdev->devfreq_cooling);
		kbdev->devfreq_cooling = NULL;
		goto cooling_reg_failed;
	}
#endif
""" + source[end:]
source = source.replace("cooling_reg_failed:\n\tkbase_ipa_term(kbdev);\nipa_init_failed:",
                        "cooling_reg_failed:")
source = source.replace("""
#if IS_ENABLED(CONFIG_DEVFREQ_THERMAL)
	if (!kbdev->model_data)
		kbase_ipa_term(kbdev);
	kfree(kbdev->model_data);
#endif
""", "")
start = source.index("#if MALI_USE_CSF && defined CONFIG_DEVFREQ_THERMAL")
end = source.index("#endif", start) + len("#endif")
source = source[:start] + source[end:]
devfreq.write_text(source)
replace("backend/gpu/mali_kbase_devfreq.h",
        "int kbase_devfreq_opp_helper(struct dev_pm_set_opp_data *data);", "")

# Mainline devfreq cooling uses the OPP energy model instead of initializing
# the vendor IPA models. Do not lock an uninitialized IPA mutex or publish
# power-model controls whose callbacks require those absent models.
replace("ipa/mali_kbase_ipa_debugfs.c",
        """void kbase_ipa_debugfs_init(struct kbase_device *kbdev)
{
	mutex_lock(&kbdev->ipa.lock);

	if (kbdev->ipa.configured_model != kbdev->ipa.fallback_model)""",
        """void kbase_ipa_debugfs_init(struct kbase_device *kbdev)
{
	if (!kbdev->ipa.fallback_model)
		return;

	mutex_lock(&kbdev->ipa.lock);

	if (kbdev->ipa.configured_model &&
	    kbdev->ipa.configured_model != kbdev->ipa.fallback_model)""")

# Probe traces and sleeps belonged to the initial register-access diagnostic.
# Production uses the driver's own hardware completion checks and timeouts.
# The mainline kernel has gated the GPU clocks before this module loads.
# Mark the device suspended so the first runtime get invokes runtime_on.
replace("platform/devicetree/mali_kbase_runtime_pm.c",
        "\tpm_runtime_set_active(kbdev->dev);\n\tpm_runtime_enable(kbdev->dev);",
        '\tret = pm_runtime_set_suspended(kbdev->dev);\n'
        '\tif (ret)\n'
        '\t\treturn ret;\n'
        '\tpm_runtime_enable(kbdev->dev);')
runtime = driver / "platform/devicetree/mali_kbase_runtime_pm.c"
source = runtime.read_text()
start = source.index("static void enable_gpu_power_control(")
end = source.index("\nstatic int pm_callback_power_on(", start)
source = source[:start] + """
static int enable_gpu_power_control(struct kbase_device *kbdev)
{
    unsigned int regulator = 0, clock = 0;
    int ret = 0;

    /* Acquire a driver reference even when a supplier already enabled power. */
    for (; regulator < kbdev->nr_regulators; ++regulator) {
        ret = regulator_enable(kbdev->regulators[regulator]);
        if (ret)
            goto release_regulators;
    }
    /* power_control_init already prepares each clock once. */
    for (; clock < kbdev->nr_clocks; ++clock) {
        ret = clk_enable(kbdev->clocks[clock]);
        if (ret)
            goto release_clocks;
    }
    return 0;

release_clocks:
    while (clock)
        clk_disable(kbdev->clocks[--clock]);
release_regulators:
    while (regulator)
        regulator_disable(kbdev->regulators[--regulator]);
    return ret;
}

static void disable_gpu_power_control(struct kbase_device *kbdev)
{
    unsigned int clock = kbdev->nr_clocks;
    unsigned int regulator = kbdev->nr_regulators;

    while (clock)
        clk_disable(kbdev->clocks[--clock]);
    while (regulator)
        WARN_ON(regulator_disable(kbdev->regulators[--regulator]));
}
""" + source[end:]
old = """#if !MALI_USE_CSF
	enable_gpu_power_control(kbdev);
#endif
	return 0;
}"""
new = """#if !MALI_USE_CSF
	return enable_gpu_power_control(kbdev);
#else
	return 0;
#endif
}"""
if source.count(old) != 1:
    raise SystemExit("Unexpected runtime-on callback")
runtime.write_text(source.replace(old, new))
# Use measured frame-deadline headroom for Mali metrics. The busy-time
# accounting differs from Panfrost, so its numeric threshold is not portable.
replace("backend/gpu/mali_kbase_devfreq.c",
        "static struct devfreq_simple_ondemand_data ondemand_data;",
        """static struct devfreq_simple_ondemand_data ondemand_data = {
    .upthreshold = 25,
    .downdifferential = 10,
};
static bool minpocket_devfreq_trace;
module_param_named(devfreq_trace, minpocket_devfreq_trace, bool, 0600);""")
replace("backend/gpu/mali_kbase_devfreq.c", "\tdp->polling_ms = 100;", "\tdp->polling_ms = 50;")
replace("backend/gpu/mali_kbase_devfreq.c",
        "\tstat->private_data = NULL;",
        """\tstat->private_data = NULL;
    if (minpocket_devfreq_trace) {
        static unsigned samples;
        if (++samples % 20 == 0)
            dev_info(dev, "MP1-DVFS busy=%lu total=%lu hz=%lu\\n",
                     stat->busy_time, stat->total_time, stat->current_frequency);
    }""")
replace("mmu/backend/mali_kbase_mmu_jm.c",
        'alloc_workqueue("mali_mmu%u", 0, 0, i)',
        'alloc_workqueue("mali_mmu%u", WQ_PERCPU, 0, i)')
replace("backend/gpu/mali_kbase_devfreq.c",
        "static bool minpocket_devfreq_trace;",
        """module_param_named(dvfs_upthreshold, ondemand_data.upthreshold, uint, 0600);
module_param_named(dvfs_downdifferential, ondemand_data.downdifferential, uint, 0600);
static bool minpocket_devfreq_trace;""")

# Linux 7.3 requires an explicit workqueue execution model. Preserve the
# per-CPU behavior that older kernels provided for these queues.
for name, old, new in (
    ("backend/gpu/mali_kbase_jm_hw.c", 'alloc_workqueue("Mali reset workqueue", 0, 1)',
     'alloc_workqueue("Mali reset workqueue", WQ_PERCPU, 1)'),
    ("mali_kbase_event.c", 'alloc_workqueue("kbase_event", WQ_MEM_RECLAIM, 1)',
     'alloc_workqueue("kbase_event", WQ_MEM_RECLAIM | WQ_PERCPU, 1)'),
    ("mali_kbase_debug_job_fault.c", 'alloc_workqueue("kbase_job_fault_resume_work_queue", WQ_MEM_RECLAIM, 1)',
     'alloc_workqueue("kbase_fault_resume", WQ_MEM_RECLAIM | WQ_PERCPU, 1)'),
    ("csf/mali_kbase_csf_reset_gpu.c", 'alloc_workqueue("Mali reset workqueue", 0, 1)',
     'alloc_workqueue("Mali reset workqueue", WQ_PERCPU, 1)'),
    ("csf/mali_kbase_csf_kcpu.c", 'alloc_workqueue("mali_kcpu_wq_%i_%i", 0, 0, kctx->tgid, kctx->id)',
     'alloc_workqueue("mali_kcpu_wq_%i_%i", WQ_PERCPU, 0, kctx->tgid, kctx->id)'),
):
    replace(name, old, new)

# The mainline DT uses lowercase interrupt names. A missing uppercase alias
# is expected; emit a diagnostic only when both supported forms are absent.
replace("mali_kbase_core_linux.c",
        "platform_get_irq_byname(pdev, irq_names_caps[i])",
        "platform_get_irq_byname_optional(pdev, irq_names_caps[i])")

# Driver removal must drain the runtime-PM reference before releasing its
# prepared clocks. Disabling runtime PM alone does not suspend an active GPU.
replace("platform/devicetree/mali_kbase_runtime_pm.c",
        "\tpm_runtime_disable(kbdev->dev);\n}",
        """\tpm_runtime_disable(kbdev->dev);
#if !MALI_USE_CSF
    if (!pm_runtime_status_suspended(kbdev->dev)) {
        disable_gpu_power_control(kbdev);
        pm_runtime_set_suspended(kbdev->dev);
    }
#endif
}""")
# Mainline OPP owns an additional regulator reference after its first target.
# Release that reference before removing the table and regulator configuration.
replace("mali_kbase_core_linux.c",
        "\tdev_pm_opp_of_remove_table(kbdev->dev);",
        "\tWARN_ON(dev_pm_opp_set_rate(kbdev->dev, 0));\n\tdev_pm_opp_of_remove_table(kbdev->dev);")

# The JM backend already quiesces GPU jobs before its platform suspend hook.
# Mainline genpd also owns clock references through runtime PM. Do not invoke
# platform runtime_on/off directly from both backend and system-sleep paths.
# A paired force_suspend/force_resume updates Linux's runtime state and lets
# genpd balance its supplier/clock references exactly once.
runtime = driver / "platform/devicetree/mali_kbase_runtime_pm.c"
source = runtime.read_text()
old = '''static void pm_callback_resume(struct kbase_device *kbdev)
{
	int ret = pm_callback_runtime_on(kbdev);

	WARN_ON(ret);
}

static void pm_callback_suspend(struct kbase_device *kbdev)
{
	pm_callback_runtime_off(kbdev);
}'''
assert source.count(old) == 1
source = source.replace(old, '#if MALI_USE_CSF || !defined(KBASE_PM_RUNTIME)\n' + old + '\n#endif')
old = '''	.power_suspend_callback = pm_callback_suspend,
	.power_resume_callback = pm_callback_resume,'''
new = '''#if defined(KBASE_PM_RUNTIME) && !MALI_USE_CSF
	/* The device system callbacks coordinate runtime PM and genpd. */
	.power_suspend_callback = NULL,
	.power_resume_callback = NULL,
#else
	.power_suspend_callback = pm_callback_suspend,
	.power_resume_callback = pm_callback_resume,
#endif'''
assert source.count(old) == 1
source = source.replace(old, new)
# force_resume may restore clocks before the backend requests power. A system
# resume must still reset the lost GPU state and restore every address space.
assert source.count('if (error == 1) {') == 1
source = source.replace('if (error == 1) {', 'if (error == 1 && !kbdev->pm.resuming) {')
runtime.write_text(source)

core_path = driver / 'mali_kbase_core_linux.c'
source = core_path.read_text()
old = '''#ifdef KBASE_PM_RUNTIME
	if (kbdev->is_runtime_resumed) {
		if (kbdev->pm.backend.callback_power_runtime_off)
			kbdev->pm.backend.callback_power_runtime_off(kbdev);
	}
#endif /* KBASE_PM_RUNTIME */'''
new = '''#if defined(KBASE_PM_RUNTIME) && !MALI_USE_CSF
	{
		int err;

		dev_info(dev, "MP1-MALI suspend runtime=%s driver_active=%u\\n",
			 pm_runtime_status_suspended(dev) ? "suspended" : "active",
			 kbdev->is_runtime_resumed);
		err = pm_runtime_force_suspend(dev);
		if (err) {
			dev_err(dev, "GPU runtime suspend failed: %d\\n", err);
			kbase_pm_resume(kbdev);
#ifdef CONFIG_MALI_BIFROST_DVFS
			kbase_pm_metrics_start(kbdev);
#endif
#ifdef CONFIG_MALI_BIFROST_DEVFREQ
			if (kbdev->devfreq)
				kbase_devfreq_enqueue_work(kbdev, DEVFREQ_WORK_RESUME);
#endif
			return err;
		}
		dev_info(dev, "MP1-MALI suspend complete driver_active=%u\\n",
			 kbdev->is_runtime_resumed);
	}
#elif defined(KBASE_PM_RUNTIME)
	if (kbdev->is_runtime_resumed) {
		if (kbdev->pm.backend.callback_power_runtime_off)
			kbdev->pm.backend.callback_power_runtime_off(kbdev);
	}
#endif /* KBASE_PM_RUNTIME */'''
assert source.count(old) == 1
source = source.replace(old, new)
old = '''#ifdef KBASE_PM_RUNTIME
	if (kbdev->is_runtime_resumed) {
		if (kbdev->pm.backend.callback_power_runtime_on)
			kbdev->pm.backend.callback_power_runtime_on(kbdev);
	}
#endif /* KBASE_PM_RUNTIME */'''
new = '''#if defined(KBASE_PM_RUNTIME) && !MALI_USE_CSF
	{
		int err = pm_runtime_force_resume(dev);

		if (err) {
			dev_err(dev, "GPU runtime resume failed: %d\\n", err);
			return err;
		}
		dev_info(dev, "MP1-MALI resume runtime=%s driver_active=%u\\n",
			 pm_runtime_status_suspended(dev) ? "suspended" : "active",
			 kbdev->is_runtime_resumed);
	}
#elif defined(KBASE_PM_RUNTIME)
	if (kbdev->is_runtime_resumed) {
		if (kbdev->pm.backend.callback_power_runtime_on)
			kbdev->pm.backend.callback_power_runtime_on(kbdev);
	}
#endif /* KBASE_PM_RUNTIME */'''
assert source.count(old) == 1
source = source.replace(old, new)
old = '''		ret = kbdev->pm.backend.callback_power_runtime_on(kbdev);
		kbdev->is_runtime_resumed = true;'''
new = '''		ret = kbdev->pm.backend.callback_power_runtime_on(kbdev);
		if (ret)
			return ret;
		kbdev->is_runtime_resumed = true;'''
assert source.count(old) == 1
core_path.write_text(source.replace(old, new))

# Built-in production Mali uses the existing second-refresh gate. Module builds
# retain upstream module_init for isolated GPU comparisons and diagnostics.
replace("mali_kbase_core_linux.c",
        "static int __init kbase_driver_init(void)",
        """#ifdef MODULE
static int __init kbase_driver_init(void)
#else
#include <linux/minpocket-late.h>
int minpocket_register_gpu(void)
#endif""")
replace("mali_kbase_core_linux.c", "module_init(kbase_driver_init);",
        "#ifdef MODULE\nmodule_init(kbase_driver_init);\n#endif")
