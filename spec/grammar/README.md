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
| `README.md` | This file: authority, notation, scope, rule-to-case map, corpus gaps, change process, open questions. |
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
Line numbers are those of `f1eadcf`.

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
| 31 | `bare`, `bare-word` (keyword lookahead, `!malformed-number`) | pf:1468-1513 | `grammar/bare_word.anvl`, `grammar/bare_dotted.anvl`, `grammar/bare_trailing_dot.anvl`, `grammar/bare_slash.anvl` | `unit/body_amp_L1029.anvl` (4021, `a@b`/backtick), `grammar/bare_import.anvl` (4018) | `x:=//host/share;` (UNC, statement value) and the same inside an array (comment!): **GAP G11** |
| 32 | `varref` | pf:1522-1556 | `grammar/varref_target.anvl`, `grammar/varref_to_object.anvl`, `grammar/bare_varref.anvl` | `grammar/bare_varref_dollar_only.anvl` (5010), `grammar/bare_varref_bad.anvl` (5010), `grammar/bare_varref_space.anvl` (5010), `grammar/bare_varref_braced.anvl` (5010) | `$y.z` (dot): covered by `bare_varref_bad`? (**GAP G12**: confirm a case with `.` after target) |
| 33 | `array` | pf:1567-1677 | `grammar/coll_array_two.anvl`, `grammar/coll_array_trailing_comma.anvl`, `grammar/coll_array_newlines.anvl`, `grammar/coll_array_comments.anvl`, `grammar/coll_array_nested.anvl`, `grammar/coll_array_mixed.anvl` | `grammar/coll_array_empty.anvl` (4009), `grammar/coll_array_missing_comma.anvl` (3007), `grammar/coll_array_leading_comma.anvl` (2003), `grammar/coll_array_double_comma.anvl` (2003), `coverage/errors/array_unclosed_eof.anvl` (3007), `grammar/coll_array_close_only.anvl` (2003) | comment glued to element (`[1/*c*/,2]`, `[1//c\n,2]`): **GAP G13** |
| 34 | `tuple` | pf:1567-1696 | `grammar/coll_tuple_two.anvl`, `grammar/coll_tuple_three.anvl`, `grammar/coll_tuple_trailing.anvl`, `grammar/coll_tuple_nested.anvl` | `grammar/coll_tuple_empty.anvl` (3012), `grammar/coll_tuple_one.anvl` (3013), `grammar/coll_tuple_one_comma.anvl` (3013), `grammar/coll_tuple_missing_comma.anvl` (4006), `coverage/errors/tuple_empty_element_double.anvl` (4007), `coverage/errors/tuple_unclosed_after_comma.anvl` (3009) | |
| 35 | `object-value` | pf:1701-1717 | `grammar/coll_object_one.anvl` (`x := { ... };`) | `grammar/coll_object_empty.anvl` (3010) | |
| 36 | `fragment`, `f-value`, `f-scalar`, `f-open` | pf:474-536 | `unit/value_fragment_L208.frag`, `coverage/errors/frag_at_digit_bare.frag` (`@2`, a BARE: the `@` form, C37, O13), `grammar/num_*.frag`, `coverage/nesting/fragment_array_256.frag` | `unit/value_fragment_L114.frag` (2010), `coverage/errors/tuple_empty_element.frag` (4007), `coverage/errors/tuple_unclosed.frag` (3009), `coverage/numbers/bound_dot_eof.frag` (5009) | the shebang forms of a fragment (`#!aml\n[1,2]` ok, `#!amp\n{a:=1;}` 3100, `#!xyz[1]` 2003): **GAP G19** |
| 37 | `amp-document`, `amp-statement`, `amp-value`, `amp-array`, `amp-tuple` | pf:943, 967, 1004, 1125, 1134, 1592; df:297, 221 | `coverage/errors/amp_no_shebang_ok.amp`, `coverage/errors/amp_tuple_not_allowed.amp` (parses: name is historical), `grammar/doc_shebang_amp.anvl` | `coverage/errors/amp_object_not_allowed.amp` (3100), `coverage/errors/amp_varref_not_allowed.amp` (3100), `coverage/errors/amp_array_of_array.amp` (4401), `coverage/errors/amp_include_not_allowed.amp` (4202), `unit/body_amp_L784.anvl` (3100, attrs), `unit/body_amp_L674.anvl` (3100, base), `unit/body_amp_L697.anvl` (3100, block form), `coverage/errors/amp_import_not_allowed.amp` (4003) | tuple/object *inside an AMP array* (4401 for `(`, `{`): **GAP G9**; module attr in AMP: **GAP G9** |
| 38 | `FS` | pf:474-536; sf:556-566 | - | - | an unterminated `/*` accepted in a fragment (`1 /*`), rejected before a value or in a collection: **GAP G19** (O12) |
| 39 | `f-blob`, `f-recovered`, `keyword-word` | pf:1397-1442, 1468-1513 | `coverage/errors/frag_at_digit_bare.frag` (`@2`) | `@ 1` (4019), `@a` (5005): **GAP G20** | `@`a``, `@709.7154`, `@1`, `@[1]`, `include[1]` accepted (C37, C38, O13, O14): **GAP G20** |
| 40 | `f-array`, `f-tuple`, `f-object`, `f-nested-statement` | pf:1567-1650, 850-902 | `coverage/nesting/fragment_array_256.frag`, `coverage/nesting/fragment_object_100.frag` | `coverage/errors/tuple_unclosed.frag` (3009) | `@` forms inside a collection or object field (`[@1]`, `{a:=@1;}`): **GAP G20** |
| 41 | `fa-value`, `fa-array`, `fa-tuple`, `fa-recovered` (`#!amp` fragments) | pf:1587-1593 | - | - | **GAP G19** (no AMP fragment case) |

