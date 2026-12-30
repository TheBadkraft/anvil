/* v0.15.0 behaviour probe for the packaged core. It uses only the public calls that v0.14.1-rc also has, so the same
 * file builds against an older package and fails there on its assertions (the RED). One PASS or FAIL line per check;
 * exit 1 when any failed.
 *   usage: probe <scratch-dir>   (the scratch directory holds nothing but what this probe writes) */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "anvil_flat.h"

static int failed;
static void check(int ok, const char *what, const char *detail) {
    printf("%s v015 core: %s%s%s%s\n", ok ? "PASS" : "FAIL", what, detail ? " (" : "", detail ? detail : "",
           detail ? ")" : "");
    if (!ok) failed = 1;
}

typedef struct { anvil_document doc; char msg[512]; int failed; double seconds; } result;

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static result load(const char *src, const char *path) {
    result r = {0};
    double t0 = now();
    r.doc = path ? anvil_load(path) : anvil_load_buffer(src, strlen(src));
    r.seconds = now() - t0;
    anvil_error err = r.doc ? anvil_document_get_error(r.doc) : NULL;
    r.failed = !r.doc || err;
    if (err) anvil_error_get_message(err, r.msg, sizeof r.msg);
    return r;
}

static void text_of(anvil_document doc, const char *name, char *buf, size_t n) {
    snprintf(buf, n, "<none>");
    anvil_statement st = anvil_document_find_statement(doc, name);
    if (st) {
        anvil_value v = anvil_statement_get_value(st);
        if (v) anvil_value_get_text(v, buf, n);
    }
}

static void put_file(const char *path, const char *text) {
    FILE *f = fopen(path, "w");
    if (!f || fputs(text, f) < 0 || fclose(f)) { perror(path); exit(2); }
}

/* ------------------------------------------------------------------ */
typedef struct { char *p; size_t len, cap; } text;
static void add(text *t, const char *s) {
    size_t n = strlen(s);
    if (t->len + n + 1 > t->cap) {
        t->cap = (t->len + n + 1) * 2;
        t->p = realloc(t->p, t->cap);
        if (!t->p) exit(2);
    }
    memcpy(t->p + t->len, s, n + 1);
    t->len += n;
}

/* Names chosen to collide under unseeded FNV-1a (the hash of 0.14.x): 8 distinct characters, then a 3-character suffix
 * that brings the low `bits` of the hash to `target`. */
#define ALPHA "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
#define FNV_OFFSET UINT64_C(14695981039346656037)
#define FNV_PRIME UINT64_C(1099511628211)
typedef char name_t[12];
static name_t *colliding(size_t n, unsigned bits, uint64_t target) {
    uint64_t mask = (UINT64_C(1) << bits) - 1, inverse = FNV_PRIME;
    for (int i = 0; i < 6; i++) inverse *= 2 - FNV_PRIME * inverse;
    uint32_t *suffix = calloc((size_t)mask + 1, sizeof *suffix);
    name_t *names = malloc(n * sizeof *names);
    for (uint32_t s = 0; s < 62 * 62 * 62; s++) {
        uint64_t h = target;
        h = (h * inverse) ^ (unsigned char)ALPHA[s % 62];
        h = (h * inverse) ^ (unsigned char)ALPHA[s / 62 % 62];
        h = (h * inverse) ^ (unsigned char)ALPHA[s / 3844];
        suffix[h & mask] = s + 1;
    }
    for (size_t i = 0, found = 0; found < n; i++) {
        name_t name;
        size_t k = i;
        uint64_t h = FNV_OFFSET;
        name[0] = 'q';
        for (int c = 1; c < 8; c++) { name[c] = ALPHA[k % 62]; k /= 62; }
        for (int c = 0; c < 8; c++) h = (h ^ (unsigned char)name[c]) * FNV_PRIME;
        uint32_t s = suffix[h & mask];
        if (!s) continue;
        s--;
        name[8] = ALPHA[s / 3844];
        name[9] = ALPHA[s / 62 % 62];
        name[10] = ALPHA[s % 62];
        name[11] = '\0';
        memcpy(names[found++], name, sizeof name);
    }
    free(suffix);
    return names;
}

