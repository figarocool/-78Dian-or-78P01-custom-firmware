/*
SDLPoP, a port/conversion of the DOS game Prince of Persia.
Copyright (C) 2013-2025  Dávid Nagy

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <https://www.gnu.org/licenses/>.

The authors of this program may be contacted at https://forum.princed.org
*/

#include "common.h"


#ifdef __amigaos4__
static const char version[] = "\0$VER: SDLPoP " SDLPOP_VERSION " (" __AMIGADATE__ ")";
static const char stack[] = "$STACK:200000";
#endif

#ifdef __PSP__
#include <psppower.h>
#endif

#ifdef PSPPHONE
#include <stdio.h>
#include <unistd.h>
#include "psp_platform.h"
/* When launched by the XMB there is no terminal to read messages from, so
 * send stdout/stderr to a file.  PRINCE_LOG overrides the path. */
static void psp_log_to_file(void)
{
	const char *log = getenv("PRINCE_LOG");
	if (!log || !log[0]) log = "/persist/prince.log";
	FILE *f = fopen(log, "w");
	if (!f) return;
	setvbuf(stdout, NULL, _IOLBF, 0);
	setvbuf(stderr, NULL, _IONBF, 0);
	dup2(fileno(f), STDOUT_FILENO);
	dup2(fileno(f), STDERR_FILENO);
	fclose(f);
}
#endif

int main(int argc, char *argv[])
{
	#ifdef __PSP__
	scePowerSetClockFrequency(333,333,166);
	#endif
	g_argc = argc;
	g_argv = argv;
#ifdef PSPPHONE
	psp_log_to_file();
	printf("[prince] start: argv[0]=%s\n", argc > 0 ? argv[0] : "?");
	printf("[prince] data root: %s\n", psp_data_root() ? psp_data_root() : "(non trovata)");
#endif
	pop_main();
	return 0;
}

