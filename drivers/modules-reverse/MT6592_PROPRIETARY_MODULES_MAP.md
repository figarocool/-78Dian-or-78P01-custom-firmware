# Mappa Completa Moduli Proprietari MUCH Snail 78P01 -> Linux 6.18.37 Open-Source

| Modulo Android 4.2 (Linux 3.4) | Hardware | Sostituto Linux 6.18.37 | Stato |
|---|---|---|---|
| `mali.ko` | ARM Mali-450 MP4 (`0x13040000`, 11 IRQ SPI 202..212) | **`CONFIG_DRM_LIMA=y`** + `gpu@13040000` DTS + `SPM MFG` in `mt6592_platform_subsys.c` | **Attivo in kernel 6.18** |
| `exfat_core.ko` + `exfat_fs.ko` | Filesystem exFAT | **`CONFIG_EXFAT_FS=y`** (mainline) | **Attivo in kernel 6.18** |
| `ntfs.ko` | Filesystem NTFS | **`CONFIG_NTFS3_FS=y`** (mainline) | **Attivo in kernel 6.18** |
| `cifs.ko` | SMB/CIFS | Mainline `CONFIG_CIFS` (attivabile) | Mainline pronto |
| `hid-logitech-dj.ko` | USB HID | Mainline `CONFIG_HID_GENERIC=y` | **Attivo in kernel 6.18** |
| `ccci_plat.ko` + `ccci.ko` | Modem MD1 (`AP_CCIF0 0x1020A000`, `MD_CCIF0 0x1020B000`, IRQ 164) | **`mt6592_platform_subsys.c`** (`/dev/mt6592_ccci` mailbox + power domain) | **Driver base 6.18 integrato** (manca firmware loader + protocollo AT/RIL completo) |
| `mtk_wmt_detect.ko` + `mtk_stp_wmt_soc.ko` + `mtk_wmt_wifi_soc.ko` + `wlan_mtk_connsys_mt6592.ko` + `bt`/`gps`/`fm` | MT6592 CONNSYS (`SPM_CONN 0x10006280`, `0x18070000`, `WIFI_RAM_CODE`) | **`mt6592_platform_subsys.c`** (`/dev/mt6592_connsys` power + chip ID) + `cfg80211`/`mac80211` + `usb0` IPv4/IPv6 | **Driver base 6.18 integrato** (protocollo 802.11n proprietario MTK WMT/HIF ~1.2 MB da completare) |