/* 80,000 keys must load in a few seconds of CPU at most; 0.14.1-rc takes well over ten. */
#define KEYS 80000
#define LIMIT 3.0
static void flood(const char *what, const text *t) {
    result r = load(t->p, NULL);
    char detail[128];
    snprintf(detail, sizeof detail, "%.2f s CPU, limit %.0f", r.seconds, LIMIT);
    check(!r.failed && r.seconds < LIMIT, what, r.failed ? r.msg : detail);
    if (r.doc) anvil_dispose(r.doc);
}

static void floods(void) {
    char item[64];
    text a = {0}, m = {0}, o = {0}, c = {0};
    add(&a, "#!aml\ns @[");
    add(&m, "#!aml\n@[");
    add(&o, "#!aml\no := {\n");
    add(&c, "#!aml\n");
    for (int i = 0; i < KEYS; i++) {
        snprintf(item, sizeof item, "%sk%07d=1", i ? ", " : "", i);
        add(&a, item);
        add(&m, item);
        snprintf(item, sizeof item, "property%08d := 1;\n", i);
        add(&o, item);
    }
    add(&a, "] := 1;\n");
    add(&m, "]\nx := 1;\n");
    add(&o, "};\n");
    name_t *names = colliding(KEYS, 18, 7);
    for (int i = 0; i < KEYS; i++) {
        snprintf(item, sizeof item, "%s := 1;\n", names[i]);
        add(&c, item);
    }
    flood("80,000 attributes on one statement load in linear time", &a);
    flood("80,000 module attributes load in linear time", &m);
    flood("80,000 members sharing 8 characters and a length load in linear time", &o);
    flood("80,000 top-level names chosen to collide load in linear time", &c);
    free(a.p); free(m.p); free(o.p); free(c.p); free(names);
}

int main(int argc, char **argv) {
    if (argc != 2 || chdir(argv[1])) { fprintf(stderr, "usage: probe <scratch-dir>\n"); return 2; }
    char value[128];

    /* includes: text in memory refuses them, a load by path follows them */
    put_file("inc.anvl", "#!aml\ny := 2;\n");
    put_file("root.anvl", "#!aml\ninclude \"inc.anvl\";\nx := 1;\n");
    result r = load("#!aml\ninclude \"inc.anvl\";\nx := 1;\n", NULL);
    check(r.failed && strstr(r.msg, "refused"), "text in memory refuses an include of an existing file", r.msg);
    result r2 = load("#!aml\ninclude \"no-such-file.anvl\";\nx := 1;\n", NULL);
    check(r2.failed && strcmp(r.msg, r2.msg) == 0, "the refusal is the same for a missing file", r2.msg);
    result p = load(NULL, "root.anvl");
    text_of(p.doc, "x", value, sizeof value);
    check(!p.failed && strcmp(value, "1") == 0, "a load by path follows includes", p.failed ? p.msg : NULL);

    /* comments after := */
    result c = load("#!aml\nx := /*c*/ 1;\n", NULL);
    if (c.doc && !c.failed) text_of(c.doc, "x", value, sizeof value);
    check(!c.failed && strcmp(value, "1") == 0, "a block comment after := is skipped", c.failed ? c.msg : value);
    result s = load("#!aml\nx := //host/share;\n", NULL);
    check(s.failed, "a bare //... value is an error", s.failed ? s.msg : "loaded");
    result q = load("#!aml\nx := \"//host/share\";\ny := a//b;\n", NULL);
    check(!q.failed, "the quoted form and a//b still load", q.failed ? q.msg : NULL);

    /* nesting limit */
    text deep = {0};
    add(&deep, "#!aml\nx := ");
    for (int i = 0; i < 257; i++) add(&deep, "[");
    add(&deep, "1");
    for (int i = 0; i < 257; i++) add(&deep, "]");
    add(&deep, ";\n");
    result d = load(deep.p, NULL);
    check(d.failed, "257 levels of nesting are refused", d.failed ? d.msg : "loaded");

    floods();
    return failed;
}
