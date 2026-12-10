/*
 * A minimal clone of the Unix `ar` archiver (university assignment, 2019).
 *
 * Supported commands:
 *   r ARCHIVE FILE...  create ARCHIVE containing FILE... (overwrites ARCHIVE)
 *   t ARCHIVE          list member names
 *   p ARCHIVE          print the contents of all members to stdout
 *   d ARCHIVE MEMBER   delete MEMBER from ARCHIVE
 *   x ARCHIVE          extract all members into the current directory
 *
 * The on-disk format is the common System V / GNU `ar` format:
 *
 *   "!<arch>\n"                       8-byte global magic
 *   then, for every member:
 *     60-byte ASCII header, fields space-padded:
 *       offset  0, 16 bytes  file name terminated by '/'
 *       offset 16, 12 bytes  modification time (decimal, Unix seconds)
 *       offset 28,  6 bytes  owner uid (decimal)
 *       offset 34,  6 bytes  group gid (decimal)
 *       offset 40,  8 bytes  file mode (octal)
 *       offset 48, 10 bytes  data size in bytes (decimal)
 *       offset 58,  2 bytes  terminator "`\n"
 *     data (size bytes), followed by one '\n' if size is odd
 *
 * Long names (> 15 characters) are not supported.
 */

#include <errno.h>
#include <libgen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

#define AR_MAGIC     "!<arch>\n"
#define AR_MAGIC_LEN 8
#define AR_FMAG      "`\n"
#define HDR_LEN      60
#define NAME_LEN     16
#define MAX_NAME     (NAME_LEN - 1) /* one byte is taken by the '/' */

struct member {
    char name[NAME_LEN + 1];
    long size;
    unsigned mode;
};

static const char *prog = "myar";

static void usage(void)
{
    fprintf(stderr,
            "usage: %s r ARCHIVE FILE...   create archive from files\n"
            "       %s t ARCHIVE           list members\n"
            "       %s p ARCHIVE           print members' contents\n"
            "       %s d ARCHIVE MEMBER    delete a member\n"
            "       %s x ARCHIVE           extract all members\n",
            prog, prog, prog, prog, prog);
}

static FILE *xfopen(const char *path, const char *mode)
{
    FILE *f = fopen(path, mode);
    if (f == NULL)
        fprintf(stderr, "%s: %s: %s\n", prog, path, strerror(errno));
    return f;
}

/* Copies exactly n bytes from in to out (out may be NULL to skip). */
static int copy_bytes(FILE *in, FILE *out, long n)
{
    char buf[8192];
    while (n > 0) {
        size_t chunk = n < (long)sizeof buf ? (size_t)n : sizeof buf;
        size_t got = fread(buf, 1, chunk, in);
        if (got != chunk)
            return -1;
        if (out != NULL && fwrite(buf, 1, got, out) != got)
            return -1;
        n -= (long)got;
    }
    return 0;
}

/* Opens an existing archive and checks the global magic. */
static FILE *open_archive(const char *path)
{
    char magic[AR_MAGIC_LEN];
    FILE *f = xfopen(path, "rb");
    if (f == NULL)
        return NULL;
    if (fread(magic, 1, AR_MAGIC_LEN, f) != AR_MAGIC_LEN ||
        memcmp(magic, AR_MAGIC, AR_MAGIC_LEN) != 0) {
        fprintf(stderr, "%s: %s: not an ar archive\n", prog, path);
        fclose(f);
        return NULL;
    }
    return f;
}

/*
 * Reads the next member header. On success fills m, stores the raw header in
 * raw (if not NULL) and returns 1. Returns 0 at end of archive, -1 on error.
 */
