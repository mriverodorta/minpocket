// SPDX-License-Identifier: GPL-2.0-only
#include <linux/cpufreq.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/jiffies.h>
#include <linux/mutex.h>
#include <linux/pm_qos.h>
#include <linux/proc_fs.h>
#include <linux/sched.h>
#include <linux/seq_file.h>
#include <linux/uaccess.h>
#include <linux/workqueue.h>

/* One root-owned descriptor, one independent minimum-frequency request.
 * Never infer ownership from policy->min: that is an asynchronous aggregate.
 * Closing or expiring the lease cannot overwrite an administrator's request. */
static DEFINE_MUTEX(mp1_ui_lock);
static struct cpufreq_policy *mp1_ui_policy;
static struct freq_qos_request mp1_ui_min;
static struct file *mp1_ui_owner;
static pid_t mp1_ui_pid;
static unsigned int mp1_ui_floor;
static unsigned long mp1_ui_deadline;
static int mp1_ui_result;
static u64 mp1_ui_renewals, mp1_ui_expiries, mp1_ui_closes;

static void mp1_ui_remove_locked(void)
{
	if (freq_qos_request_active(&mp1_ui_min))
		freq_qos_remove_request(&mp1_ui_min);
}

static int mp1_ui_apply_locked(void)
{
	if (!mp1_ui_floor) {
		mp1_ui_remove_locked();
		return 0;
	}
	if (!mp1_ui_policy)
		return -ENODEV;
	if (freq_qos_request_active(&mp1_ui_min))
		return freq_qos_update_request(&mp1_ui_min, mp1_ui_floor);
	return freq_qos_add_request(&mp1_ui_policy->constraints, &mp1_ui_min,
				    FREQ_QOS_MIN, mp1_ui_floor);
}

static void mp1_ui_expire(struct work_struct *work);
static DECLARE_DELAYED_WORK(mp1_ui_expiry, mp1_ui_expire);

static void mp1_ui_expire(struct work_struct *work)
{
	unsigned long now;

	mutex_lock(&mp1_ui_lock);
	now = jiffies;
	if (mp1_ui_owner && mp1_ui_floor) {
		if (time_before(now, mp1_ui_deadline)) {
			/* An old callback must not release a renewed lease. */
			mod_delayed_work(system_wq, &mp1_ui_expiry,
					 mp1_ui_deadline - now);
		} else {
			mp1_ui_floor = 0;
			mp1_ui_remove_locked();
			mp1_ui_expiries++;
		}
	}
	mutex_unlock(&mp1_ui_lock);
}

static int mp1_ui_policy_event(struct notifier_block *nb,
			       unsigned long event, void *data)
{
	struct cpufreq_policy *policy = data;

	if (policy->cpu != 0)
		return NOTIFY_DONE;
	mutex_lock(&mp1_ui_lock);
	if (event == CPUFREQ_CREATE_POLICY) {
		/* Registered before cpufreq-dt. The paired REMOVE notification
		 * clears this pointer before policy storage can disappear. Every
		 * dereference and request mutation uses the same mutex. */
		mp1_ui_policy = policy;
		if (mp1_ui_owner && mp1_ui_floor &&
		    time_before(jiffies, mp1_ui_deadline)) {
			mp1_ui_floor = min(mp1_ui_floor, policy->cpuinfo.max_freq);
			mp1_ui_result = mp1_ui_apply_locked();
		}
	} else if (event == CPUFREQ_REMOVE_POLICY && mp1_ui_policy == policy) {
		mp1_ui_remove_locked();
		mp1_ui_policy = NULL;
	}
	mutex_unlock(&mp1_ui_lock);
	return NOTIFY_OK;
}

static struct notifier_block mp1_ui_notifier = {
	.notifier_call = mp1_ui_policy_event,
};

static int mp1_ui_open(struct inode *inode, struct file *file)
{
	int error = 0;

	if (!(file->f_mode & FMODE_WRITE))
		return -EINVAL;
	mutex_lock(&mp1_ui_lock);
	if (mp1_ui_owner) {
		error = -EBUSY;
	} else {
		mp1_ui_owner = file;
		mp1_ui_pid = task_tgid_nr(current);
		mp1_ui_floor = 0;
		mp1_ui_deadline = 0;
		mp1_ui_result = 0;
	}
	mutex_unlock(&mp1_ui_lock);
	return error;
}

