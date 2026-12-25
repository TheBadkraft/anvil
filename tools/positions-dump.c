/* ********************************************************************** *
 * positions-dump.c - the positions mode of anvil-dump                     *
 * (FR-2612-anvl-api-005; conformance/FORMAT.md, "The positions mode").    *
 *                                                                         *
 * Built on the public flat API (anvil_flat.h) only, the way a binding or  *
 * a port reads a document: it prints, for every statement, attribute and  *
 * value, its span, its position, the document it is written in and (for a *
 * value) where its target is written. A port that mirrors the position    *
 * getters must print the same bytes.                                      *
 * ********************************************************************** */

#include "positions-dump.h"
#include "anvil_flat.h"
#include "script-common.h"
// ----------------
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *g_root_path = ""; // the root document's path, whose directory is removed from every other path

static const char *type_name(anvil_value_type t) {
   switch (t) {
   case ANVIL_VALUE_NULL: return "NULL";
   case ANVIL_VALUE_BOOL: return "BOOL";
   case ANVIL_VALUE_NUMERIC: return "NUMERIC";
   case ANVIL_VALUE_STRING: return "STRING";
   case ANVIL_VALUE_BLOB: return "BLOB";
   case ANVIL_VALUE_BARE: return "BARE";
   case ANVIL_VALUE_ARRAY: return "ARRAY";
   case ANVIL_VALUE_TUPLE: return "TUPLE";
   case ANVIL_VALUE_OBJECT: return "OBJECT";
   }
   return "UNKNOWN";
}

static const char *category_name(anvil_err_code c) {
   switch (c) {
   case ANVIL_OK: return "ANVIL_OK";
   case ANVIL_ERR_IO: return "ANVIL_ERR_IO";
   case ANVIL_ERR_HEADER: return "ANVIL_ERR_HEADER";
   case ANVIL_ERR_INCLUDE: return "ANVIL_ERR_INCLUDE";
   case ANVIL_ERR_SYNTAX: return "ANVIL_ERR_SYNTAX";
   case ANVIL_ERR_RESOLVE: return "ANVIL_ERR_RESOLVE";
   case ANVIL_ERR_MEMORY: return "ANVIL_ERR_MEMORY";
   case ANVIL_ERR_INVALID_ARGUMENT: return "ANVIL_ERR_INVALID_ARGUMENT";
   }
   return "ANVIL_ERR_UNKNOWN";
}

static void indent(int depth) {
   for (int i = 0; i < depth; i++) {
      fputs("  ", stdout);
   }
}

// A document path as the dump shows it: the root's directory removed (so the output does not depend on where the corpus is).
static void put_path(const char *p) {
   const char *slash = strrchr(g_root_path, '/');
   size_t dirlen = slash ? (size_t)(slash - g_root_path) + 1 : 0;
   if (dirlen && strncmp(p, g_root_path, dirlen) == 0) {
      p += dirlen;
   }
   dump_put_quoted(p, strlen(p));
}

// A source name from one of the getters (value, statement, attribute, target); "" prints as "".
#define PUT_SOURCE(getter, handle)                                                                                     \
   do {                                                                                                                \
      size_t need_ = getter(handle, NULL, 0);                                                                          \
      char *buf_ = malloc(need_ + 1);                                                                                  \
      if (buf_) {                                                                                                      \
         getter(handle, buf_, need_ + 1);                                                                              \
         put_path(buf_);                                                                                               \
         free(buf_);                                                                                                   \
      } else {                                                                                                         \
         dump_put_quoted("", 0);                                                                                       \
      }                                                                                                                \
   } while (0)

static void put_span_pos(bool span_ok, size_t off, size_t len, bool pos_ok, size_t poff, size_t line, size_t col) {
   if (span_ok) {
      printf(" span=%zu+%zu", off, len);
   } else {
      fputs(" span=none", stdout);
   }
   if (pos_ok) {
      printf(" pos=%zu:%zu:%zu", poff, line, col);
   } else {
      fputs(" pos=none", stdout);
   }
}

static void dump_value(anvil_value v, int depth);

static void dump_attribute(anvil_attribute a, int depth) {
   size_t klen = anvil_attribute_get_key(a, NULL, 0);
   char *key = malloc(klen + 1);
   if (!key) {
      return;
   }
   anvil_attribute_get_key(a, key, klen + 1);
   indent(depth);
   fputs("attr key=", stdout);
   dump_put_quoted(key, klen);
   free(key);
   size_t off = 0, len = 0, poff = 0, line = 0, col = 0;
   bool span_ok = anvil_attribute_get_span(a, &off, &len);
   bool pos_ok = anvil_attribute_get_position(a, &poff, &line, &col);
   put_span_pos(span_ok, off, len, pos_ok, poff, line, col);
   fputs(" source=", stdout);
   PUT_SOURCE(anvil_attribute_get_source, a);
   putchar('\n');
   anvil_value v = anvil_attribute_get_value_handle(a);
   if (v) {
      dump_value(v, depth + 1);
   }
}

