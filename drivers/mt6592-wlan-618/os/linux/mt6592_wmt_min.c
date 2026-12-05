// SPDX-License-Identifier: GPL-2.0
/*
 * mt6592_wmt_min.c - minimal WMT bring-up of the MT6592 CONNSYS MCU.
 *
 * Android's WMT stack (mtk_stp_wmt_soc.ko, mtk_wcn_soc_sw_init() in
 * conn_soc/common/core/wmt_ic_soc.c) boots the CONNSYS MCU before the Wi-Fi
 * driver may touch it: STP over BTIF, ROM patches, WMT reset, RF calibration,
 * coex and FM strap. Only after that does wmt_func_wifi_on() call the WLAN
 * probe. This file replays exactly those WMT commands, including the switch
 * from STP "BTIF mandatory" mode to full mode (sequence numbers, acks,
 * CRC-16) before the patches: in mandatory mode the chip answered small
 * commands but not the 1005-byte patch fragments (seen on the phone).
 *
 * BTIF is driven in PIO/polling mode, as hal_btif.c does with DMA disabled.
 * Every step is logged with the "mt6592-wmt:" prefix.
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/io.h>
#include <linux/delay.h>
#include <linux/jiffies.h>
#include <linux/kernel_read_file.h>
#include <linux/vmalloc.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/mutex.h>
#include <linux/kthread.h>
#include <linux/miscdevice.h>
#include <linux/poll.h>
#include <linux/wait.h>
#include <linux/spinlock.h>
#if IS_ENABLED(CONFIG_BT)
#include <net/bluetooth/bluetooth.h>
#include <net/bluetooth/hci_core.h>
#endif

extern int mt6592_pmic_rmw(u16 reg, u16 mask, u16 val);

#define BTIF_PHYS	0x1100C000u	/* BTIF_BASE (mt_reg_base.h) */
#define PERICFG_PHYS	0x10003000u
#define PERI_PDN0_CLR	0x10
#define PERI_PDN0_STA	0x18
#define PERI_CG_BTIF	BIT(20)		/* MT_CG_PERI_BTIF */

#define BTIF_RBR	0x00
#define BTIF_THR	0x00
#define BTIF_IER	0x04
#define BTIF_FIFOCTRL	0x08
#define BTIF_FAKELCR	0x0C
#define BTIF_LSR	0x14
#define BTIF_DMA_EN	0x4C
#define BTIF_TRI_LVL	0x60
#define BTIF_WAK	0x64
#define BTIF_HANDSHAKE	0x6C
#define LSR_DR		BIT(0)
#define LSR_THRE	BIT(5)
#define LSR_TEMT	BIT(6)
#define BTIF_TX_FIFO	16
#define BTIF_TX_THRE	8

#define STP_TYPE_BT	0		/* BT_TASK_INDX */
#define STP_TYPE_GPS	2		/* GPS_TASK_INDX */
#define STP_TYPE_WMT	4		/* WMT_TASK_INDX */
#define WMT_TIMEOUT_MS	3000
static int patch_frag = 1000;		/* DEFAULT_PATCH_FRAG_SIZE */
module_param(patch_frag, int, 0444);
MODULE_PARM_DESC(patch_frag, "WMT patch fragment size (stock 1000)");
#define PATCH_FRAG	patch_frag
#define PATCH_HDR	28		/* sizeof(WMT_PATCH) */

static void __iomem *btif;
static int stp_acks_rx, stp_bytes_rx;	/* diagnostics */
static unsigned int stp_rx_total_bytes, stp_rx_total_acks;
static unsigned int stp_rx_frames_by_type[8];
module_param(stp_rx_total_bytes, uint, 0444);
MODULE_PARM_DESC(stp_rx_total_bytes, "BTIF bytes received since module load");
module_param(stp_rx_total_acks, uint, 0444);
MODULE_PARM_DESC(stp_rx_total_acks, "STP ACK frames received since module load");
module_param_array(stp_rx_frames_by_type, uint, NULL, 0444);
MODULE_PARM_DESC(stp_rx_frames_by_type, "STP payload frames received, indexed by type");
module_param(stp_acks_rx, int, 0444);
MODULE_PARM_DESC(stp_acks_rx, "STP ACK frames received since module load");
module_param(stp_bytes_rx, int, 0444);
MODULE_PARM_DESC(stp_bytes_rx, "BTIF bytes received since module load");
static unsigned int stp_gps_frames_rx, stp_gps_bytes_rx;
static unsigned int stp_gps_frames_tx, stp_gps_bytes_tx;
module_param(stp_gps_frames_rx, uint, 0444);
MODULE_PARM_DESC(stp_gps_frames_rx, "GPS STP frames received since module load");
module_param(stp_gps_bytes_rx, uint, 0444);
MODULE_PARM_DESC(stp_gps_bytes_rx, "GPS STP payload bytes received since module load");
module_param(stp_gps_frames_tx, uint, 0444);
MODULE_PARM_DESC(stp_gps_frames_tx, "GPS STP frames sent since module load");
module_param(stp_gps_bytes_tx, uint, 0444);
MODULE_PARM_DESC(stp_gps_bytes_tx, "GPS STP payload bytes sent since module load");
static u8 rxbuf[2048];


/* ------------------------------------------------ CONNSYS power cycle */

/* Android powers CONNSYS down and up again on every WMT power-on
 * (spm_mtcmos_ctrl_connsys). Doing the same here lets the module be
 * reloaded (insmod from the debug shell) after a half-finished attempt.
 * LDOs and the EMI remap set up by mt6592_platform_subsys stay as they are. */
#define SPM_PHYS		0x10006000u
#define SPM_POWERON_CFG		0x000
#define SPM_CONN_PWR_CON	0x280
#define SPM_PWR_STATUS		0x60c
#define SPM_PWR_STATUS_S	0x610
#define INFRA_PHYS		0x10001000u
#define TOPAXI_PROT_EN		0x220
#define TOPAXI_PROT_STA1	0x228
#define CONN_PROT_MASK		0x0104u
#define PWR_RST_B BIT(0)
#define PWR_ISO BIT(1)
#define PWR_ON BIT(2)
#define PWR_ON_S BIT(3)
#define PWR_CLK_DIS BIT(4)
#define SRAM_PDN BIT(8)

static int wait_bits(void __iomem *r, u32 mask, u32 want)
{
	int i;

	for (i = 0; i < 1000; i++) {
		if ((readl(r) & mask) == want)
			return 0;
		udelay(10);
	}
	return -ETIMEDOUT;
}

