#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#include <sys/types.h>
#endif

#define MAX_LINE 4096
#define MAX_SEG 256
#define MAX_REG 4096
#define NAME_LEN 128

typedef struct {
    char segment[NAME_LEN];
    char reg[NAME_LEN];
    char type[NAME_LEN];
    char label[NAME_LEN];
    size_t size;
} row_t;

typedef struct {
    char name[NAME_LEN];
    size_t start;
    size_t end;
    size_t size;
} segment_t;

typedef struct {
    char segment[NAME_LEN];
    char reg[NAME_LEN];
    char type[NAME_LEN];
    char label[NAME_LEN];
    size_t size;
    size_t off;
    size_t addr;
} reg_t;

static void trim(char *s)
{
    char *p = s;
    while (*p && isspace((unsigned char)*p)) p++;
    if (p != s) memmove(s, p, strlen(p) + 1);

    size_t n = strlen(s);
    while (n && isspace((unsigned char)s[n - 1])) {
        s[--n] = '\0';
    }
}

static void ident_upper(const char *in, char *out, size_t outsz)
{
    size_t j = 0;
    for (size_t i = 0; in[i] && j + 1 < outsz; ++i) {
        unsigned char c = (unsigned char)in[i];
        out[j++] = isalnum(c) ? (char)toupper(c) : '_';
    }
    out[j] = '\0';
}

static void ident_lower(const char *in, char *out, size_t outsz)
{
    size_t j = 0;
    for (size_t i = 0; in[i] && j + 1 < outsz; ++i) {
        unsigned char c = (unsigned char)in[i];
        out[j++] = isalnum(c) ? (char)tolower(c) : '_';
    }
    out[j] = '\0';
}

static int ieq(const char *a, const char *b)
{
    while (*a && *b) {
        unsigned char ca = (unsigned char)*a++;
        unsigned char cb = (unsigned char)*b++;
        if (tolower(ca) != tolower(cb)) return 0;
    }
    return *a == '\0' && *b == '\0';
}

static size_t type_size(const char *t)
{
    char x[NAME_LEN];
    size_t i = 0;

    for (; t[i] && i + 1 < sizeof x; ++i) {
        x[i] = (char)tolower((unsigned char)t[i]);
    }
    x[i] = '\0';

    if (ieq(x, "u8") || ieq(x, "uint8_t") || ieq(x, "byte") || ieq(x, "bool") || ieq(x, "char")) return 1;
    if (ieq(x, "u16") || ieq(x, "uint16_t")) return 2;
    if (ieq(x, "u32") || ieq(x, "uint32_t")) return 4;
    if (ieq(x, "buf") || ieq(x, "bytes") || ieq(x, "array")) return 0;

    return 0;
}

static int parse_csv(const char *input_csv, row_t *rows, size_t *row_count)
{
    FILE *f = fopen(input_csv, "r");
    if (!f) {
        perror(input_csv);
        return 0;
    }

    char line[MAX_LINE];
    size_t n = 0;
    int first = 1;

    while (fgets(line, sizeof line, f)) {
        char *a = line, *b, *c, *d, *e, *extra;

        trim(a);
        if (!*a || *a == '#') continue;

        if (first) {
            first = 0;
            continue;
        }

        b = strchr(a, ';');
        if (!b) {
            fprintf(stderr, "bad csv line: %s\n", a);
            fclose(f);
            return 0;
        }
        *b++ = '\0';

        c = strchr(b, ';');
        if (!c) {
            fprintf(stderr, "bad csv line: %s;%s\n", a, b);
            fclose(f);
            return 0;
        }
        *c++ = '\0';

        d = strchr(c, ';');
        if (!d) {
            fprintf(stderr, "bad csv line: %s;%s;%s\n", a, b, c);
            fclose(f);
            return 0;
        }
        *d++ = '\0';

        e = strchr(d, ';');
        if (e) {
            *e++ = '\0';
            extra = strchr(e, ';');
            if (extra) {
                fprintf(stderr, "bad csv line (too many columns): %s;%s;%s;%s;%s\n", a, b, c, d, e);
                fclose(f);
                return 0;
            }
        }

        trim(a);
        trim(b);
        trim(c);
        trim(d);
        if (e) trim(e);

        if (!*a || !*b || !*c) {
            fprintf(stderr, "bad csv empty required field\n");
            fclose(f);
            return 0;
        }

        if (n >= MAX_REG) {
            fprintf(stderr, "too many rows\n");
            fclose(f);
            return 0;
        }

        strncpy(rows[n].segment, a, NAME_LEN - 1);
        rows[n].segment[NAME_LEN - 1] = '\0';

        strncpy(rows[n].reg, b, NAME_LEN - 1);
        rows[n].reg[NAME_LEN - 1] = '\0';

        strncpy(rows[n].type, c, NAME_LEN - 1);
        rows[n].type[NAME_LEN - 1] = '\0';

        snprintf(rows[n].label, NAME_LEN, "%s_%s", a, b);

        if (d && *d) {
            rows[n].size = (size_t)strtoul(d, NULL, 0);
        } else {
            rows[n].size = type_size(c);
        }

        if (rows[n].size == 0 && !ieq(rows[n].type, "buf")) {
            fprintf(stderr, "invalid or unsupported size/type: %s/%s\n", rows[n].type, d ? d : "");
            fclose(f);
            return 0;
        }

        if (rows[n].size == 0 && ieq(rows[n].type, "buf")) {
            fprintf(stderr, "missing explicit size for buf: %s_%s\n", a, b);
            fclose(f);
            return 0;
        }

        n++;
    }

    fclose(f);
    *row_count = n;
    return 1;
}

