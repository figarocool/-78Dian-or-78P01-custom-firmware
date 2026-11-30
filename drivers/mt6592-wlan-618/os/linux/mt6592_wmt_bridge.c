// SPDX-License-Identifier: GPL-2.0
/*
 * mt6592_wmt_bridge.c - Minimal WMT / CONNSYS bridge for MT6592 wlan_mt on Linux 6.18
 * Connects MediaTek's wlan_mt driver to mt6592_platform_subsys.c (PMIC LDOs + SPM + EMI).
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/delay.h>
#include "gl_os.h"
#include "gl_rst.h"

static MTK_WCN_WMT_WLAN_CB_INFO g_wmt_wlan_cb;
static int g_wmt_wlan_registered;

INT32 mtk_wcn_wmt_wlan_reg(P_MTK_WCN_WMT_WLAN_CB_INFO pWmtWlanCbInfo)
{
	if (!pWmtWlanCbInfo)
		return -EINVAL;

	g_wmt_wlan_cb = *pWmtWlanCbInfo;
	g_wmt_wlan_registered = 1;

	/* Power on MT6592 CONNSYS hardware (VCN18/VCN28/VCN33 + SPM_CONN_PWR_CON) */
	mt6592_connsys_power_on();
	msleep(10);

	pr_info("mt6592-wlan: WMT bridge registered (chip_id=0x%04x, emi=0x%08x), probing WLAN...\n",
		mt6592_connsys_get_chip_id(),
		(u32)mt6592_connsys_get_emi_phys());

	if (g_wmt_wlan_cb.wlan_probe_cb) {
		INT32 ret = g_wmt_wlan_cb.wlan_probe_cb();
		pr_info("mt6592-wlan: wlan_probe_cb returned %d\n", ret);
		return ret;
	}
	return 0;
}

INT32 mtk_wcn_wmt_wlan_unreg(VOID)
{
	if (g_wmt_wlan_registered && g_wmt_wlan_cb.wlan_remove_cb)
		g_wmt_wlan_cb.wlan_remove_cb();
	memset(&g_wmt_wlan_cb, 0, sizeof(g_wmt_wlan_cb));
	g_wmt_wlan_registered = 0;
	return 0;
}

BOOLEAN mtk_wcn_wmt_assert(void)
{
	pr_warn("mt6592-wlan: mtk_wcn_wmt_assert() triggered\n");
	return TRUE;
}

int mtk_wcn_wmt_hwver_get(VOID)
{
	return 0; /* WMTHWVER_E1 */
}

INT32 mtk_wcn_wmt_msgcb_reg(ENUM_WMTDRV_TYPE_T eType, PF_WMT_CB pFunc)
{
	(void)eType;
	(void)pFunc;
	return 0;
}

INT32 mtk_wcn_wmt_msgcb_unreg(ENUM_WMTDRV_TYPE_T eType)
{
	(void)eType;
	return 0;
}

/* PMIC VCN33 WIFI LDO is already controlled by mt6592_connsys_power_on() */
void upmu_set_vcn33_on_ctrl_wifi(unsigned int val)
{
	(void)val;
}

/* WMT debug/p2p callback registration shims */
void register_set_dbg_level_handler(void *fn) { (void)fn; }
void register_set_p2p_mode_handler(void *fn) { (void)fn; }

/* WEXT legacy ioctl shims (modern Linux 6.18 uses cfg80211/nl80211) */
int wext_support_ioctl(struct net_device *prDev, struct ifreq *prIfReq, int i4Cmd)
{
	(void)prDev; (void)prIfReq; (void)i4Cmd;
	return -EOPNOTSUPP;
}

int priv_support_ioctl(struct net_device *prDev, struct ifreq *prReq, int i4Cmd)
{
	(void)prDev; (void)prReq; (void)i4Cmd;
	return -EOPNOTSUPP;
}

int wext_get_priv(struct net_device *prNetDev, struct ifreq *prIfReq)
{
	(void)prNetDev; (void)prIfReq;
	return -EOPNOTSUPP;
}

void wext_indicate_wext_event(P_GLUE_INFO_T prGlueInfo, unsigned int u4Cmd,
			      unsigned char *pucData, unsigned int u4DataLen)
{
	(void)prGlueInfo; (void)u4Cmd; (void)pucData; (void)u4DataLen;
}

BOOLEAN wextSrchDesiredWPSIE(PUINT_8 pucIEStart, INT_32 i4TotalIeLen,
			     UINT_8 ucDesiredElemId, PUINT_8 *ppucDesiredIE)
{
	(void)pucIEStart; (void)i4TotalIeLen; (void)ucDesiredElemId;
	if (ppucDesiredIE)
		*ppucDesiredIE = NULL;
	return FALSE;
}
