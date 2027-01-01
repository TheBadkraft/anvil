# Conformance error-code coverage (FR-2610-anvl-conformance-002)

> Since 2026-12-31 (FR-2612-anvl-asl-001) there is no `WITH_ASL` switch. Read "with WITH_ASL=0" below as "through the public API": no public load may read AnvilScript (an internal per-load flag, off), and 5106 comes from the body parser, which is in no library build.

`include/errors.h` declares 108 internal error codes (`anvl_err_code`). The conformance corpus (`conformance/cases/`)
reaches **57** of them (4054 added by BR-2611-anvl-resolver-002) (BR-2610-anvl-parser-005 raised it from 41; see the section at the end). The other 51 cannot be produced by any input to the reader as built (`WITH_ASL=0`). This was
established three ways: (1) a search of `src/` for a site that records each code finds none for most of them (the
rest are listed with their reason below); (2) 200000 generated and mutated documents and fragments
(`conformance/fuzz` generator, seed 7, one 200k chunk under the memory cap) reached no code outside the 40 the corpus held
before this ticket, plus 3009; (3) targeted inputs for every code that does have a recording site (`coverage/errors/`,
`coverage/includes/`), which found 9002.

The codes added by this ticket: **3009** `ANVL_ERR_PARSER_EXPECTED_TUPLE_CLOSE` (an unclosed tuple that ends after a
comma: `coverage/errors/tuple_unclosed_after_comma.anvl`) and **9002** `ANVL_ERR_INVALID_ARGUMENT` (an include whose
joined path is 1024 bytes or more: `coverage/includes/path_len_1006.anvl`).

Many of the unreachable codes are names for mistakes that native reports under a different code or accepts silently.
Examples, each a corpus case: a duplicate attribute key (`errors/attr_duplicate_key.anvl`), a keyword as an attribute name
(`errors/attr_keyword_key.anvl`), a duplicate object field (`errors/object_duplicate_field.anvl`), a reference to a name that does not
exist (`errors/varref_missing_target.anvl`), inheritance from a scalar (`errors/inherit_from_scalar.anvl`), an empty attribute
block (`errors/empty_attr_block.anvl`, 2007), a trailing comma in an object (4017), a second shebang (2005), a module
attribute after a statement (2001). These are candidate defects or spec questions for the owner, not for the corpus: the dumps
record what native does today, and a port must match it.

