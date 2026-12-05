/* Start MediaTek's Android mnld with the control socket normally supplied by
 * Android init's `socket mnld stream ...` service declaration. */
#define _GNU_SOURCE
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <fcntl.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(void)
{
	struct sockaddr_un addr = { .sun_family = AF_UNIX };
	char fd_text[40];
	char path_env[] = "PATH=/system/bin:/system/xbin:/bin:/sbin";
	char ld_env[] = "LD_LIBRARY_PATH=/system/lib";
	char root_env[] = "ANDROID_ROOT=/system";
	char data_env[] = "ANDROID_DATA=/data";
	int fd;
	char *const argv[] = { "/system/xbin/mnld", NULL };

	if (mkdir("/dev/socket", 0755) < 0 && access("/dev/socket", F_OK) < 0)
		return 1;
	if (access("/dev/socket/mnld", F_OK) == 0)
		return 0;

	fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0)
		return 2;
	strncpy(addr.sun_path, "/dev/socket/mnld", sizeof(addr.sun_path) - 1);
	if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
		close(fd);
		return 3;
	}
	/* Android init passes mnld a listening socket through
	 * ANDROID_SOCKET_mnld; mnld accepts HAL connections on this fd. */
	if (listen(fd, 4) < 0) {
		unlink(addr.sun_path);
		close(fd);
		return 4;
	}
	chmod(addr.sun_path, 0660);
	if (fcntl(fd, F_SETFD, 0) < 0) {
		unlink(addr.sun_path);
		close(fd);
		return 5;
	}
	snprintf(fd_text, sizeof(fd_text), "ANDROID_SOCKET_mnld=%d", fd);
	/* execve needs a mutable environment vector so the inherited socket number
	 * can be substituted without introducing an Android init dependency. */
	{
		char *env[6];
		env[0] = path_env;
		env[1] = ld_env;
		env[2] = root_env;
		env[3] = data_env;
		env[4] = fd_text;
		env[5] = NULL;
		execve(argv[0], argv, env);
	}
	/* Keep a useful failure reason in /tmp/mnld.log if exec fails. */
	dprintf(STDERR_FILENO, "gps_mnld_socket: exec mnld failed: errno=%d\n", errno);
	unlink(addr.sun_path);
	close(fd);
	return 6;
}