static int connsys_power_cycle(void)
{
	void __iomem *spm = ioremap(SPM_PHYS, 0x1000);
	void __iomem *infra = ioremap(INFRA_PHYS, 0x1000);
	void __iomem *con;
	int ret = -ENOMEM;

	if (!spm || !infra)
		goto out;
	con = spm + SPM_CONN_PWR_CON;

	/* mtk_wcn_consys_hw_init(): zero the CONNSYS EMI control window
	 * (gConEmiPhyBase + CONSYS_EMI_AP_PHY_OFFSET, CONSYS_EMI_MEM_SIZE)
	 * before the MCU runs; it was left with whatever DRAM contained. */
	{
		void __iomem *emi = ioremap(0xFF200000u + 0x80000u, 0x55c00);

		if (emi) {
			memset_io(emi, 0, 0x55c00);
			iounmap(emi);
		} else {
			pr_warn("mt6592-wmt: CONNSYS EMI window not mapped\n");
		}
	}
	writel(0x0B160001u, spm + SPM_POWERON_CFG);

	/* power down */
	writel(readl(infra + TOPAXI_PROT_EN) | CONN_PROT_MASK, infra + TOPAXI_PROT_EN);
	wait_bits(infra + TOPAXI_PROT_STA1, CONN_PROT_MASK, CONN_PROT_MASK);
	writel(readl(con) | SRAM_PDN, con);
	writel(readl(con) | PWR_ISO, con);
	writel((readl(con) & ~PWR_RST_B) | PWR_CLK_DIS, con);
	writel(readl(con) & ~(PWR_ON | PWR_ON_S), con);
	wait_bits(spm + SPM_PWR_STATUS, BIT(1), 0);
	wait_bits(spm + SPM_PWR_STATUS_S, BIT(1), 0);
	msleep(5);

	/* power up */
	writel(readl(con) | PWR_ON, con);
	writel(readl(con) | PWR_ON_S, con);
	ret = wait_bits(spm + SPM_PWR_STATUS, BIT(1), BIT(1));
	if (!ret)
		ret = wait_bits(spm + SPM_PWR_STATUS_S, BIT(1), BIT(1));
	if (ret) {
		pr_err("mt6592-wmt: CONNSYS power ack missing\n");
		goto out;
	}
	writel(readl(con) & ~PWR_CLK_DIS, con);
	writel(readl(con) & ~PWR_ISO, con);
	writel(readl(con) | PWR_RST_B, con);
	writel(readl(con) & ~SRAM_PDN, con);
	writel(readl(infra + TOPAXI_PROT_EN) & ~CONN_PROT_MASK, infra + TOPAXI_PROT_EN);
	ret = wait_bits(infra + TOPAXI_PROT_STA1, CONN_PROT_MASK, 0);
	if (ret)
		pr_err("mt6592-wmt: CONNSYS bus protection not released\n");
	msleep(20);	/* stock: 10 us + chip id poll + 5 ms */
	pr_info("mt6592-wmt: CONNSYS power cycled (PWR_CON=%#x)\n", readl(con));
out:
	if (spm)
		iounmap(spm);
	if (infra)
		iounmap(infra);
	return ret;
}

/* ---------------------------------------------------------------- BTIF */

static int btif_init(void)
{
	void __iomem *peri = ioremap(PERICFG_PHYS, 0x20);

	if (!peri)
		return -ENOMEM;
	writel(PERI_CG_BTIF, peri + PERI_PDN0_CLR);
	if (readl(peri + PERI_PDN0_STA) & PERI_CG_BTIF) {
		pr_err("mt6592-wmt: BTIF clock gate still closed\n");
		iounmap(peri);
		return -EIO;
	}
	iounmap(peri);

	btif = ioremap(BTIF_PHYS, 0x100);
	if (!btif)
		return -ENOMEM;
	/* hal_btif_hw_init() without DMA and interrupts */
	writel(0, btif + BTIF_FAKELCR);				/* normal mode */
	writel(readl(btif + BTIF_HANDSHAKE) | 1, btif + BTIF_HANDSHAKE);
	writel((BTIF_TX_THRE & 0xf) | (1 << 4), btif + BTIF_TRI_LVL);	/* loopback off */
	writel(BIT(2), btif + BTIF_DMA_EN);			/* no DMA, auto reset */
	writel(0, btif + BTIF_IER);				/* polling */
	writel(BIT(1) | BIT(2), btif + BTIF_FIFOCTRL);		/* clear RX/TX FIFO */
	writel(readl(btif + BTIF_WAK) | 1, btif + BTIF_WAK);
	pr_info("mt6592-wmt: BTIF ready (LSR=%#x)\n", readl(btif + BTIF_LSR));
	return 0;
}

/* hal_btif_raise_wak_sig(): pulse ap_wakeup_consys low for > 1/32 kHz */
static void btif_wake_consys(void)
{
	writel(readl(btif + BTIF_WAK) & ~1u, btif + BTIF_WAK);
	usleep_range(64, 96);
	writel(readl(btif + BTIF_WAK) | 1, btif + BTIF_WAK);
}

/* The CONNSYS side drains its BTIF RX FIFO from firmware; on the phone,
 * packets longer than ~30 bytes written back-to-back were lost (the MCU
 * stayed silent), 25-byte ones always arrived. So write at most one FIFO
 * (16 bytes) at a time, wait for it to drain completely and pause. */
static int btif_gap_us = 100;
module_param(btif_gap_us, int, 0644);
MODULE_PARM_DESC(btif_gap_us, "pause after each 16-byte BTIF burst (us)");

static int btif_tx(const u8 *p, int len)
{
	unsigned long end = jiffies + msecs_to_jiffies(WMT_TIMEOUT_MS);

	while (len > 0) {
		int room;

		if (!(readl(btif + BTIF_LSR) & LSR_TEMT)) {
			if (time_after(jiffies, end))
				return -ETIMEDOUT;
			udelay(5);
			continue;
		}
		for (room = BTIF_TX_FIFO; room && len > 0; room--, len--)
			writel(*p++, btif + BTIF_THR);
		if (btif_gap_us > 0 && len > 0)
			udelay(btif_gap_us);
	}
	return 0;
}

static int btif_rx_byte(unsigned long end)
{
	for (;;) {
		if (readl(btif + BTIF_LSR) & LSR_DR) {
			stp_bytes_rx++;
			stp_rx_total_bytes++;
			return readl(btif + BTIF_RBR) & 0xff;
		}
		if (time_after(jiffies, end))
			return -ETIMEDOUT;
		usleep_range(20, 50);
	}
}

/* ---------------------------------------------------------------- STP */

