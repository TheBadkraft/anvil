CC      = gcc
STD     = c2x
ANVL   = ../..
include $(ANVL)/test/testbit.mk

# Build number: explicit override, else the commit count, else 0 (= unknown); see ../../Makefile.
BUILD_NUM := $(or $(ANVL_BUILD),$(BUILD_NUM),$(shell git rev-list --count HEAD 2>/dev/null),0)
# The AnvilScript boundary reader is always compiled (FR-2612-anvl-asl-001); WITH_ASL does nothing.
ifneq ($(origin WITH_ASL),undefined)
$(warning WITH_ASL no longer does anything: the AnvilScript boundary reader is always compiled)
endif

CFLAGS = -Wall -Wextra -g -std=$(STD) \
          -I$(ANVL)/include \
          -I/usr/local/include \
          -I$(TESTBIT)/include \
          -D_POSIX_C_SOURCE=200809L \
          -DANVL_BUILD=$(BUILD_NUM)

ANVIL_SRCS = $(ANVL)/src/core/anvil.c \
			 $(ANVL)/src/core/anvil_flat.c \
			 $(ANVL)/src/core/anvil_vtable.c \
			 $(ANVL)/src/core/asl_parser.c \
			 $(ANVL)/src/core/document.c \
			 $(ANVL)/src/core/errors.c \
			 $(ANVL)/src/core/files.c \
			 $(ANVL)/src/core/keyed_hash.c \
			 $(ANVL)/src/core/member_view.c \
			 $(ANVL)/src/core/module.c \
			 $(ANVL)/src/core/parser.c \
			 $(ANVL)/src/core/resolver.c \
			 $(ANVL)/src/core/source.c \
			 $(ANVL)/src/core/source_registry.c \
			 $(ANVL)/src/core/folder_reader.c \
			 $(ANVL)/src/sigma/list.c \
			 $(ANVL)/src/sigma/map.c \
			 $(ANVL)/src/sigma/math.c \
			 $(ANVL)/src/sigma/time.c \
			 $(ANVL)/src/sigma/arrays.c \
			 $(ANVL)/src/sigma/array_base.c \
			 $(ANVL)/src/sigma/farray.c \
          /usr/local/packages/sigma.system.alloc.o \
          $(ANVL)/src/sigma/strings.c \
			 $(ANVL)/src/sigma/collections.c \
			 $(ANVL)/src/sigma/query.c

TEST_HELPER  = $(ANVL)/test/utilities/helpers.c
TEST_DEBUG   = $(ANVL)/test/utilities/debug.c

# Opt-in modules not part of ANVIL_SRCS by default, each built entirely on the public flat API
# (anvil_flat.h), no core parser/resolver changes — see notes/native-schema.md.
#
# anvil_types.c is part of ANVL proper, just opt-in — usable without schema.c, a sibling of
# core/ and sigma/ under src/, not nested under src/schema/. schema.c (not yet built) is the
# actual add-on layered on top of it — src/schema/ is reserved for that, and will depend on
# TYPES_SRCS, never the reverse.
TYPES_SRCS  = $(ANVL)/src/anvil_types.c $(ANVL)/src/anvil_types_vtable.c
TYPES_LIB   = $(ANVIL_SRCS) $(TYPES_SRCS)

# schema.c is the real add-on layered on top of TYPES_LIB — lives under src/schema/, reserved
# for it. Depends on types, never the reverse.
SCHEMA_SRCS = $(ANVL)/src/schema/schema.c $(ANVL)/src/schema/schema_vtable.c
SCHEMA_LIB  = $(TYPES_LIB) $(SCHEMA_SRCS)

# The writer is a standalone add-on (src/writer/): it links no reader code, and the reader links
# none of it. test_writer builds from WRITER_SRCS alone, which is the proof; the round-trip suite
# links both. See FR/FR-2609-anvl-writer-001.md.
WRITER_SRCS = $(ANVL)/src/core/keyed_hash.c \
              $(ANVL)/src/writer/grammar.c \
              $(ANVL)/src/writer/writer.c \
              $(ANVL)/src/writer/writer_vtable.c \
              $(ANVL)/src/writer/builder.c \
              $(ANVL)/src/writer/builder_vtable.c

