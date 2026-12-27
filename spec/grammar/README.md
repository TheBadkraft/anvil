# ANVL core grammar

## 1. Purpose

`anvl.ebnf` is the formal grammar of core ANVL (the AML and AMP dialects) as the Native C parser accepts it at commit
`f1eadcf`. It is maintained by the Grammarian. Ask the Grammarian about syntax, semantics and efficient-form
questions (see `canonical.md` for the canonical and shortest spellings).

## 2. Authority

Until verification against the parser and tests is complete (ticket FR-2612-anvl-grammar-001), **the parser is the source of
truth**, and a mismatch between the parser and `anvl.ebnf` means the EBNF is fixed.

After that, the reader's grammar is the contract: writers, builders, bindings and ports conform to it, never the reverse.
Parser behaviour that looks wrong goes to the owner through the Engineer. It is never encoded silently and never "fixed" by
relaxing the reader.

## 3. Files

| File | Content |
|---|---|
| `anvl.ebnf` | The grammar: lexerless productions, each citing the parser function and line it came from, and the numbered constraints (C-numbers) that carry the exact error codes. |
| `README.md` | This file: authority, notation, scope, rule-to-case map, corpus gaps, change process, owner decisions. |
| `canonical.md` | Equivalence levels (L1/L2/L3), the canonical readable form, the shortest form, and the hazards of compacting or hand-writing. Every example in it was run through `anvil-dump`. |

## 4. Notation

The full legend is the header comment of `anvl.ebnf`. In short, the grammar is a **PEG** (parsing expression grammar)
written in W3C-EBNF syntax:

- The parser is **lexerless**: there are no tokens apart from the character classes. `S` (whitespace and comments, crossing
  lines) and `SL` (spaces and tabs only, no comments) are written into the productions at the exact places the parser skips
  them. Where a production shows neither between two items, the items are glued.
- `a | b` is **ordered choice**, everywhere: the first alternative that matches wins and later ones are never tried.
  Alternatives are written in the order the parser tries them.
- `?`, `*`, `+` (and `{m,n}`) are **greedy and possessive**: they never give input back. A sequence fails at its first item
  that does not match.
- `&e` tries `e` and consumes nothing: it succeeds if `e` matches. `!e` succeeds, consuming nothing, exactly when `e` does not
  match. `a - b` is defined as `!b a` (the PEG reading, not the W3C "not in the language of b"); the only uses are
  `identifier - keyword`, and `keyword` carries its own `!identifier-part` guard so that `includes` stays an identifier.
- Character classes `[...]` and `[^...]` have no backslash escapes: `]`, `\`, `"`, `-` and `^` are written `#x5D`, `#x5C`,
  `#x22`, `#x2D`, `#x5E`. `EOF` is the end of the input. `ANY` is any byte (the input is a byte string; there is no UTF-8
  decoding).
- A parse failure means the document is rejected. The `CONSTRAINT` comments, numbered `C01`...`C39`, give the error code (and
  `ANVL_ERR_*` name) and the position for each way of being rejected, and state the rules the grammar cannot express (duplicate
  keys and fields, the nesting limit, the dialect choice). Codes are the public `anvl_err_code` values.
- Comments in the file are opened by paren-star and closed by star-paren and do not nest.

## 5. Scope

In scope: lexical rules; shebang and dialect; the header (includes, then module attributes); statements; bases (top-level
statements only); attributes; all values (scalars, arrays, tuples, objects, `$` references, blobs); comments; value fragments;
the AMP profile.

Out of scope (later chapters): AnvilSchema; AnvilScript (ASL) bodies (`WITH_ASL` builds); resolver semantics beyond the
constraints that cite them (4050, 4051, 4052, 4053, 4054, 4055, 4204, 4206).

## 6. Rule-to-case map

Case paths are relative to `conformance/cases/`. `unit/...` cases are the dumps of `test/unit` inputs (valid evidence).
`conformance/seed` and `conformance/fuzz` are **not specifications** and are never cited: they are fuzz inputs.
**GAP** marks a rule side that no case in `grammar/`, `coverage/`, `handmade/`, `unit/` or `nesting_limit/` exercises; the
gap ids (G1..G22) are listed in section 7.

Abbreviations: `P` = MUST PARSE, `F` = MUST FAIL (`code`). `pf` = `parser.c`, `sf` = `source.c`, `df` = `document.c`.
Line numbers are those of `f1eadcf`, except where a citation names its commit: `pf@8105eb13` (rows 30a and C40) is the
FR-2612-anvl-grammar-010 branch.

### 6.1 Productions