/* STP starts in "BTIF mandatory" mode (header 0x80, no sequence, CRC 0).
 * After WMT "set stp" Android switches the host to BTIF full mode
 * (mtk_wcn_soc_sw_init step 3): header 0x80 | seq<<3 | ack, byte 3 = sum
 * of the first three, CRC-16/ARC of the payload, every received packet
 * acknowledged with a header-only packet carrying its sequence number. */
static int stp_full;
static u8 stp_txseq, stp_txack = 7, stp_rxseq;
static DEFINE_MUTEX(stp_tx_lock);

static u16 stp_crc16(const u8 *p, int len)
{
	u16 crc = 0;

	while (len--) {
		int i;

		crc ^= *p++;
		for (i = 0; i < 8; i++)
			crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : crc >> 1;
	}
	return crc;
}

static void stp_set_full(void)
{
	stp_full = 1;
	stp_txseq = 0;
	stp_txack = 7;
	stp_rxseq = 0;
}

static int stp_send_ack(void)
{
	u8 h[4];
	int ret;

	mutex_lock(&stp_tx_lock);
	h[0] = 0x80 | (stp_txack & 7);
	h[1] = 0;
	h[2] = 0;
	h[3] = (h[0] + h[1] + h[2]) & 0xff;
	ret = btif_tx(h, 4);
	mutex_unlock(&stp_tx_lock);
	return ret;
}

static int stp_send_pkt(u8 type, const u8 *payload, int len)
{
	u8 hdr[4];
	u8 crc[2] = { 0, 0 };
	int ret;

	if (len <= 0 || len > 4095)
		return -EINVAL;

	mutex_lock(&stp_tx_lock);
	hdr[0] = 0x80;
	hdr[1] = ((type & 0x7) << 4) | ((len >> 8) & 0x0f);
	hdr[2] = len & 0xff;
	hdr[3] = 0;

	if (stp_full) {
		u16 c = stp_crc16(payload, len);

		hdr[0] = 0x80 | (stp_txseq << 3) | (stp_txack & 7);
		hdr[3] = (hdr[0] + hdr[1] + hdr[2]) & 0xff;
		crc[0] = c & 0xff;
		crc[1] = c >> 8;
		stp_txseq = (stp_txseq + 1) & 7;
	}
	btif_wake_consys();
	ret = btif_tx(hdr, 4);
	if (!ret)
		ret = btif_tx(payload, len);
	if (!ret)
		ret = btif_tx(crc, 2);
	mutex_unlock(&stp_tx_lock);
	return ret;
}

static int stp_send_wmt(const u8 *payload, int len)
{
	return stp_send_pkt(STP_TYPE_WMT, payload, len);
}

/* Returns the payload length of the next WMT packet, skipping other types. */
static int stp_recv_wmt(u8 *out, int cap)
{
	unsigned long end = jiffies + msecs_to_jiffies(WMT_TIMEOUT_MS);

	for (;;) {
		int b, type, len, i, seq;
		u8 h[4], c[2];

		b = btif_rx_byte(end);
		if (b < 0)
			return b;
		if (!(b & 0x80) || (stp_full && (b & 0x40)))
			continue;			/* resync on the header byte */
		h[0] = b;
		for (i = 1; i < 4; i++) {
			b = btif_rx_byte(end);
			if (b < 0)
				return b;
			h[i] = b;
		}
		type = (h[1] >> 4) & 0x7;
		len = ((h[1] & 0x0f) << 8) | h[2];
		if (stp_full && ((h[0] + h[1] + h[2]) & 0xff) != h[3]) {
			pr_warn("mt6592-wmt: STP header checksum error %*ph\n", 4, h);
			continue;
		}
		if (stp_full && len == 0) {
			stp_acks_rx++;			/* pure ACK from the chip */
			stp_rx_total_acks++;
			continue;
		}
		for (i = 0; i < len; i++) {
			b = btif_rx_byte(end);
			if (b < 0)
				return b;
			if (i < cap)
				out[i] = b;
		}
		for (i = 0; i < 2; i++) {
			b = btif_rx_byte(end);
			if (b < 0)
				return b;
			c[i] = b;
		}
		if (stp_full) {
			seq = (h[0] >> 3) & 7;
			if (len <= cap && stp_crc16(out, len) != (c[0] | c[1] << 8))
				pr_warn("mt6592-wmt: STP CRC error (seq %d)\n", seq);
			stp_txack = seq;
			stp_send_ack();
			if (seq != stp_rxseq) {
				pr_info("mt6592-wmt: STP duplicate seq %d (expected %d)\n", seq, stp_rxseq);
				continue;
			}
			stp_rxseq = (stp_rxseq + 1) & 7;
		}
		if (type < ARRAY_SIZE(stp_rx_frames_by_type))
			stp_rx_frames_by_type[type]++;
		if (type == STP_TYPE_WMT)
			return len;
		pr_info("mt6592-wmt: dropped STP type %d len %d (hdr %*ph)\n", type, len, 4, h);
	}
}

/* wmt_core_init_script(): send a command, compare the whole event. */
static int wmt_cmd(const char *what, const u8 *cmd, int clen,
		   const u8 *evt, int elen, bool must_match)
{
	int n = stp_send_wmt(cmd, clen);

	if (n) {
		pr_err("mt6592-wmt: %s: TX failed (%d)\n", what, n);
		return n;
	}
	stp_acks_rx = 0;
	stp_bytes_rx = 0;
	n = stp_recv_wmt(rxbuf, sizeof(rxbuf));
	if (n < 0) {
		pr_err("mt6592-wmt: %s: no event (%d), %d bytes / %d STP acks received, tx seq %d, LSR %#x\n",
		       what, n, stp_bytes_rx, stp_acks_rx, stp_txseq, readl(btif + BTIF_LSR));
		return n;
	}
	if (n != elen || memcmp(rxbuf, evt, elen)) {
		pr_warn("mt6592-wmt: %s: event %*ph, expected %*ph\n",
			what, min(n, 32), rxbuf, elen, evt);
		if (must_match)
			return -EPROTO;
	}
	return 0;
}

#define WMT(what, c, e, strict) wmt_cmd(what, c, sizeof(c), e, sizeof(e), strict)

/* ---------------------------------------------------------- ROM patches */

static const char *const patch_files[] = {
	"/system/lib/firmware/mt6572_82_patch_e1_0_hdr.bin",
	"/system/lib/firmware/mt6572_82_patch_e1_1_hdr.bin",
};

struct wmt_patch {
	void *data;
	size_t size;
	int seq;		/* download order, from 6620_launcher */
	u8 addr[4];
};