LIB_DEBUG     = $(ANVL)/lib/debug/libanvil.a
LIB_RELEASE   = $(ANVL)/lib/release/libanvil.a

# Built by the root Makefile (core + types + schema bundled — see notes/deferred-work.md),
# not compiled here — test_release links against the real artifact, not source files.
#
# The archive is a file that this Makefile cannot see the inputs of, so the rule must NOT be "build it
# if it is missing": that linked an archive built from older sources after a branch switch or rebase
# (SR-2610-anvl-build-001). Depend on a phony target that always asks the top-level make, which tracks
# every source and header (-MMD -MP) and so does nothing when the archive is current. Same pattern as
# test/functional/Makefile.
.PHONY: lib-debug lib-release

lib-debug:
	$(MAKE) -C $(ANVL) lib-debug

lib-release:
	$(MAKE) -C $(ANVL) lib-release

$(LIB_DEBUG): lib-debug

$(LIB_RELEASE): lib-release

BIN = bin
VALGRIND_LOG = $(BIN)/valgrind_test.log
UNIT_CASES = $(patsubst test_%.c,%,$(wildcard test_*.c))

# gcc namespaces each source's .gcno/.gcda by the *binary's* name (e.g.
# bin/test_source-document.gcno) when compiling multiple sources into one -o target with
# --coverage, so all 15 suites' coverage data can safely live side by side in bin/ without
# colliding, and running the same suite twice accumulates rather than overwrites.
COVERAGE_DIR = coverage-html
COVERAGE_INFO = $(BIN)/coverage.info
COVERAGE_FILTERED = $(BIN)/coverage.filtered.info

.PHONY: coverage
coverage:
	@$(MAKE) clean
	@$(MAKE) all CFLAGS="$(CFLAGS) --coverage"
	@echo "-- running every suite to collect coverage data --"
	@for t in $(BIN)/test_*; do "$$t" >/dev/null 2>&1 || true; done
	lcov --capture --directory $(BIN) --output-file $(COVERAGE_INFO) --rc branch_coverage=0
	lcov --remove $(COVERAGE_INFO) '*/testbit/*' '*/test/unit/*' '*/test/utilities/*' \
		-o $(COVERAGE_FILTERED)
	genhtml $(COVERAGE_FILTERED) --output-directory $(BIN)/$(COVERAGE_DIR)
	@echo "Coverage report: $(BIN)/$(COVERAGE_DIR)/index.html"

# The run recipe (plain, build-only, valgrind) is shared with the valgrind-gate self-test.
include $(ANVL)/test/infra/valgrind-gate/run_test_bin.mk

.PHONY: all clean val build test test_release
.PHONY: build_test_writer build_test_writer_roundtrip build_test_builder build_test_builder_roundtrip
.PHONY: build_test_version build_test_module build_test_registry build_test_header build_test_source
.PHONY: build_test_body_amp build_test_body_aml build_test_body_asl build_test_asl_gate build_test_asl_ast build_test_types build_test_schema
.PHONY: build_test_member_view build_test_member_link build_test_member_dag
.PHONY: test_version test_module test_registry test_header test_source test_body_amp test_body_aml test_body_asl test_asl_gate test_asl_ast test_resolver test_anvil_native test_anvil_vtable test_attribute_grammar test_error_codes test_value_fragment test_element_identity test_types test_schema test_expansion_budget test_refuse_includes test_include_default test_include_reader test_find_statement test_failed_document test_abi_level test_spec_check test_positions test_script_traps test_hash_flood test_dup_flood test_member_seam test_member_view test_member_link $(UNIT_CASES) test_member_dag test_attr_inherit test_statement_form

