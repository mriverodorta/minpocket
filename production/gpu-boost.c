// SPDX-License-Identifier: GPL-2.0-only
#include <linux/device.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/jiffies.h>
#include <linux/mutex.h>
#include <linux/platform_device.h>
#include <linux/pm_qos.h>
#include <linux/proc_fs.h>
#include <linux/sched.h>
#include <linux/seq_file.h>
#include <linux/uaccess.h>
#include <linux/workqueue.h>

/* MP1 platform adapter. The devfreq core combines this independent kHz
 * request with its administrator and thermal/OPP maximum constraints.
 * Never write or restore the aggregate GPU sysfs minimum. */
static DEFINE_MUTEX(mp1_gpu_lock);
static struct dev_pm_qos_request mp1_gpu_min;
static struct device *mp1_gpu_device;
static struct file *mp1_gpu_owner;
static pid_t mp1_gpu_pid;
static unsigned int mp1_gpu_floor_hz;
static unsigned long mp1_gpu_deadline;
static int mp1_gpu_result;
static u64 mp1_gpu_renewals, mp1_gpu_expiries, mp1_gpu_closes;

static void mp1_gpu_remove_locked(void)
{
	if (dev_pm_qos_request_active(&mp1_gpu_min))
		dev_pm_qos_remove_request(&mp1_gpu_min);
	if (mp1_gpu_device) {
		put_device(mp1_gpu_device);
		mp1_gpu_device = NULL;
	}
}

static int mp1_gpu_apply_locked(void)
{
	if (!mp1_gpu_floor_hz) {
		mp1_gpu_remove_locked();
		return 0;
	}
	if (!mp1_gpu_device)
		mp1_gpu_device = bus_find_device_by_name(&platform_bus_type, NULL,
						       "fde60000.gpu");
	if (!mp1_gpu_device)
		return -ENODEV;
	/* Device PM frequency requests use kHz; the public endpoint uses Hz,
	 * matching devfreq sysfs. The existing UI target is exactly400MHz. */
	if (dev_pm_qos_request_active(&mp1_gpu_min))
		return dev_pm_qos_update_request(&mp1_gpu_min,
						mp1_gpu_floor_hz / 1000);
	return dev_pm_qos_add_request(mp1_gpu_device, &mp1_gpu_min,
				      DEV_PM_QOS_MIN_FREQUENCY,
				      mp1_gpu_floor_hz / 1000);
}

static void mp1_gpu_expire(struct work_struct *work);
static DECLARE_DELAYED_WORK(mp1_gpu_expiry, mp1_gpu_expire);

static void mp1_gpu_expire(struct work_struct *work)
{
	unsigned long now;

	mutex_lock(&mp1_gpu_lock);
	now = jiffies;
	if (mp1_gpu_owner && mp1_gpu_floor_hz) {
		if (time_before(now, mp1_gpu_deadline)) {
			mod_delayed_work(system_wq, &mp1_gpu_expiry,
					 mp1_gpu_deadline - now);
		} else {
			mp1_gpu_floor_hz = 0;
			mp1_gpu_remove_locked();
			mp1_gpu_expiries++;
		}
	}
	mutex_unlock(&mp1_gpu_lock);
}

static int mp1_gpu_device_event(struct notifier_block *nb,
				unsigned long event, void *data)
{
	if (event != BUS_NOTIFY_DEL_DEVICE)
		return NOTIFY_DONE;
	/* device_del emits DEL before device_pm_remove destroys PM-QoS.
	 * Release our request/reference before that destruction, not afterward. */
	mutex_lock(&mp1_gpu_lock);
	if (data == mp1_gpu_device) {
		mp1_gpu_floor_hz = 0;
		mp1_gpu_deadline = 0;
		mp1_gpu_remove_locked();
		cancel_delayed_work(&mp1_gpu_expiry);
	}
	mutex_unlock(&mp1_gpu_lock);
	return NOTIFY_OK;
}

static struct notifier_block mp1_gpu_notifier = {
	.notifier_call = mp1_gpu_device_event,
};

static int mp1_gpu_open(struct inode *inode, struct file *file)
{
	int result = 0;

	if (!(file->f_mode & FMODE_WRITE))
		return -EINVAL;
	mutex_lock(&mp1_gpu_lock);
	if (mp1_gpu_owner) {
		result = -EBUSY;
	} else {
		mp1_gpu_owner = file;
		mp1_gpu_pid = task_tgid_nr(current);
		mp1_gpu_floor_hz = 0;
		mp1_gpu_deadline = 0;
		mp1_gpu_result = 0;
	}
	mutex_unlock(&mp1_gpu_lock);
	return result;
}