static int patch_load(const char *path, struct wmt_patch *p)
{
	ssize_t n;
	u8 *d;

	p->data = NULL;
	n = kernel_read_file_from_path(path, 0, &p->data, INT_MAX, &p->size,
				       READING_FIRMWARE);
	if (n < 0) {
		pr_err("mt6592-wmt: cannot read %s (%zd)\n", path, n);
		return n;
	}
	if (p->size <= PATCH_HDR) {
		vfree(p->data);
		return -EINVAL;
	}
	d = p->data;
	/* 6620_launcher: lseek(0x16) hw/fw ver, then 4 bytes at 0x18;
	 * byte 0: high nibble = number of patches, low nibble = download
	 * sequence, then it is cleared and the 4 bytes are the address. */
	p->seq = d[0x18] & 0x0f;
	p->addr[0] = 0;
	p->addr[1] = d[0x19];
	p->addr[2] = d[0x1a];
	p->addr[3] = d[0x1b];
	pr_info("mt6592-wmt: patch %s: %.15s hw %02x%02x seq %d of %d addr %*ph size %zu\n",
		path, d, d[0x16], d[0x17], p->seq, d[0x18] >> 4, 4, p->addr, p->size);
	return 0;
}

static u8 WMT_PATCH_ADDRESS_CMD[] = {0x01, 0x08, 0x10, 0x00, 0x01, 0x01, 0x00, 0x01, 0x3c, 0x02, 0x09, 0x02,
				     0x00, 0x00, 0x00, 0x00, 0xff, 0xff, 0xff, 0xff};
static const u8 WMT_PATCH_ADDRESS_EVT[] = {0x02, 0x08, 0x04, 0x00, 0x00, 0x00, 0x00, 0x01};
static u8 WMT_PATCH_P_ADDRESS_CMD[] = {0x01, 0x08, 0x10, 0x00, 0x01, 0x01, 0x00, 0x01, 0xc4, 0x04, 0x09, 0x02,
				       0x00, 0x3f, 0x00, 0x01, 0xff, 0xff, 0xff, 0xff};
static const u8 WMT_PATCH_EVT[] = {0x02, 0x01, 0x01, 0x00, 0x00};
static const u8 WMT_RESET_CMD[] = {0x01, 0x07, 0x01, 0x00, 0x04};
static const u8 WMT_RESET_EVT[] = {0x02, 0x07, 0x01, 0x00, 0x00};

/* mtk_wcn_soc_patch_dwn(index) */
static int patch_download(struct wmt_patch *p)
{
	const u8 *body = (const u8 *)p->data + PATCH_HDR;
	int size = p->size - PATCH_HDR;
	int frags = DIV_ROUND_UP(size, PATCH_FRAG);
	u8 *cmd;
	int i, ret;

	ret = WMT("patch address", WMT_PATCH_ADDRESS_CMD, WMT_PATCH_ADDRESS_EVT, true);
	if (ret)
		return ret;
	memcpy(&WMT_PATCH_P_ADDRESS_CMD[12], p->addr, 4);
	ret = WMT("patch part address", WMT_PATCH_P_ADDRESS_CMD, WMT_PATCH_ADDRESS_EVT, true);
	if (ret)
		return ret;

	cmd = kmalloc(5 + PATCH_FRAG, GFP_KERNEL);
	if (!cmd)
		return -ENOMEM;
	for (i = 0; i < frags; i++) {
		int fsize = (i == frags - 1) ? size - i * PATCH_FRAG : PATCH_FRAG;
		u16 clen = 1 + fsize;

		cmd[0] = 0x01;
		cmd[1] = 0x01;			/* WMT_PATCH_CMD */
		cmd[2] = clen & 0xff;
		cmd[3] = clen >> 8;
		cmd[4] = (i == frags - 1) ? 3 : (i == 0) ? 1 : 2;	/* LAST/1ST/MID */
		memcpy(cmd + 5, body + i * PATCH_FRAG, fsize);
		ret = wmt_cmd("patch fragment", cmd, 5 + fsize,
			      WMT_PATCH_EVT, sizeof(WMT_PATCH_EVT), true);
		if (ret) {
			pr_err("mt6592-wmt: patch fragment %d/%d failed\n", i + 1, frags);
			break;
		}
	}
	kfree(cmd);
	if (!ret)
		pr_info("mt6592-wmt: patch seq %d downloaded (%d fragments)\n", p->seq, frags);
	return ret;
}

/* ------------------------------------------------------- init sequence */

static const u8 WMT_QUERY_STP_CMD[] = {0x01, 0x04, 0x01, 0x00, 0x04};
static const u8 WMT_QUERY_STP_EVT_DEFAULT[] = {0x02, 0x04, 0x06, 0x00, 0x00, 0x04, 0x11, 0x00, 0x00, 0x00};
static const u8 WMT_SET_STP_CMD[] = {0x01, 0x04, 0x05, 0x00, 0x03, 0xDF, 0x0E, 0x68, 0x01};
static const u8 WMT_SET_STP_EVT[] = {0x02, 0x04, 0x02, 0x00, 0x00, 0x03};
static const u8 WMT_QUERY_STP_EVT[] = {0x02, 0x04, 0x06, 0x00, 0x00, 0x04, 0xDF, 0x0E, 0x68, 0x01};
static const u8 WMT_CALIBRATION_CMD[] = {0x01, 0x14, 0x01, 0x00, 0x01};
static const u8 WMT_CALIBRATION_EVT[] = {0x02, 0x14, 0x02, 0x00, 0x00, 0x01};
/* WMT_SOC.cfg: coex_wmt_ant_mode=1 -> byte 5 (wmt_stp_init_coex) */
static const u8 WMT_COEX_CMD[] = {0x01, 0x10, 0x02, 0x00, 0x01, 0x01};
static const u8 WMT_COEX_EVT[] = {0x02, 0x10, 0x01, 0x00, 0x00};
/* FM over the common interface (WMT_FM_COMM = 2) */
static const u8 WMT_STRAP_FM_CMD[] = {0x01, 0x05, 0x02, 0x00, 0x02, 0x02};
static const u8 WMT_STRAP_FM_EVT[] = {0x02, 0x05, 0x02, 0x00, 0x00, 0x02};

/* MT6322 VCN33: VOSEL 0x416[3:2] (0 = 3.3 V), BT EN 0x416[7], BT ON_CTRL
 * 0x416[5], Wi-Fi EN 0x418[12], Wi-Fi ON_CTRL 0x418[14] (HW mode). */