all: $(BIN)/test_version \
	$(BIN)/test_module \
	$(BIN)/test_document \
	$(BIN)/test_registry \
	$(BIN)/test_header \
	$(BIN)/test_source \
	$(BIN)/test_body_amp \
	$(BIN)/test_body_aml \
	$(BIN)/test_body_asl \
	$(BIN)/test_asl_gate \
	$(BIN)/test_asl_ast \
	$(BIN)/test_resolver \
	$(BIN)/test_anvil_native \
	$(BIN)/test_anvil_vtable \
	$(BIN)/test_attribute_grammar \
	$(BIN)/test_error_codes \
	$(BIN)/test_value_fragment \
	$(BIN)/test_element_identity \
	$(BIN)/test_types \
	$(BIN)/test_schema \
	$(BIN)/test_expansion_budget \
	$(BIN)/test_refuse_includes \
	$(BIN)/test_include_default \
	$(BIN)/test_include_reader \
	$(BIN)/test_find_statement \
	$(BIN)/test_member_seam \
	$(BIN)/test_member_view \
	$(BIN)/test_member_link \
	$(BIN)/test_member_dag \
	$(BIN)/test_attr_inherit \
	$(BIN)/test_statement_form \
	$(BIN)/test_failed_document \
	$(BIN)/test_abi_level \
	$(BIN)/test_positions \
	$(BIN)/test_spec_check \
	$(BIN)/test_script_traps \
	$(BIN)/test_writer \
	$(BIN)/test_writer_roundtrip \
	$(BIN)/test_builder \
	$(BIN)/test_builder_roundtrip \
	$(BIN)/test_counted_blob \
	$(BIN)/test_hash_flood \
	$(BIN)/test_dup_flood
# test_writer links the writer and testbit only - no reader code at all.
$(BIN)/test_writer: test_writer.c $(WRITER_SRCS) $(TESTBIT_SRC)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_writer: $(BIN)/test_writer

test_writer: $(BIN)/test_writer
	$(call run_test_bin,test_writer)

$(BIN)/test_writer_roundtrip: test_writer_roundtrip.c $(WRITER_SRCS) $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_writer_roundtrip: $(BIN)/test_writer_roundtrip

test_writer_roundtrip: $(BIN)/test_writer_roundtrip
	$(call run_test_bin,test_writer_roundtrip)

# test_builder links the writer add-on and testbit only - no reader code at all.
$(BIN)/test_builder: test_builder.c $(WRITER_SRCS) $(TESTBIT_SRC)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_builder: $(BIN)/test_builder

test_builder: $(BIN)/test_builder
	$(call run_test_bin,test_builder)

$(BIN)/test_builder_roundtrip: test_builder_roundtrip.c $(WRITER_SRCS) $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_builder_roundtrip: $(BIN)/test_builder_roundtrip

test_builder_roundtrip: $(BIN)/test_builder_roundtrip
	$(call run_test_bin,test_builder_roundtrip)

# test_counted_blob (FR-2612-anvl-grammar-010) goes through the reader, the writer, the builder and the schema.
$(BIN)/test_counted_blob: test_counted_blob.c $(WRITER_SRCS) $(SCHEMA_LIB) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_counted_blob: $(BIN)/test_counted_blob

test_counted_blob: $(BIN)/test_counted_blob
	$(call run_test_bin,test_counted_blob)

# test_hash_flood (BR-2612-anvl-core-001): colliding names through the reader, schema, types, writer and builder.
# getrandom is wrapped so the /dev/urandom fallback can be exercised.
$(BIN)/test_hash_flood: test_hash_flood.c $(WRITER_SRCS) $(SCHEMA_LIB) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) -Wl,--wrap=getrandom $^ -lpthread -o $@

build_test_hash_flood: $(BIN)/test_hash_flood

test_hash_flood: $(BIN)/test_version $(BIN)/test_hash_flood
	$(call run_test_bin,test_hash_flood)

# test_dup_flood (BR-2612-anvl-parser-006): the parser's and builder's duplicate checks stay linear.
$(BIN)/test_dup_flood: test_dup_flood.c $(WRITER_SRCS) $(ANVIL_SRCS) $(TESTBIT_SRC)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $(filter-out $(ANVL)/src/core/keyed_hash.c,$(WRITER_SRCS)) $(ANVIL_SRCS) test_dup_flood.c $(TESTBIT_SRC) -lpthread -o $@