| # | Production | Parser function(s) | P (must parse) | F (must fail, code) | Notes |
|---|---|---|---|---|---|
| 1 | `digit` `alpha` `identifier-start` `identifier-part` | sf:346-358 | `grammar/doc_ident_underscore.anvl` | `grammar/doc_ident_digit.anvl` (2001); `grammar/doc_unicode_ident.anvl` (2002); `grammar/doc_high_bytes_ident.anvl` (2001) | ASCII only |
| 2 | `bare-start` | pf:1468-1474 | `grammar/bare_slash.anvl`, `grammar/bare_leading_dot.anvl`, `grammar/bare_digit_start.anvl` | `grammar/bare_empty.anvl` (2003) | |
| 3 | `bare-part` | sf:360-363 | `grammar/bare_colon.anvl`, `grammar/bare_dash.anvl`, `grammar/bare_dotted.anvl`, `grammar/bare_varref.anvl` (`$` inside) | `grammar/bare_star.anvl` (4017), `grammar/bare_unicode.anvl` (4017) | |
| 4 | `value-boundary` | pf:1178-1185 | `coverage/numbers/bound_comma.anvl` (`,`), `coverage/numbers/bound_tab.anvl` (tab), `coverage/numbers/bound_letter.anvl` (`1.5x` is bare), `coverage/numbers/bound_slash.anvl` (`1/2` is bare) | `coverage/numbers/bound_hash.anvl` (4017: `1#x` is bare `1` then `#`), `coverage/numbers/bound_cr.anvl` (4017, CR before `;`), `coverage/numbers/bound_close_brace.anvl` (4017: `}` is a boundary but the nested last statement still needs `;`) | numbers directory is thorough here |
| 5 | `ws` | sf:521-526 | `grammar/doc_crlf.anvl`, `grammar/doc_tabs.anvl`, `grammar/doc_cr_only.anvl` | `coverage/columns/formfeed_vt.anvl` (5001) | FF/VT are not whitespace |
| 6 | `line-comment` | sf:528-535 | `grammar/doc_line_comment_eof.anvl`, `grammar/doc_comment_only.anvl` | - | cannot fail; (CR is part of the comment: no case, G14) |
| 7 | `block-comment` | sf:537-570 | `grammar/doc_comment_between.anvl` | `grammar/doc_unterminated_block_comment.anvl` (4016, header, at EOF); `unit/anvil_native_L1838.anvl` (4016, body, at the opener); `grammar/doc_nested_block_comment.anvl` (2002, no nesting) | `/*/` self-close: no case, G14 |
| 8 | `S` | sf:514; df:160 | `grammar/doc_comment_between.anvl`, `grammar/coll_array_comments.anvl` | `grammar/doc_comment_in_value.anvl` (4017); an unterminated `/*` at an S site is 4016: `unit/anvil_native_L1831.anvl`, `L1833` (object body), `L1834` (array), `L1835` (tuple), `L1836` (attribute block), `L1837` (between statements) | `S` now fails on an unterminated `/*`, at every S site (checked with the dump tool, C09). An unterminated `/*` right after `=` in an attribute (`x@[k=/*]:=1;`), after a name, a base: **GAP G18** |
| 9 | `SL` | pf:670-674 (used pf:985, 1032, 1161) | `coverage/numbers/bound_tab.anvl` (tab before `;`) | `grammar/doc_no_semicolon.anvl` (4017); **`:=` then LF: GAP G1** | the "value on the `:=` line" rule has no case |
| 10 | `document` | pf:598; df:431 | `grammar/doc_empty_file.anvl`, `grammar/doc_whitespace_only.anvl`, `grammar/doc_comment_only.anvl` | `grammar/doc_bom.anvl` (2001) | BOM = 3 ordinary bytes |
| 11 | `shebang` | sf:431-490 | `grammar/doc_shebang_no_newline.anvl`, `grammar/doc_shebang_aml_0d.anvl`, `grammar/doc_shebang_space_before.anvl`, `grammar/doc_shebang_amp.anvl`, `coverage/errors/shebang_minified.anvl` (`#!amlx := 1;`), `unit/source_L881.anvl`, `unit/e2e_L148.anvl` (`#!amlname := 1;status := active;`) | `grammar/doc_shebang_xyz.anvl` (2011), `grammar/doc_shebang_am.anvl` (2011), `grammar/doc_shebang_AML.anvl` (2011), `grammar/doc_shebang_asl.anvl` (2012), `grammar/doc_shebang_amlx.anvl` (2002), `grammar/doc_shebang_comment_first.anvl` (2005) | zero-separator form is covered |
| 12 | `header` | df:431-502 | `grammar/inc_one.anvl`, `grammar/modattr_kv.anvl`, `coverage/errors/many_statements.anvl` | `coverage/errors/include_after_module_attr.anvl` (4201), `grammar/inc_after_stmt.anvl` (4201) | include before attrs |
| 13 | `include-decl`, `include-path` | df:205-272 | `grammar/inc_one.anvl`, `grammar/inc_two_same.anvl`, `grammar/inc_subdir.anvl` | `grammar/inc_no_quotes.anvl` (3100), `grammar/inc_no_semicolon.anvl` (3100), `coverage/includes/child_unterminated.anvl` (5002 in child), `grammar/inc_amp.amp` (4202), `coverage/errors/include_as_first_name.anvl` (3100) | glued `include"x";`, comments between tokens, path containing LF / backslash: **GAP G2** |
| 14 | `attr-block` (module) | df:274-427 | `grammar/modattr_one.anvl`, `grammar/modattr_multi_in_block.anvl`, `grammar/modattr_kv.anvl`, `grammar/modattr_only.anvl` | `grammar/modattr_dup.anvl` (4013), `coverage/errors/module_attr_empty.anvl` (2008), `coverage/errors/module_attr_missing_comma.anvl` (3014) | module attr in AMP: **GAP G9** |
| 15 | `attr-block` (statement) | pf:697-841 | `grammar/attr_kv.anvl`, `grammar/attr_flag.anvl`, `grammar/attr_multi.anvl`, `grammar/attr_newlines.anvl`, `grammar/attr_on_block.anvl`, `grammar/attr_on_inherit.anvl` | `grammar/attr_empty.anvl` (2008), `grammar/attr_leading_comma.anvl` (4012), `grammar/attr_trailing_comma.anvl` (4012), `grammar/attr_unterminated.anvl` (3100), `grammar/attr_double_block.anvl` (4011) | name glued to `@[` (`x@[k=v]:=1;`): **GAP G3** |
| 16 | `attribute`, `attr-key` | pf:711-760 | `grammar/attr_underscore_key.anvl` | `grammar/attr_digit_key.anvl` (4012), `grammar/attr_keyword_key.anvl` (4004), `grammar/attr_true_key.anvl` (4004), `grammar/attr_dup.anvl` (4013), `grammar/attr_dash_key.anvl` (3100), `grammar/attr_dot_key.anvl` (3100), `coverage/errors/attr_junk_after_key.anvl` (3100) | |
| 17 | `attr-raw`, `attr-string` | pf:762-816; df:354-416 | `grammar/attr_string_comma.anvl`, `grammar/attr_string_bracket.anvl`, `grammar/attr_two_words.anvl`, `grammar/attr_range.anvl`, `grammar/attr_comment_inside.anvl`, `grammar/attr_bad_number.anvl`, `grammar/attr_nul_value.anvl`, `grammar/attr_utf8_value.anvl` | `grammar/attr_array_value.anvl`, `grammar/attr_object_value.anvl`, `grammar/attr_blob_value.anvl`, `grammar/attr_tagged_blob_value.anvl` (all 2006); `grammar/attr_varref_value.anvl` (2009) | value starting with a comment (`@[k=//v` / `@[k=/*c*/v]`): **GAP G4**; string ending in a backslash-escaped quote: **GAP G5** |
| 18 | `body` | pf:598-660 | `grammar/doc_order.anvl`, `coverage/errors/many_statements.anvl` | `grammar/doc_double_semicolon.anvl` (2001), `grammar/doc_lone_semicolon.anvl` (2001) | |
| 19 | `top-statement` | pf:910-1058 | `grammar/doc_inherit.anvl`, `grammar/doc_block.anvl`, `grammar/attr_on_inherit.anvl` | `grammar/doc_no_assign.anvl` (2002), `grammar/doc_ident_dash.anvl` (2002), `grammar/doc_equals_only.anvl` (2002), `grammar/doc_rocket.anvl` (2002), `coverage/errors/attr_not_a_bracket_after_base.anvl` (4011), `grammar/doc_function_decl.anvl` (2002), `grammar/doc_inherit_anon.anvl` (2001: an anonymous top-level `{ ... };` is no statement start, C10) | minified multi-statement without spaces: only `unit/e2e_L148.anvl` and `unit/anvil_native_L1644.anvl` (**GAP G6** for the rest) |
| 20 | `nested-statement` | pf:910 (names != NULL), 860-902 | `grammar/coll_object_one.anvl`, `grammar/coll_object_attr_field.anvl`, `grammar/coll_object_block_field.anvl`, `grammar/coll_object_nested.anvl` | `grammar/coll_object_dup.anvl` (4001), `grammar/coll_object_keyword_field.anvl` (4003), `grammar/coll_object_number_field.anvl` (4002), `grammar/coll_object_string_field.anvl` (4002), `grammar/coll_object_colon.anvl` (2001) | |
| 21 | `base-clause`, `based-tail` | pf:942-961, 991-994 | `grammar/doc_inherit.anvl`, `grammar/doc_inherit_chain.anvl`, `grammar/doc_inherit_override.anvl`, `grammar/doc_block_inherit.anvl` (block form) | `grammar/coll_object_inherit.anvl` (4022, nested base), `coverage/errors/inherit_from_scalar_nested.anvl` (4022), `grammar/doc_inherit_to_scalar.anvl` (4020, **category 4**, at the value: `x : b := 5;` is not a `based-tail`), `coverage/errors/inherit_scalar_value_after_base.anvl` (4020, category 4, 2:10); resolver, not grammar: `coverage/errors/inherit_from_scalar.anvl` (4020, **category 5**, at the base name) | base then attrs order, `x@[a]:b:=..` (2002): **GAP G8**. `y:b:=1;` does not parse (the assign tail of a based statement takes an object) |
| 22 | `tail`, `assign-tail`, `block-tail` | pf:981-1056 | `grammar/doc_block.anvl`, `grammar/doc_block_nested.anvl` | `grammar/doc_block_no_semicolon.anvl` (4017), `grammar/doc_no_semicolon.anvl` (4017), `grammar/doc_no_value.anvl` (2003), `grammar/doc_colon_equals_space.anvl` (2001), `coverage/errors/double_assign.anvl` (2003) | newline between `}` and `;`, `;` on a later line: **GAP G7** |
| 23 | `identifier`, `identifier-nk`, `keyword` (guarded with `!identifier-part`) | pf:1065-1100; sf:36, 862 | `coverage/errors/keyword_as_value_name.anvl` (`includes`/prefix ok) | `grammar/doc_keyword_ident_import.anvl`, `..._null.anvl`, `..._true.anvl`, `..._vars.anvl` (4003), `grammar/doc_keyword_ident_include.anvl` (3100), `coverage/errors/include_nested_keyword.anvl` (4003) | |
| 24 | `object-body` | pf:850-902 | `grammar/coll_object_two.anvl`, `grammar/coll_object_nested.anvl` | `grammar/coll_object_empty.anvl` (3010), `coverage/errors/object_unclosed_eof.anvl` (3003), `grammar/coll_object_trailing_comma.anvl` (3004), `grammar/coll_object_no_semicolon.anvl` (4017), `grammar/coll_object_unterminated.anvl` (3001) | |
| 25 | `value` dispatch | pf:1110-1142 | all of the below | `grammar/bare_empty.anvl` (2003) | |
| 26 | `scalar` (ordered) | pf:1197-1225 | `grammar/bare_true.anvl`, `grammar/bare_word.anvl`, `grammar/bare_True.anvl` (case-sensitive: bare) | `grammar/bare_empty.anvl` (2003) | |
| 27 | `reserved` | pf:1227-1254 | `grammar/bare_true.anvl`, `grammar/bare_false.anvl`, `grammar/bare_null.anvl`, `grammar/bare_NULL.anvl` (bare) | `grammar/bare_include.anvl` (4018), `grammar/bare_import.anvl` (4018), `grammar/bare_vars.anvl` (4018) | `nullable`/`true1`/`true-` longest match: covered by `coverage/errors/null_bool_values.anvl`; `true-` itself: **GAP G10** |
| 28 | `number`, `malformed-number` | pf:1258-1350 | `grammar/num_018_1e3.anvl`, `grammar/num_004_1.anvl`, `grammar/num_007_00.anvl`, `grammar/num_066_0x10.anvl` (bare), `grammar/num_059_1_2_3.anvl` (bare) | `grammar/num_091_1_.anvl` (5009), `grammar/num_024_1e.anvl` (5008), `grammar/num_061___1.anvl` (2003), `grammar/num_062___1.anvl` (2003), `coverage/numbers/dot_exp_error.anvl`, `exp_sign_no_digits_error.anvl`, `double_minus_error.anvl`, `coverage/numbers/bound_dot_eof.frag` (5009), `bound_eof_error.frag` (5008); `.5` is a bare word: `grammar/num_011__5.anvl` (ok) | `grammar/num_NNN_*_attr.anvl` show attribute values never fail (G-none) |
| 29 | `string` | pf:1352-1395 | `grammar/str_plain.anvl`, `grammar/str_esc_quote.anvl`, `grammar/str_raw_newline.anvl`, `grammar/str_nul.anvl`, `grammar/str_invalid_utf8.anvl` | `grammar/str_unterminated.anvl` (5002), `grammar/str_esc_trailing_backslash_quote.anvl` (5002), `grammar/str_single_quote.anvl` (2003), `grammar/str_adjacent.anvl` (4017) | |
| 30 | `blob`, `blob-tag` | pf:1397-1461 | `grammar/blob_untagged.anvl`, `grammar/blob_tagged.anvl`, `grammar/blob_tag_31.anvl`, `grammar/blob_empty.anvl`, `grammar/blob_tag_keyword.anvl`, `grammar/blob_backslash_end.anvl` | `grammar/blob_tag_empty.anvl` (4019), `grammar/blob_tag_digit_start.anvl` (4019), `grammar/blob_tag_32.anvl` (5005), `grammar/blob_tag_space2.anvl` (5005), `grammar/blob_unterminated.anvl` (5003), `grammar/blob_double_tick.anvl` (4017) | |
| 30a | `counted-blob`, `blob-count`, `blob-payload` (FR-2612-anvl-grammar-010) | pf@8105eb13:1455-1461 (`#` after `@` or `@tag`), 1831-1884 parse_counted_blob, 1810-1827 skip_counted_payload | `counted-blob/ok/tagged_backtick.anvl`, `counted-blob/ok/untagged.anvl`, `counted-blob/ok/zero_tagged.anvl`, `counted-blob/ok/zero_untagged.anvl`, `counted-blob/ok/two_digit_count.anvl`, `counted-blob/ok/only_a_backtick.anvl`, `counted-blob/ok/all_256_bytes.anvl`, `counted-blob/ok/tag_31_chars.anvl`, `counted-blob/frag/tagged.frag`, `counted-blob/frag/untagged.frag` (all 29 in `counted-blob/ok/`, 6 valid fragments in `counted-blob/frag/`) | see C40 | `blob` is now `plain-blob` or `counted-blob`; the payload length is C40 |
| 31 | `bare`, `bare-word` (keyword lookahead, `!malformed-number`) | pf:1468-1513 | `grammar/bare_word.anvl`, `grammar/bare_dotted.anvl`, `grammar/bare_trailing_dot.anvl`, `grammar/bare_slash.anvl` | `unit/body_amp_L1029.anvl` (4021, `a@b`/backtick), `grammar/bare_import.anvl` (4018) | `x:=//host/share;` (UNC, statement value; a comment since Q33, 2003) and the same inside an array (comment!): **GAP G11** |
| 32 | `varref` | pf:1522-1556 | `grammar/varref_target.anvl`, `grammar/varref_to_object.anvl`, `grammar/bare_varref.anvl` | `grammar/bare_varref_dollar_only.anvl` (5010), `grammar/bare_varref_bad.anvl` (5010), `grammar/bare_varref_space.anvl` (5010), `grammar/bare_varref_braced.anvl` (5010) | `$y.z` (dot): covered by `bare_varref_bad`? (**GAP G12**: confirm a case with `.` after target) |
| 33 | `array` | pf:1567-1677 | `grammar/coll_array_two.anvl`, `grammar/coll_array_trailing_comma.anvl`, `grammar/coll_array_newlines.anvl`, `grammar/coll_array_comments.anvl`, `grammar/coll_array_nested.anvl`, `grammar/coll_array_mixed.anvl` | `grammar/coll_array_empty.anvl` (4009), `grammar/coll_array_missing_comma.anvl` (3007), `grammar/coll_array_leading_comma.anvl` (2003), `grammar/coll_array_double_comma.anvl` (2003), `coverage/errors/array_unclosed_eof.anvl` (3007), `grammar/coll_array_close_only.anvl` (2003) | comment glued to element (`[1/*c*/,2]`, `[1//c\n,2]`): **GAP G13** |
| 34 | `tuple` | pf:1567-1696 | `grammar/coll_tuple_two.anvl`, `grammar/coll_tuple_three.anvl`, `grammar/coll_tuple_trailing.anvl`, `grammar/coll_tuple_nested.anvl` | `grammar/coll_tuple_empty.anvl` (3012), `grammar/coll_tuple_one.anvl` (3013), `grammar/coll_tuple_one_comma.anvl` (3013), `grammar/coll_tuple_missing_comma.anvl` (4006), `coverage/errors/tuple_empty_element_double.anvl` (4007), `coverage/errors/tuple_unclosed_after_comma.anvl` (3009) | |
| 35 | `object-value` | pf:1701-1717 | `grammar/coll_object_one.anvl` (`x := { ... };`) | `grammar/coll_object_empty.anvl` (3010) | |
| 36 | `fragment`, `f-value` | pf:474-570 | `unit/value_fragment_L208.frag`, `grammar/num_*.frag`, `coverage/nesting/fragment_array_256.frag`, `coverage/errors/frag_shebang_aml_array.frag` | `unit/value_fragment_L114.frag` (2010), `coverage/errors/tuple_empty_element.frag` (4007), `coverage/errors/tuple_unclosed.frag` (3009), `coverage/numbers/bound_dot_eof.frag` (5009), `coverage/errors/frag_shebang_unknown.frag`, `frag_shebang_short.frag` (2011), `frag_shebang_asl.frag` (2012), `frag_shebang_second.frag` (2004), `frag_shebang_after_comment.frag` (2005), `frag_shebang_after_value.frag` (3100) | |
| 37 | `amp-document`, `amp-statement`, `amp-value`, `amp-array`, `amp-tuple` | pf:943, 967, 1004, 1125, 1134, 1592; df:297, 221 | `coverage/errors/amp_no_shebang_ok.amp`, `coverage/errors/amp_tuple_not_allowed.amp` (parses: name is historical), `grammar/doc_shebang_amp.anvl` | `coverage/errors/amp_object_not_allowed.amp` (3100), `coverage/errors/amp_varref_not_allowed.amp` (3100), `coverage/errors/amp_array_of_array.amp` (4401), `coverage/errors/amp_include_not_allowed.amp` (4202), `unit/body_amp_L784.anvl` (3100, attrs), `unit/body_amp_L674.anvl` (3100, base), `unit/body_amp_L697.anvl` (3100, block form), `coverage/errors/amp_import_not_allowed.amp` (4003) | tuple/object *inside an AMP array* (4401 for `(`, `{`): **GAP G9**; module attr in AMP: **GAP G9** |
| 38 | `S` in a fragment | pf:474-570; sf:556-566 | `coverage/errors/frag_comment_terminated_before_value.frag` | `coverage/errors/frag_comment_unterminated_after_value.frag`, `..._after_semicolon.frag`, `..._after_object.frag`, `..._before_value.frag`, `..._in_array.frag` (4016) | |
| 39 | `blob`, `bare-word` in a fragment (`@` and keyword words) | pf:1397-1442, 1468-1513 | - | `coverage/errors/frag_at_digit_bare.frag` (`@2`), `frag_at_digit_one.frag`, `frag_at_bare_decimal.frag`, `frag_at_blank_digit.frag`, `frag_at_untagged_blob.frag`, `frag_at_array.frag`, `frag_at_tuple.frag`, `frag_at_object.frag` (4019), `frag_at_keyword_array.frag` (5005), `frag_keyword_array.frag`, `frag_keyword_blank_array.frag`, `frag_keyword_tuple.frag`, `frag_keyword_object.frag` (4018) | |
| 40 | `f-array`, `f-tuple`, `f-object`, `f-nested-statement` | pf:1567-1650, 850-902 | `coverage/nesting/fragment_array_256.frag`, `coverage/nesting/fragment_object_100.frag` | `coverage/errors/tuple_unclosed.frag` (3009), `coverage/errors/frag_at_in_array.frag`, `frag_at_in_object.frag` (4019), `frag_keyword_in_object.frag` (4018) | |
| 41 | `amp-value` in a fragment (`#!amp`) | pf:1587-1593 | `coverage/errors/frag_shebang_amp_array.frag` | `coverage/errors/frag_shebang_amp_object.frag` (3100), `frag_shebang_amp_nested.frag` (4401) | |

