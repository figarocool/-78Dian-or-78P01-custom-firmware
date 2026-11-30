/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Linux 6.18.37 compatibility header for MT6592 CONNSYS wlan_mt driver
 * (MUCH Snail 78P01 - PSP Phone OS)
 */
#ifndef _MT6592_618_COMPAT_H_
#define _MT6592_618_COMPAT_H_

#include <linux/version.h>
#include <linux/types.h>
#include <linux/kernel.h>
#include <linux/string.h>
#include <linux/ktime.h>
#include <linux/time64.h>
#include <linux/timer.h>
#include <linux/netdevice.h>
#include <linux/etherdevice.h>
#include <linux/uaccess.h>
#include <linux/io.h>
#include <linux/sched.h>
#include <linux/sched/signal.h>
#include <linux/sched/task.h>
#include <linux/sched/types.h>
#include <linux/vmalloc.h>
#include <linux/slab.h>
#include <linux/irq.h>
#include <linux/interrupt.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/of_address.h>

/* Force-disable legacy Android / unused MTK features */
#ifdef CONFIG_HAS_EARLYSUSPEND
#undef CONFIG_HAS_EARLYSUSPEND
#endif
#ifdef CONFIG_ANDROID
#undef CONFIG_ANDROID
#endif
#ifdef CONFIG_WIRELESS_EXT
#undef CONFIG_WIRELESS_EXT
#endif

/* Compat timeval for legacy MTK structs */
#ifndef _MTK_COMPAT_TIMEVAL_DEFINED
#define _MTK_COMPAT_TIMEVAL_DEFINED
struct mtk_timeval {
	long tv_sec;
	long tv_usec;
};
#define timeval mtk_timeval
static inline void do_gettimeofday(struct mtk_timeval *tv)
{
	struct timespec64 ts;
	ktime_get_real_ts64(&ts);
	tv->tv_sec = (long)ts.tv_sec;
	tv->tv_usec = (long)(ts.tv_nsec / 1000);
}
#endif

/* strnicmp -> strncasecmp in modern kernels */
#ifndef strnicmp
#define strnicmp strncasecmp
#endif

/* MT6592 clock manager & PMIC shims (handled by mt6592_platform_subsys) */
#ifndef MT_CG_PERI_APDMA
#define MT_CG_PERI_APDMA 0
#endif
#ifndef MT_CG_PERI_AP_DMA
#define MT_CG_PERI_AP_DMA 0
#endif
static inline int enable_clock(int id, char *name)
{
	(void)id; (void)name;
	return 0;
}
static inline int disable_clock(int id, char *name)
{
	(void)id; (void)name;
	return 0;
}
#ifndef MT6323_POWER_LDO_VCN33_WIFI
#define MT6323_POWER_LDO_VCN33_WIFI 0
#define VOL_3300 3300
#endif
static inline int hwPowerOn(int powerId, int powerVolt, char *mode_name)
{
	(void)powerId; (void)powerVolt; (void)mode_name;
	return 1;
}
static inline int hwPowerDown(int powerId, char *mode_name)
{
	(void)powerId; (void)mode_name;
	return 1;
}

#ifndef ASSERT_BREAK
#define ASSERT_BREAK(_exp) do { if (!(_exp)) break; } while (0)
#endif

/* cfg80211 modern enum aliases */
#ifndef IEEE80211_BAND_2GHZ
#define IEEE80211_BAND_2GHZ NL80211_BAND_2GHZ
#endif
#ifndef IEEE80211_BAND_5GHZ
#define IEEE80211_BAND_5GHZ NL80211_BAND_5GHZ
#endif
#ifndef IEEE80211_NUM_BANDS
#define IEEE80211_NUM_BANDS NUM_NL80211_BANDS
#endif
#ifndef STATION_INFO_TX_BITRATE
#define STATION_INFO_TX_BITRATE BIT_ULL(NL80211_STA_INFO_TX_BITRATE)
#define STATION_INFO_SIGNAL     BIT_ULL(NL80211_STA_INFO_SIGNAL)
#define STATION_INFO_TX_PACKETS BIT_ULL(NL80211_STA_INFO_TX_PACKETS)
#define STATION_INFO_TX_FAILED  BIT_ULL(NL80211_STA_INFO_TX_FAILED)
#define STATION_INFO_RX_PACKETS BIT_ULL(NL80211_STA_INFO_RX_PACKETS)
#define STATION_INFO_INACTIVE_TIME BIT_ULL(NL80211_STA_INFO_INACTIVE_TIME)
#endif
#ifndef netif_rx_ni
#define netif_rx_ni(skb) netif_rx(skb)
#endif
#ifndef del_timer_sync
#define del_timer_sync timer_delete_sync
#endif

/* MT6592 CONNSYS exports from drivers/misc/mt6592_platform_subsys.c */
extern void mt6592_connsys_power_on(void);
extern u32 mt6592_connsys_get_chip_id(void);
extern phys_addr_t mt6592_connsys_get_emi_phys(void);

#endif /* _MT6592_618_COMPAT_H_ */
