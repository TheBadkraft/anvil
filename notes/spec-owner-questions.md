# Open questions for the owner: ANVL Language Specification

Total: 50 questions. Group 1: 16. Group 2: 11. Group 3: 9. Group 4: 7. Group 5: 1. Group 6: 6.

All "Observed" lines were re-run with `anvil-dump` on 2026-12-25. Positions are `line:column`. Probe IDs are under `specdraft/spec/language/probes/<AREA>/`. Spec numbers are the section of `anvl-spec.md` that describes the behaviour.

## Triage and recommendations (the Grammarian)

**Asked in Rivet (project anvil), 2026-12-29.** Answer them there; this file keeps the detail. The Rivet numbers are a
separate series from the spec numbers.

| Spec question | Rivet | Recommendation |
|---|---|---|
| Q32 (with Q25), a lone CR | Q-28 | B: a lone CR ends a line |
| Q31, a byte order mark | Q-29 | B: skip one leading mark |
| Q28, reference cycles | Q-30 | B: report 4054 (refuses documents accepted today) |
| Q48, dialect by extension | Q-31 | B: the file name only; keep `.aml`; case-sensitive |
| Q46, absolute include paths | Q-32 | B: per system (`C:\`, `C:file`, `\file`, `\\server\` on Windows) |
| The keep-as-is ruling for the other 40 | Q-33 | A: keep all 40 |

Error codes are stable ABI: a shipped code is never renumbered, reused or removed. So no question
here is answered by moving a code. A better code or message can only be added, which makes it an
enhancement: additive, and behind the .NET port.

**Five changes I recommend.** Each is written into the spec first, then made in the parser.
- **Q32 and Q25, bare CR:** treat a bare CR as a line end. Today `// c` CR `y := 2;` silently
  drops `y`, which is data loss. Fold Q25 in: CR LF after a shebang is consumed as a unit.
- **Q31, BOM:** skip one leading UTF-8 BOM. Keep accepting any bytes in strings, blobs and comments
  (primitives, not policy). This only widens what is accepted.
- **Q28, silent top-level cycles:** report 4054 for `a := $a;` and `a := $b; b := $a;` too. Today
  the value is silently null. This refuses documents that were accepted, so it is your call.
- **Q48, dialect by extension:** read the extension from the file name only, not the whole path,
  so `d.amp/plain` is AML by rule rather than by accident. Keep `.aml`, and keep the match
  case-sensitive.
- **Q46, absolute include paths:** define "absolute" per host. The .NET port runs on Windows,
  where `C:\x.anvl` must be absolute. This one goes to the ANVL Engineer first.

**Keep as is (recommended; one ruling covers all):** Q1-Q16, Q18-Q24, Q26, Q29, Q30, Q34-Q45,
Q47, Q49 and Q50. Q33 has a ruling (below).
- These are either by design or code-naming issues that stable ABI rules out changing.
- Specific codes or messages for Q1, Q3, Q6, Q9, Q10, Q14 and Q19 (the 4053 message does not name
  the file) can go to the enhancement queue.
- Q43: when AnvilScript merges, the 2012 wording becomes "a load without allow_script".
- Q44: 5011 and 5012 stay reserved.
- Q50 (line feed after `:=`, and between a value or a block's `}` and its `;`) and Q33 (no
  comment after `:=` or before `;`) were raised again by the positions implementer on
  2026-12-25. If you want them relaxed: relaxing Q50 only turns errors into accepted documents,
  so it can join the enhancement queue. Q33 is ruled (below): comments are skipped after `:=`, which breaks `x := //c;`
  on purpose.

**Not owner questions:** Q17 (how my brief was worded) and Q27 (which refusal is found first).
Dropped.

---

## 1. Error codes whose name or scope doesn't match their use

**Q1. 4017 UNTERMINATED_STATEMENT covers many different mistakes**
- **Observed:** `x := a=b;` is 4017 at 1:7. So are `x := 1 2;`, `x := 1,`, `x := 1 }`, `x := 1/*c*/;`, `x := 1 /*c*/ ;` and `o := {a := 1};`.
- **Probes:** DOC-053, DOC-056, DOC-059, DOC-060, DOC-061, DOC-064, DOC-065, SRC-031, SRC-032, LEX-007, LEX-060, VAL-048.
- **Spec:** 4 (statements), 3.1.
- **Why it looks odd:** The name says a `;` is missing, but the cause is often a second token, a comment, a `,` or a `=`.
- **Decision needed:** Is one code for all of these intended, or should some get their own code or message?

**Q2. The same control byte gets different codes by place**
- **Observed:** A control byte where a value is expected is 5001 (`x := <01>;`, 1:6). In place of a `:` it is 5001 (`x<00>:= 1;`, 1:2). Right after a value it is 4017 (`x := 1<00>;`, 1:7).
- **Probes:** SRC-012, SRC-010, SRC-009.
- **Spec:** 2 (source text), 3.
- **Why it looks odd:** One byte, three different answers; 5001 appears only where an "expected X" error would be.
- **Decision needed:** Should a control byte always be 5001, or is "5001 only where something was expected" intended?

**Q3. 4012 INVALID_ATTRIBUTE is used where there is no attribute**
- **Observed:** `x @[1] := 1;` is 4012 at 1:5 (a key not starting with a letter). `x @[a=1,] := 1;` is 4012 at 1:9 and `x @[,a=1] := 1;` at 1:5. `x @[a=1,,b=2] := 1;` is 4012 at 1:9.
- **Probes:** ATT-037, ATT-038, ATT-039, ATT-030, ATT-031, ATT-032, ATT-098, ATT-112.
- **Spec:** 5.
- **Why it looks odd:** The name says an attribute is invalid. For a stray comma there is no attribute, only a comma or `]`.
- **Decision needed:** Is one code for "bad key" and "empty slot" intended?

**Q4. 4011 INVALID_ATTRIBUTE_BLOCK covers a lone `@` and a second block**
- **Observed:** `x @a := 1;` is 4011 at 1:3. `x @[a] @[b] := 1;` is 4011 at 1:8. `@x := 1;` is 4011 at 1:1.
- **Probes:** ATT-052, ATT-051, ATT-053, ATT-082, ATT-048, ATT-049, ATT-050, ATT-085, DOC-102.
- **Spec:** 5.
- **Why it looks odd:** "An `@` without `[`" and "two blocks on one statement" are different rules under one name.
- **Decision needed:** Is one code for both intended (owner ruling O18 covers only the second block)?

**Q5. 3001 and 4002 in an object body, and `@` getting two codes**
- **Observed:** `o := {;};` is 3001 at 1:7. `o := {1 := 2;};`, `o := {!a := 1;};`, `o := {$a := 1;};` and `o := {@[x] a := 2;};` are 4002 at 1:7. `o := {@a := 1;};` is 4011 at 1:7. `o := { @[a] p := 1; };` is 4002, but `o := { p @[a=1,b=2] := 1; };` is accepted.
- **Probes:** VAL-050, VAL-051, VAL-056, VAL-059, VAL-060, VAL-110, VAL-111, VAL-112, VAL-113, ATT-063, ATT-059.
- **Spec:** 8.4.
- **Why it looks odd:** The split between 3001 and 4002 depends on the byte, 4002 covers any other byte (open-ended), and `@` at the same position is 4002 or 4011.
- **Decision needed:** Should 4002 be limited to a defined list of bytes, and should `@[` and `@x` in a field-start position share a code?

**Q6. Generic 3100 is used for many specific refusals**
- **Observed:** In AMP, `x @[a] := 1;`, `x { a := 1; };`, `x := { a := 1; };` and `y := 1; x := $y;` are all 3100. In AML, `x @[a-b] := 1;` is 3100 at 1:6, and an unterminated `x @[a` is 3100 at 2:1.
- **Probes:** AMP-008, AMP-010, AMP-011, AMP-012, AMP-013, AMP-014, ATT-040, ATT-054, ATT-055, ATT-056.
- **Spec:** 7, 5.
- **Why it looks odd:** Nearly every AMP refusal and several attribute errors share the one generic code.
- **Decision needed:** Should specific codes exist for these cases, or is 3100 meant to stay?

**Q7. A module attribute block after the first statement has three codes**
- **Observed:** In AML, `x := 1;` then `@[a]` is 3015 at 2:1. In AMP the same text is 2001 at 2:1. In AMP, `@[a=1]` before the first statement is 3100 at 1:1.
- **Probes:** ATT-079, ATT-080, AMP-031, AMP-015, AMP-007.
- **Spec:** 5, 7.
- **Why it looks odd:** The same rule gives 3015, 2001 or 3100 depending on dialect and position.
- **Decision needed:** Which one code should AMP use for each of the two cases?

**Q8. The `include` word gets four codes**
- **Observed:** In AML, `include := 1;` at the start is 3100 at 1:9. After a first statement, `include := 2;` is 4201 at 2:1. In AMP, `include := 1;` at the start is 4202 at 1:1, and after a first statement it is 4003 at 2:8. `o := { include := 1; };` is 4003. `vars := 1;` is 4003 anywhere.
- **Probes:** DOC-036, DOC-035, DOC-038, DOC-031, AMP-005, AMP-006, AMP-046, AMP-030, LEX-095.
- **Spec:** 6, 7, 3.1.
- **Why it looks odd:** The same text is a syntax error, "include not first", "includes refused in AMP" or "keyword as name", depending on place and dialect.
- **Decision needed:** Is `include := 1;` meant to be an include with no path (3100), or a keyword used as a name (4003)? Should 4201 and 4003 both exist for a later include?

**Q9. 4401 ARRAY_ELEMENT_NOT_SCALAR also covers tuples and objects**
- **Observed:** In AMP, `x := [(1, 2)];`, `x := [{ a := 1; }];` and `x := ((1, 2), 3);` are 4401 at 1:7. But `x := { a := 1; };` is 3100 at 1:6.
- **Probes:** AMP-016 to AMP-021, AMP-022, AMP-012.
- **Spec:** 7.
- **Why it looks odd:** The name says "array element", yet it covers tuple elements and objects. An object as a statement value is 3100, as an element 4401.
- **Decision needed:** Is the name and the 3100/4401 split intended?

**Q10. 3007 and 4006 are named for a missing comma but cover more**
- **Observed:** `a := [1;` is 3007 at 1:8. `a := [1,2);` is 3007 at 1:10. `t := (1, 2];` is 4006 at 1:11.
- **Probes:** VAL-024, VAL-025, VAL-026, VAL-030, VAL-031.
- **Spec:** 8.
- **Why it looks odd:** 3007 MISSING_COMMA_IN_ARRAY also means "wrong closer" or `;`.
- **Decision needed:** Should the name stay, or should a wrong closer get its own code or message?

**Q11. 4020 is one code with two rules and two categories**
- **Observed:** `y : b := 1;` is 4020 at 1:10 (category syntax). `a := 1;` then `b : a := { c := 1; };` is 4020 at 2:5 (category resolve).
- **Probes:** INH-009, INH-010, INH-024, INH-025, INH-029, INH-031.
- **Spec:** 9.
- **Why it looks odd:** "A base on a non-object value" is found by the parser, "the base is not an object" by the resolver, under one code.
- **Decision needed:** Is one code for both intended?

**Q12. The keyword set for values is smaller than for names**
- **Observed:** `x := include;` is 4018 at 1:13. `vars := 1;` is 4003 at 1:5. `x := [true, false, null];` is accepted. `x := [includes, vars_x, "include", import2];` is accepted.
- **Probes:** LEX-017, LEX-018, LEX-019, LEX-106, LEX-021, LEX-022, LEX-025, LEX-020.
- **Spec:** 3.1.
- **Why it looks odd:** Names refuse six words (4003), values three (4018). The code names differ (VALUE_IS_KEYWORD, IDENTIFIER_IS_KEYWORD).
- **Decision needed:** Is this difference by design (true, false and null are values)?

**Q13. A stray `;` is 2001 EXPECTED_IDENTIFIER**
- **Observed:** `x := 1;;` is 2001 at 1:8. A document that is only `;` is 2001 at 1:1.
- **Probes:** DOC-075, DOC-076.
- **Spec:** 4.
- **Why it looks odd:** The name does not describe a stray `;`.
- **Decision needed:** Is a stray `;` meant to be an error and not an empty statement? If an error, is 2001 the right code?

**Q14. 9002 INVALID_ARGUMENT is used for a too-long include path**
- **Observed:** An include path whose joined length is 1024 bytes or more is 9002 at 1:1. One byte shorter is 4204.
- **Probes:** INC-016, INC-017, INC-018, INC-019.
- **Spec:** 6.
- **Why it looks odd:** The name and category read like an internal argument check, but the input decides it.
- **Decision needed:** Should a specific "include path too long" code exist?

**Q15. A directory and an empty path are 4204 "file not found"**
- **Observed:** `include "sub";` (a directory) is 4204 at 1:1. `include "";` is 4204 at 1:1.
- **Probes:** INC-014, INC-015.
- **Spec:** 6.
- **Why it looks odd:** The file is not missing; it is a directory, or no path was given.
- **Decision needed:** Is 4204 acceptable for both?

**Q16. A `,` after a value gets 4017, 3004 or 3001 depending on what follows**
- **Observed:** `o := { a := 1, b := 2; };` is 4017 at 1:14. `o := {a := 1,};` is 3004 at 1:13. `o := {a := 1,/* c */};` is 4017 at 1:13. `o := {a := 1;,};` is 3004 at 1:14. `o := {a := 1;,b := 2;};` is 3001 at 1:14.
- **Probes:** DOC-065, DOC-111, VAL-043, VAL-044, VAL-045, VAL-046, VAL-047, VAL-049.
- **Spec:** 8.4, 4.
- **Why it looks odd:** The same byte gets three codes depending on what comes after it, and a comment changes 3004 to 4017.
- **Decision needed:** Are the comment case and the 3001 case intended?

---

## 2. Error positions

**Q17. Include errors: loading errors at the `include`, other errors in the included file**
- **Observed:** A missing file is 4204 at the `include` keyword (`  include "nope.anvl";` is 2:3). An included file containing `x := ;` is 2003 at 1:6 in that file. A bad `#!` line or an AMP error in an included file is also reported in that file.
- **Probes:** INC-012, INC-013, INC-009, INC-031, INC-032, INC-034, INC-037.
- **Spec:** 6.
- **Why it looks odd:** The brief said errors of an include are reported at the `include` keyword; that is true only for 4204, 4206 and 9002.
- **Decision needed:** Is this split intended?

**Q18. A missing include file hides every other error in the root**
- **Observed:** `include "nope.anvl";` followed by `x := ;` is 4204 at 1:1, not 2003. With `x = 1;` it is also 4204.
- **Probes:** INC-028, DOC-120, DOC-103.
- **Spec:** 6.
- **Why it looks odd:** The loader runs before any body is read, so syntax errors of the root come second.
- **Decision needed:** Is that order intended, or should syntax errors of the root come first?

**Q19. A duplicate name across documents is reported in the later document**
- **Observed:** The root is `include "a.anvl";` then `x := 1;`, and `a.anvl` holds `x := 2;`. 4053 is reported in `a.anvl` at 1:1, with the message "first declared at line 2" (a line of the root).
- **Probes:** INC-038, INC-039, INC-040, INC-041.
- **Spec:** 6, 9.
- **Why it looks odd:** A root statement written after the `include` is never the one reported, and the line in the message belongs to another file.
- **Decision needed:** Is "the later document in load order holds the repeat" the intended rule?

**Q20. Which duplicate error comes first: 4001 or 4053**
- **Observed:** `x := 1;` `x := 2;` `o := { a := 1; a := 2; };` is 4001 at 3:16. The duplicate at top level (4053) is earlier in the text.
- **Probes:** DOC-052, DOC-043, DOC-050.
- **Spec:** 4, 9.
- **Why it looks odd:** An in-object duplicate is syntax (4001, found while parsing). A top-level duplicate is resolve (4053, found later). So the first in the text is not reported first.
- **Decision needed:** Is the order "parse errors before resolve errors" intended?

**Q21. 4054 is never reported at a reference that is the whole value of a top-level statement**
- **Observed:** `a := $b;` `b := [ $c ];` `c := { y := $a; };` is 4054 at 2:8 (the `$c`), not at the first reference in the text.
- **Probes:** REF-036, REF-037, REF-017.
- **Spec:** 10.
- **Why it looks odd:** The reported position is not the first reference on the cycle in the text.
- **Decision needed:** Is that intended, or should the first reference in the text be reported?

**Q22. 4055 is reported at the start of the statement, not at a value**
- **Observed:** With `--max-expanded 1`, `a := 1;` `b := 2;` is 4055 at 2:1.
- **Probes:** REF-019, REF-021, REF-029.
- **Spec:** 10.
- **Why it looks odd:** The limit is hit by values, but the position is the statement start.
- **Decision needed:** Is the statement start the intended position?

**Q23. 4020 is reported at the value, 4022 at the base name**
- **Observed:** `a := { k := 1; };` then `o : a := 1;` is 4020 at the value (DOC-108: 2:10, category syntax). A nested base `o := { p : b { j := 2; }; };` is 4022 at the base name (2:12). The resolver 4020 (`a := 1;` then `b : a := {...};`) is at the base name (2:5).
- **Probes:** DOC-108, DOC-116, DOC-097, INH-009, INH-010.
- **Spec:** 9.
- **Why it looks odd:** The same mistake, a base that cannot work, is reported at the `:`-side name, at the value, or elsewhere.
- **Decision needed:** Why not the base name for 4020 in the parser?

**Q24. Positions of "unterminated" errors differ**
- **Observed:** An unterminated string (`x := "ab` then LF) is 5002 at 2:1. An unterminated raw blob is 5003 at 2:1. `x := 1; /*` is 4016 at 1:9 (the opener), but `/*` then `x := 1;` is 4016 at 3:1 (end of input). A 32-byte blob tag gives 5005 at 1:38 (the 32nd byte of the tag), while `x := @a;` gives 5005 at 1:8 (the byte after the tag).
- **Probes:** LEX-041, LEX-074, SRC-033, SRC-034, SRC-035, LEX-066, LEX-071.
- **Spec:** 3.
- **Why it looks odd:** Some are at the opener, some at the end of input, some at the byte after.
- **Decision needed:** Are these positions meant, or should they be one rule?

**Q25. 2012 after `#!asl` is at 2:1 with LF but at 1:6 with CR LF**
- **Observed:** `#!asl` LF `x := 1;` is 2012 at 2:1. `#!asl` CR LF `x := 1;` is 2012 at 1:6. `#!aslx := 1;` is 2012 at 1:6.
- **Probes:** SRC-047, SRC-048, SRC-049.
- **Spec:** 2.
- **Why it looks odd:** The LF after the shebang is consumed and the CR is not.
- **Decision needed:** Should CR LF be consumed as a unit?

**Q26. A fragment with an unresolved reference reports 2010 at the end of input**
- **Observed:** Fragment `$a` is 2010 at 1:3. Fragment `[$a]` is 2010 at 1:5. Fragment `{a := $b;}` is 2010 at 1:11.
- **Probes:** VAL-088, VAL-089, VAL-090, VAL-107.
- **Spec:** 8, 2.
- **Why it looks odd:** The error is at the end of input, not at the `$`.
- **Decision needed:** Is the end of input the intended position?

**Q27. In AMP, the refusal at `:` comes before the refusal of the object that follows**
- **Observed:** `x : b := { a := 1; }; b := { c := 1; };` in AMP is 3100 at 1:3 (the `:`). `x := { a := 1; };` is 3100 at 1:6 (the `{`).
- **Probes:** AMP-009, AMP-010, AMP-012.
- **Spec:** 7.
- **Why it looks odd:** Refusals appear to be reported by position, not by priority.
- **Decision needed:** Is "first refusal by position" the rule, or is there a priority list?

---

## 3. Accepted silently but probably meant to be refused, or the reverse

**Q28. Reference cycles that go through plain values are silent**
- **Observed:** `a := $a;` and `a := $b; b := $a;` have status ok, with the reference unresolved (`resolved=0`). `s1 := { a := $s1; };` and `a := [$a];` are 4054.
- **Probes:** REF-008, REF-009, REF-016, REF-017, REF-035, REF-037.
- **Spec:** 10.
- **Why it looks odd:** A cycle through an object or an array is 4054, but a bare cycle is silent.
- **Decision needed:** Is the silent result intended, or should 4054 apply?

**Q29. A statement whose value is a reference to an object is refused as a base**
- **Observed:** `a := { x := 1; };` `b := $a;` `c : b := { y := 2; };` is 4020 at 3:5.
- **Probes:** INH-011.
- **Spec:** 9.
- **Why it looks odd:** `b` has the public type OBJECT, but the resolver does not look through the reference.
- **Decision needed:** Should the base lookup follow a reference?

**Q30. A reference name is not checked for keywords**
- **Observed:** `f := $true;` is accepted (unresolved reference). `f := [$include, $import, $vars, $true, $false, $null];` is accepted. `true := 1;` is 4003.
- **Probes:** REF-007, REF-026, DOC-028.
- **Spec:** 10, 3.1.
- **Why it looks odd:** Keywords cannot be names, yet a reference to such a name is accepted.
- **Decision needed:** Should `$true` and the other keyword references be refused?

**Q31. A UTF-8 BOM is refused, but invalid UTF-8 is accepted**
- **Observed:** A file starting with the bytes EF BB BF is 2001 at 1:1. `x := "café";` and `x := `é`;` are accepted. Other non-ASCII bytes are accepted in strings, raw blobs and comments, and are never checked for UTF-8.
- **Probes:** SRC-004, SRC-001, SRC-065, SRC-066, SRC-002, SRC-003.
- **Spec:** 2.
- **Why it looks odd:** A BOM is common and harmless, while arbitrary invalid bytes in text pass.
- **Decision needed:** Should a BOM be skipped or kept as an error? Should invalid UTF-8 in strings be refused?

**Q32. A bare CR is whitespace, not a line end, and swallows a comment end**
- **Observed:** `x := 1;` CR `y := ;` is 2003 at 1:14 (one line). `x := 1; // c` CR `y := 2;` has one statement: `y` is dropped inside the comment. `x := 1;` CR `y := 2;` has two statements. `x := 1` CR `;` is 4017 at 1:7. CR LF between statements is accepted.
- **Probes:** SRC-015, SRC-022, SRC-013, SRC-014, DOC-062, AMP-002.
- **Spec:** 2.
- **Why it looks odd:** A CR is whitespace between tokens, but it does not end a line comment or count as a line for positions, and it is not a blank before `;`.
- **Decision needed:** Is a bare CR meant to be neither a line end nor a comment end?

**Q33. Comments are not skipped after `:=` or before `;`**
- **Observed:** `x := /*c*/ 1;` is 4017 at 1:7 (`/` read as a bare word). `x := //c` LF `1;` is 4017 at 1:9. `x := 1 /*c*/ ;` is 4017 at 1:8. `x := //c;` is accepted: the bare word `//c`, then the `;`. `x := a//b;` is accepted.
- **Probes:** DOC-072, DOC-073, DOC-056, DOC-057, SRC-031, SRC-032, LEX-008, LEX-010.
- **Spec:** 3.1, 4.
- **Why it looks odd:** Comments are skipped between names, collection elements and statements, but not here. A bare word can start with `//`, so text that looks like a comment is a value.
- **Decision needed:** Is a bare word allowed to start with `//`, and are comments meant to be refused after `:=` and before `;`?
- **Ruling (owner, 2026-12-26, relayed by the ANVL Engineer):** a comment right after `:=` "is bad form and those documents should be few and far between", which accepts the break of `x := //c;`. The spec-first draft skips blanks and comments after `:=`. The line rule of Q50 still holds, so a line comment there is 2003 at its LF. The probes that flip are SRC-031, DOC-073, DOC-072 and LEX-010. **Confirmed by the owner 2026-12-27** (relayed by the ANVL Engineer; FR-2612-anvl-spec-006): `x := //host/share;` becomes an error, blanks and comments are skipped after `:=`, a line comment there is 2003 at its LF, a block comment holding a LF is 2003 at that LF, and `x := a//b;` is unchanged. Comments between the value and `;` are not ruled and stay refused.

**Q34. An attribute value runs to the next `,` or `]`, so a missing comma is never 3014**
- **Observed:** `x @[a=1 b=2] := 1;` is accepted: one attribute with the bare value `1 b=2`. `x @[a=1 2] := 1;` is accepted. `x @[a b] := 1;` is 3014 at 1:7.
- **Probes:** ATT-016, ATT-011, ATT-033, ATT-034.
- **Spec:** 5.
- **Why it looks odd:** 3014 can only follow a flag. After a valued attribute a missing comma is silently part of the value.
- **Decision needed:** Is that intended?

**Q35. Quotes and backslashes inside a bare attribute value**
- **Observed:** `x @[a=x"y,z"] := 1;` is accepted as one bare value that keeps the quotes. `x @[a="s" x] := 1;` is accepted as one bare value `"s" x`. `x @[a="p\"]q"] := 1;` is accepted; the scan for the end honours `\"`.
- **Probes:** ATT-095, ATT-096, ATT-097, ATT-012.
- **Spec:** 5.
- **Why it looks odd:** A bare value with quotes inside looks accidental, and a "raw text" value honours string escapes while finding its end.
- **Decision needed:** Should a quote inside a bare value be refused, and should the end scan match string escapes?

**Q36. A number that overflows is accepted with no value**
- **Observed:** `x := 9223372036854775808;` and `x := 1e999;` are accepted, and the dump shows `overflow=1` with no value.
- **Probes:** LEX-046, LEX-047, LEX-103.
- **Spec:** 3.3.
- **Why it looks odd:** The language says "no value", but the grammar does not say what a reader must offer (error, saturation, text only).
- **Decision needed:** Where is that defined, and what must a reader's API offer?

---

## 4. Differences between contexts

**Q37. Array and tuple closers use different code families**
- **Observed:** `a := [1 2];` is 3007 at 1:9. `t := (1 2);` is 4006 at 1:9. `a := [1` is 3007 at 1:8. `t := (1` is 4006 at 1:8. `a := [` is 3008. `t := (` is 3009.
- **Probes:** VAL-024, VAL-027, VAL-030, VAL-032, VAL-028, VAL-033.
- **Spec:** 8.
- **Why it looks odd:** The same mistake is parser-object family for an array and semantic family for a tuple. 3008 and 3009 apply only right after the opener or a comma.
- **Decision needed:** Is "3008 and 3009 only right after the opener or a comma" intended, and should arrays and tuples share a family?

**Q38. An empty slot is 4007 in a tuple but 2003 in an array**
- **Observed:** `t := (1,,2);` is 4007 at 1:9. `a := [1,,2];` is 2003 at 1:9.
- **Probes:** VAL-020, VAL-021, VAL-022, VAL-023.
- **Spec:** 8.
- **Why it looks odd:** The same mistake gets different codes by collection type.
- **Decision needed:** Is the asymmetry intended?

**Q39. Statement versus fragment: what may sit between a closer and `;`**
- **Observed:** In a statement, `a := [1, 2]` LF `;` is 4017 at 1:12, and `a := [1, 2]/* c */;` is 4017 at 1:12. In a fragment, `[1, 2]` LF `;`, `[1] /* c */ ;` and `[1] // c` LF `;` are accepted.
- **Probes:** VAL-061, VAL-062, VAL-063, VAL-086, VAL-108, VAL-109.
- **Spec:** 8, 2.
- **Why it looks odd:** A fragment accepts blanks, comments and line breaks that a statement refuses.
- **Decision needed:** Is the difference between statement and fragment intended?

**Q40. In AMP an empty array element is 4401; in AML it is 4009**
- **Observed:** In AMP, `x := [[]];` is 4401 at 1:7. In AML (`#!amp` absent), `x := [[]];` is 4009 at 1:8. In AMP, `x := [];` is 4009 at 1:7.
- **Probes:** AMP-023, AMP-047, AMP-042.
- **Spec:** 7.
- **Why it looks odd:** The AMP refusal of a nested array wins over the empty-array error, so 4009 is not reached for an element.
- **Decision needed:** Is "AMP refusal before empty-array error" the intended order of checks?

**Q41. Control bytes are accepted in attribute values but not in statement values**
- **Observed:** `x@[k=a<01>b]:=1;` is accepted. `x := <01>;` is 5001 at 1:6.
- **Probes:** SRC-071, SRC-012.
- **Spec:** 5, 2.
- **Why it looks odd:** Attribute value text holds any control byte, while a statement value refuses it.
- **Decision needed:** Is the difference intended?

**Q42. Module attribute keys are unique in one header but may repeat in an included document**
- **Observed:** `@[a=1]` then `@[a=2]` then `x := 1;` is 4013 at 2:3. The root with `@[k=1]` and an included file with `@[k=2]` is accepted.
- **Probes:** ATT-069, ATT-070, ATT-086.
- **Spec:** 5, 6.
- **Why it looks odd:** Uniqueness is per document, not across the whole load.
- **Decision needed:** Is the per-document scope intended?

**Q43. Core language results depend on whether AnvilScript is built in**
- **Observed:** `x(1);` is 2002 at 1:2. `#!asl` followed by LF is 2012. An included `.asl` file is 2012.
- **Probes:** DOC-086, SRC-047, SRC-050, SRC-064, INC-037.
- **Spec:** 4, 2, 6.
- **Why it looks odd:** With AnvilScript, `x(1);` is a function declaration and `#!asl` is accepted, so the core's result depends on the build.
- **Decision needed:** Are 2002 and 2012 normative for the core language?

---

## 5. Reserved and unreachable codes

**Q44. 5010 is the only varref error; 5011 and 5012 are never reported**
- **Observed:** `b := $"x{a}";`, `b := ${a};`, `b := $a.b;`, `x := $;`, `x := $1;` and `b := $ a;` are all 5010.
- **Probes:** REF-010, REF-011, REF-012, REF-013, REF-014, REF-015.
- **Spec:** 10.
- **Why it looks odd:** The specific codes 5011 and 5012 exist but no input reaches them.
- **Decision needed:** Is it final that no interpolation form exists, so 5011 and 5012 stay reserved?

---

## 6. Anything else

**Q45. The include path limit depends on how the root file was named**
- **Observed:** The limit is on the joined path (directory part included). With a root named `main.anvl` an include text of 1032 bytes passes, 1033 gives 9002. With a root `sub/main.anvl` the limit is 2 bytes lower: 1030 passes, 1031 gives 9002.
- **Probes:** INC-016, INC-017, INC-048, INC-049, INC-050, INC-051.
- **Spec:** 6.
- **Why it looks odd:** The same include text passes or fails depending on the includer's spelling.
- **Decision needed:** Should the limit count only the written path?

**Q46. An absolute include path is defined only for `/`**
- **Observed:** `include "/dev/null";` is accepted. `include "/nonexistent-dir/a.anvl";` is 4204.
- **Probes:** INC-003, INC-004, INC-018, INC-019.
- **Spec:** 6.
- **Why it looks odd:** "A path starting with `/` is used as written" is not defined for a drive letter or a backslash.
- **Decision needed:** Does the spec need a portable rule for absolute paths?

**Q47. Where a bare word ends, and where a number becomes a bare word**
- **Observed:** `x := 1e+5x;` is 4017 at 1:8 (the `+`). `x := 1e5x;` and `x := 1x;` and `x := 1ex;` are accepted as bare words. `x := 1e-x;` and `x := 1e+x;` are 5008 at 1:6. `x := -1x;` is 2003 at 1:6.
- **Probes:** LEX-057, LEX-101, LEX-119, LEX-120, LEX-102, LEX-014.
- **Spec:** 3.1, 3.3.
- **Why it looks odd:** `1ex` is a bare word but `1e-x` is an error, and `-1x` is an error while `1x` is a word. The split at `+` is a byte rule.
- **Decision needed:** Is the line "a sign after the `e`" intended, and should `-1x` be a bare word like `1x`?

**Q48. The dialect is chosen by the text after the last `.` of the path**
- **Observed:** `.anvl`, `.aml` and `.txt` are AML. `.amp` is AMP. `.AMP` and `.ASL` are AML. `x.txt.amp` is AMP. `x.amp.txt` is AML. Standard input is AML.
- **Probes:** SRC-056, SRC-057, SRC-058, SRC-059, SRC-060, SRC-083, SRC-084, SRC-085.
- **Spec:** 2.5.
- **Why it looks odd:** The rule reads the whole path, so `d.amp/plain` is AML only by accident of the `/`. Case matters. Section 2.5 does not say that a buffer is AML.
- **Decision needed:** Is `.aml` an official extension, is case-sensitivity intended, and should the rule use only the file name?

**Q49. How 4055 counts nodes**
- **Observed:** `a := 1;` `b := 2;` fails at limit 1 and passes at 2. `a := [1,2,3];` `b := $a;` fails at 6 and 7 and passes at 8. `a := { x := 1; };` `b : a := { y := 2; };` fails at 4 and passes at 5.
- **Probes:** REF-019, REF-020, REF-021, REF-022, REF-033, REF-029, REF-030.
- **Spec:** 10.
- **Why it looks odd:** The grammar does not give the rule. A reference counts as what it expands to, and a based statement counts as its own object plus all resolved fields.
- **Decision needed:** Is "every array, tuple and object node counts as one; a reference counts as what it expands to" the intended rule?

**Q50. A line feed is allowed in some places inside a statement but not others**
- **Observed:** `x` LF `:=` TAB `1;` is accepted. `x :=` LF `1;` is 2003 at 1:5. `x := 1` LF `;` is 4017 at 1:7. `o { a := 1; }` LF `;` is 4017 at 1:14.
- **Probes:** DOC-007, DOC-074, DOC-055, DOC-067.
- **Spec:** 4.
- **Why it looks odd:** A line feed is fine between a name and `:=` and after `;`, but not between `:=` and the value or between a value and its `;`.
- **Decision needed:** Is the asymmetry intended?