### 6.2 Constraints

| # | Constraint (code) | Parser function(s) | P | F | Notes |
|---|---|---|---|---|---|
| C01 | invalid/short shebang (2011) | sf:455-481; df:448-451 | `grammar/doc_shebang_no_newline.anvl` | `grammar/doc_shebang_empty.anvl`, `..._xyz.anvl`, `..._AML.anvl`, `coverage/errors/shebang_bang_only.anvl`, `coverage/errors/shebang_asl_short.anvl` (all 2011) | |
| C02 | `#!asl` in non-ASL build (2012, HEADER, after the shebang and its LF) | df:453-468 | - (ASL build not covered) | `grammar/doc_shebang_asl.anvl`, `coverage/errors/asl_dialect_without_asl.anvl` (2012) | corpus is generated by a WITH_ASL=0 native; the shebang-less `.asl` case is C27 |
| C03 | 2004 / 2005 (HEADER; a 2005 after the first statement is SYNTAX); shebang first is an owner ruling (O16) | df:500-507; pf:609-626 | - | `grammar/doc_shebang_dup.anvl` (2004), `grammar/doc_shebang_late.anvl` (2004), `coverage/errors/second_shebang.anvl` (2004), `coverage/errors/shebang_after_statement.anvl` (2005), `grammar/doc_shebang_comment_first.anvl` (2005), `coverage/errors/shebang_after_comment.anvl` (2005 at 2:1, a `//` comment first) | `#!` inside an object body (4002): **GAP G16** |
| C04 | extension hint: the text after the LAST `.` of the whole path, compared exactly (`dir/a.amp` is AMP, `a.amp/f` is AML); a shebang beats it | files.c:110-130; sf:145-165 | `grammar/doc_aml_ext_amp_shebang.aml`, `coverage/errors/amp_no_shebang_ok.amp`, `coverage/errors/shebang_amp_in_anvl_file.anvl` (AMP), `coverage/errors/asl_ext_shebang_aml.asl` (AML), `coverage/errors/asl_ext_upper.ASL` (AML), `coverage/errors/asl_ext_dir.asl/x.anvl` (AML) | `coverage/errors/amp_no_shebang.amp` (3100), `coverage/errors/asl_ext_no_shebang.asl` (2012, C27) | `.AMP` upper-case (-> AML): **GAP G15** |
| C05 | include order / position (4201, 3100, 4003); 4201 for a statement-position include is raised in step 4, so a missing include file (4204, step 3) masks it | df:476-481; pf:1089-1094 | - | `grammar/inc_after_stmt.anvl`, `grammar/inc_with_attr.anvl`, `coverage/errors/include_after_module_attr.anvl`, `coverage/errors/include_after_statement.anvl`, `coverage/errors/include_after_attr_and_statement.anvl` (4201); `grammar/doc_keyword_ident_include.anvl` (3100); `grammar/inc_in_object.anvl` (4003) | AMP "include" after a statement (4003): **GAP G9** |
| C06 | include-decl errors (3100, 5002, 4202; loader 4204/4206/9002, raised in step 3 before any body is parsed) | df:205-272 | `grammar/inc_chain.anvl`, `grammar/inc_target.anvl` | `grammar/inc_missing.anvl` (4204), `grammar/inc_cycle_a.anvl` (4206), `grammar/inc_self.anvl` (4206), `coverage/includes/path_len_1006.anvl` (9002), `coverage/includes/child_unterminated.anvl` (5002), `grammar/inc_dup_name.anvl` (4053) | unterminated path in the ROOT document: **GAP G2**; a missing include masking a root body error (`include"nope.anvl";x=;` is 4204, 1:1): **GAP G21** |
| C07 | attribute-block errors (2006, 2008, 2009, 3014, 4004, 4011, 4012, 4013, 3015) | df:274-427; pf:697-841 | `coverage/errors/attr_value_quoted_brackets_ok.anvl`, `coverage/errors/attr_value_scalars_ok.anvl` | see rows 14-17; `grammar/modattr_after_stmt.anvl` (3015), `coverage/errors/attr_not_a_bracket_nested.anvl` (4011), `coverage/errors/attr_missing_comma_flags.anvl` (3014) | |
| C08 | comments skipped around key/`=`/`,`, not inside raw value; an unterminated `/*` at those sites is 4016 (`x@[k=/*]:=1;`, `x@[k=/*e]:=1;`) | pf:762-770; df:344-352 | `grammar/attr_comment_inside.anvl` | `coverage/errors/attr_empty_with_comment.anvl` (2008), `unit/anvil_native_L1836.anvl` (4016, after `,`) | leading-comment value turning into a flag: **GAP G4**; unterminated `/*` right after `=`: **GAP G18** |
| C09 | unterminated `/*` (4016) at every S site: body position (the opener) vs header position (EOF) | sf:556-566; df:179-196 | - | `grammar/doc_unterminated_block_comment.anvl` (4016, header: line = EOF line), `unit/anvil_native_L1838.anvl` (4016, body: opener position) | both positions covered |
| C10 | keyword names (4003); a name start that is not an identifier start (2001) | pf:1085-1097 | `coverage/errors/keyword_as_value_name.anvl` | `coverage/errors/keyword_as_name.anvl`, `grammar/doc_keyword_ident_*.anvl` (4003); `grammar/doc_import_stmt.anvl` (4003), `grammar/doc_vars_block.anvl` (4003); `grammar/doc_inherit_anon.anvl` (2001, anonymous top-level `{`) | |
| C11 | duplicate names (4001 parser; 4053 resolver, category 5, at the repeat in one document, in the included document across an include) | pf:924-935; resolver.c | `grammar/doc_inherit_override.anvl` | `grammar/coll_object_dup.anvl` (4001), `coverage/errors/object_duplicate_assign_then_block.anvl` (4001), `grammar/doc_dup_top.anvl` (4053), `grammar/doc_repeat_names.anvl` (4053), `grammar/inc_dup_name.anvl` (4053, source `inc_target.anvl`, 2:1 in the dump), `coverage/includes/src_dup_root.anvl` (4053, source `src_dup_child.anvl`) | |
| C12 | base rules (4022, 4020 syntax category 4, 2001; 4051/4050/4052 resolver, 4020 resolver category 5) | pf:942-961, 991-994; resolver.c | `coverage/errors/inherit_from_object_ok.anvl`, `grammar/doc_inherit_chain.anvl` | `grammar/coll_object_inherit.anvl` (4022), `grammar/doc_inherit_to_scalar.anvl` (4020, category 4), `coverage/errors/inherit_from_scalar.anvl` (4020, category 5, at the base name), `coverage/errors/inherit_unknown_base.anvl` (4051), `coverage/errors/inherit_cycle.anvl` (4050), `coverage/errors/inherit_from_anonymous.anvl` (4052), `grammar/doc_inherit_missing.anvl` (4051), `grammar/doc_inherit_cycle.anvl` (4050) | `y : x := \n{...}` (value on next line, 4020): **GAP G1** |
| C13 | value starts on the `:=` line (2003 / 4017) | pf:985 | - | **no case** | **GAP G1** |
| C14 | `;` on the value's line (4017, 3004, 2002, 2003) | pf:1161-1166, 1032-1036, 268-287 | `coverage/numbers/bound_tab.anvl` | `grammar/doc_no_semicolon.anvl`, `grammar/doc_comment_in_value.anvl`, `grammar/doc_block_no_semicolon.anvl`, `grammar/bare_star.anvl` (4017); `grammar/coll_object_trailing_comma.anvl`, `coverage/errors/object_trailing_comma_after_semicolon.anvl` (3004) | `x := 1` then LF then `;`: **GAP G7** |
| C15 | objects (3010, 3003) | pf:864-898 | - | `grammar/coll_object_empty.anvl` (3010), `coverage/errors/object_unclosed_eof.anvl` (3003) | O17: `{}` is parked as FR-2612-anvl-grammar-003 |
| C16 | collections (4009, 3012, 3013, 4007, 3007, 4006, 3008, 3009, 2003) | pf:1572-1641 | rows 33-34 | `grammar/coll_array_empty.anvl`, `grammar/coll_tuple_empty.anvl`, `grammar/coll_tuple_one.anvl`, `coverage/errors/array_empty_element.anvl` (2003), `coverage/errors/tuple_unclosed_in_array.anvl` (3008), `unit/body_amp_L430.anvl` (3008) | O17: a tuple has at least two elements; `[]` is parked as FR-2612-anvl-grammar-003 |
| C17 | nesting limit 256 (4023) | pf:851, 1655; anvil_builder.h:55 | `nesting_limit/array_256.anvl`, `nesting_limit/tuple_256.anvl`, `nesting_limit/object_256.anvl`, `nesting_limit/block_256.anvl`, `nesting_limit/mixed_256.anvl`, `nesting_limit/fragment_array_256.frag` | `nesting_limit/array_257.anvl`, `tuple_257.anvl`, `object_257.anvl`, `block_257.anvl`, `mixed_257.anvl`, `fragment_*_257.frag` (4023) | well covered |
| C18 | number rules (2003, 5008, 5009, bare fallbacks; `.5` is bare, not 2003) | pf:1258-1350 | `grammar/num_*` (248 cases), `coverage/numbers/bound_*` | see row 28; `coverage/numbers/dot_no_digits_error.anvl` (5009), `exp_no_digits_error.anvl` (5008) | thorough |
| C19 | reserved literal longest match | pf:1232-1235 | `coverage/errors/null_bool_values.anvl` | - | `true-`, `true.x`, `true"x"`: **GAP G10** |
| C20 | bare word stop bytes, `@`/backtick, keyword (2003, 4017, 3007, 4021, 4018) | pf:1468-1513 | rows 2-3, 31 | `grammar/bare_star.anvl` (4017), `unit/body_amp_L1029.anvl` (4021), `grammar/bare_import.anvl` (4018) | `a@b`, ``a`b` `` in AML: only the AMP corpus (4021 x2): **GAP G11** |
| C21 | unterminated string (5002) | pf:1376-1379 | row 29 | `grammar/str_unterminated.anvl`, `grammar/str_unterminated_escape.anvl`, `grammar/str_unterminated_nl.anvl` | |
| C22 | blob errors (4019, 5005, 5003) | pf:1402-1442 | row 30 | row 30 | |
| C23 | varref errors (5010) | pf:1526-1545 | `grammar/varref_*` | `grammar/bare_varref_*` (5010) | |
| C24 | stray control byte -> 5001 | pf:1721-1729, 326 | `grammar/doc_nul_in_comment.anvl` (NUL in a comment is fine) | `grammar/doc_nul_in_body.anvl` (5001), `coverage/errors/char_control_value.anvl`, `char_control_object_key.anvl`, `char_control_statement_start.anvl`, `char_control_after_name.anvl`, `char_nul_value.anvl`, `char_del_value.anvl` (5001) | |
| C26 | AMP profile (3100, 4401, 4202) | see row 37 | rows 37 | rows 37 | G9 |
| C27 | ASL: a shebang-less `.asl` file is 2012 at 1:1 in a non-ASL build (its own message; INCLUDE category, at 1:1 of the included file, when included; a comment-led `#!aml` in a `.asl` file is 2012, not 2005); attach (WITH_ASL only) | df:453-468, 518-524; pf:1039-1047; asl_parser.c:285-345 | - | `coverage/errors/asl_ext_no_shebang.asl`, `asl_ext_empty.asl`, `asl_ext_blank.asl`, `asl_ext_leading_ws.asl`, `asl_ext_reported.asl`, `asl_ext_inc.asl` (2012 at 1:1), `asl_ext_include.anvl` (2012, category 3, source `asl_ext_inc.asl`); `grammar/doc_function_decl.anvl` (2002 in a non-ASL build) | ASL build is not in the corpus (corpus is made by WITH_ASL=0 native); BR-2612-anvl-parser-002, owner decision O8 |
| C30 | first error wins (in the order of work: loader, then root body, then resolver) / attribute decode is a trial / an error recorded and carried on past (4016, 4019, 4018) still rejects and is the one reported, in a fragment too | pf:1721-1758; pf:338-398; pf:456-466, 534 | `grammar/attr_bad_number.anvl` | `coverage/errors/frag_first_error_blob_then_number.frag`, `frag_first_error_blob_then_varref.frag`, `frag_first_error_blob_double_semicolon.frag`, `frag_first_error_at_then_varref.frag` (4019), `frag_first_error_keyword_then_token.frag` (4018) | |
| C31 | glue: comment cannot follow a number/bare word | pf:1338; sf:360; pf:1161 | `coverage/errors/many_statements.anvl` | `coverage/numbers/bound_slash_comment.anvl` (4017, `1/* c */;`) | `[1/*c*/,2]` (3007), `[1//c\n,2]` (parses as bare): **GAP G13** |
| C33 | nested statement-start errors (3001, 4002, 4011, 3004) | pf:293-316 | - | `coverage/errors/object_key_missing_after_field.anvl`, `object_key_missing_assign.anvl` (3001), `object_key_attribute_block.anvl`, `object_key_numeric.anvl` (4002), `coverage/errors/attr_not_a_bracket_nested.anvl` (4011) | |
| C34 | stray `;` (2001) | pf:1071-1073 | - | `grammar/doc_double_semicolon.anvl`, `grammar/doc_lone_semicolon.anvl` (2001) | |
| C35 | fragment shebang: the document's checks and codes (2011, 2012, 2004, 2005); `#!amp` selects AMP (3100 object/`$`, 4401 nested element) | pf:487-508; sf:431-490 | `coverage/errors/frag_shebang_aml_array.frag`, `frag_shebang_amp_array.frag` | `coverage/errors/frag_shebang_unknown.frag`, `frag_shebang_short.frag` (2011), `frag_shebang_asl.frag` (2012), `frag_shebang_second.frag` (2004), `frag_shebang_after_comment.frag` (2005), `frag_shebang_after_value.frag` (3100), `frag_shebang_amp_object.frag` (3100), `frag_shebang_amp_nested.frag` (4401) | categories agree with a document since BR-2612-anvl-parser-003: 2011, 2012, 2004, 2005 HEADER (2), every other fragment error SYNTAX (4) |
| C36 | fragment comments: as a document; an unterminated `/*` is 4016 at the opener wherever it is | pf:534; sf:556-566 | `coverage/errors/frag_comment_terminated_before_value.frag` | `coverage/errors/frag_comment_unterminated_*.frag` (4016, five cases) | |
| C37 | fragment `@`: as a document (4019, 5005, 4021) | pf:1397-1442, 534 | - | `coverage/errors/frag_at_*.frag` (4019; `frag_at_keyword_array.frag` 5005) | |
| C38 | fragment keyword words: 4018 at the byte after the word, whatever follows | pf:1497-1503, 534 | - | `coverage/errors/frag_keyword_*.frag` (4018) | |
| C39 | fragment rest: empty 2003; after the value a recorded error first, then trailing text 3100, then varref 2010; own depth counter | pf:525-570 | `coverage/nesting/fragment_array_256.frag` | `unit/value_fragment_L114.frag` (2010), `nesting_limit/fragment_array_257.frag` and `fragment_*_257` (4023), `coverage/errors/frag_shebang_after_value.frag` (3100) | empty input: dump tool only (`""` 2003 at 1:1) |
| C40 | counted blob: count spelling 5013, cap 2147483647 5014, backtick after the count 5005, payload past the end 5015, no closing backtick after the payload 5016; LF counted; valid where plain blobs are, never in attributes (2006); L1 with the plain blob | pf@8105eb13:1831-1884 (5013 at 1838, 5014 at 1847, 5005 at 1855, 5015 at 1863, 5016 at 1870); line and column 1810-1827 | `counted-blob/ok/lf_and_crlf.anvl`, `counted-blob/ok/many_lines.anvl`, `counted-blob/ok/nul_and_high_bytes.anvl`, `counted-blob/ok/array.anvl`, `counted-blob/ok/tuple.anvl`, `counted-blob/ok/object.anvl`, `counted-blob/ok/block_form.anvl`, `counted-blob/ok/amp_statement.anvl`, `counted-blob/ok/amp_array.anvl`, `counted-blob/frag/object.frag`, `counted-blob/frag/padded.frag`, `counted-blob/ok/attr_hash_is_raw_text.anvl` (`@[k=#5]` stays raw text) | `counted-blob/errors/e5013_leading_zero.anvl` (5013), `counted-blob/errors/e5013_no_digit.anvl` (5013), `counted-blob/errors/e5014_2147483648.anvl` (5014), `counted-blob/errors/e5005_space.anvl` (5005), `counted-blob/errors/e5005_eof.anvl` (5005), `counted-blob/errors/e5015_short.anvl` (5015), `counted-blob/errors/e5015_exact_then_eof.anvl` (5015), `counted-blob/errors/e5016_one_over.anvl` (5016), `counted-blob/errors/e5016_one_under.anvl` (5016), `counted-blob/errors/amp_5016.anvl` (5016), `counted-blob/errors/attr_tagged_2006.anvl` (2006), `counted-blob/errors/attr_untagged_2006.anvl` (2006), `counted-blob/errors/at_space_hash_4019.anvl` (4019), `counted-blob/frag/e5015.frag` (5015), `counted-blob/frag/e5016_nested.frag` (5016) (60 error cases in `counted-blob/errors/`, 9 in `counted-blob/frag/`; writer scripts in `writer/counted/`) | FR-2612-anvl-grammar-010 |

