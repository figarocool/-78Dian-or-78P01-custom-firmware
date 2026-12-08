// SPDX-License-Identifier: GPL-2.0
/*
 * mt6592_vcodec.c - Linux 6.18 Hardware Video Decoder (VDEC + M4U + SMI)
 *                   driver for MUCH Snail 78P01 (MediaTek MT6592).
 *
 * Exposes:
 *   - /dev/Vcodec      : MTCMOS VDE power/clocks, VDEC HW lock, IRQ wait,
 *                        non-cached DMA allocations, VDEC MMIO mmap
 *   - /dev/M4U_device  : Hardware M4U 1-level IOMMU page table (0x10205000) &
 *                        SMI_LARB1 virtual port mapping + ARMv7 L1/L2 DMA sync
 *   - /dev/MTK_SMI     : SMI bandwidth/scenario ioctl compatibility stub
 *   - /dev/devmap      : Controlled MMIO mmap for chip ID & VDEC HAL checks
 */

#include <linux/bitmap.h>
#include <linux/completion.h>
#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/ioctl.h>
#include <linux/irq.h>
#include <linux/irqdomain.h>
#include <linux/kernel.h>
#include <linux/list.h>
#include <linux/miscdevice.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/platform_device.h>
#include <linux/scatterlist.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/uaccess.h>
#include <asm/cacheflush.h>
#include <asm/outercache.h>

/* ---------------- MT6592 Physical Register Map ---------------- */
#define TOPCKGEN_PHYS		0x10000000u
#define CLK_CFG_1		0x0050u

#define INFRACFG_AO_PHYS	0x10001000u
#define INFRA_PDN_CLR		0x0044u
#define INFRA_CG_SMI		BIT(1)	/* MT_CG_INFRA_SMI = 33 */
#define INFRA_CG_M4U		BIT(8)	/* MT_CG_INFRA_M4U = 40 */

#define SPM_PHYS		0x10006000u
#define SPM_POWERON_CFG		0x0000u
#define SPM_VDE_PWR_CON		0x0210u
#define SPM_PWR_STATUS		0x060cu
#define SPM_PWR_STATUS_S	0x0610u
#define VDE_PWR_STA_MASK	BIT(7)
#define VDE_SRAM_PDN_MASK	(0xfu << 8)
#define VDE_SRAM_ACK_MASK	BIT(12)

#define SMI_AO_PHYS		0x1000c000u
#define REG_SMI_SECUR_CON(x)	(0x05c0u + ((x) << 2))

#define M4U_PHYS		0x10205000u
#define REG_MMUg_PT_BASE	0x0000u
#define REG_MMUg_PT_BASE_SEC	0x0004u
#define REG_MMU_PFH_DIST(p)	(0x0080u + (((p) >> 3) << 2))
#define REG_MMU_PFH_DIR(p)	(((p) < 32) ? 0x00f0u : 0x00f4u)
#define REG_MMU_CTRL_REG	0x0210u
#define REG_MMU_IVRP_PADDR	0x0214u
#define REG_MMU_INT_CONTROL	0x0220u
#define REG_MMUg_INVLD		0x05c0u
#define REG_MMUg_INVLD_SA	0x05c4u
#define REG_MMUg_INVLD_EA	0x05c8u
#define REG_MMUg_CTRL		0x05d8u
#define REG_MMUg_DCM		0x05f0u
#define REG_L2_GDC_OP		0x0604u

#define F_DESC_VALID		0x2u
#define F_DESC_NONSEC		BIT(3)

#define DISPSYS_PHYS		0x14000000u
#define DISP_CG_CLR0		0x0108u
#define DISP_CG_SMI_COMMON	BIT(0)	/* MT_CG_DISP0_SMI_COMMON = 96 */

#define VENC_PHYS		0x15009000u
#define VENC_SIZE		0x1000u

#define VDEC_GCON_PHYS		0x16000000u
#define VDEC_CKEN_SET		0x0000u
#define VDEC_CKEN_CLR		0x0004u
#define LARB_CKEN_SET		0x0008u
#define LARB_CKEN_CLR		0x000cu

#define SMI_LARB1_PHYS		0x16010000u
#define SMI_SHARE_EN		0x00f0u

#define VDEC_BASE_PHYS		0x16020000u
#define VDEC_BASE_SIZE		0x9000u
#define VDEC_IRQ_CFG_REG	0x00a4u	/* VDEC_MISC_BASE + 41 * 4 */

/* MT_VDEC_IRQ_ID = 203 -> GIC_SPI (203 - 32) = 171 */
#define VDEC_GIC_SPI		171u

/* LARB1 VDEC M4U ports: 10..16 (VDEC_MC_EXT .. VDEC_PP_INT) */
#define M4U_PORT_VDEC_FIRST	10
#define M4U_PORT_VDEC_LAST	16
#define M4U_PORT_NR_MAX		54

/* 512 MiB MVA pool (128K x 4 KiB pages -> 512 KiB flat page table, 1 MiB alloc) */
#define M4U_PT_ENTRIES		(256 * 1024)	/* covers 0x00000000..0x3fffffff (1 GiB) */
#define M4U_PT_BYTES		(M4U_PT_ENTRIES * sizeof(u32))
#define M4U_MVA_START_PAGE	512		/* start handing out MVAs at 2 MiB */

/* ---------------- Vcodec Userspace ABI (32-bit ARM) ---------------- */
#define MFV_IOC_MAGIC			'M'
#define VCODEC_WAITISR			_IOW(MFV_IOC_MAGIC, 0x0b, u32)
#define VCODEC_LOCKHW			_IOW(MFV_IOC_MAGIC, 0x0d, u32)
#define VCODEC_PMEM_FLUSH		_IOW(MFV_IOC_MAGIC, 0x10, u32)
#define VCODEC_PMEM_CLEAN		_IOW(MFV_IOC_MAGIC, 0x11, u32)
#define VCODEC_INC_SYSRAM_USER		_IOW(MFV_IOC_MAGIC, 0x13, u32)
#define VCODEC_DEC_SYSRAM_USER		_IOW(MFV_IOC_MAGIC, 0x14, u32)
#define VCODEC_INC_ENC_EMI_USER		_IOW(MFV_IOC_MAGIC, 0x15, u32)
#define VCODEC_DEC_ENC_EMI_USER		_IOW(MFV_IOC_MAGIC, 0x16, u32)
#define VCODEC_INC_DEC_EMI_USER		_IOW(MFV_IOC_MAGIC, 0x17, u32)
#define VCODEC_DEC_DEC_EMI_USER		_IOW(MFV_IOC_MAGIC, 0x18, u32)
#define VCODEC_INITHWLOCK		_IOW(MFV_IOC_MAGIC, 0x20, u32)
#define VCODEC_DEINITHWLOCK		_IOW(MFV_IOC_MAGIC, 0x21, u32)
#define VCODEC_ALLOC_NON_CACHE_BUFFER	_IOW(MFV_IOC_MAGIC, 0x22, u32)
#define VCODEC_FREE_NON_CACHE_BUFFER	_IOW(MFV_IOC_MAGIC, 0x23, u32)
#define VCODEC_SET_THREAD_ID		_IOW(MFV_IOC_MAGIC, 0x24, u32)
#define VCODEC_INC_PWR_USER		_IOW(MFV_IOC_MAGIC, 0x27, u32)
#define VCODEC_DEC_PWR_USER		_IOW(MFV_IOC_MAGIC, 0x28, u32)
#define VCODEC_GET_CPU_LOADING_INFO	_IOW(MFV_IOC_MAGIC, 0x29, u32)
#define VCODEC_GET_CORE_LOADING		_IOW(MFV_IOC_MAGIC, 0x30, u32)
#define VCODEC_GET_CORE_NUMBER		_IOW(MFV_IOC_MAGIC, 0x31, u32)
#define VCODEC_SET_CPU_OPP_LIMIT	_IOW(MFV_IOC_MAGIC, 0x32, u32)
#define VCODEC_UNLOCKHW			_IOW(MFV_IOC_MAGIC, 0x33, u32)
#define VCODEC_MB			_IOW(MFV_IOC_MAGIC, 0x34, u32)
#define VCODEC_SET_SCENARIO		_IOW(MFV_IOC_MAGIC, 0x3a, u32)
#define VCODEC_GET_SCENARIO_CNT		_IOW(MFV_IOC_MAGIC, 0x3b, u32)
#define VCODEC_INC_LIVEPHOTO_EMI_USER	_IOW(MFV_IOC_MAGIC, 0x3c, u32)
#define VCODEC_DEC_LIVEPHOTO_EMI_USER	_IOW(MFV_IOC_MAGIC, 0x3d, u32)

