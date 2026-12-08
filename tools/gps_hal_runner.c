/* Tiny Android Bionic client for the stock 78P01 GPS HAL. The callbacks send
 * NMEA sentences to a FIFO consumed by the PSP Phone XMB. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <pthread.h>
#include <signal.h>
#include <sys/ucontext.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct hw_module_t hw_module_t;
typedef struct hw_device_t hw_device_t;
typedef struct {
	int (*open)(const hw_module_t *, const char *, hw_device_t **);
} hw_module_methods_t;

struct hw_module_t {
	uint32_t tag;
	uint16_t module_api_version;
	uint16_t hal_api_version;
	const char *id;
	const char *name;
	const char *author;
	hw_module_methods_t *methods;
	void *dso;
	uint32_t reserved[25];
};

struct hw_device_t {
	uint32_t tag;
	uint32_t version;
	hw_module_t *module;
	uint32_t reserved[12];
	int (*close)(hw_device_t *);
};

typedef struct {
	size_t size;
	void (*location_cb)(const void *);
	void (*status_cb)(const void *);
	void (*sv_status_cb)(const void *);
	void (*nmea_cb)(int64_t, const char *, int);
	void (*test_cb)(const void *); /* MediaTek factory test extension. */
	void (*set_capabilities_cb)(uint32_t);
	void (*acquire_wakelock_cb)(void);
	void (*release_wakelock_cb)(void);
	pthread_t (*create_thread_cb)(const char *, void (*)(void *), void *);
	void (*request_utc_time_cb)(void);
} GpsCallbacks;

typedef struct {
	size_t size;
	int (*init)(GpsCallbacks *);
	int (*start)(void);
	int (*stop)(void);
	void (*cleanup)(void);
	int (*inject_time)(int64_t, int64_t, int);
	int (*inject_location)(double, double, float);
	void (*delete_aiding_data)(uint16_t);
	int (*set_position_mode)(uint16_t, uint16_t, uint32_t, uint32_t, uint32_t);
	const void *(*get_extension)(const char *);
} GpsInterface;

/* Android 4.2 gps.h: the XTRA callbacks have no size field. */
typedef struct {
	void (*download_request_cb)(void);
	pthread_t (*create_thread_cb)(const char *, void (*)(void *), void *);
} GpsXtraCallbacks;

typedef struct {
	size_t size;
	int (*init)(GpsXtraCallbacks *);
	int (*inject_xtra_data)(char *, int);
} GpsXtraInterface;

typedef struct {
	hw_device_t common;
	const GpsInterface *(*get_gps_interface)(void *);
} GpsDevice;

struct thread_start {
	void (*fn)(void *);
	void *arg;
};

static volatile sig_atomic_t stopping;
static int fifo_fd = -1;
static volatile int callback_counts[4]; /* location, sv, status, nmea */

static void stop_signal(int sig)
{
	(void)sig;
	stopping = 1;
}

/* The stock HAL fails silently. Report where a crash happened so it can be
 * matched against /proc/<pid>/maps and the HAL disassembly. */
static void crash_signal(int sig, siginfo_t *info, void *opaque)
{
	ucontext_t *uc = opaque;
	char line[160];
	int fd, n;

	n = snprintf(line, sizeof(line), "gps_hal_runner: signal %d addr=%p pc=%08lx lr=%08lx\n",
		     sig, info ? info->si_addr : NULL,
		     (unsigned long)uc->uc_mcontext.arm_pc, (unsigned long)uc->uc_mcontext.arm_lr);
	(void)write(STDERR_FILENO, line, (size_t)n);
	fd = open("/proc/self/maps", O_RDONLY);
	if (fd >= 0) {
		char buf[512];
		ssize_t got;
		while ((got = read(fd, buf, sizeof(buf))) > 0)
			(void)write(STDERR_FILENO, buf, (size_t)got);
		close(fd);
	}
	_exit(128 + sig);
}

static void *thread_trampoline(void *opaque)
{
	struct thread_start *start = opaque;
	void (*fn)(void *) = start->fn;
	void *arg = start->arg;
	free(start);
	fn(arg);
	return NULL;
}

static pthread_t gps_create_thread(const char *name, void (*fn)(void *), void *arg)
{
	pthread_t thread;
	struct thread_start *start = malloc(sizeof(*start));
	if (!start)
		return (pthread_t)0;
	start->fn = fn;
	start->arg = arg;
	if (pthread_create(&thread, NULL, thread_trampoline, start) != 0) {
		free(start);
		return (pthread_t)0;
	}
	if (name)
		pthread_setname_np(thread, name);
	pthread_detach(thread);
	return thread;
}