Constraint ids C25, C28, C29, C32 were never allocated (numbering is stable with the `.ebnf` comments; no rule is missing).

**Counts**: 65 productions (42 numbered rows above group related ones), 36 constraints (C01-C24, C26, C27, C30, C31, C33-C40).
**GAP groups**: 22 ids (G1-G22, section 7; G20 and G22 closed, G15 and G19 narrowed); rows carrying a GAP: 9 (SL/value-on-line), 13, 15, 17, 19, 21, 22,
27, 31, 32, 33, 37, and constraints C03, C04, C05, C06, C08, C12, C13, C14, C19, C20, C31.

### 6.3 Positions and categories of the post-parse errors (confirmed by an independent verifier)

These come from the resolver (step 5 of the order of work in `anvl.ebnf`), not from the syntax rules, but readers keep asking
where they point. All checked with the dump tool and the corpus dumps.

- **4053** (duplicate top-level name) is reported at the **repeated statement name**, category **5** (RESOLVE). In one
  document `x:=1;x:=2;` is 1:6. Across an include it is reported in the **included** document: root
  `include"inc.anvl";` newline `zinc:=2;` with `inc.anvl` = `zinc:=1;` is 4053, category 5, source `./inc.anvl`, at 1:1.
- **4050** (cycle), **4051** (missing base) and **4052** (anonymous base target) print **0:0**, category **5**, with the root
  as the source, as `FORMAT.md` says.
