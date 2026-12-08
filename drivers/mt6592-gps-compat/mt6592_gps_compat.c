// SPDX-License-Identifier: GPL-2.0
/* Compatibility ABI expected by the stock MT6592 GPS userspace:
 * - the /sys/class/gpsdrv/gps attributes written by mnld;
 * - /dev/gps, the stock mt3326 power-control node opened by both
 *   gps.default.so and libmnlp_mt6592. The receiver data path is the
 *   separate single-open /dev/stpgps, so /dev/gps must not alias it. */
#include <linux/device.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/poll.h>
#include <linux/sched/signal.h>
#include <linux/uaccess.h>
#include <linux/wait.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/slab.h>

static struct class *gps_compat_class;
static struct device *gps_compat_dev;
static DEFINE_MUTEX(gps_compat_lock);
static char gps_status[48];
static unsigned int gps_pwrctl;
static unsigned int gps_suspend;
static unsigned int gps_state;
static unsigned int gps_pwrsave;

static ssize_t status_show(struct device *dev, struct device_attribute *attr,
			   char *buf)
{
	ssize_t n;
	mutex_lock(&gps_compat_lock);
	n = scnprintf(buf, PAGE_SIZE, "%s\n", gps_status);
	mutex_unlock(&gps_compat_lock);
	return n;
}

static ssize_t status_store(struct device *dev, struct device_attribute *attr,
			    const char *buf, size_t count)
{
	size_t n = min(count, sizeof(gps_status) - 1);
	mutex_lock(&gps_compat_lock);
	memcpy(gps_status, buf, n);
	gps_status[n] = '\0';
	mutex_unlock(&gps_compat_lock);
	return count;
}

#define GPS_NUM_ATTR(_name, _field) \
static ssize_t _name##_show(struct device *dev, struct device_attribute *attr, char *buf) \
{ \
	unsigned int value; \
	mutex_lock(&gps_compat_lock); \
	value = _field; \
	mutex_unlock(&gps_compat_lock); \
	return sysfs_emit(buf, "%u\n", value); \
} \
static ssize_t _name##_store(struct device *dev, struct device_attribute *attr, \
			     const char *buf, size_t count) \
{ \
	unsigned int value; \
	int ret = kstrtouint(buf, 10, &value); \
	if (ret) return ret; \
	mutex_lock(&gps_compat_lock); \
	_field = value; \
	mutex_unlock(&gps_compat_lock); \
	return count; \
} \
static DEVICE_ATTR_RW(_name)

static DEVICE_ATTR_RW(status);
GPS_NUM_ATTR(pwrctl, gps_pwrctl);
GPS_NUM_ATTR(suspend, gps_suspend);
GPS_NUM_ATTR(state, gps_state);
GPS_NUM_ATTR(pwrsave, gps_pwrsave);

static struct attribute *gps_compat_attrs[] = {
	&dev_attr_status.attr,
	&dev_attr_pwrctl.attr,
	&dev_attr_suspend.attr,
	&dev_attr_state.attr,
	&dev_attr_pwrsave.attr,
	NULL,
};
ATTRIBUTE_GROUPS(gps_compat);

/* The stock mt3326 node is a byte pipe: libmnlp writes NMEA sentences
 * into it ("nmea port (/dev/gps)") and gps.default.so reads them back to
 * call nmea_cb. Keep a ring buffer; if the reader falls behind, the oldest
 * bytes are dropped so the engine never blocks. */
#define GPS_NODE_BUF_SIZE 16384
static DECLARE_WAIT_QUEUE_HEAD(gps_node_wait);
static DEFINE_MUTEX(gps_node_lock);
static char gps_node_buf[GPS_NODE_BUF_SIZE];
static size_t gps_node_head, gps_node_len;

static int gps_node_open(struct inode *inode, struct file *file)
{
	return 0;
}

static bool gps_node_has_data(void)
{
	bool ret;

	mutex_lock(&gps_node_lock);
	ret = gps_node_len != 0;
	mutex_unlock(&gps_node_lock);
	return ret;
}

