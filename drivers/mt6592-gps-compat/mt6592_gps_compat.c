// SPDX-License-Identifier: GPL-2.0
/* Compatibility sysfs ABI expected by the stock MT6592 mnld daemon. */
#include <linux/device.h>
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

static int __init gps_compat_init(void)
{
	gps_compat_class = class_create("gpsdrv");
	if (IS_ERR(gps_compat_class))
		return PTR_ERR(gps_compat_class);
	gps_compat_class->dev_groups = gps_compat_groups;
	gps_compat_dev = device_create(gps_compat_class, NULL, 0, NULL, "gps");
	if (IS_ERR(gps_compat_dev)) {
		int ret = PTR_ERR(gps_compat_dev);
		class_destroy(gps_compat_class);
		return ret;
	}
	pr_info("mt6592-gps-compat: exposed stock mnld sysfs ABI\n");
	return 0;
}

static void __exit gps_compat_exit(void)
{
	device_destroy(gps_compat_class, 0);
	class_destroy(gps_compat_class);
}

module_init(gps_compat_init);
module_exit(gps_compat_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("MT6592 stock mnld sysfs compatibility ABI");