static int ensure_dir(const char *path)
{
#ifdef _WIN32
    return _mkdir(path);
#else
    return mkdir(path, 0777);
#endif
}

static void ensure_parent_dirs(const char *path)
{
    char tmp[1024];
    strncpy(tmp, path, sizeof(tmp) - 1);
    tmp[sizeof(tmp) - 1] = '\0';

    for (char *p = tmp; *p; ++p) {
        if (*p == '/' || *p == '\\') {
            char c = *p;
            *p = '\0';
            if (strlen(tmp)) ensure_dir(tmp);
            *p = c;
        }
    }
}

static void archive_existing_file(const char *path, const char *tag)
{
    FILE *in = fopen(path, "rb");
    if (!in) return;

    char bak[1200];
    snprintf(bak, sizeof(bak), "%s.%s.bak", path, tag);

    FILE *out = fopen(bak, "wb");
    if (!out) {
        fclose(in);
        return;
    }

    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, in)) > 0) {
        fwrite(buf, 1, n, out);
    }

    fclose(in);
    fclose(out);
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: %s <input.csv> <output-dir> [archive-tag]\n", argv[0]);
        return 1;
    }

    const char *input_csv = argv[1];
    const char *out_dir = argv[2];
    const char *archive_tag = (argc >= 4) ? argv[3] : NULL;

    row_t *rows = calloc(MAX_REG, sizeof(*rows));
    segment_t *segs = calloc(MAX_SEG, sizeof(*segs));
    reg_t *regs = calloc(MAX_REG, sizeof(*regs));

    if (!rows || !segs || !regs) {
        fprintf(stderr, "out of memory\n");
        free(rows);
        free(segs);
        free(regs);
        return 1;
    }

    size_t row_count = 0;
    if (!parse_csv(input_csv, rows, &row_count)) {
        fprintf(stderr, "failed to parse %s\n", input_csv);
        free(rows);
        free(segs);
        free(regs);
        return 1;
    }

    size_t seg_count = 0;
    size_t reg_count = 0;
    size_t addr = 0;

    for (size_t i = 0; i < row_count; ++i) {
        size_t si = (size_t)-1;

        for (size_t s = 0; s < seg_count; ++s) {
            if (strcmp(segs[s].name, rows[i].segment) == 0) {
                si = s;
                break;
            }
        }

        if (si == (size_t)-1) {
            if (seg_count >= MAX_SEG) {
                fprintf(stderr, "too many segments\n");
                goto cleanup;
            }

            si = seg_count++;
            memset(&segs[si], 0, sizeof(segs[si]));
            strncpy(segs[si].name, rows[i].segment, NAME_LEN - 1);
            segs[si].name[NAME_LEN - 1] = '\0';
            segs[si].start = addr;
        }

        if (reg_count >= MAX_REG) {
            fprintf(stderr, "too many registers\n");
            goto cleanup;
        }

        strncpy(regs[reg_count].segment, rows[i].segment, NAME_LEN - 1);
        regs[reg_count].segment[NAME_LEN - 1] = '\0';

        strncpy(regs[reg_count].reg, rows[i].reg, NAME_LEN - 1);
        regs[reg_count].reg[NAME_LEN - 1] = '\0';

        strncpy(regs[reg_count].type, rows[i].type, NAME_LEN - 1);
        regs[reg_count].type[NAME_LEN - 1] = '\0';

        strncpy(regs[reg_count].label, rows[i].label, NAME_LEN - 1);
        regs[reg_count].label[NAME_LEN - 1] = '\0';

        regs[reg_count].size = rows[i].size;
        regs[reg_count].off = addr - segs[si].start;
        regs[reg_count].addr = addr;

        segs[si].size += rows[i].size;
        segs[si].end = segs[si].start + segs[si].size;

        addr += rows[i].size;
        reg_count++;
    }

    char out1[512], out2[512], out3[512], out4[512];
    snprintf(out1, sizeof(out1), "%s/memory_map.h", out_dir);
    snprintf(out2, sizeof(out2), "%s/views.h", out_dir);
    snprintf(out3, sizeof(out3), "%s/labels.h", out_dir);
    snprintf(out4, sizeof(out4), "%s/generated_map.csv", out_dir);

    ensure_parent_dirs(out1);
    ensure_parent_dirs(out2);
    ensure_parent_dirs(out3);
    ensure_parent_dirs(out4);

    if (archive_tag) {
        archive_existing_file(out1, archive_tag);
        archive_existing_file(out2, archive_tag);
        archive_existing_file(out3, archive_tag);
        archive_existing_file(out4, archive_tag);
    }

    FILE *h = fopen(out1, "w");
    FILE *v = fopen(out2, "w");
    FILE *l = fopen(out3, "w");
    FILE *m = fopen(out4, "w");

    if (!h || !v || !l || !m) {
        fprintf(stderr, "failed to open output files\n");
        goto cleanup_files;
    }

    fprintf(h, "#pragma once\n#include <stdint.h>\n\n/* generated from %s */\n\n", input_csv);
    fprintf(h, "#define W32DL1414_TOTAL_RAM_BASE 0u\n");
    fprintf(h, "#define W32DL1414_TOTAL_RAM_SIZE %zuu\n\n", addr);

    for (size_t s = 0; s < seg_count; ++s) {
        char su[NAME_LEN];
        ident_upper(segs[s].name, su, sizeof su);

        fprintf(h, "#define W32DL1414_SEG_%s_START_ADDR 0x%04zXu\n", su, segs[s].start);
        fprintf(h, "#define W32DL1414_SEG_%s_END_ADDR   0x%04zXu\n", su, segs[s].end);
        fprintf(h, "#define W32DL1414_SEG_%s_SIZE       %zuu\n\n", su, segs[s].size);

        for (size_t r = 0; r < reg_count; ++r) {
            if (strcmp(regs[r].segment, segs[s].name) != 0) continue;

            char ru[NAME_LEN];
            ident_upper(regs[r].reg, ru, sizeof ru);

            fprintf(h, "#define W32DL1414_%s_REG_%s_OFF  0x%04zXu\n", su, ru, regs[r].off);
            fprintf(h, "#define W32DL1414_%s_REG_%s_ADDR 0x%04zXu\n", su, ru, regs[r].addr);
            fprintf(h, "#define W32DL1414_%s_REG_%s_LEN  %zuu\n\n", su, ru, regs[r].size);
        }
    }

    fprintf(v, "#pragma once\n#include <stdint.h>\n#include \"memory_map.h\"\n\n/* generated from %s */\n\n", input_csv);
    fprintf(v,
            "#if defined(__GNUC__)\n"
            "#define W32DL1414_PACKED __attribute__((packed))\n"
            "#else\n"
            "#define W32DL1414_PACKED\n"
            "#endif\n\n"
            "#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L\n"
            "#define W32DL1414_STATIC_ASSERT _Static_assert\n"
            "#else\n"
            "#define W32DL1414_STATIC_ASSERT(cond, msg) typedef char static_assertion_##msg[(cond)?1:-1]\n"
            "#endif\n\n");

    for (size_t s = 0; s < seg_count; ++s) {
        char su[NAME_LEN];
        char tl[NAME_LEN];

        ident_upper(segs[s].name, su, sizeof su);
        ident_lower(segs[s].name, tl, sizeof tl);

        fprintf(v, "typedef struct W32DL1414_PACKED {\n");
        for (size_t r = 0; r < reg_count; ++r) {
            if (strcmp(regs[r].segment, segs[s].name) != 0) continue;

            char fl[NAME_LEN];
            ident_lower(regs[r].reg, fl, sizeof fl);

            if (regs[r].size == 1) {
                fprintf(v, "    uint8_t %s;\n", fl);
            } else if (regs[r].size == 2 && !ieq(regs[r].type, "buf")) {
                fprintf(v, "    uint16_t %s;\n", fl);
            } else if (regs[r].size == 4 && !ieq(regs[r].type, "buf")) {
                fprintf(v, "    uint32_t %s;\n", fl);
            } else {
                fprintf(v, "    uint8_t %s[%zuu];\n", fl, regs[r].size);
            }
        }
        fprintf(v, "} w32dl1414_%s_view_t;\n", tl);
        fprintf(v,
                "W32DL1414_STATIC_ASSERT(sizeof(w32dl1414_%s_view_t) == W32DL1414_SEG_%s_SIZE, %s_view_size_mismatch);\n\n",
                tl, su, tl);
    }

    fprintf(l,
            "#pragma once\n"
            "#include <cstddef>\n"
            "#include <string>\n"
            "#include <unordered_map>\n\n"
            "struct w32dl1414_map_entry_t {\n"
            "    const char *segment;\n"
            "    const char *reg;\n"
            "    const char *label;\n"
            "    const char *type;\n"
            "    std::size_t size;\n"
            "    std::size_t offset;\n"
            "    std::size_t address;\n"
            "};\n\n");

    fprintf(l,
            "inline const std::unordered_map<std::size_t, w32dl1414_map_entry_t> w32dl1414_map_by_offset = {\n");
    for (size_t r = 0; r < reg_count; ++r) {
        fprintf(l,
                "    { %zuu, { \"%s\", \"%s\", \"%s\", \"%s\", %zuu, %zuu, %zuu } },\n",
                regs[r].off,
                regs[r].segment,
                regs[r].reg,
                regs[r].label,
                regs[r].type,
                regs[r].size,
                regs[r].off,
                regs[r].addr);
    }
    fprintf(l, "};\n\n");

    fprintf(l,
            "inline const std::unordered_map<std::string, w32dl1414_map_entry_t> w32dl1414_map_by_name = {\n");
    for (size_t r = 0; r < reg_count; ++r) {
        fprintf(l,
                "    { \"%s\", { \"%s\", \"%s\", \"%s\", \"%s\", %zuu, %zuu, %zuu } },\n",
                regs[r].label,
                regs[r].segment,
                regs[r].reg,
                regs[r].label,
                regs[r].type,
                regs[r].size,
                regs[r].off,
                regs[r].addr);
    }
    fprintf(l, "};\n");

    fprintf(m, "segment_name,register_name,type,size,label,segment_start,segment_end,offset,address\n");
    for (size_t r = 0; r < reg_count; ++r) {
        for (size_t s = 0; s < seg_count; ++s) {
            if (strcmp(regs[r].segment, segs[s].name) == 0) {
                fprintf(m, "%s,%s,%s,%zu,%s,%zu,%zu,%zu,%zu\n",
                        regs[r].segment,
                        regs[r].reg,
                        regs[r].type,
                        regs[r].size,
                        regs[r].label,
                        segs[s].start,
                        segs[s].end,
                        regs[r].off,
                        regs[r].addr);
                break;
            }
        }
    }

cleanup_files:
    if (h) fclose(h);
    if (v) fclose(v);
    if (l) fclose(l);
    if (m) fclose(m);

cleanup:
    free(rows);
    free(segs);
    free(regs);
    return 0;
}