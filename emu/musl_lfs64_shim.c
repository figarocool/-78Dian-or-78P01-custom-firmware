/* The prebuilt ffmpeg in ppsspp/ffmpeg/linux/armv7 is built against glibc and
 * calls the LFS64 aliases; musl >= 1.2.4 dropped them (off_t is already 64-bit). */
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
FILE *fopen64(const char *p, const char *m) { return fopen(p, m); }
int open64(const char *p, int f, ...) {
	va_list ap; va_start(ap, f); int mode = va_arg(ap, int); va_end(ap);
	return open(p, f, mode);
}
int fcntl64(int fd, int cmd, ...) {
	va_list ap; va_start(ap, cmd); long arg = va_arg(ap, long); va_end(ap);
	return fcntl(fd, cmd, arg);
}