### 6.2 Constraints

| # | Constraint (code) | Parser function(s) | P | F | Notes |
|---|---|---|---|---|---|
| C01 | invalid/short shebang (2011) | sf:455-481; df:445 | `grammar/doc_shebang_no_newline.anvl` | `grammar/doc_shebang_empty.anvl`, `..._xyz.anvl`, `..._AML.anvl`, `coverage/errors/shebang_bang_only.anvl`, `coverage/errors/shebang_asl_short.anvl` (all 2011) | |
| C02 | `#!asl` in non-ASL build (2012) | df:455-461 | - (ASL build not covered) | `grammar/doc_shebang_asl.anvl`, `coverage/errors/asl_dialect_without_asl.anvl` (2012) | corpus is generated by a WITH_ASL=0 native: `.asl` extension w/o shebang: **GAP G15** |
| C03 | 2004 / 2005 | df:490-497; pf:609-626 | - | `grammar/doc_shebang_dup.anvl` (2004), `grammar/doc_shebang_late.anvl` (2004), `coverage/errors/second_shebang.anvl` (2004), `coverage/errors/shebang_after_statement.anvl` (2005), `grammar/doc_shebang_comment_first.anvl` (2005) | `#!` inside an object body (4002): **GAP G16** |
| C04 | extension hint: the text after the LAST `.` of the whole path, compared exactly (`dir/a.amp` is AMP, `a.amp/f` is AML) | files.c:110-130; sf:145-165 | `grammar/doc_aml_ext_amp_shebang.aml`, `coverage/errors/amp_no_shebang_ok.amp` | `coverage/errors/amp_no_shebang.amp` (3100) | `.AMP` upper-case (-> AML), `.asl`, `.anvl` with `#!amp`: **GAP G15** |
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
| C15 | objects (3010, 3003) | pf:864-898 | - | `grammar/coll_object_empty.anvl` (3010), `coverage/errors/object_unclosed_eof.anvl` (3003) | |
| C16 | collections (4009, 3012, 3013, 4007, 3007, 4006, 3008, 3009, 2003) | pf:1572-1641 | rows 33-34 | `grammar/coll_array_empty.anvl`, `grammar/coll_tuple_empty.anvl`, `grammar/coll_tuple_one.anvl`, `coverage/errors/array_empty_element.anvl` (2003), `coverage/errors/tuple_unclosed_in_array.anvl` (3008), `unit/body_amp_L430.anvl` (3008) | |
| C17 | nesting limit 256 (4023) | pf:851, 1655; anvil_builder.h:55 | `nesting_limit/array_256.anvl`, `nesting_limit/tuple_256.anvl`, `nesting_limit/object_256.anvl`, `nesting_limit/block_256.anvl`, `nesting_limit/mixed_256.anvl`, `nesting_limit/fragment_array_256.frag` | `nesting_limit/array_257.anvl`, `tuple_257.anvl`, `object_257.anvl`, `block_257.anvl`, `mixed_257.anvl`, `fragment_*_257.frag` (4023) | well covered |
| C18 | number rules (2003, 5008, 5009, bare fallbacks; `.5` is bare, not 2003) | pf:1258-1350 | `grammar/num_*` (248 cases), `coverage/numbers/bound_*` | see row 28; `coverage/numbers/dot_no_digits_error.anvl` (5009), `exp_no_digits_error.anvl` (5008) | thorough |
| C19 | reserved literal longest match | pf:1232-1235 | `coverage/errors/null_bool_values.anvl` | - | `true-`, `true.x`, `true"x"`: **GAP G10** |
| C20 | bare word stop bytes, `@`/backtick, keyword (2003, 4017, 3007, 4021, 4018) | pf:1468-1513 | rows 2-3, 31 | `grammar/bare_star.anvl` (4017), `unit/body_amp_L1029.anvl` (4021), `grammar/bare_import.anvl` (4018) | `a@b`, ``a`b` `` in AML: only the AMP corpus (4021 x2): **GAP G11** |
| C21 | unterminated string (5002) | pf:1376-1379 | row 29 | `grammar/str_unterminated.anvl`, `grammar/str_unterminated_escape.anvl`, `grammar/str_unterminated_nl.anvl` | |
| C22 | blob errors (4019, 5005, 5003) | pf:1402-1442 | row 30 | row 30 | |
| C23 | varref errors (5010) | pf:1526-1545 | `grammar/varref_*` | `grammar/bare_varref_*` (5010) | |
| C24 | stray control byte -> 5001 | pf:1721-1729, 326 | `grammar/doc_nul_in_comment.anvl` (NUL in a comment is fine) | `grammar/doc_nul_in_body.anvl` (5001), `coverage/errors/char_control_value.anvl`, `char_control_object_key.anvl`, `char_control_statement_start.anvl`, `char_control_after_name.anvl`, `char_nul_value.anvl`, `char_del_value.anvl` (5001) | |
| C26 | AMP profile (3100, 4401, 4202) | see row 37 | rows 37 | rows 37 | G9 |
| C27 | ASL attach (WITH_ASL only) | pf:1039-1047; asl_parser.c:285-345 | - | `grammar/doc_function_decl.anvl` (2002 in a non-ASL build) | ASL build is not in the corpus (corpus is made by WITH_ASL=0 native) |
| C30 | first error wins (in the order of work: loader, then root body, then resolver) / attribute decode is a trial / a fragment reports its first *recorded* error, even one the parser carried on past (4016, 4019, 4018) | pf:1721-1758; pf:338-398; pf:456-466 | `grammar/attr_bad_number.anvl` | fragment rule: **GAP G22** (``@`a` 5`` 4019 at 1:2; ``[@`a`,$a]`` 4019 at 1:3) | |
| C31 | glue: comment cannot follow a number/bare word | pf:1338; sf:360; pf:1161 | `coverage/errors/many_statements.anvl` | `coverage/numbers/bound_slash_comment.anvl` (4017, `1/* c */;`) | `[1/*c*/,2]` (3007), `[1//c\n,2]` (parses as bare): **GAP G13** |
| C33 | nested statement-start errors (3001, 4002, 4011, 3004) | pf:293-316 | - | `coverage/errors/object_key_missing_after_field.anvl`, `object_key_missing_assign.anvl` (3001), `object_key_attribute_block.anvl`, `object_key_numeric.anvl` (4002), `coverage/errors/attr_not_a_bracket_nested.anvl` (4011) | |
| C34 | stray `;` (2001) | pf:1071-1073 | - | `grammar/doc_double_semicolon.anvl`, `grammar/doc_lone_semicolon.anvl` (2001) | |
| C35 | fragment shebang: `#!aml`/`#!asl` consumed, `#!amp` selects AMP (3100 object/`$`, 4401 nested element), other `#!` is 2003 | sf:431-490; pf:474-536 | - | - | **GAP G19** (checked with the dump tool: `#!aml\n[1,2]` ok, `#!amp\n{a:=1;}` 3100 at 2:1, `#!xyz[1]` 2003 at 1:1, `#!asl\n[1]` ok) |
| C36 | fragment comments: an unterminated `/*` is accepted after the value (O12), 4016 before a value or in a collection | sf:556-566; pf:474-536 | - | - | **GAP G19** (`1 /*` ok, `1; /*` ok, `/*` 4016 at 1:1, `[1 /*` 4016 at 1:4) |
| C37 | fragment `@` forms: `@`a``, `@709.7154` (BARE), `@1`, `@[1]` accepted; `@ 1` 4019 (O13) | pf:1397-1442, 1197-1225, 1110-1142 | `coverage/errors/frag_at_digit_bare.frag` (`@2`, a BARE) | **no case** | **GAP G20** for the rest (checked with the dump tool: ``@`a` `` ok, `@709.7154` ok, `@ 1` 4019 at 1:2, `@a` 5005) |
| C38 | fragment keyword then bracket: `include[1]` is the array `[1]` (O14); `include [1]` is 4018 | pf:1497-1503, 1110-1142 | - | - | **GAP G20** |
| C39 | fragment rest: empty 2003, varref 2010, trailing text 3100, own depth counter (codes hold only when no ignored error was recorded earlier, C30) | pf:474-536 | `coverage/nesting/fragment_array_256.frag` | `unit/value_fragment_L114.frag` (2010), `nesting_limit/fragment_array_257.frag` and `fragment_*_257` (4023) | empty input and trailing text: **GAP G19** |