#define VAL_DRIVER_TYPE_MP4_ENC		1
#define VAL_DRIVER_TYPE_H263_ENC	3
#define VAL_DRIVER_TYPE_H264_ENC	5
#define VAL_DRIVER_TYPE_VP8_ENC		23
#define VAL_DRIVER_TYPE_JPEG_ENC	27
#define VAL_DRIVER_TYPE_HEVC_ENC	28
#define VAL_DRIVER_TYPE_H264_ENC_LIVE	30

struct val_memory_abi {
	u32 eMemType;
	u32 u4MemSize;
	u32 pvMemVa;
	u32 pvMemPa;
	u32 eAlignment;
	u32 pvAlignMemVa;
	u32 pvAlignMemPa;
	u32 eMemCodec;
	u32 pvReserved;
	u32 u4ReservedSize;
};

struct val_hw_lock_abi {
	u32 pvHandle;
	u32 u4HandleSize;
	u32 pvLock;
	u32 u4TimeoutMs;
	u32 pvReserved;
	u32 u4ReservedSize;
	u32 eDriverType;
	u8  bSecureInst;
	u8  pad[3];
};

struct val_isr_abi {
	u32 pvHandle;
	u32 u4HandleSize;
	u32 eDriverType;
	u32 pvIsrFunction;
	u32 pvReserved;
	u32 u4ReservedSize;
	u32 u4TimeoutMs;
	u32 u4IrqStatusNum;
	u32 u4IrqStatus[16];
};

struct val_cpu_loading_abi {
	u64 cpu_idle_time;
	u64 thread_cpu_time;
	u64 sched_clock_ns;
	u32 inst_count;
	u32 pad;
};

struct val_core_loading_abi {
	s32 cpuid;
	s32 loading;
};

struct val_scenario_abi {
	u32 scenario;
	u32 on_off;
};

struct val_scenario_cnt_abi {
	u32 scenario;
	u32 ref_count;
};

/* ---------------- M4U & Devinfo Userspace ABI ---------------- */
#define DEV_IOC_MAGIC			'd'
#define READ_DEV_DATA			_IOR(DEV_IOC_MAGIC, 1, unsigned int)
#define APHW_CODE_PHYS			0x08000000u

#define MTK_M4U_MAGICNO			'g'
#define MTK_M4U_T_POWER_ON		_IOW(MTK_M4U_MAGICNO, 0, int)
#define MTK_M4U_T_POWER_OFF		_IOW(MTK_M4U_MAGICNO, 1, int)
#define MTK_M4U_T_ALLOC_MVA		_IOWR(MTK_M4U_MAGICNO, 4, int)
#define MTK_M4U_T_DEALLOC_MVA		_IOW(MTK_M4U_MAGICNO, 5, int)
#define MTK_M4U_T_INSERT_TLB_RANGE	_IOW(MTK_M4U_MAGICNO, 6, int)
#define MTK_M4U_T_INVALID_TLB_RANGE	_IOW(MTK_M4U_MAGICNO, 7, int)
#define MTK_M4U_T_INVALID_TLB_ALL	_IOW(MTK_M4U_MAGICNO, 8, int)
#define MTK_M4U_T_MANUAL_INSERT_ENTRY	_IOW(MTK_M4U_MAGICNO, 9, int)
#define MTK_M4U_T_CACHE_SYNC		_IOW(MTK_M4U_MAGICNO, 10, int)
#define MTK_M4U_T_CONFIG_PORT		_IOW(MTK_M4U_MAGICNO, 11, int)
#define MTK_M4U_T_INSERT_WRAP_RANGE	_IOW(MTK_M4U_MAGICNO, 13, int)
#define MTK_M4U_T_MONITOR_START		_IOW(MTK_M4U_MAGICNO, 14, int)
#define MTK_M4U_T_MONITOR_STOP		_IOW(MTK_M4U_MAGICNO, 15, int)
#define MTK_M4U_T_RESET_MVA_RELEASE_TLB	_IOW(MTK_M4U_MAGICNO, 16, int)
#define MTK_M4U_T_CONFIG_PORT_ROTATOR	_IOW(MTK_M4U_MAGICNO, 17, int)
#define MTK_M4U_T_QUERY_MVA		_IOW(MTK_M4U_MAGICNO, 18, int)
#define MTK_M4U_T_M4UDrv_CONSTRUCT	_IOW(MTK_M4U_MAGICNO, 19, int)
#define MTK_M4U_T_M4UDrv_DECONSTRUCT	_IOW(MTK_M4U_MAGICNO, 20, int)
#define MTK_M4U_T_REGISTER_BUFFER	_IOW(MTK_M4U_MAGICNO, 22, int)
#define MTK_M4U_T_CACHE_FLUSH_ALL	_IOW(MTK_M4U_MAGICNO, 23, int)

#define M4U_CACHE_FLUSH_BEFORE_HW_READ_MEM	0
#define M4U_CACHE_FLUSH_BEFORE_HW_WRITE_MEM	1
#define M4U_CACHE_CLEAN_BEFORE_HW_READ_MEM	2
#define M4U_CACHE_INVALID_AFTER_HW_WRITE_MEM	3

struct m4u_module_abi {
	s32 eModuleID;
	u32 BufAddr;
	u32 BufSize;
	u32 MVAStart;
	u32 MVAEnd;
	u32 ePriority;
	u32 entryCount;
	u32 EntryMVA;
	u32 Lock;
	s32 security;
	s32 cache_coherent;
};

struct m4u_cache_abi {
	s32 eModuleID;
	u32 eCacheSync;
	u32 BufAddr;
	u32 BufSize;
};

struct m4u_port_abi {
	s32 ePortID;
	u32 Virtuality;
	u32 Security;
	u32 domain;
	u32 Distance;
	u32 Direction;
};

/* ---------------- Driver State ---------------- */
struct vcodec_nc_buf {
	struct list_head node;
	struct file *owner;
	void *kva;
	dma_addr_t pa;
	size_t size;
	size_t aligned_size;
};

struct m4u_mva_node {
	struct list_head node;
	struct file *owner;
	pid_t tgid;		/* owning process: libvcodec_utility syncs caches
				 * through a fresh M4U fd per call */
	u32 va_start;
	u32 size;
	u32 page_off;
	u32 nr_pages;
	u32 mva_page;
	u32 mva_addr;
	struct page **pages;
	struct sg_table sgt;
	bool sgt_mapped;
};

static struct platform_device *vcodec_pdev;
static void __iomem *topck_base;
static void __iomem *infra_base;
static void __iomem *spm_base;
static void __iomem *smi_ao_base;
static void __iomem *m4u_base;
static void __iomem *dispsys_base;
static void __iomem *vdec_gcon_base;
static void __iomem *larb1_base;
static void __iomem *vdec_base;
static void __iomem *hw_code_base;

static int vdec_irq = -1;
static bool vdec_irq_enabled;
static DEFINE_SPINLOCK(vdec_irq_lock);
static unsigned int vdec_spurious_irqs;