static void dump_statement(anvil_statement s, int depth) {
   size_t nlen = anvil_statement_get_name(s, NULL, 0);
   char *name = malloc(nlen + 1);
   if (!name) {
      return;
   }
   anvil_statement_get_name(s, name, nlen + 1);
   indent(depth);
   fputs("stmt name=", stdout);
   dump_put_quoted(name, nlen);
   free(name);
   size_t off = 0, len = 0, poff = 0, line = 0, col = 0;
   bool span_ok = anvil_statement_get_span(s, &off, &len);
   bool pos_ok = anvil_statement_get_position(s, &poff, &line, &col);
   put_span_pos(span_ok, off, len, pos_ok, poff, line, col);
   fputs(" source=", stdout);
   PUT_SOURCE(anvil_statement_get_source, s);
   putchar('\n');
   size_t nattrs = anvil_statement_get_attribute_count(s);
   for (size_t i = 0; i < nattrs; i++) {
      dump_attribute(anvil_statement_get_attribute(s, i), depth + 1);
   }
   anvil_value v = anvil_statement_get_value(s);
   if (v) {
      dump_value(v, depth + 1);
   }
}

// A value record, then its children. A reference is the one value whose target differs from its own place (or is missing):
// it is not descended into, since the target is dumped where it is written.
static void dump_value(anvil_value v, int depth) {
   size_t off = 0, len = 0, poff = 0, line = 0, col = 0, toff = 0, tline = 0, tcol = 0;
   bool span_ok = anvil_value_get_span(v, &off, &len);
   bool pos_ok = anvil_value_get_position(v, &poff, &line, &col);
   bool target_ok = anvil_value_get_target_position(v, &toff, &tline, &tcol);
   indent(depth);
   printf("value type=%s", type_name(anvil_value_get_type(v)));
   put_span_pos(span_ok, off, len, pos_ok, poff, line, col);
   fputs(" source=", stdout);
   PUT_SOURCE(anvil_value_get_source, v);
   if (target_ok) {
      printf(" target=%zu:%zu:%zu target-source=", toff, tline, tcol);
   } else {
      fputs(" target=none target-source=", stdout);
   }
   PUT_SOURCE(anvil_value_get_target_source, v);
   putchar('\n');

   char own[512], target[512];
   bool is_reference = !target_ok || toff != poff;
   if (!is_reference) { // the same offset in another document is still a reference
      anvil_value_get_source(v, own, sizeof own);
      anvil_value_get_target_source(v, target, sizeof target);
      is_reference = strcmp(own, target) != 0;
   }
   if (is_reference) {
      return;
   }
   anvil_value_type t = anvil_value_get_type(v);
   size_t n = anvil_value_get_count(v);
   if (t == ANVIL_VALUE_ARRAY || t == ANVIL_VALUE_TUPLE) {
      for (size_t i = 0; i < n; i++) {
         dump_value(anvil_value_get_element(v, i), depth + 1);
      }
   } else if (t == ANVIL_VALUE_OBJECT) {
      for (size_t i = 0; i < n; i++) {
         dump_statement(anvil_value_get_statement(v, i), depth + 1);
      }
   }
}

/* ---------------------------------------------------------------------- *
 * Documents: the root, then each document its includes resolved to, numbered in the order the plain dump numbers them
 * ---------------------------------------------------------------------- */

typedef struct {
   anvil_document *docs;
   char **paths;
   size_t count, cap;
} doc_list;

static char *document_path(anvil_document d) {
   size_t n = anvil_document_get_path(d, NULL, 0);
   char *p = malloc(n + 1);
   if (p) {
      anvil_document_get_path(d, p, n + 1);
   }
   return p;
}

// Pre-order visit; a document reached again (a diamond) keeps its first number. Takes ownership of `d`'s handle when it is
// an included document (owned = true): a repeated one is disposed here, the others by free_docs.
static void collect(doc_list *set, anvil_document d, bool owned) {
   char *path = document_path(d);
   for (size_t i = 0; path && i < set->count; i++) {
      if (strcmp(set->paths[i], path) == 0) {
         free(path);
         if (owned) {
            anvil_dispose(d);
         }
         return;
      }
   }
   if (!path) {
      return;
   }
   if (set->count == set->cap) {
      set->cap = set->cap ? set->cap * 2 : 8;
      set->docs = realloc(set->docs, set->cap * sizeof *set->docs);
      set->paths = realloc(set->paths, set->cap * sizeof *set->paths);
      if (!set->docs || !set->paths) {
         exit(2);
      }
   }
   set->docs[set->count] = d;
   set->paths[set->count++] = path;
   anvil_document_iterator it = anvil_document_get_includes(d);
   anvil_document child = NULL;
   while (it && anvil_document_iterator_next(it, &child)) {
      collect(set, child, true);
   }
   anvil_document_iterator_dispose(it);
}