static int read_header(FILE *f, struct member *m, char raw[HDR_LEN])
{
    char hdr[HDR_LEN];
    char field[16];
    size_t got = fread(hdr, 1, HDR_LEN, f);
    if (got == 0)
        return 0;
    if (got != HDR_LEN || memcmp(hdr + 58, AR_FMAG, 2) != 0) {
        fprintf(stderr, "%s: malformed member header\n", prog);
        return -1;
    }

    /* BSD/macOS long names ("#1/N") keep the name inside the data area */
    if (memcmp(hdr, "#1/", 3) == 0) {
        fprintf(stderr, "%s: BSD long-name members (#1/N) are not supported\n",
                prog);
        return -1;
    }

    /* name: up to the first '/' (or trailing spaces) */
    size_t n = 0;
    while (n < NAME_LEN && hdr[n] != '/' && hdr[n] != ' ')
        n++;
    memcpy(m->name, hdr, n);
    m->name[n] = '\0';

    memcpy(field, hdr + 40, 8);
    field[8] = '\0';
    m->mode = (unsigned)strtoul(field, NULL, 8);

    memcpy(field, hdr + 48, 10);
    field[10] = '\0';
    char *end;
    m->size = strtol(field, &end, 10);
    if (end == field || m->size < 0) {
        fprintf(stderr, "%s: malformed member size\n", prog);
        return -1;
    }

    if (raw != NULL)
        memcpy(raw, hdr, HDR_LEN);
    return 1;
}

/* Skips (or copies to out) the member data plus its padding byte. */
static int pass_data(FILE *in, FILE *out, const struct member *m)
{
    if (copy_bytes(in, out, m->size) != 0) {
        fprintf(stderr, "%s: %s: truncated member\n", prog, m->name);
        return -1;
    }
    if (m->size % 2 != 0) {
        int c = getc(in);
        if (c != EOF && out != NULL)
            putc(c, out);
    }
    return 0;
}

static int cmd_create(const char *archive, int nfiles, char **files)
{
    FILE *out = xfopen(archive, "wb");
    if (out == NULL)
        return 1;
    fputs(AR_MAGIC, out);

    int rc = 0;
    for (int i = 0; i < nfiles; i++) {
        struct stat st;
        if (stat(files[i], &st) == -1) {
            fprintf(stderr, "%s: %s: %s\n", prog, files[i], strerror(errno));
            rc = 1;
            continue;
        }
        if (!S_ISREG(st.st_mode)) {
            fprintf(stderr, "%s: %s: not a regular file\n", prog, files[i]);
            rc = 1;
            continue;
        }

        char pathbuf[4096];
        snprintf(pathbuf, sizeof pathbuf, "%s", files[i]);
        const char *name = basename(pathbuf);
        if (strlen(name) > MAX_NAME) {
            fprintf(stderr, "%s: %s: name longer than %d characters\n",
                    prog, name, MAX_NAME);
            rc = 1;
            continue;
        }

        FILE *in = xfopen(files[i], "rb");
        if (in == NULL) {
            rc = 1;
            continue;
        }

        char hdr[HDR_LEN + 1]; /* +1 for snprintf's terminating NUL */
        char namefield[NAME_LEN + 1];
        snprintf(namefield, sizeof namefield, "%s/", name);
        snprintf(hdr, sizeof hdr, "%-16s%-12lld%-6u%-6u%-8o%-10lld" AR_FMAG,
                 namefield, (long long)st.st_mtime,
                 (unsigned)st.st_uid % 1000000u, (unsigned)st.st_gid % 1000000u,
                 (unsigned)(st.st_mode & 07777), (long long)st.st_size);
        fwrite(hdr, 1, HDR_LEN, out);

        long size = (long)st.st_size;
        if (copy_bytes(in, out, size) != 0) {
            fprintf(stderr, "%s: %s: read error\n", prog, files[i]);
            rc = 1;
        }
        if (size % 2 != 0)
            putc('\n', out);
        fclose(in);
    }

    if (fclose(out) != 0) {
        fprintf(stderr, "%s: %s: %s\n", prog, archive, strerror(errno));
        rc = 1;
    }
    return rc;
}

static int cmd_list(const char *archive)
{
    FILE *f = open_archive(archive);
    if (f == NULL)
        return 1;
    struct member m;
    int r;
    while ((r = read_header(f, &m, NULL)) == 1) {
        if (m.name[0] != '\0') /* skip GNU symbol / long-name tables */
            puts(m.name);
        if (pass_data(f, NULL, &m) != 0) {
            r = -1;
            break;
        }
    }
    fclose(f);
    return r < 0;
}