static DEFINE_MUTEX(vdec_hw_mutex);
static DEFINE_MUTEX(vdec_state_mutex);
static wait_queue_head_t vdec_lock_wq;
static struct completion vdec_isr_comp;
static struct file *vdec_lock_file;
static u32 vdec_lock_handle;
static int vdec_open_count;
static bool vdec_powered;

static u32 dec_emi_users;
static u32 enc_emi_users;
static u32 pwr_users;
static u32 vdec_scen_cnt;

static DEFINE_MUTEX(nc_list_mutex);
static LIST_HEAD(nc_buf_list);

static DEFINE_MUTEX(m4u_mutex);
static LIST_HEAD(m4u_mva_list);
static DECLARE_BITMAP(m4u_page_bitmap, M4U_PT_ENTRIES);
static u32 *m4u_pt_va;
static dma_addr_t m4u_pt_pa;
static void *m4u_protect_va;
static dma_addr_t m4u_protect_pa;

/* ---------------- Hardware Helpers ---------------- */
static bool is_encoder_type(u32 drv_type)
{
	return drv_type == VAL_DRIVER_TYPE_MP4_ENC ||
	       drv_type == VAL_DRIVER_TYPE_H263_ENC ||
	       drv_type == VAL_DRIVER_TYPE_H264_ENC ||
	       drv_type == VAL_DRIVER_TYPE_VP8_ENC ||
	       drv_type == VAL_DRIVER_TYPE_JPEG_ENC ||
	       drv_type == VAL_DRIVER_TYPE_HEVC_ENC ||
	       drv_type == VAL_DRIVER_TYPE_H264_ENC_LIVE;
}

static void m4u_tlb_inv_all(void)
{
	if (!m4u_base)
		return;
	wmb();
	writel(0x1u, m4u_base + REG_MMUg_CTRL);
	writel(0x2u, m4u_base + REG_MMUg_INVLD);
	udelay(2);
	writel(0x0u, m4u_base + REG_MMUg_INVLD);
}

static void m4u_tlb_inv_range(u32 mva_start, u32 mva_end)
{
	if (!m4u_base)
		return;
	wmb();
	writel(0x1u, m4u_base + REG_MMUg_CTRL);
	writel(mva_start & ~0xfffu, m4u_base + REG_MMUg_INVLD_SA);
	writel(mva_end & ~0xfffu, m4u_base + REG_MMUg_INVLD_EA);
	writel(0x1u, m4u_base + REG_MMUg_INVLD);
	udelay(1);
	writel(0x0u, m4u_base + REG_MMUg_INVLD);
}

static void m4u_set_port_virtual(int port, bool virt, u32 dist, u32 dir)
{
	u32 reg_off, shift, mask, nibble, val;

	/* Only allow configuring LARB1 VDEC ports (10..16); leave DISP & CAM untouched */
	if (port < M4U_PORT_VDEC_FIRST || port > M4U_PORT_VDEC_LAST)
		return;
	if (!smi_ao_base || !m4u_base)
		return;

	/* Prefetch direction & distance */
	val = readl(m4u_base + REG_MMU_PFH_DIR(port));
	if (dir)
		val |= BIT(port & 0x1f);
	else
		val &= ~BIT(port & 0x1f);
	writel(val, m4u_base + REG_MMU_PFH_DIR(port));

	shift = (port & 0x7) * 4;
	val = readl(m4u_base + REG_MMU_PFH_DIST(port));
	val &= ~(0xfu << shift);
	val |= ((dist & 0xfu) << shift);
	writel(val, m4u_base + REG_MMU_PFH_DIST(port));

	/* SMI_SECUR_CON: for LARB1, smi_port == m4u_port (10..16) */
	reg_off = REG_SMI_SECUR_CON(port >> 3);
	mask = 0xfu << shift;
	nibble = (3u << 1) | (virt ? BIT(3) : 0u); /* domain=3, non-secure, virt bit 3 */
	val = readl(smi_ao_base + reg_off);
	val = (val & ~mask) | (nibble << shift);
	writel(val, smi_ao_base + reg_off);
}

static void m4u_hw_setup(void)
{
	u32 aligned_protect;

	if (infra_base)
		writel(INFRA_CG_SMI | INFRA_CG_M4U, infra_base + INFRA_PDN_CLR);
	if (dispsys_base)
		writel(DISP_CG_SMI_COMMON, dispsys_base + DISP_CG_CLR0);

	if (!m4u_base)
		return;

	writel((u32)m4u_pt_pa, m4u_base + REG_MMUg_PT_BASE);
	writel((u32)m4u_pt_pa, m4u_base + REG_MMUg_PT_BASE_SEC);
	writel(0x1u, m4u_base + REG_MMUg_DCM);

	/* Bypass M4U L2 GDC SRAM cache so table walks read coherent DDR directly */
	writel(BIT(5), m4u_base + REG_L2_GDC_OP);

	/* Enable table walk, TF protection=2, bus coherency=1, disable speculative prefetch */
	writel(BIT(0) | (2u << 5) | BIT(8), m4u_base + REG_MMU_CTRL_REG);
	writel(0x0u, m4u_base + REG_MMU_INT_CONTROL);

	aligned_protect = ALIGN((u32)m4u_protect_pa, 128);
	writel(aligned_protect, m4u_base + REG_MMU_IVRP_PADDR);

	m4u_tlb_inv_all();
}

static void vdec_power_on(void)
{
	u32 v;
	int t;

	if (vdec_powered)
		return;

	/* 1. Ungate TOPCKGEN MUX_VDEC (CLK_CFG_1 bits 10:8 = src 1, bit 15 = PDN 0) */
	if (topck_base) {
		v = readl(topck_base + CLK_CFG_1);
		if (v & BIT(15)) {
			v = (v & ~0x00008700u) | 0x00000100u;
			writel(v, topck_base + CLK_CFG_1);
			udelay(10);
		}
	}

	/* 2. Ungate INFRA SMI+M4U and DISP0 SMI_COMMON clocks */
	if (infra_base)
		writel(INFRA_CG_SMI | INFRA_CG_M4U, infra_base + INFRA_PDN_CLR);
	if (dispsys_base)
		writel(DISP_CG_SMI_COMMON, dispsys_base + DISP_CG_CLR0);

	/* 3. Power on SPM VDE MTCMOS domain (0x10006210, status bit 7) */
	if (spm_base) {
		writel(0x0B160001u, spm_base + SPM_POWERON_CFG);
		v = readl(spm_base + SPM_VDE_PWR_CON);
		v |= BIT(2); /* PWR_ON */
		writel(v, spm_base + SPM_VDE_PWR_CON);
		udelay(1);
		v |= BIT(3); /* PWR_ON_S */
		writel(v, spm_base + SPM_VDE_PWR_CON);
		for (t = 0; t < 1000; t++) {
			if ((readl(spm_base + SPM_PWR_STATUS) & VDE_PWR_STA_MASK) &&
			    (readl(spm_base + SPM_PWR_STATUS_S) & VDE_PWR_STA_MASK))
				break;
			udelay(5);
		}
		v &= ~BIT(4); /* ~PWR_CLK_DIS */
		writel(v, spm_base + SPM_VDE_PWR_CON);
		v &= ~BIT(1); /* ~PWR_ISO */
		writel(v, spm_base + SPM_VDE_PWR_CON);
		v |= BIT(0);  /* PWR_RST_B */
		writel(v, spm_base + SPM_VDE_PWR_CON);
		v &= ~VDE_SRAM_PDN_MASK;
		writel(v, spm_base + SPM_VDE_PWR_CON);
		for (t = 0; t < 1000; t++) {
			if (!(readl(spm_base + SPM_VDE_PWR_CON) & VDE_SRAM_ACK_MASK))
				break;
			udelay(5);
		}
	}

	/* 4. Ungate VDEC & SMI_LARB1 local clocks */
	if (vdec_gcon_base) {
		writel(0x1u, vdec_gcon_base + VDEC_CKEN_SET);
		writel(0x1u, vdec_gcon_base + LARB_CKEN_SET);
		udelay(5);
	}
	if (larb1_base)
		writel(0x0u, larb1_base + SMI_SHARE_EN);
	if (vdec_base) {
		v = readl(vdec_base + VDEC_IRQ_CFG_REG);
		writel(v | 0x11u, vdec_base + VDEC_IRQ_CFG_REG);
		writel(readl(vdec_base + VDEC_IRQ_CFG_REG) & ~0x10u,
		       vdec_base + VDEC_IRQ_CFG_REG);
	}

	vdec_powered = true;
}