static void dump_document(const doc_list *set, size_t index) {
   anvil_document d = set->docs[index];
   printf("doc %zu path=", index);
   if (index == 0) {
      fputs("\"<root>\"", stdout);
   } else {
      put_path(set->paths[index]);
   }
   putchar('\n');
   size_t nattrs = anvil_document_get_attribute_count(d);
   for (size_t i = 0; i < nattrs; i++) {
      dump_attribute(anvil_document_get_attribute(d, i), 1);
   }
   anvil_statement_iterator it = anvil_document_get_statements(d);
   anvil_statement s = NULL;
   while (it && anvil_statement_iterator_next(it, &s)) {
      dump_statement(s, 1);
   }
   anvil_statement_iterator_dispose(it);
}

static void dump_error(anvil_document doc) {
   anvil_error e = anvil_document_get_error(doc);
   anvil_err_code cat = anvil_get_error(doc);
   size_t name_len = anvil_error_get_name(e, NULL, 0), msg_len = anvil_error_get_message(e, NULL, 0);
   char *name = malloc(name_len + 1), *msg = malloc(msg_len + 1);
   if (!name || !msg) {
      exit(2);
   }
   anvil_error_get_name(e, name, name_len + 1);
   anvil_error_get_message(e, msg, msg_len + 1);
   printf("error code=%d name=%s category=%d category-name=%s line=%zu column=%zu source=", (int)anvil_error_get_code(e), name,
          (int)cat, category_name(cat), anvil_error_get_line(e), anvil_error_get_column(e));
   PUT_SOURCE(anvil_error_get_source, e);
   fputs(" message=", stdout);
   dump_put_quoted(msg, msg_len);
   putchar('\n');
   free(name);
   free(msg);
}

static char *read_all(FILE *f, size_t *len) {
   size_t cap = 4096, n = 0;
   char *buf = malloc(cap);
   size_t got;
   while (buf && (got = fread(buf + n, 1, cap - n, f)) > 0) {
      n += got;
      if (n == cap) {
         char *bigger = realloc(buf, cap *= 2);
         if (!bigger) {
            free(buf);
            return NULL;
         }
         buf = bigger;
      }
   }
   *len = n;
   return buf;
}

int positions_dump_run(const char *path, bool fragment) {
   bool from_stdin = strcmp(path, "-") == 0;
   size_t len = 0;
   char *bytes = NULL;
   FILE *f = from_stdin ? stdin : fopen(path, "rb");
   if (f) {
      bytes = read_all(f, &len);
      if (!from_stdin) {
         fclose(f);
      }
      if (!bytes) {
         return 2;
      }
   } else if (fragment) {
      fprintf(stderr, "anvil-dump: cannot read %s\n", path);
      return 2;
   }
   anvil_document doc = fragment ? anvil_parse_value_fragment(bytes, len)
                                 : from_stdin ? anvil_load_buffer(bytes, len) : anvil_load(path);
   if (!doc) {
      fputs("anvil-dump: native returned no handle\n", stderr);
      free(bytes);
      return 2;
   }
   bool failed = anvil_has_errors(doc);
   printf("anvil-positions 1\nmode %s\ninput-bytes %zu\nstatus %s\n", fragment ? "fragment" : "document", len,
          failed ? "error" : "ok");
   if (failed) {
      size_t n = anvil_document_get_path(doc, NULL, 0);
      char *root = malloc(n + 1);
      if (root) {
         anvil_document_get_path(doc, root, n + 1);
      }
      g_root_path = root ? root : "";
      dump_error(doc);
      free(root);
      g_root_path = "";
   } else if (fragment) {
      dump_value(anvil_document_get_fragment_value(doc), 0);
   } else {
      doc_list set = {0};
      collect(&set, doc, false);
      g_root_path = set.count ? set.paths[0] : "";
      for (size_t i = 0; i < set.count; i++) {
         dump_document(&set, i);
      }
      g_root_path = "";
      for (size_t i = 0; i < set.count; i++) {
         free(set.paths[i]);
         if (i > 0) {
            anvil_dispose(set.docs[i]);
         }
      }
      free(set.docs);
      free(set.paths);
   }
   anvil_dispose(doc);
   free(bytes);
   return 0;
}
