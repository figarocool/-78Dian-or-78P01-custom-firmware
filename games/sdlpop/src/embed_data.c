/*
 * embed_data.c - dati di gioco dentro l'eseguibile.
 *
 * La XMB copia solo i byte dell'ELF in /tmp/run.elf, quindi tutto quello che
 * sta dopo l'ELF andrebbe perso.  Il blob e' percio' dentro la sezione .rodata
 * (vedi mkembed.py) e al primo avvio viene estratto in una cartella scrivibile.
 * Da quel momento il gioco legge i file veri dal disco: nessun file da
 * installare a mano, un solo PBPX.
 */

#include "psp_platform.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

extern const unsigned char prince_embed_start[];
extern const unsigned char prince_embed_end[];

#define EMBED_MAGIC "PDPDATA1"
#define MARKER_NAME ".embed-version"
#define MAX_PATH_LEN 512

static uint32_t rd32(const unsigned char *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
	       ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int is_dir(const char *path)
{
	struct stat st;
	return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

/* mkdir -p, ignorando EEXIST. */
static int mkdir_p(const char *path)
{
	char tmp[MAX_PATH_LEN];
	size_t n = strlen(path);
	if (n == 0 || n >= sizeof(tmp)) return -1;
	memcpy(tmp, path, n + 1);
	if (tmp[n - 1] == '/') tmp[n - 1] = 0;
	for (char *p = tmp + 1; *p; ++p) {
		if (*p != '/') continue;
		*p = 0;
		if (mkdir(tmp, 0777) != 0 && errno != EEXIST) return -1;
		*p = '/';
	}
	if (mkdir(tmp, 0777) != 0 && errno != EEXIST) return -1;
	return 0;
}

static int marker_matches(const char *dir, uint32_t version)
{
	char path[MAX_PATH_LEN];
	snprintf(path, sizeof(path), "%s/%s", dir, MARKER_NAME);
	FILE *f = fopen(path, "r");
	if (!f) return 0;
	unsigned v = 0;
	int ok = fscanf(f, "%x", &v) == 1;
	fclose(f);
	return ok && v == version;
}

static int write_marker(const char *dir, uint32_t version)
{
	char path[MAX_PATH_LEN];
	snprintf(path, sizeof(path), "%s/%s", dir, MARKER_NAME);
	FILE *f = fopen(path, "wb");
	if (!f) return -1;
	int rc = fprintf(f, "%08x\n", version) > 0 ? 0 : -1;
	if (fclose(f) != 0) rc = -1;
	return rc;
}

static int write_file(const char *path, const unsigned char *data, size_t size, unsigned mode)
{
	FILE *f = fopen(path, "wb");
	if (!f) return -1;
	size_t done = fwrite(data, 1, size, f);
	int rc = (done == size) ? 0 : -1;
	if (fclose(f) != 0) rc = -1;
	if (rc == 0) chmod(path, (mode_t)(mode ? mode : 0644));
	return rc;
}

/* Crea $HOME/.SDLPoP: e' li' che SDLPoP salva i salvataggi veloci e le
 * registrazioni (locate_save_file_), cosi' restano anche dopo un riavvio. */
static void create_save_dir(void)
{
	const char *home = getenv("HOME");
	if (!home || !home[0]) return;
	char path[MAX_PATH_LEN];
	snprintf(path, sizeof(path), "%s/.SDLPoP", home);
	mkdir_p(path);
}

/*
 * Estrae il blob e restituisce la cartella che contiene "data/", oppure NULL.
 * Se il marker e' aggiornato e i dati ci sono, non tocca nulla (avvio veloce).
 */
const char *psp_embed_extract(void)
{
	static char chosen[MAX_PATH_LEN];
	static int done;
	if (done) return chosen[0] ? chosen : NULL;
	done = 1;

	const unsigned char *header = prince_embed_start;
	const unsigned char *end = prince_embed_end;
	if ((size_t)(end - header) < 16 || memcmp(header, EMBED_MAGIC, 8) != 0) {
		printf("[prince] embed: nessun blob valido\n");
		return NULL;
	}
	const uint32_t version = rd32(header + 8);
	const uint32_t count = rd32(header + 12);

	/* /persist e' la partizione utente scrivibile; /tmp e' il ripiego. */
	static const char *const candidates[] = {
		"/persist/games/prince",
		"/tmp/prince",
	};

	for (unsigned c = 0; c < sizeof(candidates) / sizeof(candidates[0]); ++c) {
		const char *dir = candidates[c];
		char probe[MAX_PATH_LEN];
		snprintf(probe, sizeof(probe), "%s/data", dir);
		if (mkdir_p(dir) != 0) continue;

		if (marker_matches(dir, version) && is_dir(probe)) {
			printf("[prince] embed: dati gia' presenti in %s (v%08x)\n", dir, version);
			snprintf(chosen, sizeof(chosen), "%s", dir);
			create_save_dir();
			return chosen;
		}

		printf("[prince] embed: estrazione in %s (v%08x, %u file)\n", dir, version, count);
		const unsigned char *p = header + 16;
		int failed = 0;
		for (uint32_t i = 0; i < count && !failed; ++i) {
			if ((size_t)(end - p) < 12) { failed = 1; break; }
			uint32_t name_len = rd32(p);
			uint32_t mode = rd32(p + 4);
			uint32_t size = rd32(p + 8);
			p += 12;
			if (name_len == 0 || name_len > 200 || (size_t)(end - p) < (size_t)name_len + size) {
				failed = 1;
				break;
			}
			char name[256];
			memcpy(name, p, name_len);
			name[name_len] = 0;
			p += name_len;
			const unsigned char *data = p;
			p += size;

			/* Solo percorsi relativi e senza "..". */
			if (name[0] == '/' || strstr(name, "..")) { failed = 1; break; }

			char full[MAX_PATH_LEN];
			if (snprintf(full, sizeof(full), "%s/%s", dir, name) >= (int)sizeof(full)) {
				failed = 1;
				break;
			}

			/* Directory intermedie (es. data/IBM_SND1). */
			char parent[MAX_PATH_LEN];
			snprintf(parent, sizeof(parent), "%s", full);
			char *slash = strrchr(parent, '/');
			if (slash) {
				*slash = 0;
				if (mkdir_p(parent) != 0) { failed = 1; break; }
			}

			/* controls.conf / SDLPoP.ini: non sovrascrivere le modifiche
			 * dell'utente, ne' al primo avvio ne' dopo un aggiornamento. */
			int user_file = strcmp(name, "controls.conf") == 0 ||
			                strcmp(name, "SDLPoP.ini") == 0;
			if (user_file && access(full, F_OK) == 0) continue;

			if (write_file(full, data, size, mode) != 0) {
				printf("[prince] embed: scrittura fallita %s: %s\n", full, strerror(errno));
				failed = 1;
			}
		}

		if (failed) {
			printf("[prince] embed: estrazione incompleta in %s\n", dir);
			continue;
		}
		if (write_marker(dir, version) != 0) {
			printf("[prince] embed: marker non scrivibile in %s\n", dir);
			continue;
		}
		snprintf(chosen, sizeof(chosen), "%s", dir);
		create_save_dir();
		printf("[prince] embed: pronto %s\n", chosen);
		return chosen;
	}

	printf("[prince] embed: nessuna cartella scrivibile, uso i percorsi di ripiego\n");
	return NULL;
}