static void vdec_power_off(void)
{
	u32 v;
	int t;

	if (!vdec_powered)
		return;

	if (vdec_gcon_base) {
		writel(0x1u, vdec_gcon_base + VDEC_CKEN_CLR);
		writel(0x1u, vdec_gcon_base + LARB_CKEN_CLR);
	}

	if (spm_base) {
		writel(0x0B160001u, spm_base + SPM_POWERON_CFG);
		v = readl(spm_base + SPM_VDE_PWR_CON) | VDE_SRAM_PDN_MASK;
		writel(v, spm_base + SPM_VDE_PWR_CON);
		for (t = 0; t < 1000; t++) {
			if (readl(spm_base + SPM_VDE_PWR_CON) & VDE_SRAM_ACK_MASK)
				break;
			udelay(5);
		}
		v |= BIT(1); /* PWR_ISO */
		writel(v, spm_base + SPM_VDE_PWR_CON);
		v = (v & ~BIT(0)) | BIT(4); /* ~PWR_RST_B | PWR_CLK_DIS */
		writel(v, spm_base + SPM_VDE_PWR_CON);
		v &= ~(BIT(2) | BIT(3)); /* ~(PWR_ON | PWR_ON_S) */
		writel(v, spm_base + SPM_VDE_PWR_CON);
		for (t = 0; t < 1000; t++) {
			if (!(readl(spm_base + SPM_PWR_STATUS) & VDE_PWR_STA_MASK) &&
			    !(readl(spm_base + SPM_PWR_STATUS_S) & VDE_PWR_STA_MASK))
				break;
			udelay(5);
		}
	}

	vdec_powered = false;
}

/* ---------------- VDEC Interrupt Handler ---------------- */
static irqreturn_t mt6592_vdec_isr(int irq, void *dev_id)
{
	u32 cg_sta, done_sta;
	unsigned long flags;

	if (!vdec_gcon_base || !vdec_base)
		return IRQ_NONE;

	cg_sta = readl(vdec_gcon_base + VDEC_CKEN_SET);
	done_sta = ((cg_sta & 0x10u) == 0) ? readl(vdec_base + VDEC_IRQ_CFG_REG) : 0;

	if ((cg_sta & 0x10u) != 0 || !(done_sta & BIT(16))) {
		spin_lock_irqsave(&vdec_irq_lock, flags);
		if (++vdec_spurious_irqs >= 16 && vdec_irq_enabled) {
			disable_irq_nosync(irq);
			vdec_irq_enabled = false;
		}
		spin_unlock_irqrestore(&vdec_irq_lock, flags);
		return IRQ_NONE;
	}

	/* Acknowledge VDEC interrupt exactly as stock videocodec_kernel_driver.c */
	writel(done_sta | 0x11u, vdec_base + VDEC_IRQ_CFG_REG);
	writel(readl(vdec_base + VDEC_IRQ_CFG_REG) & ~0x10u, vdec_base + VDEC_IRQ_CFG_REG);

	spin_lock_irqsave(&vdec_irq_lock, flags);
	vdec_spurious_irqs = 0;
	if (vdec_irq_enabled) {
		disable_irq_nosync(irq);
		vdec_irq_enabled = false;
	}
	spin_unlock_irqrestore(&vdec_irq_lock, flags);

	complete(&vdec_isr_comp);
	return IRQ_HANDLED;
}

/* ---------------- /dev/Vcodec & /dev/devmap ---------------- */
static void vcodec_free_nc_for_file(struct file *file)
{
	struct vcodec_nc_buf *b, *tmp;

	mutex_lock(&nc_list_mutex);
	list_for_each_entry_safe(b, tmp, &nc_buf_list, node) {
		if (!file || b->owner == file) {
			list_del(&b->node);
			dma_free_coherent(&vcodec_pdev->dev, b->aligned_size, b->kva, b->pa);
			kfree(b);
		}
	}
	mutex_unlock(&nc_list_mutex);
}

static void vcodec_flush_cpu_cache(void *unused)
{
	flush_cache_all();
}

