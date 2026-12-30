/* v0.15.0 probe of the new public surface of the packaged core: ABI level, the include setting, the include reader and
 * the folder reader. It needs the 0.15.0 headers. One PASS or FAIL line per check; exit 1 when any failed.
 *   usage: probe <scratch-dir> <out-of-folder-file-name> */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "anvil_flat.h"
#include "anvil_vtable.h"

static int failed;
static void check(int ok, const char *what, const char *detail) {
    printf("%s v015 api: %s%s%s%s\n", ok ? "PASS" : "FAIL", what, detail ? " (" : "", detail ? detail : "",
           detail ? ")" : "");
    if (!ok) failed = 1;
}

static int code_of(anvil_document doc) {
    anvil_error err = doc ? anvil_document_get_error(doc) : NULL;
    return err ? (int)anvil_error_get_code(err) : 0;
}

static int mem(const char *src, const anvil_load_options *opts) {
    anvil_document doc = anvil_load_buffer_ex(src, strlen(src), opts);
    int code = doc ? code_of(doc) : -1;
    if (doc) anvil_dispose(doc);
    return code;
}

static void put_file(const char *path, const char *text) {
    FILE *f = fopen(path, "w");
    if (!f || fputs(text, f) < 0 || fclose(f)) { perror(path); exit(2); }
}

static int calls;
static char asked[256];
static bool reader(void *user, const char *path, size_t n, const char **bytes, size_t *len) {
    (void)user;
    calls++;
    snprintf(asked, sizeof asked, "%.*s", (int)n, path);
    *bytes = "#!aml\ny := 2;\n";
    *len = strlen(*bytes);
    return true;
}

static void expect(int got, int want, const char *what) {
    char detail[64];
    snprintf(detail, sizeof detail, "code %d, want %d", got, want);
    check(got == want, what, detail);
}

#define INC "#!aml\ninclude \"inc.anvl\";\nx := 1;\n"

int main(int argc, char **argv) {
    if (argc != 2 || chdir(argv[1])) { fprintf(stderr, "usage: probe <scratch-dir>\n"); return 2; }
    put_file("outside.anvl", "#!aml\nz := 3;\n");
    if (mkdir("folder", 0700)) { perror("folder"); return 2; }
    put_file("folder/inc.anvl", "#!aml\ny := 2;\n");
    put_file("inc.anvl", "#!aml\ny := 2;\n");

    char detail[64];
    snprintf(detail, sizeof detail, "%u, min %u", anvil_get_abi_level(), anvil_get_abi_level_min());
    check(anvil_get_abi_level() == 5 && anvil_get_abi_level_min() == 5 && ANVL_ABI_LEVEL == 5 && ANVL_ABI_LEVEL_MIN == 5,
          "ABI level 5, minimum 5, in the library and the headers", detail);
    check(Anvil.get_abi_level() == 5 && Anvil.load_buffer_ex == anvil_load_buffer_ex &&
              Anvil.folder_reader_new == anvil_folder_reader_new,
          "the Anvil vtable carries the same calls", NULL);

    anvil_load_options o = {.size = sizeof o};
    expect(mem(INC, NULL), ANVL_ERR_INCLUDE_REFUSED, "NULL options: text in memory refuses (4207)");
    expect(mem(INC, &o), ANVL_ERR_INCLUDE_REFUSED, "ANVIL_INCLUDES_DEFAULT: text in memory refuses");
    o.includes = ANVIL_INCLUDES_FOLLOW;
    expect(mem(INC, &o), 0, "ANVIL_INCLUDES_FOLLOW: text in memory follows");
    o.includes = (anvil_include_mode)99;
    expect(mem(INC, &o), ANVL_ERR_INCLUDE_REFUSED, "an unknown include setting refuses");
    anvil_load_options old = {.size = offsetof(anvil_load_options, includes), .includes = ANVIL_INCLUDES_FOLLOW};
    expect(mem(INC, &old), ANVL_ERR_INCLUDE_REFUSED, "options that end before the member refuse from memory");

    put_file("root.anvl", INC);
    o.includes = ANVIL_INCLUDES_REFUSE;
    anvil_document doc = anvil_load_ex("root.anvl", &o);
    expect(code_of(doc), ANVL_ERR_INCLUDE_REFUSED, "a load by path can be told to refuse");
    anvil_dispose(doc);
    doc = anvil_load("root.anvl");
    expect(code_of(doc), 0, "a load by path follows by default");
    anvil_dispose(doc);

    anvil_load_options rd = {.size = sizeof rd, .reader = reader};
    expect(mem(INC, &rd), ANVL_ERR_INCLUDE_REFUSED, "a reader alone does not turn following on");
    check(calls == 0, "the reader is not called while includes are refused", NULL);
    rd.includes = ANVIL_INCLUDES_FOLLOW;
    expect(mem(INC, &rd), 0, "a reader serves a followed include");
    check(calls == 1 && strcmp(asked, "inc.anvl") == 0, "the reader is given the root-relative path", asked);

    anvil_folder_reader folder = anvil_folder_reader_new("folder");
    check(folder != NULL, "a folder reader opens a folder", NULL);
    anvil_load_options f = {.size = sizeof f, .includes = ANVIL_INCLUDES_FOLLOW, .reader = anvil_folder_reader_read,
                            .reader_user = folder};
    expect(mem(INC, &f), 0, "the folder reader serves a file in its folder");
    expect(mem("#!aml\ninclude \"../outside.anvl\";\nx := 1;\n", &f), ANVL_ERR_INCLUDE_FILE_NOT_FOUND,
           "the folder reader refuses .. above the folder (4204)");
    expect(mem("#!aml\ninclude \"/etc/hostname\";\nx := 1;\n", &f), ANVL_ERR_INCLUDE_FILE_NOT_FOUND,
           "the folder reader refuses an absolute path (4204)");
    if (symlink("../outside.anvl", "folder/link.anvl")) { perror("symlink"); return 2; }
    expect(mem("#!aml\ninclude \"link.anvl\";\nx := 1;\n", &f), ANVL_ERR_INCLUDE_FILE_NOT_FOUND,
           "the folder reader refuses a link that leads outside (4204)");
    anvil_folder_reader_dispose(folder);
    return failed;
}