- **4020** has two faces. The **resolver** one (the base names a statement whose value is not an object, `a := 1; b : a :=
  {c := 1;};`) is category **5** at the **base name** (2:5). The **syntax** one (`y:b:=1;`, `x : b := 5;`) is category **4** at
  the **start of the value**. Same code, two categories (O2).

## 7. Corpus gaps

Each id is a missing must-parse or must-fail case. The Rivet tickets that add them use the topic code `anvl-grammar`.

| Id | What is missing | Rule |
|---|---|---|
| G1 | A value that does not start on the `:=` line (LF/CR after `:=`; base then `:=` then LF) | `assign-tail`, `SL`, C13, C12 |
| G2 | Include token glue (`include"a";`, comments between pieces), unterminated path in the root document, `;` missing | `include-decl`, C06 |
| G3 | Name glued to the attribute block (`x@[k=v]:=1;`) | `attr-block` (statement), C07 |
| G4 | Attribute value that starts with a comment (`@[k=//v` ...) | `attr-raw`, C08 |
| G5 | Attribute string ending in a backslash-escaped quote | `attr-string` |
| G6 | Minified multi-statement documents without spaces | `top-statement`, C31 |
| G7 | Newline between the value (or `}`) and its `;` | `tail`, C14 |
| G8 | Order name, base, attributes (`x@[a]:b:=...` is 2002) | `base-clause`, C07, C12 |
| G9 | AMP: module attribute, tuple/object inside an array, `include` after a statement, `$` in an element | `amp-*`, C26, C05 |
| G10 | Reserved-literal longest match (`true-`, `null.x`, `true"a"`) | `reserved`, C19 |
| G11 | Bare-word edge bytes (`//host/share` as a value, `a@b`, `` a`b` ``, comment forms inside arrays) | `bare`, C20 |
| G12 | `$y.z` (dot after a reference target) | `varref`, C23 |
| G13 | A comment glued to an array/tuple element | `array`, `tuple`, C31 |
| G14 | Comment details: CR inside a line comment, `/*/` not closing itself, `/**/`, a lone `/` | `line-comment`, `block-comment`, C09 |
| G15 | Dialect hints: `.AMP` upper-case (-> AML). Narrowed by BR-2612-anvl-parser-002: `.asl` without a shebang, `.ASL`, `#!aml` in `.asl` and a `.asl` directory are `coverage/errors/asl_ext_*`; `.anvl` with `#!amp` is `coverage/errors/shebang_amp_in_anvl_file.anvl` | C04 |
| G16 | `#!` inside an object body (4002) | C03 |
| G17 | Minified nested forms: nested base 4022, `@[..]` inside an object 4002, block-form field without `;` | C12, C33 |
| G18 | An unterminated `/*` at the S sites that have no case yet: right after `=` in an attribute (`x@[k=/*]:=1;`, `x@[k=/*e]:=1;`), after a name, after a base, after a key | `S`, C08, C09 |
| G19 | Value fragment: empty or blank input (2003 at EOF). The shebang, comment, trailing-text and AMP cases were added with BR-2612-anvl-parser-001 (`coverage/errors/frag_*.frag`) | `fragment`, C39 |
| G20 | Closed by BR-2612-anvl-parser-001: `coverage/errors/frag_at_*.frag`, `frag_keyword_*.frag` | C37, C38 |
| G21 | A missing include file masking a body error of the root (`include"nope.anvl";x=;` is 4204 at 1:1; with the file present 2002) and a root error masking an included document's error | order of work, C05, C06, C30 |
| G22 | Closed by BR-2612-anvl-parser-001: `coverage/errors/frag_first_error_*.frag` | C30, C39 |