void mt6592_wmt_pa_ldo(bool bt, bool on)
{
	if (on) {
		mt6592_pmic_rmw(0x0416, 0x3 << 2, 0);
		if (bt) {
			mt6592_pmic_rmw(0x0416, BIT(7), BIT(7));
			mt6592_pmic_rmw(0x0416, BIT(5), BIT(5));
		} else {
			mt6592_pmic_rmw(0x0418, BIT(12), BIT(12));
			mt6592_pmic_rmw(0x0418, BIT(14), BIT(14));
		}
	} else {
		if (bt) {
			mt6592_pmic_rmw(0x0416, BIT(5), 0);
			mt6592_pmic_rmw(0x0416, BIT(7), 0);
		} else {
			mt6592_pmic_rmw(0x0418, BIT(14), 0);
			mt6592_pmic_rmw(0x0418, BIT(12), 0);
		}
	}
}

static int wmt_min_done;

/* ----------------------------------------------------- Bluetooth HCI (STP) */

#if IS_ENABLED(CONFIG_BT)
static const u8 WMT_BT_ON_CMD[]   = {0x01, 0x06, 0x02, 0x00, 0x00, 0x01};
static const u8 WMT_BT_OFF_CMD[]  = {0x01, 0x06, 0x02, 0x00, 0x00, 0x00};
static const u8 WMT_BT_CTRL_EVT[] = {0x02, 0x06, 0x01, 0x00, 0x00};

static struct hci_dev *mt6592_hdev;
static struct task_struct *bt_rx_task;
static DEFINE_MUTEX(bt_state_lock);

/* H4 packet reassembler state (used only by bt_rx_task) */
static u8 h4_buf[4096];
static u8 h4_type;
static int h4_have;
static int h4_need;

static void h4_reset(void)
{
	h4_type = 0;
	h4_have = 0;
	h4_need = 0;
}

static void h4_feed_bytes(struct hci_dev *hdev, const u8 *data, int len)
{
	while (len > 0) {
		if (!h4_type) {
			u8 t = *data++;
			len--;
			if (t == HCI_EVENT_PKT) {
				h4_type = t;
				h4_have = 0;
				h4_need = 2; /* evt + plen */
			} else if (t == HCI_ACLDATA_PKT) {
				h4_type = t;
				h4_have = 0;
				h4_need = 4; /* handle(2) + dlen(2) */
			} else if (t == HCI_SCODATA_PKT) {
				h4_type = t;
				h4_have = 0;
				h4_need = 3; /* handle(2) + dlen(1) */
			} else {
				pr_warn_ratelimited("mt6592-bt: unexpected H4 type %#02x\n", t);
			}
			continue;
		}

		{
			int hdr_len = (h4_type == HCI_EVENT_PKT) ? 2 :
				      (h4_type == HCI_ACLDATA_PKT) ? 4 : 3;
			int take = min(len, h4_need - h4_have);

			if (h4_have + take > (int)sizeof(h4_buf)) {
				pr_warn_ratelimited("mt6592-bt: H4 packet overflow (%d)\n",
						    h4_need);
				h4_reset();
				continue;
			}
			memcpy(h4_buf + h4_have, data, take);
			h4_have += take;
			data += take;
			len -= take;

			if (h4_have == hdr_len && h4_need == hdr_len) {
				int plen = 0;

				if (h4_type == HCI_EVENT_PKT)
					plen = h4_buf[1];
				else if (h4_type == HCI_ACLDATA_PKT)
					plen = h4_buf[2] | (h4_buf[3] << 8);
				else
					plen = h4_buf[2];
				h4_need = hdr_len + plen;
			}

			if (h4_have == h4_need) {
				/* MT6592 CONNSYS BT 4.0 ROM returns status 0x11/0x01 on
				 * HCI_OP_READ_LOCAL_EXT_FEATURES (0x1004) for higher pages;
				 * Linux 6.18 aborts hci0 bring-up on any error here.
				 * Clamp to success with max_page=1 and zeroed features. */
				if (h4_type == HCI_EVENT_PKT && h4_have >= 6 &&
				    h4_buf[0] == 0x0e && h4_buf[3] == 0x04 &&
				    h4_buf[4] == 0x10 && h4_buf[5] != 0x00) {
					h4_buf[1] = 0x0e;
					h4_buf[5] = 0x00;
					h4_buf[6] = 0x01;
					h4_buf[7] = 0x01;
					memset(h4_buf + 8, 0, 8);
					h4_have = 16;
				}
				struct sk_buff *skb = bt_skb_alloc(h4_have, GFP_KERNEL);

				if (skb) {
					hci_skb_pkt_type(skb) = h4_type;
					skb_put_data(skb, h4_buf, h4_have);
					hdev->stat.byte_rx += h4_have + 1;
					hci_recv_frame(hdev, skb);
				} else {
					hdev->stat.err_rx++;
				}
				h4_reset();
			}
		}
	}
}

static int btif_rx_byte_stop(unsigned long end)
{
	for (;;) {
		if (readl(btif + BTIF_LSR) & LSR_DR) {
			stp_bytes_rx++;
			stp_rx_total_bytes++;
			return readl(btif + BTIF_RBR) & 0xff;
		}
		if (kthread_should_stop())
			return -EINTR;
		if (time_after(jiffies, end))
			return -ETIMEDOUT;
		usleep_range(20, 50);
	}
}

static void gps_feed_bytes(const u8 *data, int len);