static long vcodec_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	void __user *uarg = (void __user *)arg;

	switch (cmd) {
	case VCODEC_INITHWLOCK:
	case VCODEC_DEINITHWLOCK:
	case VCODEC_SET_THREAD_ID:
	case VCODEC_SET_CPU_OPP_LIMIT:
	case VCODEC_PMEM_FLUSH:
	case VCODEC_PMEM_CLEAN:
		return 0;

	case VCODEC_MB:
		mb();
		return 0;

	case VCODEC_SET_SCENARIO: {
		struct val_scenario_abi sc;

		if (copy_from_user(&sc, uarg, sizeof(sc)))
			return -EFAULT;
		mutex_lock(&vdec_state_mutex);
		if (sc.on_off)
			vdec_scen_cnt++;
		else if (vdec_scen_cnt > 0)
			vdec_scen_cnt--;
		mutex_unlock(&vdec_state_mutex);
		return 0;
	}

	case VCODEC_GET_SCENARIO_CNT: {
		struct val_scenario_cnt_abi sc;

		if (copy_from_user(&sc, uarg, sizeof(sc)))
			return -EFAULT;
		mutex_lock(&vdec_state_mutex);
		sc.ref_count = vdec_scen_cnt;
		mutex_unlock(&vdec_state_mutex);
		if (copy_to_user(uarg, &sc, sizeof(sc)))
			return -EFAULT;
		return 0;
	}

	case VCODEC_INC_DEC_EMI_USER:
	case VCODEC_INC_SYSRAM_USER:
	case VCODEC_INC_LIVEPHOTO_EMI_USER: {
		u32 cnt;

		mutex_lock(&vdec_state_mutex);
		cnt = ++dec_emi_users;
		mutex_unlock(&vdec_state_mutex);
		if (uarg && copy_to_user(uarg, &cnt, sizeof(cnt)))
			return -EFAULT;
		return 0;
	}

	case VCODEC_DEC_DEC_EMI_USER:
	case VCODEC_DEC_SYSRAM_USER:
	case VCODEC_DEC_LIVEPHOTO_EMI_USER: {
		u32 cnt;

		mutex_lock(&vdec_state_mutex);
		if (dec_emi_users > 0)
			dec_emi_users--;
		cnt = dec_emi_users;
		mutex_unlock(&vdec_state_mutex);
		if (uarg && copy_to_user(uarg, &cnt, sizeof(cnt)))
			return -EFAULT;
		return 0;
	}

	case VCODEC_INC_ENC_EMI_USER: {
		u32 cnt;

		mutex_lock(&vdec_state_mutex);
		cnt = ++enc_emi_users;
		mutex_unlock(&vdec_state_mutex);
		if (uarg && copy_to_user(uarg, &cnt, sizeof(cnt)))
			return -EFAULT;
		return 0;
	}

	case VCODEC_DEC_ENC_EMI_USER: {
		u32 cnt;

		mutex_lock(&vdec_state_mutex);
		if (enc_emi_users > 0)
			enc_emi_users--;
		cnt = enc_emi_users;
		mutex_unlock(&vdec_state_mutex);
		if (uarg && copy_to_user(uarg, &cnt, sizeof(cnt)))
			return -EFAULT;
		return 0;
	}

	case VCODEC_INC_PWR_USER:
		mutex_lock(&vdec_state_mutex);
		pwr_users++;
		mutex_unlock(&vdec_state_mutex);
		return 0;

	case VCODEC_DEC_PWR_USER:
		mutex_lock(&vdec_state_mutex);
		if (pwr_users > 0)
			pwr_users--;
		mutex_unlock(&vdec_state_mutex);
		return 0;

	case VCODEC_GET_CORE_NUMBER: {
		int ncpus = num_online_cpus();

		if (copy_to_user(uarg, &ncpus, sizeof(ncpus)))
			return -EFAULT;
		return 0;
	}

	case VCODEC_GET_CORE_LOADING: {
		struct val_core_loading_abi cl;

		if (copy_from_user(&cl, uarg, sizeof(cl)))
			return -EFAULT;
		cl.loading = 10;
		if (copy_to_user(uarg, &cl, sizeof(cl)))
			return -EFAULT;
		return 0;
	}

	case VCODEC_GET_CPU_LOADING_INFO: {
		struct val_cpu_loading_abi info = {
			.sched_clock_ns = ktime_get_ns(),
			.inst_count = 1,
		};

		if (copy_to_user(uarg, &info, sizeof(info)))
			return -EFAULT;
		return 0;
	}

	case VCODEC_ALLOC_NON_CACHE_BUFFER: {
		struct val_memory_abi mem;
		struct vcodec_nc_buf *b;
		size_t aligned;

		if (copy_from_user(&mem, uarg, sizeof(mem)))
			return -EFAULT;
		if (mem.u4MemSize == 0 || mem.u4MemSize > SZ_32M)
			return -EINVAL;

		aligned = PAGE_ALIGN(mem.u4MemSize);
		b = kzalloc(sizeof(*b), GFP_KERNEL);
		if (!b)
			return -ENOMEM;

		b->kva = dma_alloc_coherent(&vcodec_pdev->dev, aligned, &b->pa, GFP_KERNEL);
		if (!b->kva) {
			kfree(b);
			return -ENOMEM;
		}
		b->owner = file;
		b->size = mem.u4MemSize;
		b->aligned_size = aligned;

		mutex_lock(&nc_list_mutex);
		list_add(&b->node, &nc_buf_list);
		mutex_unlock(&nc_list_mutex);

		mem.u4ReservedSize = (u32)b->pa;
		mem.pvMemPa = (u32)b->pa;
		if (copy_to_user(uarg, &mem, sizeof(mem)))
			return -EFAULT;
		return 0;
	}

	case VCODEC_FREE_NON_CACHE_BUFFER: {
		struct val_memory_abi mem;
		struct vcodec_nc_buf *b, *found = NULL;

		if (copy_from_user(&mem, uarg, sizeof(mem)))
			return -EFAULT;

		mutex_lock(&nc_list_mutex);
		list_for_each_entry(b, &nc_buf_list, node) {
			if ((u32)b->pa == mem.pvMemPa) {
				found = b;
				list_del(&b->node);
				break;
			}
		}
		mutex_unlock(&nc_list_mutex);

		if (found) {
			dma_free_coherent(&vcodec_pdev->dev, found->aligned_size,
					  found->kva, found->pa);
			kfree(found);
		}
		mem.u4ReservedSize = 0;
		mem.pvMemPa = 0;
		if (copy_to_user(uarg, &mem, sizeof(mem)))
			return -EFAULT;
		return 0;
	}

	case VCODEC_LOCKHW: {
		struct val_hw_lock_abi lk;
		unsigned long timeout;
		long wret;

		if (copy_from_user(&lk, uarg, sizeof(lk)))
			return -EFAULT;
		if (is_encoder_type(lk.eDriverType))
			return -EOPNOTSUPP;

		timeout = msecs_to_jiffies(lk.u4TimeoutMs ? lk.u4TimeoutMs : 1000);
		for (;;) {
			mutex_lock(&vdec_hw_mutex);
			if (!vdec_lock_file) {
				vdec_lock_file = file;
				vdec_lock_handle = lk.pvHandle;
				reinit_completion(&vdec_isr_comp);
				vdec_power_on();
				mutex_unlock(&vdec_hw_mutex);
				return 0;
			}
			mutex_unlock(&vdec_hw_mutex);

			wret = wait_event_interruptible_timeout(vdec_lock_wq,
								!READ_ONCE(vdec_lock_file),
								timeout);
			if (wret < 0)
				return -ERESTARTSYS;
			if (wret == 0)
				return -ETIMEDOUT;
		}
	}

	case VCODEC_UNLOCKHW: {
		struct val_hw_lock_abi lk;
		unsigned long flags;
		bool need_disable = false;

		if (copy_from_user(&lk, uarg, sizeof(lk)))
			return -EFAULT;

		mutex_lock(&vdec_hw_mutex);
		if (vdec_lock_file == file) {
			spin_lock_irqsave(&vdec_irq_lock, flags);
			if (vdec_irq >= 0 && vdec_irq_enabled) {
				vdec_irq_enabled = false;
				need_disable = true;
			}
			spin_unlock_irqrestore(&vdec_irq_lock, flags);
			if (need_disable)
				disable_irq(vdec_irq);
			vdec_lock_file = NULL;
			vdec_lock_handle = 0;
			mutex_unlock(&vdec_hw_mutex);
			wake_up_interruptible(&vdec_lock_wq);
			return 0;
		}
		mutex_unlock(&vdec_hw_mutex);
		return -EFAULT;
	}

	case VCODEC_WAITISR: {
		struct val_isr_abi isr;
		unsigned long timeout, flags;
		bool need_enable = false, need_disable = false;
		long wret;

		if (copy_from_user(&isr, uarg, sizeof(isr)))
			return -EFAULT;

		mutex_lock(&vdec_hw_mutex);
		if (vdec_lock_file != file) {
			mutex_unlock(&vdec_hw_mutex);
			return -EFAULT;
		}
		spin_lock_irqsave(&vdec_irq_lock, flags);
		vdec_spurious_irqs = 0;
		if (vdec_irq >= 0 && !vdec_irq_enabled &&
		    !completion_done(&vdec_isr_comp)) {
			vdec_irq_enabled = true;
			need_enable = true;
		}
		spin_unlock_irqrestore(&vdec_irq_lock, flags);
		if (need_enable)
			enable_irq(vdec_irq);
		mutex_unlock(&vdec_hw_mutex);

		timeout = msecs_to_jiffies(isr.u4TimeoutMs ? isr.u4TimeoutMs : 1000);
		wret = wait_for_completion_interruptible_timeout(&vdec_isr_comp, timeout);

		spin_lock_irqsave(&vdec_irq_lock, flags);
		if (vdec_irq >= 0 && vdec_irq_enabled) {
			vdec_irq_enabled = false;
			need_disable = true;
		}
		spin_unlock_irqrestore(&vdec_irq_lock, flags);
		if (need_disable)
			disable_irq(vdec_irq);

		if (wret <= 0)
			return -2;
		return 0;
	}

	default:
		return 0;
	}
}

static bool is_allowed_mmio_range(unsigned long phys, unsigned long size)
{
	unsigned long end = phys + size;

	if (end < phys)
		return false;
	/* APHW_CODE / chip version block (0x08000000, stock HW_BASE 0x07fff000) */
	if (phys >= 0x07fff000ul && end <= 0x08010000ul)
		return true;
	/* MT6592 MMIO registers (TOPCKGEN/INFRA/DRAMC/EFUSE/VENC/VDEC: 0x10000000..0x17000000) */
	if (phys >= 0x10000000ul && end <= 0x17000000ul)
		return true;
	return false;
}