build_test_dup_flood: $(BIN)/test_dup_flood

test_dup_flood: $(BIN)/test_version $(BIN)/test_dup_flood
	$(call run_test_bin,test_dup_flood)

# test_types links src/anvil_types.c (TYPES_LIB) instead of plain ANVIL_SRCS
# — the one binary in this suite that needs the opt-in type registry.
$(BIN)/test_types: test_types.c $(TYPES_LIB) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_types: $(BIN)/test_types

test_types: $(BIN)/test_version $(BIN)/test_types
	$(call run_test_bin,test_types)
	@if [ -z "$(filter build val,$(MAKECMDGOALS))" ]; then \
		$(BIN)/test_version; \
	fi

# test_schema links src/schema/schema.c (SCHEMA_LIB, which already includes TYPES_LIB) —
# the one binary in this suite that needs the schema add-on.
$(BIN)/test_schema: test_schema.c $(SCHEMA_LIB) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_schema: $(BIN)/test_schema

test_schema: $(BIN)/test_version $(BIN)/test_schema
	$(call run_test_bin,test_schema)
	@if [ -z "$(filter build val,$(MAKECMDGOALS))" ]; then \
		$(BIN)/test_version; \
	fi

# test_expansion_budget loads a schema document too, so it links SCHEMA_LIB.
$(BIN)/test_expansion_budget: test_expansion_budget.c $(SCHEMA_LIB) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_expansion_budget: $(BIN)/test_expansion_budget

test_expansion_budget: $(BIN)/test_version $(BIN)/test_expansion_budget
	$(call run_test_bin,test_expansion_budget)
	@if [ -z "$(filter build val,$(MAKECMDGOALS))" ]; then \
		$(BIN)/test_version; \
	fi

# test_refuse_includes (BR-2612-anvl-load-001) counts the file calls of a load, so the calls are wrapped at link time.
REFUSE_WRAP = -Wl,--wrap=fopen,--wrap=open,--wrap=openat,--wrap=stat,--wrap=lstat,--wrap=fstat,--wrap=access,--wrap=realpath,--wrap=opendir
$(BIN)/test_refuse_includes: test_refuse_includes.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $(REFUSE_WRAP) $^ -o $@

build_test_refuse_includes: $(BIN)/test_refuse_includes

test_refuse_includes: $(BIN)/test_version $(BIN)/test_refuse_includes
	$(call run_test_bin,test_refuse_includes)

# test_include_default (BR-2612-anvl-load-003): the include default per entry point, and the anvil-dump switches.
$(BIN)/test_include_default: test_include_default.c $(ANVIL_SRCS) $(TESTBIT_SRC)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_include_default: $(BIN)/test_include_default

test_include_default: $(BIN)/test_version $(BIN)/test_include_default
	$(call run_test_bin,test_include_default)

# test_include_reader (FR-2612-anvl-load-001): the per-load include reader and the folder reader.
$(BIN)/test_include_reader: test_include_reader.c $(ANVIL_SRCS) $(TESTBIT_SRC)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -lpthread -o $@

build_test_include_reader: $(BIN)/test_include_reader

test_include_reader: $(BIN)/test_version $(BIN)/test_include_reader
	$(call run_test_bin,test_include_reader)

# test_failed_document reads conformance/cases/failed-document (what a failed load exposes) through the public API only.
$(BIN)/test_failed_document: test_failed_document.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_failed_document: $(BIN)/test_failed_document

test_failed_document: $(BIN)/test_version $(BIN)/test_failed_document
	$(call run_test_bin,test_failed_document)

# test_abi_level (FR-2612-anvl-api-006): the level getters, and scripts/check-abi-level.sh on scratch fixtures.
$(BIN)/test_abi_level: test_abi_level.c $(ANVIL_SRCS) $(TESTBIT_SRC)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_abi_level: $(BIN)/test_abi_level

test_abi_level: $(BIN)/test_version $(BIN)/test_abi_level
	$(call run_test_bin,test_abi_level)

# test_positions (FR-2612-anvl-api-005): source positions of values, statements and attributes, through the public flat API.
$(BIN)/test_positions: test_positions.c $(ANVIL_SRCS) $(TESTBIT_SRC)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_positions: $(BIN)/test_positions