static int mt6592_bt_rx_thread(void *arg)
{
	struct hci_dev *hdev = arg;
	static u8 bt_stp_buf[2048];
	int burst = 0;

	h4_reset();
	while (!kthread_should_stop()) {
		unsigned long end;
		int b, type, len, i, seq;
		u8 h[4], c[2];

		if (!(readl(btif + BTIF_LSR) & LSR_DR)) {
			if (burst > 0) {
				burst--;
				usleep_range(50, 150);
			} else {
				usleep_range(500, 1000);
			}
			continue;
		}
		burst = 40;
		b = readl(btif + BTIF_RBR) & 0xff;
		stp_bytes_rx++;
		if (!(b & 0x80) || (b & 0x40))
			continue;

		end = jiffies + msecs_to_jiffies(500);
		h[0] = b;
		for (i = 1; i < 4; i++) {
			b = btif_rx_byte_stop(end);
			if (b < 0)
				break;
			h[i] = b;
		}
		if (i < 4)
			continue;

		type = (h[1] >> 4) & 0x7;
		len = ((h[1] & 0x0f) << 8) | h[2];
		if (((h[0] + h[1] + h[2]) & 0xff) != h[3]) {
			pr_warn_ratelimited("mt6592-bt: STP hdr csum error %*ph\n", 4, h);
			continue;
		}
		if (len == 0) {
			stp_acks_rx++;
			stp_rx_total_acks++;
			continue;
		}
		for (i = 0; i < len; i++) {
			b = btif_rx_byte_stop(end);
			if (b < 0)
				break;
			if (i < (int)sizeof(bt_stp_buf))
				bt_stp_buf[i] = b;
		}
		if (i < len)
			continue;
		for (i = 0; i < 2; i++) {
			b = btif_rx_byte_stop(end);
			if (b < 0)
				break;
			c[i] = b;
		}
		if (i < 2)
			continue;

		seq = (h[0] >> 3) & 7;
		if (len <= (int)sizeof(bt_stp_buf) &&
		    stp_crc16(bt_stp_buf, len) != (c[0] | (c[1] << 8)))
			pr_warn_ratelimited("mt6592-bt: STP CRC error (seq %d)\n", seq);
		stp_txack = seq;
		stp_send_ack();
		if (seq != stp_rxseq)
			continue;
		stp_rxseq = (stp_rxseq + 1) & 7;
		if (type < ARRAY_SIZE(stp_rx_frames_by_type))
			stp_rx_frames_by_type[type]++;

		if (type == STP_TYPE_BT && hdev && len <= (int)sizeof(bt_stp_buf))
			h4_feed_bytes(hdev, bt_stp_buf, len);
		else if (type == STP_TYPE_GPS && len <= (int)sizeof(bt_stp_buf)) {
			stp_gps_frames_rx++;
			stp_gps_bytes_rx += len;
			if (!(stp_gps_frames_rx % 20))
				pr_info("mt6592-gps: STP RX frames=%u bytes=%u last=%d\n",
					stp_gps_frames_rx, stp_gps_bytes_rx, len);
			gps_feed_bytes(bt_stp_buf, len);
		}
	}
	return 0;
}

/* ---- CONNSYS GPS (/dev/stpgps over STP channel 2) ---- */
static const u8 WMT_GPS_ON_CMD[]   = {0x01, 0x06, 0x02, 0x00, 0x02, 0x01};
static const u8 WMT_GPS_OFF_CMD[]  = {0x01, 0x06, 0x02, 0x00, 0x02, 0x00};
static const u8 WMT_GPS_CTRL_EVT[] = {0x02, 0x06, 0x01, 0x00, 0x00};

/* Stock mtk_wcn_soc_gps_sync_ctrl: switch the CONNSYS GSYNC pin
 * to its GPS function before GPS ON and restore its GPIO mode on OFF. */
static int wmt_gps_sync(bool enable)
{
	u8 cmd[] = {
		0x01, 0x08, 0x10, 0x00, 0x01, 0x01, 0x00, 0x01,
		0x78, 0x00, 0x05, 0x80, 0x00, 0x00, 0x00, 0x00,
		0x00, 0x00, 0x00, 0x70
	};
	static const u8 evt[] = {0x02, 0x08, 0x04, 0x00, 0, 0, 0, 1};

	cmd[15] = enable ? 0x10 : 0x50;
	return WMT("GPS sync mux", cmd, evt, true);
}

static void __iomem *gps_gpio;
static u32 gps_lna_saved_mode, gps_lna_saved_dir, gps_lna_saved_out;

static int gps_lna_enable(void)
{
	const u32 bit = BIT(15); /* GPIO 47, verified in stock wmt_plat_gps_lna_ctrl */

	gps_gpio = ioremap(0x10005000, 0x1000);
	if (!gps_gpio)
		return -ENOMEM;
	gps_lna_saved_mode = readl(gps_gpio + 0x690) & (7u << 6);
	gps_lna_saved_dir = readl(gps_gpio + 0x020) & bit;
	gps_lna_saved_out = readl(gps_gpio + 0x420) & bit;
	writel(bit, gps_gpio + 0x424);
	writel(bit, gps_gpio + 0x024);
	writel(readl(gps_gpio + 0x690) & ~(7u << 6), gps_gpio + 0x690);
	return 0;
}

static void gps_lna_disable(void)
{
	const u32 bit = BIT(15);

	if (!gps_gpio)
		return;
	writel(bit, gps_gpio + (gps_lna_saved_out ? 0x424 : 0x428));
	writel(bit, gps_gpio + (gps_lna_saved_dir ? 0x024 : 0x028));
	writel((readl(gps_gpio + 0x690) & ~(7u << 6)) | gps_lna_saved_mode,
	       gps_gpio + 0x690);
	iounmap(gps_gpio);
	gps_gpio = NULL;
}


#define GPS_RING_SIZE 4096
static u8 gps_rx_ring[GPS_RING_SIZE];
static u32 gps_rx_head, gps_rx_tail;
static DEFINE_SPINLOCK(gps_rx_lock);
static DECLARE_WAIT_QUEUE_HEAD(gps_rx_wq);
static int stp_rx_users;
static bool gps_is_open;
static bool stpgps_registered;

static void gps_feed_bytes(const u8 *data, int len)
{
	unsigned long flags;
	int i;

	spin_lock_irqsave(&gps_rx_lock, flags);
	for (i = 0; i < len; i++) {
		u32 next = (gps_rx_head + 1) & (GPS_RING_SIZE - 1);
		if (next == gps_rx_tail)
			break;
		gps_rx_ring[gps_rx_head] = data[i];
		gps_rx_head = next;
	}
	spin_unlock_irqrestore(&gps_rx_lock, flags);
	wake_up_interruptible(&gps_rx_wq);
}

static int mt6592_bt_open(struct hci_dev *hdev)
{
	int ret;

	mutex_lock(&bt_state_lock);
	if (!wmt_min_done || !btif) {
		mutex_unlock(&bt_state_lock);
		return -ENODEV;
	}
	mt6592_wmt_pa_ldo(true, true);
	msleep(5);
	ret = WMT("BT func ON", WMT_BT_ON_CMD, WMT_BT_CTRL_EVT, true);
	if (ret) {
		pr_err("mt6592-bt: WMT BT ON failed (%d)\n", ret);
		mt6592_wmt_pa_ldo(true, false);
		mutex_unlock(&bt_state_lock);
		return ret;
	}
	if (!bt_rx_task) {
		bt_rx_task = kthread_run(mt6592_bt_rx_thread, hdev, "mt6592-bt-rx");
		if (IS_ERR(bt_rx_task)) {
			ret = PTR_ERR(bt_rx_task);
			bt_rx_task = NULL;
			WMT("BT func OFF", WMT_BT_OFF_CMD, WMT_BT_CTRL_EVT, false);
			mt6592_wmt_pa_ldo(true, false);
			mutex_unlock(&bt_state_lock);
			return ret;
		}
	}
	stp_rx_users++;
	pr_info("mt6592-bt: hci0 powered ON (CONNSYS BT ready)\n");
	mutex_unlock(&bt_state_lock);
	return 0;
}