static ssize_t mp1_gpu_write(struct file *file, const char __user *buffer,
			     size_t count, loff_t *position)
{
	char text[13];
	unsigned int value;
	size_t length, i;
	int result;

	if (!count || count >= sizeof(text))
		return -EINVAL;
	if (copy_from_user(text, buffer, count))
		return -EFAULT;
	length = count;
	if (text[length - 1] == '\n')
		length--;
	if (!length)
		return -EINVAL;
	for (i = 0; i < length; i++)
		if (text[i] < '0' || text[i] > '9')
			return -EINVAL;
	text[length] = 0;
	result = kstrtouint(text, 10, &value);
	if (result)
		return result;
	if (value > 1000000000U)
		return -ERANGE;
	mutex_lock(&mp1_gpu_lock);
	if (mp1_gpu_owner != file) {
		result = -EPERM;
	} else {
		unsigned int previous = mp1_gpu_floor_hz;

		mp1_gpu_floor_hz = value;
		result = mp1_gpu_apply_locked();
		mp1_gpu_result = result;
		if (result < 0) {
			mp1_gpu_floor_hz = previous;
		} else if (value) {
			mp1_gpu_deadline = jiffies + msecs_to_jiffies(350);
			mp1_gpu_renewals++;
			mod_delayed_work(system_wq, &mp1_gpu_expiry,
					 msecs_to_jiffies(350));
		} else {
			mp1_gpu_deadline = 0;
			cancel_delayed_work(&mp1_gpu_expiry);
		}
	}
	mutex_unlock(&mp1_gpu_lock);
	return result < 0 ? result : count;
}

static int mp1_gpu_close(struct inode *inode, struct file *file)
{
	mutex_lock(&mp1_gpu_lock);
	if (mp1_gpu_owner == file) {
		mp1_gpu_floor_hz = 0;
		mp1_gpu_deadline = 0;
		mp1_gpu_remove_locked();
		mp1_gpu_owner = NULL;
		mp1_gpu_pid = 0;
		mp1_gpu_closes++;
		cancel_delayed_work(&mp1_gpu_expiry);
	}
	mutex_unlock(&mp1_gpu_lock);
	return 0;
}

static int mp1_gpu_show(struct seq_file *file, void *unused)
{
	unsigned long remaining = 0, now;
	struct device *device;

	mutex_lock(&mp1_gpu_lock);
	now = jiffies;
	if (mp1_gpu_floor_hz && time_before(now, mp1_gpu_deadline))
		remaining = jiffies_to_msecs(mp1_gpu_deadline - now);
	device = bus_find_device_by_name(&platform_bus_type, NULL, "fde60000.gpu");
	seq_printf(file, "owner_pid=%d requested_hz=%u active=%u remaining_ms=%lu result=%d\n",
		   mp1_gpu_pid, mp1_gpu_floor_hz,
		   dev_pm_qos_request_active(&mp1_gpu_min), remaining, mp1_gpu_result);
	seq_printf(file, "device_available=%u aggregate_min_khz=%d aggregate_max_khz=%d\n",
		   !!device,
		   device ? dev_pm_qos_read_value(device, DEV_PM_QOS_MIN_FREQUENCY) : -1,
		   device ? dev_pm_qos_read_value(device, DEV_PM_QOS_MAX_FREQUENCY) : -1);
	if (device)
		put_device(device);
	seq_printf(file, "renewals=%llu expiries=%llu closes=%llu\n",
		   mp1_gpu_renewals, mp1_gpu_expiries, mp1_gpu_closes);
	mutex_unlock(&mp1_gpu_lock);
	return 0;
}

static int mp1_gpu_status_open(struct inode *inode, struct file *file)
{
	return single_open(file, mp1_gpu_show, NULL);
}

static const struct proc_ops mp1_gpu_ops = {
	.proc_open = mp1_gpu_open,
	.proc_write = mp1_gpu_write,
	.proc_release = mp1_gpu_close,
	.proc_lseek = noop_llseek,
};
static const struct proc_ops mp1_gpu_status_ops = {
	.proc_open = mp1_gpu_status_open,
	.proc_read = seq_read,
	.proc_lseek = seq_lseek,
	.proc_release = single_release,
};

static int __init mp1_gpu_init(void)
{
	return bus_register_notifier(&platform_bus_type, &mp1_gpu_notifier);
}
subsys_initcall(mp1_gpu_init);

static int __init mp1_gpu_proc_init(void)
{
	struct proc_dir_entry *control;

	control = proc_create("minpocket_gpu_boost", 0600, NULL, &mp1_gpu_ops);
	if (!control)
		return -ENOMEM;
	if (!proc_create("minpocket_gpu_boost_status", 0444, NULL, &mp1_gpu_status_ops)) {
		proc_remove(control);
		return -ENOMEM;
	}
	return 0;
}
late_initcall(mp1_gpu_proc_init);