| code | name | in corpus | first case, or why it cannot be reached |
|---|---|---|---|
| 0 | `ANVL_ERR_NONE` | no | Not an error: the dump writes it when native fails before it records anything (an unreadable root file). An input is a file that exists, so the corpus cannot hold one. |
| 1001 | `ANVL_ERR_IO_FILE_READ` | no | Raised only when the root file cannot be read. An included file that fails is reported as 4204. |
| 1002 | `ANVL_ERR_IO_FILE_NOT_FOUND` | no | Raised only when the root file does not exist. An included file that does not exist is 4204. |
| 1003 | `ANVL_ERR_IO_INVALID_PATH` | no | Raised for an empty or invalid root path, never for document content. An include with such a path is 4204. |
| 2000 | `ANVL_ERR_PARSER_INITIALIZATION_FAILED` | no | Written only when the parser cannot be set up or fails without recording a cause (out of memory). |
| 2001 | `ANVL_ERR_PARSER_EXPECTED_IDENTIFIER` | yes (59 dumps) | `coverage/columns/bom_ok.anvl` |
| 2002 | `ANVL_ERR_PARSER_EXPECTED_ASSIGN` | yes (32 dumps) | `coverage/columns/before_assign__bad_utf8.anvl` |
| 2003 | `ANVL_ERR_PARSER_EXPECTED_VALUE` | yes (69 dumps) | `coverage/columns/mb_ident_value.anvl` |
| 2004 | `ANVL_ERR_PARSER_MULTIPLE_SHEBANG` | yes (8 dumps) | `coverage/errors/second_shebang.anvl` |
| 2005 | `ANVL_ERR_PARSER_SHEBANG_AFTER_STATEMENTS` | yes (6 dumps) | `coverage/errors/shebang_after_statement.anvl` |
| 2006 | `ANVL_ERR_PARSER_INVALID_VALUE_IN_ATTRIBUTE` | yes (9 dumps) | `coverage/errors/attr_value_array.anvl` |
| 2007 | `ANVL_ERR_PARSER_INVALID_IDENTIFIER` | no | Nothing records it any more (BR-2610-anvl-parser-005): its only producer was an invalid attribute key, which is now 4012 (`errors/attr_invalid_key_digit.anvl`), or 2008 for an empty block. |
| 2008 | `ANVL_ERR_PARSER_EMPTY_ATTRIBUTE_BLOCK` | yes (4 dumps) | `coverage/errors/attr_empty_with_comment.anvl` |
| 2009 | `ANVL_ERR_PARSER_VARREF_NOT_ALLOWED_IN_ATTRIBUTE` | yes (3 dumps) | `grammar/attr_varref_value.anvl` |
| 2010 | `ANVL_ERR_PARSER_VARREF_NOT_ALLOWED_IN_FRAGMENT` | yes (2 dumps) | `unit/value_fragment_L114.frag` |
| 2011 | `ANVL_ERR_PARSER_INVALID_SHEBANG_DIALECT` | yes (18 dumps) | `coverage/errors/shebang_asl_short.anvl` |
| 2012 | `ANVL_ERR_HEADER_ASL_NOT_SUPPORTED` | yes (30 dumps) | `coverage/errors/asl_dialect_without_asl.anvl` |
| 3001 | `ANVL_ERR_PARSER_EXPECTED_OBJECT_FIELD` | yes (5 dumps) | `coverage/errors/object_key_missing_after_field.anvl` |
| 3002 | `ANVL_ERR_PARSER_EXPECTED_OBJECT_VALUE` | no | Declared and named in `errors.c`, but nothing in `src/` ever records it; native reports the mistake under another code or accepts it. See the cases named in the section below. |
| 3003 | `ANVL_ERR_PARSER_EXPECTED_OBJECT_CLOSE` | yes (3 dumps) | `coverage/errors/object_unclosed_eof.anvl` |
| 3004 | `ANVL_ERR_PARSER_TRAILING_COMMA_IN_OBJECT` | yes (6 dumps) | `coverage/errors/object_trailing_comma_after_object.anvl` |
| 3007 | `ANVL_ERR_PARSER_MISSING_COMMA_IN_ARRAY` | yes (9 dumps) | `coverage/columns/mb_fragment_error.frag` |
| 3008 | `ANVL_ERR_PARSER_EXPECTED_ARRAY_CLOSE` | yes (2 dumps) | `coverage/errors/tuple_unclosed_in_array.anvl` |
| 3009 | `ANVL_ERR_PARSER_EXPECTED_TUPLE_CLOSE` | yes (7 dumps) | `coverage/errors/tuple_unclosed.frag` |
| 3010 | `ANVL_ERR_PARSER_EMPTY_OBJECT_NOT_ALLOWED` | yes (5 dumps) | `coverage/errors/empty_object.anvl` |
| 3011 | `ANVL_ERR_PARSER_EMPTY_ARRAY_NOT_ALLOWED` | no | A synonym of 4009 (`errors/empty_array.anvl`); no input gets a generic code, so native keeps reporting 4009. Left as is (BR-2610-anvl-parser-005). |
| 3012 | `ANVL_ERR_PARSER_EMPTY_TUPLE_NOT_ALLOWED` | yes (4 dumps) | `coverage/errors/empty_tuple.anvl` |
| 3013 | `ANVL_ERR_PARSER_TUPLE_TOO_FEW_ELEMENTS` | yes (7 dumps) | `coverage/errors/tuple_one_element.anvl` |
| 3014 | `ANVL_ERR_PARSER_MISSING_COMMA_IN_ATTRIBUTES` | yes (3 dumps) | `coverage/errors/attr_missing_comma_flags.anvl` |
| 3015 | `ANVL_ERR_PARSER_UNEXPECTED_MODULE_ATTRIBUTES` | yes (5 dumps) | `coverage/errors/module_attr_after_statement.anvl` |
| 3016 | `ANVL_ERR_PARSER_EXPECTED_COLON` | no | No input fits: a missing `:=` is 2002 (`errors/assign_equals.anvl`), and no other position expects a colon. Left reserved (BR-2610-anvl-parser-005). |
| 3100 | `ANVL_ERR_PARSER_UNEXPECTED_TOKEN` | yes (37 dumps) | `coverage/errors/amp_no_shebang.amp` |
| 4001 | `ANVL_ERR_PARSER_DUPLICATE_FIELD_IN_OBJECT` | yes (11 dumps) | `coverage/errors/object_duplicate_assign_then_block.anvl` |
| 4002 | `ANVL_ERR_PARSER_INVALID_KEY_IN_OBJECT` | yes (9 dumps) | `coverage/errors/object_key_attribute_block.anvl` |
| 4003 | `ANVL_ERR_PARSER_IDENTIFIER_IS_KEYWORD` | yes (27 dumps) | `coverage/errors/amp_import_not_allowed.amp` |
| 4004 | `ANVL_ERR_PARSER_ATTRIBUTE_IS_KEYWORD` | yes (15 dumps) | `coverage/errors/attr_key_keyword_false.anvl` |
| 4005 | `ANVL_ERR_PARSER_TUPLE_TOO_SHORT` | no | A synonym of 3013 (`errors/tuple_one_element.anvl`); no input gets a generic code, so native keeps reporting 3013. Left as is (BR-2610-anvl-parser-005). |
| 4006 | `ANVL_ERR_PARSER_EXPECTED_COMMA_IN_TUPLE` | yes (4 dumps) | `coverage/errors/tuple_missing_comma_eof.anvl` |
| 4007 | `ANVL_ERR_PARSER_EMPTY_TUPLE_ELEMENT` | yes (5 dumps) | `coverage/errors/tuple_empty_element.frag` |
| 4008 | `ANVL_ERR_PARSER_ROCKET_OP_NOT_VALID` | no | Reserved, out of scope for BR-2610-anvl-parser-005 (backlogged as FR-2610-anvl-errors-001); declared and named in `errors.c`, but nothing in `src/` ever records it; native reports the mistake under another code or accepts it. See the cases named in the section below. |
| 4009 | `ANVL_ERR_PARSER_ARRAY_CANNOT_BE_EMPTY` | yes (5 dumps) | `coverage/errors/empty_array.anvl` |
| 4010 | `ANVL_ERR_PARSER_ASSIGNMENT_NOT_ALLOWED_HERE` | no | Reserved, out of scope for BR-2610-anvl-parser-005 (backlogged as FR-2610-anvl-errors-001); declared and named in `errors.c`, but nothing in `src/` ever records it; native reports the mistake under another code or accepts it. See the cases named in the section below. |
| 4011 | `ANVL_ERR_PARSER_INVALID_ATTRIBUTE_BLOCK` | yes (7 dumps) | `coverage/errors/attr_not_a_block.anvl` |
| 4012 | `ANVL_ERR_PARSER_INVALID_ATTRIBUTE` | yes (12 dumps) | `coverage/columns/mb_attr_error.anvl` |
| 4013 | `ANVL_ERR_PARSER_DUPLICATE_ATTRIBUTE_KEY` | yes (9 dumps) | `coverage/errors/attr_duplicate_flag.anvl` |
| 4014 | `ANVL_ERR_PARSER_ATTRIBUTES_NOT_ALLOWED_ON_TYPE` | no | Reserved, out of scope for BR-2610-anvl-parser-005 (backlogged as FR-2610-anvl-errors-001); declared and named in `errors.c`, but nothing in `src/` ever records it; native reports the mistake under another code or accepts it. See the cases named in the section below. |
| 4015 | `ANVL_ERR_ANON_BLOCK_REDECLARATION` | no | Not used: a block and a later name collision at top level is 4053 (`errors/document_duplicate_name.anvl`, `errors/object_duplicate_assign_then_block.anvl` is 4001 in an object), because a second statement with the same name is already caught where it happens, whatever the form of either: 4053 at top level, 4001 inside an object. Owner decision 2026-10-30: stays reserved and unused. |
| 4016 | `ANVL_ERR_PARSER_UNTERMINATED_COMMENT` | yes (13 dumps) | `coverage/errors/block_comment_unterminated.anvl` |
| 4017 | `ANVL_ERR_PARSER_UNTERMINATED_STATEMENT` | yes (67 dumps) | `coverage/columns/multiline_string__bad_utf8.anvl` |
| 4018 | `ANVL_ERR_PARSER_VALUE_IS_KEYWORD` | yes (5 dumps) | `grammar/bare_import.anvl` |
| 4019 | `ANVL_ERR_PARSER_INVALID_BLOB_TAG` | yes (5 dumps) | `coverage/errors/blob_tag_invalid.anvl` |
| 4020 | `ANVL_ERR_PARSER_INHERITANCE_REQUIRES_OBJECT` | yes (17 dumps) | `coverage/errors/inherit_from_array.anvl` |
| 4021 | `ANVL_ERR_PARSER_INVALID_BARE_LITERAL` | yes (2 dumps) | `unit/body_amp_L1029.anvl` |
| 4022 | `ANVL_ERR_PARSER_NESTED_BASE` | yes (20 dumps) | `coverage/errors/nested_base_reproduction.anvl` (BR-2611-anvl-resolver-001; only a top-level statement may have a base) |
| 4050 | `ANVL_ERR_RESOLVER_CYCLE_DETECTED` | yes (4 dumps) | `coverage/errors/inherit_cycle.anvl` |
| 4051 | `ANVL_ERR_RESOLVER_MISSING_BASE` | yes (4 dumps) | `coverage/errors/inherit_unknown_base.anvl` |
| 4052 | `ANVL_ERR_CANNOT_INHERIT_FROM_ANONYMOUS` | yes (2 dumps) | `coverage/errors/inherit_from_anonymous.anvl` |
| 4053 | `ANVL_ERR_RESOLVER_DUPLICATE_IDENTIFIER` | yes (17 dumps) | `coverage/errors/document_duplicate_name.anvl` |
| 4054 | `ANVL_ERR_RESOLVER_REFERENCE_CYCLE` | yes (68 dumps) | `refcycle/err/self_object.anvl` (BR-2611-anvl-resolver-002; a `$` reference that leads back to a container holding it) |
| 4101 | `ANVL_ERR_VARS_BLOCK_ALREADY_DEFINED` | no | For the `vars` block, an AnvilScript feature: with WITH_ASL=0 `vars` is a reserved word and `vars { ... }` is 4003 (`errors/vars_block_is_keyword.anvl`). Nothing records it. |
| 4102 | `ANVL_ERR_VARS_NOT_FIRST` | no | For the `vars` block, an AnvilScript feature: with WITH_ASL=0 `vars` is a reserved word and `vars { ... }` is 4003 (`errors/vars_block_is_keyword.anvl`). Nothing records it. |
| 4103 | `ANVL_ERR_VARS_DUPLICATE_KEY` | no | For the `vars` block, an AnvilScript feature: with WITH_ASL=0 `vars` is a reserved word and `vars { ... }` is 4003 (`errors/vars_block_is_keyword.anvl`). Nothing records it. |
| 4104 | `ANVL_ERR_VARS_CIRCULAR_REF` | no | For the `vars` block, an AnvilScript feature: with WITH_ASL=0 `vars` is a reserved word and `vars { ... }` is 4003 (`errors/vars_block_is_keyword.anvl`). Nothing records it. |
| 4105 | `ANVL_ERR_VARS_KEY_NOT_FOUND` | no | For the `vars` block, an AnvilScript feature: with WITH_ASL=0 `vars` is a reserved word and `vars { ... }` is 4003 (`errors/vars_block_is_keyword.anvl`). Nothing records it. |
| 4201 | `ANVL_ERR_INCLUDE_NOT_FIRST` | yes (9 dumps) | `coverage/errors/include_after_attr_and_statement.anvl` |
| 4202 | `ANVL_ERR_INCLUDE_AMP_FORBIDDEN` | yes (3 dumps) | `coverage/errors/amp_include_not_allowed.amp` |
| 4203 | `ANVL_ERR_INCLUDE_DUPLICATE_ALIAS` | no | Not enforced: the reference has no include aliases ("no aliasing and no namespaces"), so there is nothing to duplicate. Owner decision 2026-10-30: stays reserved and unused. |
| 4204 | `ANVL_ERR_INCLUDE_FILE_NOT_FOUND` | yes (12 dumps) | `coverage/includes/abs_missing.anvl` |
| 4206 | `ANVL_ERR_INCLUDE_CYCLIC` | yes (10 dumps) | `coverage/includes/mutual_a.anvl` |
| 4305 | `ANVL_ERR_IMPORT_MODULE_NOT_FOUND` | no | For `import`, an AnvilScript feature: with WITH_ASL=0 it is a reserved word (4003, `errors/import_in_aml.anvl`, `errors/amp_import_not_allowed.amp`). Nothing records it. |
| 4306 | `ANVL_ERR_IMPORT_IN_AMP` | no | For `import`, an AnvilScript feature: with WITH_ASL=0 it is a reserved word (4003, `errors/import_in_aml.anvl`, `errors/amp_import_not_allowed.amp`). Nothing records it. |
| 4307 | `ANVL_ERR_IMPORT_AFTER_STATEMENTS` | no | For `import`, an AnvilScript feature: with WITH_ASL=0 it is a reserved word (4003, `errors/import_in_aml.anvl`, `errors/amp_import_not_allowed.amp`). Nothing records it. |
| 4401 | `ANVL_ERR_AMP_ARRAY_ELEMENT_NOT_SCALAR` | yes (3 dumps) | `coverage/errors/amp_array_of_array.amp` |
| 4501 | `ANVL_ERR_SERIALIZER_AMP_OBJECT_NOT_ALLOWED` | no | Reserved, out of scope for BR-2610-anvl-parser-005 (backlogged as FR-2610-anvl-errors-001); declared and named in `errors.c`, but nothing in `src/` ever records it; native reports the mistake under another code or accepts it. See the cases named in the section below. |
| 4601 | `ANVL_ERR_SCHEMA_ATTR_MISSING` | no | Schema validation code. The reader never validates a schema, and nothing in `src/` records it as a load error (schema violations have their own diagnostic codes). |
| 4602 | `ANVL_ERR_SCHEMA_TYPE_UNRESOLVED` | no | Schema validation code. The reader never validates a schema, and nothing in `src/` records it as a load error (schema violations have their own diagnostic codes). |
| 4603 | `ANVL_ERR_SCHEMA_BASE_UNKNOWN` | no | Schema validation code. The reader never validates a schema, and nothing in `src/` records it as a load error (schema violations have their own diagnostic codes). |
| 4604 | `ANVL_ERR_SCHEMA_VALIDATION_REQUIRED` | no | Schema validation code. The reader never validates a schema, and nothing in `src/` records it as a load error (schema violations have their own diagnostic codes). |
| 4605 | `ANVL_ERR_SCHEMA_VALIDATION_TYPE_MISMATCH` | no | Schema validation code. The reader never validates a schema, and nothing in `src/` records it as a load error (schema violations have their own diagnostic codes). |
| 4606 | `ANVL_ERR_SCHEMA_VALIDATION_UNKNOWN_FIELD` | no | Schema validation code. The reader never validates a schema, and nothing in `src/` records it as a load error (schema violations have their own diagnostic codes). |
| 4701 | `ANVL_ERR_ASL_DUPLICATE_PARAMETER` | no | AnvilScript only (asl_parser.c): `#!asl` is rejected with 2012 before any script is read while WITH_ASL=0. |
| 4702 | `ANVL_ERR_ASL_VARARG_NOT_LAST` | no | AnvilScript only, as 4701. |
| 4703 | `ANVL_ERR_ASL_UNTERMINATED_BODY` | no | AnvilScript only, as 4701. |
| 5001 | `ANVL_ERR_PARSER_UNEXPECTED_CHAR` | yes (17 dumps) | `coverage/columns/before_assign__ctrl.anvl` |
| 5002 | `ANVL_ERR_PARSER_UNTERMINATED_STRING` | yes (16 dumps) | `coverage/columns/error_at_eof_after_tab.anvl` |
| 5003 | `ANVL_ERR_PARSER_UNTERMINATED_BLOB` | yes (5 dumps) | `coverage/errors/blob_tagged_unterminated.anvl` |
| 5004 | `ANVL_ERR_PARSER_IO_ERROR` | no | Reserved, out of scope for BR-2610-anvl-parser-005 (backlogged as FR-2610-anvl-errors-001); declared and named in `errors.c`, but nothing in `src/` ever records it; native reports the mistake under another code or accepts it. See the cases named in the section below. |
| 5005 | `ANVL_ERR_PARSER_EXPECTED_BACKTICK` | yes (6 dumps) | `grammar/blob_tag_32.anvl` |
| 5006 | `ANVL_ERR_PARSER_UNTERMINATED_FREEFORM` | no | Reserved, out of scope for BR-2610-anvl-parser-005 (backlogged as FR-2610-anvl-errors-001); declared and named in `errors.c`, but nothing in `src/` ever records it; native reports the mistake under another code or accepts it. See the cases named in the section below. |
| 5007 | `ANVL_ERR_PARSER_INVALID_HEX_LITERAL` | no | Reserved, out of scope for BR-2610-anvl-parser-005 (backlogged as FR-2610-anvl-errors-001); declared and named in `errors.c`, but nothing in `src/` ever records it; native reports the mistake under another code or accepts it. See the cases named in the section below. |
| 5008 | `ANVL_ERR_PARSER_INVALID_EXPONENT` | yes (21 dumps) | `coverage/columns/error_on_last_byte.anvl` |
| 5009 | `ANVL_ERR_PARSER_INVALID_NUMBER` | yes (43 dumps) | `coverage/columns/comment_then_num__bad_utf8.anvl` |
| 5010 | `ANVL_ERR_VARS_INVALID_VARREF` | yes (12 dumps) | `coverage/errors/braced_ref_unterminated.anvl` |
| 5011 | `ANVL_ERR_VARS_UNTERMINATED_INTERP` | no | Reserved, out of scope for BR-2610-anvl-parser-005 (backlogged as FR-2610-anvl-errors-001); declared and named in `errors.c`, but nothing in `src/` ever records it; native reports the mistake under another code or accepts it. See the cases named in the section below. |
| 5012 | `ANVL_ERR_VARS_UNTERMINATED_BRACED_VARREF` | no | Reserved, out of scope for BR-2610-anvl-parser-005 (backlogged as FR-2610-anvl-errors-001); declared and named in `errors.c`, but nothing in `src/` ever records it; native reports the mistake under another code or accepts it. See the cases named in the section below. |
| 5013 | `ANVL_ERR_PARSER_INVALID_BLOB_COUNT` | yes (17 dumps) | `counted-blob/errors/e5013_no_digit.anvl` (FR-2612-anvl-grammar-010) |
| 5014 | `ANVL_ERR_PARSER_BLOB_COUNT_TOO_LARGE` | yes (10 dumps) | `counted-blob/errors/e5014_2147483648.anvl` |
| 5015 | `ANVL_ERR_PARSER_BLOB_COUNT_PAST_END` | yes (12 dumps) | `counted-blob/errors/e5015_short.anvl` |
| 5016 | `ANVL_ERR_PARSER_BLOB_COUNT_MISMATCH` | yes (13 dumps) | `counted-blob/errors/e5016_one_over.anvl` |
| 5101 | `ANVL_ERR_ASL_PARSE_ERROR` | no | AnvilScript runtime error: declared and named, but nothing in `src/` records it; the runtime is a separate build. |
| 5102 | `ANVL_ERR_ASL_RUNTIME_ERROR` | no | AnvilScript runtime error: declared and named, but nothing in `src/` records it; the runtime is a separate build. |
| 5103 | `ANVL_ERR_ASL_CALL_DEPTH_EXCEEDED` | no | AnvilScript runtime error: declared and named, but nothing in `src/` records it; the runtime is a separate build. |
| 5104 | `ANVL_ERR_ASL_BREAK_OUTSIDE_LOOP` | no | AnvilScript runtime error: declared and named, but nothing in `src/` records it; the runtime is a separate build. |
| 5105 | `ANVL_ERR_ASL_CONTINUE_OUTSIDE_LOOP` | no | AnvilScript runtime error: declared and named, but nothing in `src/` records it; the runtime is a separate build. |
| 5106 | `ANVL_ERR_ASL_NESTING_TOO_DEEP` | no | AnvilScript parse error (BR-2610-anvl-asl-001): expression nesting past `ASL_MAX_NESTING_DEPTH` (256); recorded only by the `WITH_ASL=1` body parser, which the conformance corpus does not reach. Tested in `test/unit/test_asl_ast.c`. |
| 7001 | `ANVL_ERR_MEMORY_ALLOC_FAILED` | no | Allocation failure; not reachable from a well-formed input. |
| 7002 | `ANVL_ERR_ARENA_NOT_INITIALIZED` | no | The arena is not initialised: an internal state a loaded document never reaches. |
| 9001 | `ANVL_ERR_INVALID_OPERATION` | no | Reserved, out of scope for BR-2610-anvl-parser-005 (backlogged as FR-2610-anvl-errors-001); declared and named in `errors.c`, but nothing in `src/` ever records it; native reports the mistake under another code or accepts it. See the cases named in the section below. |
| 9002 | `ANVL_ERR_INVALID_ARGUMENT` | yes (7 dumps) | `coverage/includes/path_len_1006.anvl` |
| 9003 | `ANVL_ERR_SOURCE_NOT_FOUND` | no | Internal source-registry lookup of a source that does not exist; not reachable through a load. |
| 9004 | `ANVL_ERR_CONTEXT_INVALID` | no | Internal: an invalid context passed to a source function; not reachable through a load. |
| 9005 | `ANVL_ERR_SOURCE_ALREADY_LOADED` | no | The same file (or the same document) registered twice in one context (the message text still says "identical content": pinned public text). An include that repeats a file is handled internally and resolves to the existing document (no error), and a root load always has a fresh context. |
| 9999 | `ANVL_ERR_NOT_IMPLEMENTED` | no | Reserved, out of scope for BR-2610-anvl-parser-005 (backlogged as FR-2610-anvl-errors-001); declared and named in `errors.c`, but nothing in `src/` ever records it; native reports the mistake under another code or accepts it. See the cases named in the section below. |


## BR-2610-anvl-parser-005: what changed

Codes now reached by the corpus (16 more, 2007 no longer): 2004, 4004, 2006, 2008, 3001, 3004, 3014, 3015, 4001, 4002, 4007,
4011, 4012, 4013, 4201, 5001 (and 4020 now also by a non-object base). Several rows above that read "native reports the
mistake under another code or accepts it" were written before this ticket: the duplicate attribute key
(`errors/attr_duplicate_key.anvl`), the duplicate object field (`errors/object_duplicate_field.anvl`) and inheritance
from a scalar (`errors/inherit_from_scalar.anvl`) are now errors with the code in their dump.

Codes the ticket asked for and left, with the reason, are in the rows above: 4015 and 4203 (the language
reference defines no such rule; the owner confirmed they stay reserved and unused), 3011, 4005 (synonyms of 4009 and 3013) and 3016 (no input). The leftover reserved codes
(4008, 4010, 4014, 4501, 5004, 5006, 5007, 5011, 5012, 9001, 9999) are backlogged as FR-2610-anvl-errors-001.