test_positions: $(BIN)/test_version $(BIN)/test_positions
	$(call run_test_bin,test_positions)

# test_spec_check (FR-2612-anvl-spec-002): spec/language/tools/spec_check.py --check-current on scratch spec trees; links testbit only.
$(BIN)/test_spec_check: test_spec_check.c $(TESTBIT_SRC)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_spec_check: $(BIN)/test_spec_check

test_spec_check: $(BIN)/test_version $(BIN)/test_spec_check
	$(call run_test_bin,test_spec_check)

# test_script_traps (BR-2612-anvl-tooling-019): an INT or TERM stops the gate scripts in scripts/; links testbit only.
$(BIN)/test_script_traps: test_script_traps.c $(TESTBIT_SRC)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_script_traps: $(BIN)/test_script_traps

test_script_traps: $(BIN)/test_version $(BIN)/test_script_traps
	$(call run_test_bin,test_script_traps)

$(BIN)/test_find_statement: test_find_statement.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_find_statement: $(BIN)/test_find_statement

test_find_statement: $(BIN)/test_version $(BIN)/test_find_statement
	$(call run_test_bin,test_find_statement)

$(BIN)/test_member_seam: test_member_seam.c $(ANVIL_SRCS) $(TESTBIT_SRC)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_member_seam: $(BIN)/test_member_seam

test_member_seam: $(BIN)/test_version $(BIN)/test_member_seam
	$(call run_test_bin,test_member_seam)

$(BIN)/test_member_view: test_member_view.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_member_view: $(BIN)/test_member_view

test_member_view: $(BIN)/test_version $(BIN)/test_member_view
	$(call run_test_bin,test_member_view)

# test_attr_inherit (FR-2612-anvl-spec-007): inherited attributes; it fails Resolution's allocations one by one.
$(BIN)/test_attr_inherit: test_attr_inherit.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=mod_resolve_context $^ -o $@

build_test_attr_inherit: $(BIN)/test_attr_inherit

test_attr_inherit: $(BIN)/test_version $(BIN)/test_attr_inherit
	$(call run_test_bin,test_attr_inherit)

# test_statement_form (FR-2612-anvl-api-008): a statement's form and base name.
$(BIN)/test_statement_form: test_statement_form.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_statement_form: $(BIN)/test_statement_form

test_statement_form: $(BIN)/test_version $(BIN)/test_statement_form
	$(call run_test_bin,test_statement_form)

# test_member_link fails Resolution's allocations one by one, so those calls are wrapped at link time.
$(BIN)/test_member_link: test_member_link.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=mod_resolve_context $^ -o $@

build_test_member_link: $(BIN)/test_member_link

test_member_link: $(BIN)/test_version $(BIN)/test_member_link
	$(call run_test_bin,test_member_link)

$(BIN)/test_member_dag: test_member_dag.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_member_dag: $(BIN)/test_member_dag

test_member_dag: $(BIN)/test_version $(BIN)/test_member_dag
	$(call run_test_bin,test_member_dag)

$(BIN)/test_version: test_version.c $(ANVIL_SRCS) $(TESTBIT_SRC)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_version: $(BIN)/test_version

test_version: $(BIN)/test_version
	$(call run_test_bin,test_version)

$(BIN)/test_module: test_module.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_module: $(BIN)/test_module

test_module: $(BIN)/test_version $(BIN)/test_module
	$(call run_test_bin,test_module)
	@if [ -z "$(filter build val,$(MAKECMDGOALS))" ]; then \
		$(BIN)/test_version; \
	fi

$(BIN)/test_document: test_document.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_document: $(BIN)/test_document

test_document: $(BIN)/test_version $(BIN)/test_document
	$(call run_test_bin,test_document)
	@if [ -z "$(filter build val,$(MAKECMDGOALS))" ]; then \
		$(BIN)/test_version; \
	fi

$(BIN)/test_registry: test_registry.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_registry: $(BIN)/test_registry

