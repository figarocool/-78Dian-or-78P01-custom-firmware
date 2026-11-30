// SPDX-License-Identifier: GPL-2.0
/* Read-only bring-up of the AP-side CCIF v1 receive window. */
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>

#define CCIF_BUSY       0x004
#define CCIF_RX_PENDING 0x010
#define CCIF_RX_DATA    0x180
#define CCIF_SLOTS      8
#define CCIF_FRAME_SIZE 16

static ssize_t busy_show(struct device *dev, struct device_attribute *attr,
                         char *buf)
{
	void __iomem *base = dev_get_drvdata(dev);

	return sysfs_emit(buf, "0x%02x\n", readl(base + CCIF_BUSY) & 0xff);
}
static DEVICE_ATTR_RO(busy);

/* No acknowledge: this observer does not consume packets from the modem. */
static ssize_t pending_frames_show(struct device *dev,
				   struct device_attribute *attr, char *buf)
{
	void __iomem *base = dev_get_drvdata(dev);
	u32 pending = readl(base + CCIF_RX_PENDING);
	int len = 0, slot;

	for (slot = 0; slot < CCIF_SLOTS; slot++) {
		void __iomem *frame = base + CCIF_RX_DATA + slot * CCIF_FRAME_SIZE;

		if (pending & BIT(slot))
			len += sysfs_emit_at(buf, len, "%d %08x %08x %08x %08x\n",
					     slot, readl(frame), readl(frame + 4),
					     readl(frame + 8), readl(frame + 12));
	}
	return len;
}
static DEVICE_ATTR_RO(pending_frames);

static struct attribute *ccif_attrs[] = {
	&dev_attr_busy.attr, &dev_attr_pending_frames.attr, NULL,
};
ATTRIBUTE_GROUPS(ccif);

static int ccif_probe(struct platform_device *pdev)
{
	struct resource *res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	void __iomem *base;

	if (!res || resource_size(res) < CCIF_RX_DATA + CCIF_SLOTS * CCIF_FRAME_SIZE)
		return -EINVAL;
	base = devm_ioremap_resource(&pdev->dev, res);
	if (IS_ERR(base))
		return PTR_ERR(base);
	platform_set_drvdata(pdev, base);
	return 0;
}

static const struct of_device_id ccif_match[] = {
	{ .compatible = "78p01psp,ccif-v1-observer" }, {}
};
MODULE_DEVICE_TABLE(of, ccif_match);
static struct platform_driver ccif_driver = {
	.probe = ccif_probe,
	.driver = {
		.name = "mt6592-ccif-observer",
		.of_match_table = ccif_match,
		.dev_groups = ccif_groups,
	},
};
module_platform_driver(ccif_driver);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("MT6592 CCIF v1 read-only receive window");
