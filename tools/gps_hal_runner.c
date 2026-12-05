/* Tiny Android Bionic client for the stock 78P01 GPS HAL. The callbacks send
 * NMEA sentences to a FIFO consumed by the PSP Phone XMB. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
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
	int (*close)(hw_device_t *);
	uint32_t reserved[12];
};

typedef struct {
	size_t size;
	void *location_cb;
	void *status_cb;
	void *sv_status_cb;
	void (*nmea_cb)(int64_t, const char *, int);
	void *set_capabilities_cb;
	void *acquire_wakelock_cb;
	void *release_wakelock_cb;
	pthread_t (*create_thread_cb)(const char *, void (*)(void *), void *);
	void *request_utc_time_cb;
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

static void stop_signal(int sig)
{
	(void)sig;
	stopping = 1;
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
	if (fifo_fd < 0)
		fifo_fd = open("/tmp/psp-gps-nmea", O_WRONLY | O_NONBLOCK);
	if (fifo_fd < 0)
		return;
	(void)write(fifo_fd, sentence, (size_t)length);
}

int main(void)
{
	void *handle;
	hw_module_t *module;
	GpsDevice *device = NULL;
	const GpsInterface *gps;
	GpsCallbacks callbacks = {
		.size = sizeof(GpsCallbacks),
		.nmea_cb = gps_nmea,
		.create_thread_cb = gps_create_thread,
	};
	struct sigaction stop_action = {0};
	int rc;

	/* The stock Android 4.4 Bionic libc exports sigaction, not signal(). */
	stop_action.sa_handler = stop_signal;
	(void)sigaction(SIGTERM, &stop_action, NULL);
	(void)sigaction(SIGINT, &stop_action, NULL);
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
	if (gps->set_position_mode)
		(void)gps->set_position_mode(0 /* standalone */, 0 /* periodic */, 1000, 0, 0);
	rc = gps->start();
	if (rc) {
		fprintf(stderr, "gps HAL start failed: %d\n", rc);
		return 16;
	}

	while (!stopping)
		usleep(200000);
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