test_registry: $(BIN)/test_version $(BIN)/test_registry
	$(call run_test_bin,test_registry)
	@if [ -z "$(filter build val,$(MAKECMDGOALS))" ]; then \
		$(BIN)/test_version; \
	fi

$(BIN)/test_header: test_header.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_header: $(BIN)/test_header

test_header: $(BIN)/test_version $(BIN)/test_header
	$(call run_test_bin,test_header)
	@if [ -z "$(filter build val,$(MAKECMDGOALS))" ]; then \
		$(BIN)/test_version; \
	fi

$(BIN)/test_source: test_source.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_source: $(BIN)/test_source

test_source: $(BIN)/test_version $(BIN)/test_source
	$(call run_test_bin,test_source)
	@if [ -z "$(filter build val,$(MAKECMDGOALS))" ]; then \
		$(BIN)/test_version; \
	fi

$(BIN)/test_body_amp: test_body_amp.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_body_amp: $(BIN)/test_body_amp

test_body_amp: $(BIN)/test_version $(BIN)/test_body_amp
	$(call run_test_bin,test_body_amp)
	@if [ -z "$(filter build val,$(MAKECMDGOALS))" ]; then \
		$(BIN)/test_version; \
	fi

$(BIN)/test_asl_gate: test_asl_gate.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_asl_gate: $(BIN)/test_asl_gate

test_asl_gate: $(BIN)/test_version $(BIN)/test_asl_gate
	$(call run_test_bin,test_asl_gate)
	@if [ -z "$(filter build val,$(MAKECMDGOALS))" ]; then \
		$(BIN)/test_version; \
	fi

$(BIN)/test_body_aml: test_body_aml.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_body_aml: $(BIN)/test_body_aml

test_body_aml: $(BIN)/test_version $(BIN)/test_body_aml
	$(call run_test_bin,test_body_aml)
	@if [ -z "$(filter build val,$(MAKECMDGOALS))" ]; then \
		$(BIN)/test_version; \
	fi

# AnvlScript boundary-reader suite: its contexts set the internal allow_script flag, so the
# fixtures are read (a default load refuses them with 2012 -- see test_asl_gate.c).
$(BIN)/test_body_asl: test_body_asl.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_body_asl: $(BIN)/test_body_asl

test_body_asl: $(BIN)/test_version $(BIN)/test_body_asl
	$(call run_test_bin,test_body_asl)
	@if [ -z "$(filter build val,$(MAKECMDGOALS))" ]; then \
		$(BIN)/test_version; \
	fi

# The real ScriptEngine body/AST parser: the only test target that pulls in src/asl/asl_body_parser.c,
# which is not part of the core library ($(ANVIL_SRCS)); it is built only for its own tests.
$(BIN)/test_asl_ast: test_asl_ast.c $(ANVIL_SRCS) $(ANVL)/src/asl/asl_body_parser.c $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_asl_ast: $(BIN)/test_asl_ast

test_asl_ast: $(BIN)/test_version $(BIN)/test_asl_ast
	$(call run_test_bin,test_asl_ast)
	@if [ -z "$(filter build val,$(MAKECMDGOALS))" ]; then \
		$(BIN)/test_version; \
	fi

$(BIN)/test_resolver: test_resolver.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_resolver: $(BIN)/test_resolver

test_resolver: $(BIN)/test_version $(BIN)/test_resolver
	$(call run_test_bin,test_resolver)
	@if [ -z "$(filter build val,$(MAKECMDGOALS))" ]; then \
		$(BIN)/test_version; \
	fi

$(BIN)/test_anvil_native: test_anvil_native.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_anvil_native: $(BIN)/test_anvil_native

test_anvil_native: $(BIN)/test_version $(BIN)/test_anvil_native
	$(call run_test_bin,test_anvil_native)
	@if [ -z "$(filter build val,$(MAKECMDGOALS))" ]; then \
		$(BIN)/test_version; \
	fi

$(BIN)/test_anvil_vtable: test_anvil_vtable.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_anvil_vtable: $(BIN)/test_anvil_vtable