Constraint ids C25, C28, C29, C32 were never allocated (numbering is stable with the `.ebnf` comments; no rule is missing).

**Counts**: 73 productions (41 numbered rows above group related ones), 35 constraints (C01-C24, C26, C27, C30, C31, C33-C39).
**GAP groups**: 22 (G1-G22, section 7); rows carrying a GAP: 9 (SL/value-on-line), 13, 15, 17, 19, 21, 22,
27, 31, 32, 33, 37, and constraints C02, C03, C04, C05, C06, C08, C12, C13, C14, C19, C20, C31.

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
| G15 | Dialect hints: `.asl` without shebang, `.AMP` upper-case, `.anvl` with `#!amp` | C04, C02 |
| G16 | `#!` inside an object body (4002) | C03 |
| G17 | Minified nested forms: nested base 4022, `@[..]` inside an object 4002, block-form field without `;` | C12, C33 |
| G18 | An unterminated `/*` at the S sites that have no case yet: right after `=` in an attribute (`x@[k=/*]:=1;`, `x@[k=/*e]:=1;`), after a name, after a base, after a key | `S`, C08, C09 |
| G19 | Value fragment: the shebang (`#!aml\n[1,2]` ok, `#!amp\n{a:=1;}` 3100, `#!xyz[1]` 2003), an unterminated `/*` (`1 /*` ok, `/*` 4016), empty input 2003, trailing text 3100, an AMP fragment | `fragment`, `FS`, `fa-*`, C35, C36, C39, O12, O15 |
| G20 | Value fragment `@` and keyword forms: `@`a`` ok, `@709.7154` ok, `@1` ok (only `@2` has a case), `@[1]` ok, `@ 1` 4019, `include[1]` ok, `include [1]` 4018; the same inside a collection or object field | `f-blob`, `f-recovered`, C37, C38, O13, O14 |
| G21 | A missing include file masking a body error of the root (`include"nope.anvl";x=;` is 4204 at 1:1; with the file present 2002) and a root error masking an included document's error | order of work, C05, C06, C30 |
| G22 | A rejected fragment reporting an earlier ignored error (``@`a` 5`` is 4019 at 1:2, ``[@`a`,$a]`` 4019 at 1:3, `include[1] x` 4018 at 1:8) | C30 (fragment rule), C39 |