static int vcodec_mmap(struct file *file, struct vm_area_struct *vma)
{
	unsigned long size = vma->vm_end - vma->vm_start;
	unsigned long phys = (unsigned long)vma->vm_pgoff << PAGE_SHIFT;
	struct vcodec_nc_buf *b, *found = NULL;

	mutex_lock(&nc_list_mutex);
	list_for_each_entry(b, &nc_buf_list, node) {
		if ((unsigned long)b->pa == phys && size <= b->aligned_size) {
			found = b;
			break;
		}
	}
	mutex_unlock(&nc_list_mutex);

	if (found) {
		vma->vm_pgoff = 0;
		return dma_mmap_coherent(&vcodec_pdev->dev, vma, found->kva,
					 found->pa, size);
	}

	if (!is_allowed_mmio_range(phys, size))
		return -EINVAL;

	/*
	 * IMGSYS/VENC (0x15000000..0x15ffffff) sits in the SYS_ISP MTCMOS domain,
	 * which is powered off when camera is idle. Map a harmless zeroed page for
	 * any VENC MMIO mmap so shared userspace HAL libraries never stall AXI.
	 */
	if (phys >= 0x15000000ul && phys + size <= 0x16000000ul) {
		if (size > PAGE_SIZE)
			return -EINVAL;
		vma->vm_pgoff = 0;
		return dma_mmap_coherent(&vcodec_pdev->dev, vma, m4u_protect_va,
					 m4u_protect_pa, size);
	}

	vma->vm_page_prot = pgprot_noncached(vma->vm_page_prot);
	return io_remap_pfn_range(vma, vma->vm_start, vma->vm_pgoff,
				  size, vma->vm_page_prot);
}

static int vcodec_open(struct inode *inode, struct file *file)
{
	mutex_lock(&vdec_hw_mutex);
	if (vdec_open_count++ == 0)
		vdec_power_on();
	mutex_unlock(&vdec_hw_mutex);
	return 0;
}

static int vcodec_release(struct inode *inode, struct file *file)
{
	unsigned long flags;
	bool need_disable = false;

	mutex_lock(&vdec_hw_mutex);
	if (vdec_lock_file == file) {
		spin_lock_irqsave(&vdec_irq_lock, flags);
		if (vdec_irq >= 0 && vdec_irq_enabled) {
			vdec_irq_enabled = false;
			need_disable = true;
		}
		spin_unlock_irqrestore(&vdec_irq_lock, flags);
		if (need_disable)
			disable_irq(vdec_irq);
		vdec_lock_file = NULL;
		vdec_lock_handle = 0;
		wake_up_interruptible(&vdec_lock_wq);
	}
	if (vdec_open_count > 0 && --vdec_open_count == 0)
		vdec_power_off();
	mutex_unlock(&vdec_hw_mutex);

	vcodec_free_nc_for_file(file);
	return 0;
}

static long devmap_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	void __user *uarg = (void __user *)arg;
	u32 idx, val = 0;

	if (cmd != READ_DEV_DATA)
		return -ENOTTY;
	if (copy_from_user(&idx, uarg, sizeof(idx)))
		return -EFAULT;
	if (idx >= 32)
		return -EINVAL;

	/* Index 20 is get_hw_code() in libmtk_drvb.so -> 0x6592 */
	if (idx == 20)
		val = hw_code_base ? (readl(hw_code_base) & 0xffffu) : 0x6592u;
	else
		val = 0;

	if (copy_to_user(uarg, &val, sizeof(val)))
		return -EFAULT;
	return 0;
}

/* ---------------- /dev/M4U_device ---------------- */
static void m4u_free_node(struct m4u_mva_node *n)
{
	u32 i;

	for (i = 0; i < n->nr_pages; i++)
		m4u_pt_va[n->mva_page + i] = 0;
	m4u_tlb_inv_range(n->mva_page << PAGE_SHIFT,
			  (n->mva_page + n->nr_pages - 1) << PAGE_SHIFT);
	bitmap_clear(m4u_page_bitmap, n->mva_page, n->nr_pages);

	if (n->sgt_mapped) {
		dma_unmap_sgtable(&vcodec_pdev->dev, &n->sgt, DMA_BIDIRECTIONAL, 0);
		sg_free_table(&n->sgt);
	}
	if (n->pages) {
		unpin_user_pages_dirty_lock(n->pages, n->nr_pages, true);
		kvfree(n->pages);
	}
	kfree(n);
}

static int m4u_alloc_mva_user(struct file *file, struct m4u_module_abi *m)
{
	u32 va_page, off, nr_pages;
	unsigned long mva_page;
	struct m4u_mva_node *n;
	int pinned, ret, i;

	if (m->BufSize == 0 || m->BufAddr == 0 || m->BufSize > SZ_64M)
		return -EINVAL;

	va_page = m->BufAddr & PAGE_MASK;
	off = m->BufAddr & ~PAGE_MASK;
	nr_pages = (off + m->BufSize + PAGE_SIZE - 1) >> PAGE_SHIFT;

	n = kzalloc(sizeof(*n), GFP_KERNEL);
	if (!n)
		return -ENOMEM;

	n->pages = kvmalloc_array(nr_pages, sizeof(struct page *), GFP_KERNEL);
	if (!n->pages) {
		kfree(n);
		return -ENOMEM;
	}

	pinned = pin_user_pages_fast(va_page, nr_pages, FOLL_WRITE, n->pages);
	if (pinned != (int)nr_pages) {
		if (pinned > 0)
			unpin_user_pages(n->pages, pinned);
		kvfree(n->pages);
		kfree(n);
		return pinned < 0 ? pinned : -EFAULT;
	}

	ret = sg_alloc_table_from_pages(&n->sgt, n->pages, nr_pages,
					0, nr_pages << PAGE_SHIFT, GFP_KERNEL);
	if (ret) {
		unpin_user_pages(n->pages, nr_pages);
		kvfree(n->pages);
		kfree(n);
		return ret;
	}

	ret = dma_map_sgtable(&vcodec_pdev->dev, &n->sgt, DMA_BIDIRECTIONAL, 0);
	if (ret) {
		sg_free_table(&n->sgt);
		unpin_user_pages(n->pages, nr_pages);
		kvfree(n->pages);
		kfree(n);
		return ret;
	}
	n->sgt_mapped = true;

	mutex_lock(&m4u_mutex);
	/* Allocate with a 1-page guard gap between allocations */
	mva_page = bitmap_find_next_zero_area(m4u_page_bitmap, M4U_PT_ENTRIES,
					      M4U_MVA_START_PAGE, nr_pages + 1, 0);
	if (mva_page >= M4U_PT_ENTRIES) {
		mutex_unlock(&m4u_mutex);
		dma_unmap_sgtable(&vcodec_pdev->dev, &n->sgt, DMA_BIDIRECTIONAL, 0);
		sg_free_table(&n->sgt);
		unpin_user_pages(n->pages, nr_pages);
		kvfree(n->pages);
		kfree(n);
		return -ENOMEM;
	}
	bitmap_set(m4u_page_bitmap, mva_page, nr_pages);

	n->owner = file;
	n->tgid = current->tgid;
	n->va_start = m->BufAddr;
	n->size = m->BufSize;
	n->page_off = off;
	n->nr_pages = nr_pages;
	n->mva_page = (u32)mva_page;
	n->mva_addr = ((u32)mva_page << PAGE_SHIFT) + off;

	for (i = 0; i < (int)nr_pages; i++) {
		u32 pa = (u32)page_to_phys(n->pages[i]);

		m4u_pt_va[mva_page + i] = (pa & PAGE_MASK) | F_DESC_VALID | F_DESC_NONSEC;
	}
	m4u_tlb_inv_range((u32)mva_page << PAGE_SHIFT,
			  (u32)(mva_page + nr_pages - 1) << PAGE_SHIFT);

	list_add(&n->node, &m4u_mva_list);
	mutex_unlock(&m4u_mutex);

	m->MVAStart = n->mva_addr;
	return 0;
}