static void gps_nmea(int64_t timestamp, const char *sentence, int length)
{
	(void)timestamp;
	if (!sentence || length <= 0)
		return;
	__atomic_fetch_add(&callback_counts[3], 1, __ATOMIC_RELAXED);
	if (fifo_fd < 0)
		fifo_fd = open("/tmp/psp-gps-nmea", O_WRONLY | O_NONBLOCK);
	if (fifo_fd < 0)
		return;
	(void)write(fifo_fd, sentence, (size_t)length);
}

/* This client consumes NMEA. The stock HAL also calls framework
 * callbacks during startup, even before a satellite fix is available. */
static void count_location(const void *report) { (void)report; callback_counts[0]++; }
static void count_sv_status(const void *report) { (void)report; callback_counts[1]++; }
static void report_status(const void *report)
{
	/* GpsStatus: size_t size; uint16_t status (1 begin, 2 end, 3 on, 4 off). */
	const struct { size_t size; uint16_t status; } *st = report;
	callback_counts[2]++;
	if (st)
		fprintf(stderr, "gps HAL status=%u\n", st->status);
}
static void ignore_capabilities(uint32_t flags) { (void)flags; }
static void ignore_notification(void) {}

/* The HAL asks from its own thread and retains the injection buffer while
 * its EPO worker copies it to /data/misc. Keep it alive until shutdown. */
#define EPO_SET_BYTES (32 * 72)
#define EPO_MAX_BYTES (120 * EPO_SET_BYTES)
static unsigned char epo_data[EPO_MAX_BYTES + 1];
static int epo_requested;
static pid_t epo_child;
static int epo_fd = -1;
static off_t epo_size;
static unsigned epo_check_at;

static void xtra_download_request(void)
{
	__atomic_store_n(&epo_requested, 1, __ATOMIC_RELAXED);
}

static int start_epo_download(void)
{
	char path[] = "/tmp/gps-epo-XXXXXX";
	epo_fd = mkstemp(path);
	if (epo_fd < 0)
		return -1;
	unlink(path);
	epo_child = fork();
	if (epo_child == 0) {
		char *const argv[] = { "/system/bin/curl", "--fail", "--silent", "--show-error",
			"--cacert", "/system/etc/ca-certificates.crt", "--connect-timeout", "5",
			"--max-time", "25", "--max-filesize", "276480",
			"https://epodownload.mediatek.com/EPO.DAT", NULL };
		char *const env[] = { "LD_LIBRARY_PATH=/system/lib", NULL };
		if (dup2(epo_fd, STDOUT_FILENO) >= 0)
			execve(argv[0], argv, env);
		_exit(127);
	}
	if (epo_child < 0) {
		close(epo_fd);
		epo_fd = -1;
		return -1;
	}
	return 0;
}

static int inject_epo(const GpsXtraInterface *xtra)
{
	struct stat st;
	if (fstat(epo_fd, &st) || st.st_size <= 0 || st.st_size > EPO_MAX_BYTES ||
	    st.st_size % EPO_SET_BYTES || pread(epo_fd, epo_data, st.st_size, 0) != st.st_size)
		return -1;
	unsigned first = 0;
	for (int pos = 0; pos < st.st_size; pos += 72) {
		unsigned char *rec = epo_data + pos;
		unsigned hour = rec[0] | (rec[1] << 8) | (rec[2] << 16);
		if (!pos)
			first = hour;
		if (hour != first + 6u * (pos / EPO_SET_BYTES) ||
		    (rec[3] && rec[3] != 1 + (pos / 72) % 32))
			return -1;
	}
	int64_t start = 315964800LL + first * 3600LL;
	time_t now = time(NULL);
	if (now < start || now >= start + (st.st_size / EPO_SET_BYTES) * 21600LL)
		return -1;
	epo_size = st.st_size;
	return xtra->inject_xtra_data((char *)epo_data, st.st_size);
}

static void poll_epo(const GpsXtraInterface *xtra, unsigned tick)
{
	static unsigned retry_at;
	static int delivered;
	/* mnld must have finished starting its engine before it can apply EPO. */
	if (!__atomic_load_n(&callback_counts[3], __ATOMIC_RELAXED) ||
	    !xtra || !xtra->inject_xtra_data || delivered ||
	    !__atomic_load_n(&epo_requested, __ATOMIC_RELAXED))
		return;
	if (epo_fd < 0) {
		if (tick >= retry_at) {
			retry_at = tick + 1500; /* Network may become available later. */
			if (start_epo_download() < 0)
				fprintf(stderr, "GPS EPO: cannot start downloader\n");
		}
		return;
	}
	int status;
	pid_t done = waitpid(epo_child, &status, WNOHANG);
	if (!done || (done < 0 && errno == EINTR))
		return;
	delivered = done > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0 &&
		inject_epo(xtra) == 0;
	fprintf(stderr, "GPS EPO: %s\n", delivered ? "accepted by HAL" : "download or validation failed");
	if (delivered)
		epo_check_at = tick + 10;
	close(epo_fd);
	epo_fd = -1;
	epo_child = 0;
}