static ssize_t gps_node_read(struct file *file, char __user *buf, size_t count,
			     loff_t *ppos)
{
	char tmp[512];
	size_t n, first;
	int ret;

	if (!count)
		return 0;
	for (;;) {
		mutex_lock(&gps_node_lock);
		if (gps_node_len)
			break;
		mutex_unlock(&gps_node_lock);
		if (file->f_flags & O_NONBLOCK)
			return -EAGAIN;
		ret = wait_event_interruptible(gps_node_wait, gps_node_has_data());
		if (ret)
			return ret;
	}
	n = min3(count, gps_node_len, sizeof(tmp));
	first = min(n, GPS_NODE_BUF_SIZE - gps_node_head);
	memcpy(tmp, gps_node_buf + gps_node_head, first);
	memcpy(tmp + first, gps_node_buf, n - first);
	gps_node_head = (gps_node_head + n) % GPS_NODE_BUF_SIZE;
	gps_node_len -= n;
	mutex_unlock(&gps_node_lock);
	if (copy_to_user(buf, tmp, n))
		return -EFAULT;
	return n;
}

static ssize_t gps_node_write(struct file *file, const char __user *buf,
			      size_t count, loff_t *ppos)
{
	char tmp[512];
	size_t done = 0;

	while (done < count) {
		size_t n = min(count - done, sizeof(tmp));
		size_t tail, first, i;

		if (copy_from_user(tmp, buf + done, n))
			return done ? done : -EFAULT;
		mutex_lock(&gps_node_lock);
		for (i = 0; i < n; i += first) {
			if (gps_node_len == GPS_NODE_BUF_SIZE) {
				/* Drop the oldest byte to make room. */
				gps_node_head = (gps_node_head + 1) % GPS_NODE_BUF_SIZE;
				gps_node_len--;
			}
			tail = (gps_node_head + gps_node_len) % GPS_NODE_BUF_SIZE;
			first = min3(n - i, GPS_NODE_BUF_SIZE - tail,
				     GPS_NODE_BUF_SIZE - gps_node_len);
			memcpy(gps_node_buf + tail, tmp + i, first);
			gps_node_len += first;
		}
		mutex_unlock(&gps_node_lock);
		done += n;
	}
	wake_up_interruptible(&gps_node_wait);
	return count;
}

static __poll_t gps_node_poll(struct file *file, poll_table *wait)
{
	__poll_t mask = EPOLLOUT | EPOLLWRNORM;

	poll_wait(file, &gps_node_wait, wait);
	if (gps_node_has_data())
		mask |= EPOLLIN | EPOLLRDNORM;
	return mask;
}

static const struct file_operations gps_node_fops = {
	.owner = THIS_MODULE,
	.open = gps_node_open,
	.read = gps_node_read,
	.write = gps_node_write,
	.poll = gps_node_poll,
	.llseek = noop_llseek,
};

static struct miscdevice gps_node_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "gps",
	.fops = &gps_node_fops,
	.mode = 0660,
};

static int __init gps_compat_init(void)
{
	int ret;

	gps_compat_class = class_create("gpsdrv");
	if (IS_ERR(gps_compat_class))
		return PTR_ERR(gps_compat_class);
	gps_compat_class->dev_groups = gps_compat_groups;
	gps_compat_dev = device_create(gps_compat_class, NULL, 0, NULL, "gps");
	if (IS_ERR(gps_compat_dev)) {
		ret = PTR_ERR(gps_compat_dev);
		class_destroy(gps_compat_class);
		return ret;
	}
	ret = misc_register(&gps_node_misc);
	if (ret) {
		device_destroy(gps_compat_class, 0);
		class_destroy(gps_compat_class);
		return ret;
	}
	pr_info("mt6592-gps-compat: exposed stock mnld sysfs ABI and /dev/gps\n");
	return 0;
}

static void __exit gps_compat_exit(void)
{
	misc_deregister(&gps_node_misc);
	device_destroy(gps_compat_class, 0);
	class_destroy(gps_compat_class);
}

module_init(gps_compat_init);
module_exit(gps_compat_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("MT6592 stock mnld sysfs compatibility ABI");