static long m4u_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	void __user *uarg = (void __user *)arg;

	switch (cmd) {
	case MTK_M4U_T_ALLOC_MVA: {
		struct m4u_module_abi m;
		int ret;

		if (copy_from_user(&m, uarg, sizeof(m)))
			return -EFAULT;
		ret = m4u_alloc_mva_user(file, &m);
		if (ret)
			return ret;
		if (copy_to_user(&((struct m4u_module_abi __user *)uarg)->MVAStart,
				 &m.MVAStart, sizeof(m.MVAStart)))
			return -EFAULT;
		return 0;
	}

	case MTK_M4U_T_QUERY_MVA: {
		struct m4u_module_abi m;
		struct m4u_mva_node *n;
		u32 found_mva = 0;
		int ret;

		if (copy_from_user(&m, uarg, sizeof(m)))
			return -EFAULT;

		mutex_lock(&m4u_mutex);
		list_for_each_entry(n, &m4u_mva_list, node) {
			if (n->tgid == current->tgid &&
			    m.BufAddr >= n->va_start &&
			    m.BufAddr + m.BufSize <= n->va_start + n->size) {
				found_mva = n->mva_addr + (m.BufAddr - n->va_start);
				break;
			}
		}
		mutex_unlock(&m4u_mutex);

		if (!found_mva) {
			ret = m4u_alloc_mva_user(file, &m);
			if (ret)
				return ret;
			found_mva = m.MVAStart;
		}
		if (copy_to_user(&((struct m4u_module_abi __user *)uarg)->MVAStart,
				 &found_mva, sizeof(found_mva)))
			return -EFAULT;
		return 0;
	}

	case MTK_M4U_T_DEALLOC_MVA: {
		struct m4u_module_abi m;
		struct m4u_mva_node *n, *found = NULL;

		if (copy_from_user(&m, uarg, sizeof(m)))
			return -EFAULT;
		if (m.MVAStart == 0)
			return 0;

		mutex_lock(&m4u_mutex);
		list_for_each_entry(n, &m4u_mva_list, node) {
			if ((n->owner == file || n->tgid == current->tgid) &&
			    (n->mva_addr == m.MVAStart || n->va_start == m.BufAddr)) {
				found = n;
				list_del(&n->node);
				break;
			}
		}
		mutex_unlock(&m4u_mutex);

		if (found)
			m4u_free_node(found);
		return 0;
	}

	case MTK_M4U_T_CACHE_SYNC: {
		struct m4u_cache_abi c;
		struct m4u_mva_node *n;

		if (copy_from_user(&c, uarg, sizeof(c)))
			return -EFAULT;

		mutex_lock(&m4u_mutex);
		list_for_each_entry(n, &m4u_mva_list, node) {
			if (n->tgid == current->tgid &&
			    c.BufAddr < n->va_start + n->size &&
			    c.BufAddr + c.BufSize > n->va_start) {
				if (c.eCacheSync == M4U_CACHE_INVALID_AFTER_HW_WRITE_MEM)
					dma_sync_sgtable_for_cpu(&vcodec_pdev->dev,
								 &n->sgt, DMA_BIDIRECTIONAL);
				else
					dma_sync_sgtable_for_device(&vcodec_pdev->dev,
								    &n->sgt, DMA_BIDIRECTIONAL);
			}
		}
		mutex_unlock(&m4u_mutex);
		return 0;
	}

	case MTK_M4U_T_CACHE_FLUSH_ALL:
		/*
		 * libvcodecdrv asks for this around every frame. As in the stock
		 * MTK kernel (smp_inner_dcache_flush_all + outer_flush_all), clean
		 * and invalidate the whole data cache by set/way on every CPU: a few
		 * tens of microseconds, where syncing each buffer of the process by
		 * address (tens of MiB, both directions) took ~15 ms of CPU a frame.
		 */
		on_each_cpu(vcodec_flush_cpu_cache, NULL, 1);
		outer_flush_all();
		return 0;

	case MTK_M4U_T_CONFIG_PORT: {
		struct m4u_port_abi p;

		if (copy_from_user(&p, uarg, sizeof(p)))
			return -EFAULT;
		mutex_lock(&m4u_mutex);
		m4u_set_port_virtual(p.ePortID, p.Virtuality != 0, p.Distance, p.Direction);
		mutex_unlock(&m4u_mutex);
		return 0;
	}

	case MTK_M4U_T_INVALID_TLB_RANGE: {
		struct m4u_module_abi m;

		if (copy_from_user(&m, uarg, sizeof(m)))
			return -EFAULT;
		mutex_lock(&m4u_mutex);
		m4u_tlb_inv_range(m.MVAStart, m.MVAEnd);
		mutex_unlock(&m4u_mutex);
		return 0;
	}

	case MTK_M4U_T_INVALID_TLB_ALL:
		mutex_lock(&m4u_mutex);
		m4u_tlb_inv_all();
		mutex_unlock(&m4u_mutex);
		return 0;

	case MTK_M4U_T_POWER_ON:
	case MTK_M4U_T_POWER_OFF:
	case MTK_M4U_T_INSERT_TLB_RANGE:
	case MTK_M4U_T_MANUAL_INSERT_ENTRY:
	case MTK_M4U_T_INSERT_WRAP_RANGE:
	case MTK_M4U_T_MONITOR_START:
	case MTK_M4U_T_MONITOR_STOP:
	case MTK_M4U_T_RESET_MVA_RELEASE_TLB:
	case MTK_M4U_T_CONFIG_PORT_ROTATOR:
	case MTK_M4U_T_M4UDrv_CONSTRUCT:
	case MTK_M4U_T_M4UDrv_DECONSTRUCT:
	case MTK_M4U_T_REGISTER_BUFFER:
	default:
		return 0;
	}
}

static int m4u_release(struct inode *inode, struct file *file)
{
	struct m4u_mva_node *n, *tmp;
	LIST_HEAD(to_free);

	mutex_lock(&m4u_mutex);
	list_for_each_entry_safe(n, tmp, &m4u_mva_list, node) {
		if (!file || n->owner == file)
			list_move(&n->node, &to_free);
	}
	mutex_unlock(&m4u_mutex);

	list_for_each_entry_safe(n, tmp, &to_free, node) {
		list_del(&n->node);
		m4u_free_node(n);
	}
	return 0;
}

/* ---------------- /dev/MTK_SMI ---------------- */
static long smi_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	return 0;
}

/* ---------------- Device Registration ---------------- */
static const struct file_operations vcodec_fops = {
	.owner		= THIS_MODULE,
	.open		= vcodec_open,
	.unlocked_ioctl	= vcodec_ioctl,
	.mmap		= vcodec_mmap,
	.release	= vcodec_release,
};

static const struct file_operations devmap_fops = {
	.owner		= THIS_MODULE,
	.unlocked_ioctl	= devmap_ioctl,
	.mmap		= vcodec_mmap,
};

static const struct file_operations m4u_fops = {
	.owner		= THIS_MODULE,
	.unlocked_ioctl	= m4u_ioctl,
	.release	= m4u_release,
};

static const struct file_operations smi_fops = {
	.owner		= THIS_MODULE,
	.unlocked_ioctl	= smi_ioctl,
};

static struct miscdevice vcodec_misc = {
	.minor	= MISC_DYNAMIC_MINOR,
	.name	= "Vcodec",
	.fops	= &vcodec_fops,
	.mode	= 0666,
};

static struct miscdevice devmap_misc = {
	.minor	= MISC_DYNAMIC_MINOR,
	.name	= "devmap",
	.fops	= &devmap_fops,
	.mode	= 0666,
};

static struct miscdevice m4u_misc = {
	.minor	= MISC_DYNAMIC_MINOR,
	.name	= "M4U_device",
	.fops	= &m4u_fops,
	.mode	= 0666,
};