int main(void)
{
	void *handle;
	hw_module_t *module;
	GpsDevice *device = NULL;
	const GpsInterface *gps;
	const GpsXtraInterface *xtra = NULL;
	GpsCallbacks callbacks = {
		.size = sizeof(GpsCallbacks),
		.location_cb = count_location,
		.status_cb = report_status,
		.sv_status_cb = count_sv_status,
		.set_capabilities_cb = ignore_capabilities,
		.acquire_wakelock_cb = ignore_notification,
		.release_wakelock_cb = ignore_notification,
		.request_utc_time_cb = ignore_notification,
		.nmea_cb = gps_nmea,
		.create_thread_cb = gps_create_thread,
	};
	struct sigaction stop_action = {0};
	int rc;

	/* The stock Android 4.4 Bionic libc exports sigaction, not signal(). */
	stop_action.sa_handler = stop_signal;
	(void)sigaction(SIGTERM, &stop_action, NULL);
	(void)sigaction(SIGINT, &stop_action, NULL);
	{
		struct sigaction crash_action = {0};
		crash_action.sa_sigaction = crash_signal;
		crash_action.sa_flags = SA_SIGINFO;
		(void)sigaction(SIGSEGV, &crash_action, NULL);
		(void)sigaction(SIGBUS, &crash_action, NULL);
		(void)sigaction(SIGILL, &crash_action, NULL);
	}
	/* The UI opens the read side before launching us, so the writer won't block. */
	for (int i = 0; i < 50 && fifo_fd < 0; ++i) {
		fifo_fd = open("/tmp/psp-gps-nmea", O_WRONLY | O_NONBLOCK);
		if (fifo_fd < 0)
			usleep(100000);
	}
	if (fifo_fd < 0)
		return 10;

	handle = dlopen("/system/lib/hw/gps.default.so", RTLD_NOW);
	if (!handle) {
		fprintf(stderr, "gps HAL dlopen failed: %s\n", dlerror());
		return 11;
	}
	module = (hw_module_t *)dlsym(handle, "HMI");
	if (!module || !module->methods || !module->methods->open)
		return 12;
	rc = module->methods->open(module, "gps", (hw_device_t **)&device);
	if (rc || !device || !device->get_gps_interface)
		return 13;
	gps = device->get_gps_interface(device);
	if (!gps || !gps->init || !gps->start)
		return 14;
	rc = gps->init(&callbacks);
	if (rc)
		return 15;
	if (gps->get_extension) {
		static GpsXtraCallbacks xtra_callbacks = {
			.download_request_cb = xtra_download_request,
			.create_thread_cb = gps_create_thread,
		};
		xtra = gps->get_extension("gps-xtra");
		if (xtra && (!xtra->init || xtra->init(&xtra_callbacks) != 0)) {
			xtra = NULL;
			fprintf(stderr, "gps HAL: XTRA init failed\n");
		}
	}
	if (gps->set_position_mode)
		(void)gps->set_position_mode(0 /* standalone */, 0 /* periodic */, 1000, 0, 0);
	rc = gps->start();
	if (rc) {
		fprintf(stderr, "gps HAL start failed: %d\n", rc);
		return 16;
	}

	setvbuf(stderr, NULL, _IONBF, 0);
	for (unsigned ticks = 0; !stopping; ++ticks) {
		poll_epo(xtra, ticks);
		/* This HAL can leave EPOHAL.DAT staged until the next start.
		 * Reopen a searching session once the HAL has finished writing. */
		if (epo_check_at && ticks >= epo_check_at) {
			struct stat st;
			if (!callback_counts[0] && gps->stop &&
			    stat("/data/misc/EPOHAL.DAT", &st) == 0 &&
			    st.st_size == epo_size && (st.st_mode & S_IXUSR)) {
				fprintf(stderr, "GPS EPO: activating staged orbits\n");
				if (gps->stop() || gps->start()) {
					fprintf(stderr, "GPS EPO: session restart failed\n");
					break;
				}
			}
			epo_check_at = 0;
		}
		usleep(200000);
		/* One line a minute (gps_start.sh sends it to /tmp/gps_hal.log)
		 * shows from the USB shell whether the HAL is delivering data. */
		if (ticks % 300 == 299)
			fprintf(stderr, "gps HAL callbacks location=%d sv=%d status=%d nmea=%d\n",
				callback_counts[0], callback_counts[1], callback_counts[2],
				__atomic_load_n(&callback_counts[3], __ATOMIC_RELAXED));
	}
	if (epo_child > 0) {
		kill(epo_child, SIGTERM);
		waitpid(epo_child, NULL, 0);
	}
	if (gps->stop)
		(void)gps->stop();
	if (gps->cleanup)
		gps->cleanup();
	if (device->common.close)
		(void)device->common.close((hw_device_t *)device);
	dlclose(handle);
	if (fifo_fd >= 0)
		close(fifo_fd);
	return 0;
}