## 8. Change process

For every ticket that touches the grammar (bug fix, enhancement or feature):

1. Update `anvl.ebnf` and the rule map (section 6) **in the same branch** as the parser change.
2. Each new or changed rule gets a must-parse and a must-fail conformance case, with its exact error code.
3. Run the EBNF differential check: accept/reject of a checker transcribed from `anvl.ebnf` against the Native parser, on the
   conformance corpus plus a fuzz pass. **Zero disagreements is the gate.** (The checker's location will be added here when it
   is checked in.)
4. Update the cited parser line numbers (`pf:`, `sf:`, `df:` and the `file:line` citations in `anvl.ebnf`) when they move.
5. The ports (anvil.js, anvil.py, anvil.java) inherit every new case through the shared conformance corpus.

## 9. Owner decisions (2026-12-20; O16 2026-12-21; O17-O19 2026-12-22)

The owner ruled on all fifteen items of the first review (O1-O15), on O16 a day later, and on O17-O19 the day after, through the Engineer, under "we provide the primitives, not the policy": ANVL is not
fragile, and garbage in gives garbage out. The grammar encodes what the parser does; where a decision changes the parser, the
grammar changes in the same branch as the fix (section 8).

| Id | Finding | Decision |
|---|---|---|
| O1 | `@` directly followed by a backtick is 4019, but the language reference calls the tag optional there | Parser kept; docs corrected |
| O2 | 4020 from the parser (syntax category, at the value) vs the reference (resolve category, at the base name) | Parser kept; docs corrected |
| O3 | 4016: reported at EOF in the header, where the comment opens in the body | Parser kept; docs corrected |
| O4 | The value must start on the `:=` line (newline after `:=` is 2003); undocumented | Kept; documented and pinned with corpus cases (FR-2612-anvl-conformance-006) |
| O5 | A comment glued to a number or bare word silently becomes part of the word | Kept; documented and pinned with corpus cases (FR-2612-anvl-conformance-006) |
| O6 | Comments inside attribute blocks: skipped around the key and `=`, kept inside the raw value; `@[k=1 b=2]` is one attribute | Kept; documented and pinned with corpus cases (FR-2612-anvl-conformance-006) |
| O7 | `include := 1;` before any statement is 3100, not 4003 | Parser kept; docs corrected |
| O8 | Dialect gating is AMP only; ASL parses as AML; the dialect matrix is stale | **Done** (4eceb6e): a shebang-less `.asl` file in a build without AnvilScript is 2012 at 1:1 (C04, C27) |
| O9 | AMP also refuses `$`, block form, nested elements and module attributes; the reference omits them | Parser kept; docs corrected |
| O10 | The file-extension dialect hint is exact and case-sensitive | Parser kept; docs corrected |
| O11 | The last field of an object still needs its `;` (`{x:=1}` is 4017) | Parser kept; docs corrected |
| O12 | A value fragment accepted an unterminated `/*` (`1 /*`) where a document gives 4016 | Fragments are as strict as documents: **done** (BR-2612-anvl-parser-001, merged in c481bec); 4016 now (C36) |
| O13 | A value fragment accepted `@` forms a document refuses (`` @`a` ``, `@709.7154`, `@1`, `@[1]`) | **Done** (c481bec): 4019 / 5005 as in a document (C37) |
| O14 | A value fragment accepted a keyword word glued to a bracket (`include[1]`) as the collection | **Done** (c481bec): 4018 as in a document (C38) |
| O15 | A value fragment never ran the header scan (`#!asl` accepted, a bad shebang 2003) | **Done** (c481bec): 2011, 2012, 2004, 2005 as in a document (C35) |
| O16 | A comment before the shebang is 2005 (2026-12-21) | Kept as an owner ruling: the shebang comes first; header comments go after it, and a document without a shebang may start with comments (C03). BR-2612-anvl-parser-004 closed as won't-fix; the 2005 message now says "Shebang must come first; put comments after it" (FR-2612-anvl-parser-001, 05f8ac0) |
| O17 | Empty collections are errors (`[]` 4009, `{}` 3010, `()` 3012, `(n)` 3013), intent audit item 3 (2026-12-22) | Owner ruling: a tuple has at least two elements, so `()` and `(n)` stay errors by design (C16), and an optional property is written `name := null;`, never dropped. Allowing `[]` and `{}` was delegated to the Grammarian and the Engineer, who approved it for after the .NET port: FR-2612-anvl-grammar-003, parked, depends on FR-2612-anvl-net-007. Until then the grammar keeps 4009 and 3010 (C15, C16) |
| O18 | Intent audit items 5, 6, 7, 12 and 13 (2026-12-22) | Kept as owner rulings, no code change: a missing digit is never filled in, so `.5` stays BARE and `5.` stays 5009, and a typo is not propagated as a number (C18); reserved literals are case-sensitive by design, `True` and `Null` are BARE (C19); `1_000` stays BARE, with no digit separators (C18); one attribute block per statement, while a module header may have several (C07); a block-form statement is anonymous and read-only, so it cannot be a base, and `c := $a` is a read-only reference, not inheritance (C12; the 4052 message is BR-2612-anvl-parser-005). The audit's enhancements are tickets after the .NET port: FR-2612-anvl-grammar-004 to -009, FR-2612-anvl-writer-001, BR-2612-anvl-writer-003 |
| O19 | Intent audit items 4 and 15 (2026-12-22) | Kept as owner rulings, no code change: `import` and `vars` stay reserved (4003 as a name, 4018 as a value) ahead of AnvilScript, where `import` is the foreign-code bridge (include/constants.h:106-111, FR-2610-anvl-asl-017; keyword production, C10); a malformed number in an attribute value (`@[k=1.]`) stays accepted as BARE, unlike the statement value's 5009 (C07, C30). Also ruled: E1 skips a UTF-8 BOM at byte 0 (FR-2612-anvl-parser-002), and a block comment at a C13/C14 site may not contain a newline (FR-2612-anvl-grammar-004); both are after the .NET port and change the grammar only when they land |