static ssize_t mp1_ui_write(struct file *file, const char __user *buffer,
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
	/* Reject accidental Hz values. The actual target is also capped to the
	 * policy's supported maximum. Never change its maximum or governor. */
	if (value > 3000000)
		return -ERANGE;
	mutex_lock(&mp1_ui_lock);
	if (mp1_ui_owner != file) {
		result = -EPERM;
	} else if (value && !mp1_ui_policy) {
		result = -ENODEV;
	} else {
		unsigned int previous = mp1_ui_floor;

		mp1_ui_floor = value ? min(value, mp1_ui_policy->cpuinfo.max_freq) : 0;
		result = mp1_ui_apply_locked();
		mp1_ui_result = result;
		if (result < 0) {
			mp1_ui_floor = previous;
		} else if (mp1_ui_floor) {
			mp1_ui_deadline = jiffies + msecs_to_jiffies(350);
			mp1_ui_renewals++;
			mod_delayed_work(system_wq, &mp1_ui_expiry,
					 msecs_to_jiffies(350));
		} else {
			mp1_ui_deadline = 0;
			cancel_delayed_work(&mp1_ui_expiry);
		}
	}
	mutex_unlock(&mp1_ui_lock);
	return result < 0 ? result : count;
}

static int mp1_ui_close(struct inode *inode, struct file *file)
{
	mutex_lock(&mp1_ui_lock);
	if (mp1_ui_owner == file) {
		mp1_ui_floor = 0;
		mp1_ui_deadline = 0;
		mp1_ui_remove_locked();
		mp1_ui_owner = NULL;
		mp1_ui_pid = 0;
		mp1_ui_closes++;
		cancel_delayed_work(&mp1_ui_expiry);
	}
	mutex_unlock(&mp1_ui_lock);
	return 0;
}

static int mp1_ui_show(struct seq_file *file, void *unused)
{
	unsigned long remaining = 0, now;

	mutex_lock(&mp1_ui_lock);
	now = jiffies;
	if (mp1_ui_floor && time_before(now, mp1_ui_deadline))
		remaining = jiffies_to_msecs(mp1_ui_deadline - now);
	seq_printf(file, "owner_pid=%d requested_khz=%u active=%u remaining_ms=%lu result=%d\n",
		   mp1_ui_pid, mp1_ui_floor, freq_qos_request_active(&mp1_ui_min),
		   remaining, mp1_ui_result);
	seq_printf(file, "policy_available=%u effective_min_khz=%u effective_max_khz=%u user_min_request_khz=%d\n",
		   !!mp1_ui_policy,
		   mp1_ui_policy ? READ_ONCE(mp1_ui_policy->min) : 0,
		   mp1_ui_policy ? READ_ONCE(mp1_ui_policy->max) : 0,
		   mp1_ui_policy ? READ_ONCE(mp1_ui_policy->min_freq_req.pnode.prio) : 0);
	seq_printf(file, "renewals=%llu expiries=%llu closes=%llu\n",
		   mp1_ui_renewals, mp1_ui_expiries, mp1_ui_closes);
	mutex_unlock(&mp1_ui_lock);
	return 0;
}

static int mp1_ui_status_open(struct inode *inode, struct file *file)
{
	return single_open(file, mp1_ui_show, NULL);
}

static const struct proc_ops mp1_ui_ops = {
	.proc_open = mp1_ui_open,
	.proc_write = mp1_ui_write,
	.proc_release = mp1_ui_close,
	.proc_lseek = noop_llseek,
};
static const struct proc_ops mp1_ui_status_ops = {
	.proc_open = mp1_ui_status_open,
	.proc_read = seq_read,
	.proc_lseek = seq_lseek,
	.proc_release = single_release,
};

static int __init mp1_ui_init(void)
{
	return cpufreq_register_notifier(&mp1_ui_notifier, CPUFREQ_POLICY_NOTIFIER);
}
subsys_initcall(mp1_ui_init);

static int __init mp1_ui_proc_init(void)
{
	struct proc_dir_entry *control;

	control = proc_create("minpocket_ui_boost", 0600, NULL, &mp1_ui_ops);
	if (!control)
		return -ENOMEM;
	if (!proc_create("minpocket_ui_boost_status", 0444, NULL, &mp1_ui_status_ops)) {
		proc_remove(control);
		return -ENOMEM;
	}
	return 0;
}
late_initcall(mp1_ui_proc_init);
