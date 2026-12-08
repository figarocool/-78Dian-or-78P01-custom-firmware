/* LD_PRELOAD shim for the stock 78P01 GPS HAL (Android 4.2.2 Bionic).
 *
 * gps.default.so's mt3326_start_daemon() sends "ctl.start mnld" and then
 * polls the Android property init.svc.mnld until it reads "running". This
 * firmware has no Android init or property service: gps_start.sh starts
 * mnld itself and checks that /dev/socket/mnld is bound before launching
 * gps_hal_runner. Without this shim the HAL never sees mnld as running and
 * mt3326_init() fails silently (it still returns 0), so no NMEA arrives.
 *
 * Only init.svc.mnld is answered. Every other property stays "not found",
 * the same result the HAL gets today without a property area. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct prop_info;

static const char mnld_name[] = "init.svc.mnld";
static const char mnld_value[] = "running";
static const int mnld_prop = 1; /* Address used only as a non-NULL handle. */

#define PROP_VALUE_MAX 92

const struct prop_info *__system_property_find(const char *name)
{
	if (name && strcmp(name, mnld_name) == 0)
		return (const struct prop_info *)&mnld_prop;
	return 0;
}

int __system_property_read(const struct prop_info *pi, char *name, char *value)
{
	if (pi != (const struct prop_info *)&mnld_prop) {
		if (value)
			value[0] = 0;
		return 0;
	}
	if (name)
		strcpy(name, mnld_name);
	if (value)
		strcpy(value, mnld_value);
	return (int)sizeof(mnld_value) - 1;
}

int __system_property_get(const char *name, char *value)
{
	const struct prop_info *pi = __system_property_find(name);

	if (!pi) {
		if (value)
			value[0] = 0;
		return 0;
	}
	return __system_property_read(pi, 0, value);
}

/* ctl.start/ctl.stop are handled by gps_start.sh and the XMB GPS toggle. */
int property_set(const char *key, const char *value)
{
	(void)key;
	(void)value;
	return 0;
}

int property_get(const char *key, char *value, const char *default_value)
{
	int len = __system_property_get(key, value);

	if (len > 0)
		return len;
	if (!value)
		return 0;
	if (default_value) {
		len = (int)strlen(default_value);
		if (len >= PROP_VALUE_MAX)
			len = PROP_VALUE_MAX - 1;
		memcpy(value, default_value, (size_t)len);
		value[len] = 0;
		return len;
	}
	value[0] = 0;
	return 0;
}

/* MediaTek xlog writes to Android's /dev/log, which this firmware does not
 * have. With PSP_GPS_XLOG=1 the stock GPS daemons and HAL log to stderr. */
struct xlog_record {
	const char *tag_str;
	const char *fmt_str;
	int prio;
};

int __xlog_buf_printf(int bufid, const struct xlog_record *rec, ...)
{
	static int enabled = -1;
	va_list ap;

	(void)bufid;
	if (enabled < 0) {
		const char *env = getenv("PSP_GPS_XLOG");
		enabled = env && env[0] == '1';
	}
	if (!enabled || !rec || !rec->fmt_str)
		return 0;
	fprintf(stderr, "[%s] ", rec->tag_str ? rec->tag_str : "xlog");
	va_start(ap, rec);
	vfprintf(stderr, rec->fmt_str, ap);
	va_end(ap);
	fputc('\n', stderr);
	return 0;
}