test_anvil_vtable: $(BIN)/test_version $(BIN)/test_anvil_vtable
	$(call run_test_bin,test_anvil_vtable)
	@if [ -z "$(filter build val,$(MAKECMDGOALS))" ]; then \
		$(BIN)/test_version; \
	fi

$(BIN)/test_attribute_grammar: test_attribute_grammar.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_attribute_grammar: $(BIN)/test_attribute_grammar

test_attribute_grammar: $(BIN)/test_version $(BIN)/test_attribute_grammar
	$(call run_test_bin,test_attribute_grammar)
	@if [ -z "$(filter build val,$(MAKECMDGOALS))" ]; then \
		$(BIN)/test_version; \
	fi

# error_code_pins.h is the committed, hand-maintained pin table of the stable error codes. Nothing generates it.
$(BIN)/test_error_codes: test_error_codes.c error_code_pins.h $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $(filter-out %.h,$^) -o $@

build_test_error_codes: $(BIN)/test_error_codes

test_error_codes: $(BIN)/test_version $(BIN)/test_error_codes
	$(call run_test_bin,test_error_codes)
	@if [ -z "$(filter build val,$(MAKECMDGOALS))" ]; then \
		$(BIN)/test_version; \
	fi

$(BIN)/test_value_fragment: test_value_fragment.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_value_fragment: $(BIN)/test_value_fragment

test_value_fragment: $(BIN)/test_version $(BIN)/test_value_fragment
	$(call run_test_bin,test_value_fragment)
	@if [ -z "$(filter build val,$(MAKECMDGOALS))" ]; then \
		$(BIN)/test_version; \
	fi

$(BIN)/test_element_identity: test_element_identity.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER) $(TEST_DEBUG)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) $^ -o $@

build_test_element_identity: $(BIN)/test_element_identity

test_element_identity: $(BIN)/test_version $(BIN)/test_element_identity
	$(call run_test_bin,test_element_identity)
	@if [ -z "$(filter build val,$(MAKECMDGOALS))" ]; then \
		$(BIN)/test_version; \
	fi

# Shorthand aliases: make core [val|build] -> make test_module [val|build]
$(UNIT_CASES): %: test_%
	@:

# Mode-switch goal for: make test_module val
val:
	@:

# Mode-switch goal for: make test_module build
build:
	@:

# Mode-switch goal for: make fixtures test
test:
	@:

# Inactive test targets (kept as placeholders while test files are absent in test/unit/):
# $(BIN)/test_amp_collections: test_amp_collections.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER)
# 	@mkdir -p $(BIN)
# 	$(CC) $(CFLAGS) $^ -o $@
#
# test_amp_collections: $(BIN)/test_version $(BIN)/test_amp_collections
# 	@$(BIN)/test_amp_collections
# 	@$(BIN)/test_version
#
# $(BIN)/test_module: test_module.c $(ANVIL_SRCS) $(TESTBIT_SRC)
# 	@mkdir -p $(BIN)
# 	$(CC) $(CFLAGS) $^ -o $@
#
# test_module: $(BIN)/test_version $(BIN)/test_module
# 	@$(BIN)/test_module
# 	@$(BIN)/test_version
#
# $(BIN)/test_parser_core: test_parser_core.c $(ANVIL_SRCS) $(TESTBIT_SRC) $(TEST_HELPER)
# 	@mkdir -p $(BIN)
# 	$(CC) $(CFLAGS) $^ -o $@
#
# test_parser_core: $(BIN)/test_version $(BIN)/test_parser_core
# 	@$(BIN)/test_parser_core
# 	@$(BIN)/test_version

test_release: $(LIB_RELEASE) $(TESTBIT_SRC)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) test_module.c $(TEST_HELPER) $(TEST_DEBUG) $(TESTBIT_SRC) $(LIB_RELEASE) -o $(BIN)/rel_test_module
	$(CC) $(CFLAGS) test_version.c          $(TESTBIT_SRC) $(LIB_RELEASE) -o $(BIN)/rel_test_version
	@echo "-- release QC --"
	@$(BIN)/rel_test_module
	@$(BIN)/rel_test_version

clean:
	rm -rf $(BIN)/*