static struct miscdevice smi_misc = {
	.minor	= MISC_DYNAMIC_MINOR,
	.name	= "MTK_SMI",
	.fops	= &smi_fops,
	.mode	= 0666,
};

static int map_vdec_irq(void)
{
	struct device_node *np;
	struct irq_fwspec fwspec = {};
	int virq;

	np = of_find_compatible_node(NULL, NULL, "mediatek,mt6592-sysirq");
	if (!np)
		np = of_find_compatible_node(NULL, NULL, "arm,cortex-a7-gic");
	if (!np)
		return -ENODEV;

	fwspec.fwnode = of_node_to_fwnode(np);
	fwspec.param_count = 3;
	fwspec.param[0] = 0; /* GIC_SPI */
	fwspec.param[1] = VDEC_GIC_SPI;
	fwspec.param[2] = IRQ_TYPE_LEVEL_LOW;

	virq = irq_create_fwspec_mapping(&fwspec);
	of_node_put(np);
	return virq > 0 ? virq : -EINVAL;
}

static int __init mt6592_vcodec_init(void)
{
	struct platform_device_info pdevinfo = {
		.name		= "mt6592-vcodec",
		.id		= PLATFORM_DEVID_NONE,
		.dma_mask	= DMA_BIT_MASK(32),
	};
	int ret, port;

	init_waitqueue_head(&vdec_lock_wq);
	init_completion(&vdec_isr_comp);

	vcodec_pdev = platform_device_register_full(&pdevinfo);
	if (IS_ERR(vcodec_pdev))
		return PTR_ERR(vcodec_pdev);

	topck_base	= ioremap(TOPCKGEN_PHYS, 0x1000);
	infra_base	= ioremap(INFRACFG_AO_PHYS, 0x1000);
	spm_base	= ioremap(SPM_PHYS, 0x1000);
	smi_ao_base	= ioremap(SMI_AO_PHYS, 0x1000);
	m4u_base	= ioremap(M4U_PHYS, 0x1000);
	dispsys_base	= ioremap(DISPSYS_PHYS, 0x1000);
	vdec_gcon_base	= ioremap(VDEC_GCON_PHYS, 0x1000);
	larb1_base	= ioremap(SMI_LARB1_PHYS, 0x1000);
	vdec_base	= ioremap(VDEC_BASE_PHYS, VDEC_BASE_SIZE);
	hw_code_base	= ioremap(APHW_CODE_PHYS, 0x1000);

	if (!topck_base || !infra_base || !spm_base || !smi_ao_base ||
	    !m4u_base || !dispsys_base || !vdec_gcon_base || !larb1_base ||
	    !vdec_base || !hw_code_base) {
		ret = -ENOMEM;
		goto err_unmap;
	}

	m4u_pt_va = dma_alloc_coherent(&vcodec_pdev->dev, M4U_PT_BYTES,
				       &m4u_pt_pa, GFP_KERNEL);
	if (!m4u_pt_va) {
		ret = -ENOMEM;
		goto err_unmap;
	}
	if (m4u_pt_pa & 0xffffu) {
		pr_err("mt6592_vcodec: M4U PT PA %pad not 64K aligned\n", &m4u_pt_pa);
		ret = -EINVAL;
		goto err_pt;
	}

	m4u_protect_va = dma_alloc_coherent(&vcodec_pdev->dev, PAGE_SIZE,
					    &m4u_protect_pa, GFP_KERNEL);
	if (!m4u_protect_va) {
		ret = -ENOMEM;
		goto err_pt;
	}

	m4u_hw_setup();

	vdec_irq = map_vdec_irq();
	if (vdec_irq < 0) {
		pr_err("mt6592_vcodec: failed to map VDEC GIC_SPI %u: %d\n",
		       VDEC_GIC_SPI, vdec_irq);
		ret = vdec_irq;
		goto err_prot;
	}

	ret = request_irq(vdec_irq, mt6592_vdec_isr,
			  IRQF_TRIGGER_LOW | IRQF_NO_AUTOEN,
			  "mt6592-vdec", NULL);
	if (ret) {
		pr_err("mt6592_vcodec: request_irq(%d) failed: %d\n", vdec_irq, ret);
		goto err_prot;
	}

	ret = misc_register(&vcodec_misc);
	if (ret)
		goto err_irq;
	ret = misc_register(&devmap_misc);
	if (ret)
		goto err_vcodec;
	ret = misc_register(&m4u_misc);
	if (ret)
		goto err_devmap;
	ret = misc_register(&smi_misc);
	if (ret)
		goto err_m4u;

	pr_info("mt6592_vcodec: ready (VDEC virq=%d, M4U PT=%pad, 1 GiB MVA)\n",
		vdec_irq, &m4u_pt_pa);
	return 0;

err_m4u:
	misc_deregister(&m4u_misc);
err_devmap:
	misc_deregister(&devmap_misc);
err_vcodec:
	misc_deregister(&vcodec_misc);
err_irq:
	free_irq(vdec_irq, NULL);
err_prot:
	for (port = M4U_PORT_VDEC_FIRST; port <= M4U_PORT_VDEC_LAST; port++)
		m4u_set_port_virtual(port, false, 1, 0);
	m4u_tlb_inv_all();
	dma_free_coherent(&vcodec_pdev->dev, PAGE_SIZE, m4u_protect_va, m4u_protect_pa);
err_pt:
	dma_free_coherent(&vcodec_pdev->dev, M4U_PT_BYTES, m4u_pt_va, m4u_pt_pa);
err_unmap:
	if (hw_code_base)
		iounmap(hw_code_base);
	if (vdec_base)
		iounmap(vdec_base);
	if (larb1_base)
		iounmap(larb1_base);
	if (vdec_gcon_base)
		iounmap(vdec_gcon_base);
	if (dispsys_base)
		iounmap(dispsys_base);
	if (m4u_base)
		iounmap(m4u_base);
	if (smi_ao_base)
		iounmap(smi_ao_base);
	if (spm_base)
		iounmap(spm_base);
	if (infra_base)
		iounmap(infra_base);
	if (topck_base)
		iounmap(topck_base);
	platform_device_unregister(vcodec_pdev);
	return ret;
}

static void __exit mt6592_vcodec_exit(void)
{
	int port;

	misc_deregister(&smi_misc);
	misc_deregister(&m4u_misc);
	misc_deregister(&devmap_misc);
	misc_deregister(&vcodec_misc);

	if (vdec_irq >= 0) {
		if (vdec_irq_enabled)
			disable_irq(vdec_irq);
		free_irq(vdec_irq, NULL);
	}
	vdec_power_off();

	m4u_release(NULL, NULL);
	vcodec_free_nc_for_file(NULL);

	for (port = M4U_PORT_VDEC_FIRST; port <= M4U_PORT_VDEC_LAST; port++)
		m4u_set_port_virtual(port, false, 1, 0);

	dma_free_coherent(&vcodec_pdev->dev, PAGE_SIZE, m4u_protect_va, m4u_protect_pa);
	dma_free_coherent(&vcodec_pdev->dev, M4U_PT_BYTES, m4u_pt_va, m4u_pt_pa);

	iounmap(hw_code_base);
	iounmap(vdec_base);
	iounmap(larb1_base);
	iounmap(vdec_gcon_base);
	iounmap(dispsys_base);
	iounmap(m4u_base);
	iounmap(smi_ao_base);
	iounmap(spm_base);
	iounmap(infra_base);
	iounmap(topck_base);
	platform_device_unregister(vcodec_pdev);
}

module_init(mt6592_vcodec_init);
module_exit(mt6592_vcodec_exit);

MODULE_DESCRIPTION("MT6592 Hardware Video Decoder (VDEC + M4U + SMI) for Linux 6.18");
MODULE_LICENSE("GPL");