static int mt6592_bt_close(struct hci_dev *hdev)
{
	mutex_lock(&bt_state_lock);
	if (stp_rx_users > 0)
		stp_rx_users--;
	if (stp_rx_users == 0 && bt_rx_task) {
		kthread_stop(bt_rx_task);
		bt_rx_task = NULL;
	}
	if (wmt_min_done && btif) {
		WMT("BT func OFF", WMT_BT_OFF_CMD, WMT_BT_CTRL_EVT, false);
		mt6592_wmt_pa_ldo(true, false);
	}
	pr_info("mt6592-bt: hci0 powered OFF\n");
	mutex_unlock(&bt_state_lock);
	return 0;
}

static int stpgps_open(struct inode *inode, struct file *file)
{
	int ret;

	mutex_lock(&bt_state_lock);
	if (!wmt_min_done || !btif) {
		mutex_unlock(&bt_state_lock);
		return -ENODEV;
	}
	if (gps_is_open) {
		mutex_unlock(&bt_state_lock);
		return -EBUSY;
	}
	/* Pause shared RX thread briefly so WMT cmd/evt doesn't race */
	if (bt_rx_task) {
		kthread_stop(bt_rx_task);
		bt_rx_task = NULL;
	}
	ret = wmt_gps_sync(true);
	if (!ret)
		ret = gps_lna_enable();
	if (!ret)
		ret = WMT("GPS func ON", WMT_GPS_ON_CMD, WMT_GPS_CTRL_EVT, true);
	if (ret)
		goto restore_transport;
	gps_rx_head = gps_rx_tail = 0;
	gps_is_open = true;
	stp_rx_users++;
	bt_rx_task = kthread_run(mt6592_bt_rx_thread, mt6592_hdev, "mt6592-bt-rx");
	if (IS_ERR(bt_rx_task)) {
		ret = PTR_ERR(bt_rx_task);
		bt_rx_task = NULL;
		stp_rx_users--;
		gps_is_open = false;
		WMT("GPS func OFF", WMT_GPS_OFF_CMD, WMT_GPS_CTRL_EVT, true);
		goto restore_transport;
	}
	pr_info("mt6592-gps: /dev/stpgps powered ON (CONNSYS GPS ready)\n");
	mutex_unlock(&bt_state_lock);
	return 0;

restore_transport:
	pr_err("mt6592-gps: GPS startup failed (%d)\n", ret);
	gps_lna_disable();
	wmt_gps_sync(false);
	if (stp_rx_users > 0) {
		bt_rx_task = kthread_run(mt6592_bt_rx_thread, mt6592_hdev, "mt6592-bt-rx");
		if (IS_ERR(bt_rx_task))
			bt_rx_task = NULL;
	}
	mutex_unlock(&bt_state_lock);
	return ret;
}

static int stpgps_release(struct inode *inode, struct file *file)
{
	mutex_lock(&bt_state_lock);
	if (gps_is_open) {
		gps_is_open = false;
		if (stp_rx_users > 0)
			stp_rx_users--;
		if (bt_rx_task) {
			kthread_stop(bt_rx_task);
			bt_rx_task = NULL;
		}
		if (wmt_min_done && btif) {
			wmt_gps_sync(false);
			gps_lna_disable();
			WMT("GPS func OFF", WMT_GPS_OFF_CMD, WMT_GPS_CTRL_EVT, true);
		} else {
			gps_lna_disable();
		}
		if (stp_rx_users > 0)
			bt_rx_task = kthread_run(mt6592_bt_rx_thread, mt6592_hdev, "mt6592-bt-rx");
		pr_info("mt6592-gps: /dev/stpgps powered OFF\n");
	}
	mutex_unlock(&bt_state_lock);
	return 0;
}

static ssize_t stpgps_read(struct file *file, char __user *buf, size_t count, loff_t *ppos)
{
	u8 tmp[512];
	size_t n = 0;
	unsigned long flags;

	if (!(file->f_flags & O_NONBLOCK)) {
		int ret = wait_event_interruptible(gps_rx_wq, gps_rx_head != gps_rx_tail);
		if (ret)
			return ret;
	}
	spin_lock_irqsave(&gps_rx_lock, flags);
	while (n < count && n < sizeof(tmp) && gps_rx_head != gps_rx_tail) {
		tmp[n++] = gps_rx_ring[gps_rx_tail];
		gps_rx_tail = (gps_rx_tail + 1) & (GPS_RING_SIZE - 1);
	}
	spin_unlock_irqrestore(&gps_rx_lock, flags);
	if (n == 0)
		return -EAGAIN;
	if (copy_to_user(buf, tmp, n))
		return -EFAULT;
	return n;
}

static ssize_t stpgps_write(struct file *file, const char __user *buf, size_t count, loff_t *ppos)
{
	u8 tmp[512];
	size_t n = min_t(size_t, count, sizeof(tmp));
	int ret;

	if (copy_from_user(tmp, buf, n))
		return -EFAULT;
	ret = stp_send_pkt(STP_TYPE_GPS, tmp, (int)n);
	if (!ret) {
		stp_gps_frames_tx++;
		stp_gps_bytes_tx += n;
	}
	return ret ? ret : (ssize_t)n;
}

static __poll_t stpgps_poll(struct file *file, poll_table *wait)
{
	poll_wait(file, &gps_rx_wq, wait);
	return (gps_rx_head != gps_rx_tail) ? (EPOLLIN | EPOLLRDNORM) : 0;
}

static const struct file_operations stpgps_fops = {
	.owner   = THIS_MODULE,
	.open    = stpgps_open,
	.release = stpgps_release,
	.read    = stpgps_read,
	.write   = stpgps_write,
	.poll    = stpgps_poll,
};

static struct miscdevice stpgps_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name  = "stpgps",
	.fops  = &stpgps_fops,
};

static int mt6592_bt_flush(struct hci_dev *hdev)
{
	return 0;
}

static int mt6592_bt_send_frame(struct hci_dev *hdev, struct sk_buff *skb)
{
	u8 *buf;
	int total = 1 + skb->len;
	int ret;

	if (total > 2048) {
		kfree_skb(skb);
		return -EMSGSIZE;
	}
	buf = kmalloc(total, GFP_KERNEL);
	if (!buf) {
		kfree_skb(skb);
		return -ENOMEM;
	}
	buf[0] = hci_skb_pkt_type(skb);
	memcpy(buf + 1, skb->data, skb->len);

	switch (buf[0]) {
	case HCI_COMMAND_PKT:
		hdev->stat.cmd_tx++;
		break;
	case HCI_ACLDATA_PKT:
		hdev->stat.acl_tx++;
		break;
	case HCI_SCODATA_PKT:
		hdev->stat.sco_tx++;
		break;
	}

	ret = stp_send_pkt(STP_TYPE_BT, buf, total);
	kfree(buf);
	if (!ret)
		hdev->stat.byte_tx += total;
	else
		hdev->stat.err_tx++;
	kfree_skb(skb);
	return ret;
}