static int cmd_print(const char *archive)
{
    FILE *f = open_archive(archive);
    if (f == NULL)
        return 1;
    struct member m;
    int r;
    while ((r = read_header(f, &m, NULL)) == 1) {
        if (m.name[0] == '\0') { /* skip GNU symbol / long-name tables */
            if (pass_data(f, NULL, &m) != 0) {
                r = -1;
                break;
            }
            continue;
        }
        if (copy_bytes(f, stdout, m.size) != 0) {
            fprintf(stderr, "%s: %s: truncated member\n", prog, m.name);
            r = -1;
            break;
        }
        if (m.size % 2 != 0)
            getc(f);
    }
    fclose(f);
    return r < 0;
}

static int cmd_delete(const char *archive, const char *target)
{
    FILE *in = open_archive(archive);
    if (in == NULL)
        return 1;

    char tmp_path[4096];
    snprintf(tmp_path, sizeof tmp_path, "%s.tmp", archive);
    FILE *out = xfopen(tmp_path, "wb");
    if (out == NULL) {
        fclose(in);
        return 1;
    }
    fputs(AR_MAGIC, out);

    struct member m;
    char raw[HDR_LEN];
    int r, found = 0;
    while ((r = read_header(in, &m, raw)) == 1) {
        int skip = !found && strcmp(m.name, target) == 0;
        if (skip)
            found = 1;
        else
            fwrite(raw, 1, HDR_LEN, out);
        if (pass_data(in, skip ? NULL : out, &m) != 0) {
            r = -1;
            break;
        }
    }
    fclose(in);

    if (fclose(out) != 0 || r < 0) {
        remove(tmp_path);
        return 1;
    }
    if (!found) {
        fprintf(stderr, "%s: %s: no such member\n", prog, target);
        remove(tmp_path);
        return 1;
    }
    if (rename(tmp_path, archive) != 0) {
        fprintf(stderr, "%s: %s: %s\n", prog, archive, strerror(errno));
        remove(tmp_path);
        return 1;
    }
    return 0;
}

static int cmd_extract(const char *archive)
{
    FILE *f = open_archive(archive);
    if (f == NULL)
        return 1;
    struct member m;
    int r, rc = 0;
    while ((r = read_header(f, &m, NULL)) == 1) {
        if (m.name[0] == '\0' || strcmp(m.name, ".") == 0 ||
            strcmp(m.name, "..") == 0) {
            /* special GNU members (symbol table, long-name table) or unsafe names */
            if (pass_data(f, NULL, &m) != 0) {
                r = -1;
                break;
            }
            continue;
        }
        FILE *out = xfopen(m.name, "wb");
        if (out == NULL) {
            rc = 1;
            if (pass_data(f, NULL, &m) != 0) {
                r = -1;
                break;
            }
            continue;
        }
        if (copy_bytes(f, out, m.size) != 0) {
            fprintf(stderr, "%s: %s: truncated member\n", prog, m.name);
            fclose(out);
            r = -1;
            break;
        }
        if (m.size % 2 != 0)
            getc(f);
        fclose(out);
        if (m.mode != 0)
            chmod(m.name, m.mode & 0777);
    }
    fclose(f);
    return r < 0 || rc;
}

int main(int argc, char *argv[])
{
    if (argc < 3 || argv[1][0] == '\0' || argv[1][1] != '\0') {
        usage();
        return 2;
    }

    const char *archive = argv[2];
    switch (argv[1][0]) {
    case 'r':
        if (argc < 4)
            break;
        return cmd_create(archive, argc - 3, argv + 3);
    case 't':
        return cmd_list(archive);
    case 'p':
        return cmd_print(archive);
    case 'd':
        if (argc != 4)
            break;
        return cmd_delete(archive, argv[3]);
    case 'x':
        return cmd_extract(archive);
    default:
        fprintf(stderr, "%s: %s is an incorrect key\n", prog, argv[1]);
        break;
    }
    usage();
    return 2;
}