## 8. Change process

For every ticket that touches the grammar (bug fix, enhancement or feature):

1. Update `anvl.ebnf` and the rule map (section 6) **in the same branch** as the parser change.
2. Each new or changed rule gets a must-parse and a must-fail conformance case, with its exact error code.
3. Run the EBNF differential check: accept/reject of a checker transcribed from `anvl.ebnf` against the Native parser, on the
   conformance corpus plus a fuzz pass. **Zero disagreements is the gate.** (The checker's location will be added here when it
   is checked in.)
4. Update the cited parser line numbers (`pf:`, `sf:`, `df:` and the `file:line` citations in `anvl.ebnf`) when they move.
5. The ports (anvil.js, anvil.py, anvil.java) inherit every new case through the shared conformance corpus.

## 9. Open questions for the owner

These are pending the owner's decision, through the Engineer. The grammar encodes what the parser does until they are decided.

| Id | Question |
|---|---|
| O1 | `@` directly followed by a backtick is 4019, but the language reference calls the tag optional there |
| O2 | 4020 from the parser (syntax category, at the value) vs the reference (resolve category, at the base name) |
| O3 | 4016: reported at EOF in the header, where the comment opens in the body |
| O4 | The value must start on the `:=` line (newline after `:=` is 2003); undocumented |
| O5 | A comment glued to a number or bare word silently becomes part of the word |
| O6 | Comments inside attribute blocks: skipped around the key and `=`, kept inside the raw value; `@[k=1 b=2]` is one attribute |
| O7 | `include := 1;` before any statement is 3100, not 4003 |
| O8 | Dialect gating is AMP only; ASL parses as AML; the dialect matrix is stale |
| O9 | AMP also refuses `$`, block form, nested elements and module attributes; the reference omits them |
| O10 | The file-extension dialect hint is exact and case-sensitive |
| O11 | The last field of an object still needs its `;` (`{x:=1}` is 4017) |
| O12 | A value fragment accepts an unterminated `/*` (`1 /*`, `1; /*`) where a document gives 4016: the fragment path never checks the errors recorded while skipping (`parse_source` does, parser.c:646-653) |
| O13 | A value fragment accepts `@` forms that a document refuses: `` @`a` `` (an untagged blob), `@709.7154` and `@1` (BARE), `@[1]` (an array); `@ 1` is 4019. Cause: the recorded 4019 is not checked, and `parse_blob_literal` consumes `@` and the tag without restoring the position, so the rest is read as a bare word or a collection. `coverage/errors/frag_at_digit_bare.frag` (`@2`) is a corpus case. O1 applies to documents only |
| O14 | A value fragment accepts a keyword word glued to a bracket (`include[1]`, `vars(1,2)`, `import{a:=1;}`) as the collection; with a blank (`include [1]`) it is 4018. Same cause as O12: 4018 is recorded, the word is consumed, the bracket is read |
| O15 | A value fragment never runs the header scan: `#!asl` is accepted (a document gives 2012), and an invalid or short shebang is 2003 at the `#`, not 2011; `#!amp` makes the fragment AMP (3100 for `{` and `$`, 4401 for a nested element) |