static int mt6592_bt_set_bdaddr(struct hci_dev *hdev, const bdaddr_t *bdaddr)
{
	struct sk_buff *skb;
	int ret = 0;

	/* MediaTek vendor HCI command 0xFC1A: Write BD_ADDR */
	skb = __hci_cmd_sync(hdev, 0xfc1a, 6, bdaddr, HCI_INIT_TIMEOUT);
	if (IS_ERR(skb)) {
		ret = PTR_ERR(skb);
		pr_warn("mt6592-bt: set_bdaddr failed (%d)\n", ret);
		return ret;
	}
	kfree_skb(skb);
	return 0;
}

static void mt6592_bt_hci_register(void)
{
	struct hci_dev *hdev;
	int ret;

	if (mt6592_hdev)
		return;
	hdev = hci_alloc_dev();
	if (!hdev) {
		pr_err("mt6592-bt: hci_alloc_dev failed\n");
		return;
	}
	hdev->bus = HCI_UART;
	hdev->manufacturer = 70; /* MediaTek */
	hdev->open = mt6592_bt_open;
	hdev->close = mt6592_bt_close;
	hdev->flush = mt6592_bt_flush;
	hdev->send = mt6592_bt_send_frame;
	hdev->set_bdaddr = mt6592_bt_set_bdaddr;

	ret = hci_register_dev(hdev);
	if (ret) {
		pr_err("mt6592-bt: hci_register_dev failed (%d)\n", ret);
		hci_free_dev(hdev);
		return;
	}
	mt6592_hdev = hdev;
	if (!stpgps_registered && misc_register(&stpgps_misc) == 0) {
		stpgps_registered = true;
		pr_info("mt6592-gps: registered /dev/stpgps over CONNSYS BTIF/STP\n");
	}
	pr_info("mt6592-bt: registered %s over CONNSYS BTIF/STP\n", hdev->name);
}

void mt6592_wmt_min_stop(void)
{
	if (stpgps_registered) {
		misc_deregister(&stpgps_misc);
		stpgps_registered = false;
	}
	if (mt6592_hdev) {
		hci_unregister_dev(mt6592_hdev);
		hci_free_dev(mt6592_hdev);
		mt6592_hdev = NULL;
	}
}
#else
static void mt6592_bt_hci_register(void) {}
void mt6592_wmt_min_stop(void) {}
#endif

int mt6592_wmt_min_start(void)
{
	struct wmt_patch patches[ARRAY_SIZE(patch_files)];
	int i, j, ret;

	if (wmt_min_done)
		return 0;
	stp_full = 0;
	ret = connsys_power_cycle();
	if (ret)
		return ret;
	ret = btif_init();
	if (ret)
		return ret;

	/* init_table_1_2: proves the MCU answers on BTIF/STP */
	ret = WMT("query stp default", WMT_QUERY_STP_CMD, WMT_QUERY_STP_EVT_DEFAULT, false);
	if (ret) {
		pr_err("mt6592-wmt: CONNSYS MCU silent on BTIF\n");
		return ret;
	}
	pr_info("mt6592-wmt: CONNSYS MCU answers (STP default %*ph)\n", 4, rxbuf + 6);

	/* init_table_4 + host full mode + init_table_5 (mtk_wcn_soc_sw_init 2-5) */
	ret = WMT("set stp", WMT_SET_STP_CMD, WMT_SET_STP_EVT, true);
	if (ret)
		return ret;
	stp_set_full();
	msleep(10);
	ret = WMT("query stp (full mode)", WMT_QUERY_STP_CMD, WMT_QUERY_STP_EVT, false);
	if (ret)
		return ret;
	pr_info("mt6592-wmt: STP full mode (options %*ph)\n", 4, rxbuf + 6);

	for (i = 0; i < ARRAY_SIZE(patch_files); i++) {
		ret = patch_load(patch_files[i], &patches[i]);
		if (ret) {
			while (i--)
				vfree(patches[i].data);
			return ret;
		}
	}
	/* download in launcher sequence order, WMT reset after each patch */
	for (j = 1, ret = 0; j <= ARRAY_SIZE(patch_files) && !ret; j++) {
		for (i = 0; i < ARRAY_SIZE(patch_files); i++) {
			if (patches[i].seq != j)
				continue;
			ret = patch_download(&patches[i]);
			if (!ret)
				ret = WMT("wmt reset", WMT_RESET_CMD, WMT_RESET_EVT, true);
			break;
		}
	}
	for (i = 0; i < ARRAY_SIZE(patch_files); i++)
		vfree(patches[i].data);
	if (ret)
		return ret;

	/* RF calibration with both PA LDOs in HW mode, then back off */
	mt6592_wmt_pa_ldo(true, true);
	mt6592_wmt_pa_ldo(false, true);
	/* This firmware answers with the calibration results appended
	 * (02 14 <len> 00 01 ...), not the bare 6-byte event the stock tables
	 * list: status byte 4 = 0 and byte 5 = 1 is success. */
	ret = WMT("RF calibration", WMT_CALIBRATION_CMD, WMT_CALIBRATION_EVT, false);
	if (!ret && !(rxbuf[0] == 0x02 && rxbuf[1] == 0x14 && rxbuf[4] == 0x00 && rxbuf[5] == 0x01)) {
		pr_err("mt6592-wmt: RF calibration failed (status %02x %02x)\n", rxbuf[4], rxbuf[5]);
		ret = -EIO;
	}
	if (!ret)
		pr_info("mt6592-wmt: RF calibration done (%d bytes of results)\n",
			rxbuf[2] | rxbuf[3] << 8);
	mt6592_wmt_pa_ldo(true, false);
	mt6592_wmt_pa_ldo(false, false);
	if (ret)
		return ret;

	ret = WMT("coex", WMT_COEX_CMD, WMT_COEX_EVT, true);
	if (!ret)
		ret = WMT("FM strap", WMT_STRAP_FM_CMD, WMT_STRAP_FM_EVT, true);
	if (ret)
		return ret;

	wmt_min_done = 1;
	pr_info("mt6592-wmt: CONNSYS MCU initialised, Wi-Fi and Bluetooth ready\n");
	mt6592_bt_hci_register();
	return 0;
}
