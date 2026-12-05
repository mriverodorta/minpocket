"""Add bounded startup counters without initcall logging or kernel symbols."""
from pathlib import Path
import sys

root = Path(sys.argv[1])
steps = [
    ("cgroup_early", "init/main.c", "\tcgroup_init_early();"),
    ("scheduler", "init/main.c", "\tsched_init();"),
    ("memory", "init/main.c", "\tmm_core_init();"),
    ("vfs", "init/main.c", "\tvfs_caches_init();"),
    ("memcg", "init/main.c", "\tmem_cgroup_init();"),
    ("cgroup", "init/main.c", "\tcgroup_init();"),
    ("pre_smp", "init/main.c", "\tdo_pre_smp_initcalls();"),
    ("smp", "init/main.c", "\tsmp_init();"),
    ("basic_setup", "init/main.c", "\tdo_basic_setup();"),
    ("initramfs_wait", "init/main.c", "\twait_for_initramfs();"),
    ("initramfs_unpack", "init/initramfs.c", "\terr = unpack_to_rootfs((char *)initrd_start, initrd_end - initrd_start);"),
]
names = ",".join('"' + item[0] + '"' for item in steps)
header = """/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_STARTUP_PROFILE_H
#define MINPOCKET_STARTUP_PROFILE_H
#include <linux/types.h>
extern u64 minpocket_startup_ticks[];
void minpocket_startup_initcall(const void *fn, u64 ticks);
static inline u64 minpocket_startup_counter(void)
{
 u64 value;
 asm volatile("isb; mrs %0, cntvct_el0" : "=r" (value));
 return value;
}
#define MP_STARTUP_TIME(index, call) do { \
 u64 mp_start = minpocket_startup_counter(); \
 call; \
 minpocket_startup_ticks[index] = minpocket_startup_counter() - mp_start; \
} while (0)
#endif
"""
(root / "include/linux/minpocket-startup.h").write_text(header)
for path in {item[1] for item in steps}:
    file = root / path
    source = '#include <linux/minpocket-startup.h>\n' + file.read_text()
    for index, (_, filename, anchor) in enumerate(steps):
        if filename != path:
            continue
        if source.count(anchor) != 1:
            raise SystemExit(f"Expected one startup timing anchor: {path}: {anchor}")
        source = source.replace(anchor, f"\tMP_STARTUP_TIME({index}, {anchor.strip()[:-1]});")
    if path == "init/main.c":
        anchor = "\tdo_trace_initcall_start(fn);\n\tret = fn();"
        if source.count(anchor) != 1:
            raise SystemExit("Expected one initcall timing anchor")
        source = source.replace(anchor, "\tdo_trace_initcall_start(fn);\n"
                                "\tu64 mp_call_start = minpocket_startup_counter();\n"
                                "\tret = fn();\n"
                                "\tminpocket_startup_initcall(fn, minpocket_startup_counter() - mp_call_start);")
    file.write_text(source)
(root / "init/minpocket-startup.c").write_text("""// SPDX-License-Identifier: GPL-2.0-only
#include <linux/init.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/percpu_counter.h>
#include <linux/minpocket-startup.h>
u64 minpocket_startup_ticks[""" + str(len(steps)) + """];
static struct { const void *fn; u64 ticks; } calls[512];
static unsigned count;
void minpocket_startup_initcall(const void *fn, u64 ticks)
{
 if (count < ARRAY_SIZE(calls)) {
  calls[count].fn = fn;
  calls[count++].ticks = ticks;
 }
}
static int mp_startup_show(struct seq_file *out, void *unused)
{
 static const char *const names[] = {""" + names + """};
 u64 rate;
 asm volatile("mrs %0, cntfrq_el0" : "=r" (rate));
 if (!rate) return -EINVAL;
 for (unsigned i = 0; i < ARRAY_SIZE(names); i++)
  seq_printf(out, "%s_us %llu\\n", names[i], minpocket_startup_ticks[i] * 1000000 / rate);
 for (unsigned i = 0; i < count; i++)
  seq_printf(out, "initcall %px %llu\\n", calls[i].fn, calls[i].ticks * 1000000 / rate);
 seq_printf(out, "percpu_counter_batch %d\\n", percpu_counter_batch);
 return 0;
}
static int __init mp_startup_init(void)
{
 return proc_create_single("minpocket_startup_profile", 0400, NULL, mp_startup_show) ? 0 : -ENOMEM;
}
late_initcall(mp_startup_init);
""")
makefile = root / "init/Makefile"
makefile.write_text(makefile.read_text() + "\nobj-y += minpocket-startup.o\n")
