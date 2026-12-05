/* Build a Navit configuration containing only maps copied to Memory Stick. */
#define _DEFAULT_SOURCE
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static int has_bin_suffix(const char *s) {
    size_t n = strlen(s);
    if (n < 4) return 0;
    const char *p = s + n - 4;
    return p[0] == '.' && (p[1] == 'b' || p[1] == 'B') &&
           (p[2] == 'i' || p[2] == 'I') && (p[3] == 'n' || p[3] == 'N');
}

static void xml_path(FILE *out, const char *path) {
    for (const unsigned char *p = (const unsigned char *)path; *p; ++p) {
        switch (*p) {
        case '&': fputs("&amp;", out); break;
        case '<': fputs("&lt;", out); break;
        case '>': fputs("&gt;", out); break;
        case '"': fputs("&quot;", out); break;
        case '\'': fputs("&apos;", out); break;
        default: fputc(*p, out); break;
        }
    }
}

static int append_maps(FILE *out, const char *directory) {
    DIR *dir = opendir(directory);
    if (!dir) return 0;
    int found = 0;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (!has_bin_suffix(entry->d_name)) continue;
        char path[512];
        int n = snprintf(path, sizeof(path), "%s/%s", directory, entry->d_name);
        if (n <= 0 || (size_t)n >= sizeof(path)) continue;
        struct stat st;
        if (stat(path, &st) || !S_ISREG(st.st_mode)) continue;
        fputs("\t\t\t<map type=\"binfile\" enabled=\"yes\" data=\"", out);
        xml_path(out, path);
        fputs("\"/>\n", out);
        ++found;
    }
    closedir(dir);
    return found;
}

int main(int argc, char **argv) {
    if (argc < 4) return 2;
    FILE *in = fopen(argv[1], "r");
    FILE *out = fopen(argv[2], "w");
    if (!in || !out) {
        if (in) fclose(in);
        if (out) fclose(out);
        return 3;
    }
    char line[2048];
    int marker = 0;
    while (fgets(line, sizeof(line), in)) {
        if (strstr(line, "<!-- PSP_OFFLINE_MAPS -->")) {
            marker = 1;
            for (int i = 3; i < argc; ++i) (void)append_maps(out, argv[i]);
        } else if (fputs(line, out) == EOF) {
            fclose(in); fclose(out); return 4;
        }
    }
    fclose(in);
    if (fclose(out) || !marker) return 5;
    return 0;
}
