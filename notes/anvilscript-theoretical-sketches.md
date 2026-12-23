# AnvilScript — Theoretical Sketches

> **Status 2026-12-23 (SR-2610-anvl-asl-003).** The owner answered decisions D1 to D13 of `notes/plan-2610-anvilscript-parser.md` section 10. Passages that those decisions or rows 1 to 29 of that plan's section 2 supersede are marked in place with a dated `SUPERSEDED` pointer; the original text is kept. The AST contract is now `notes/anvilscript-ast-contract.md`. The Grammarian owns the AnvilScript body grammar as EBNF. **Packaging (the `WITH_ASL` compile switch versus an add-on) is OPEN** and gates all other ASL work. Nothing here is implemented beyond what the "Implementation" section of `anvilscript-design.md` lists.

This note collects concrete-but-speculative examples for AnvilScript built-ins, extension methods, host bindings, and compilation formats. Nothing here is committed; it is source material for the design in `notes/anvilscript-design.md`.

## `math.anvs`

> **[SUPERSEDED 2026-12-23 (plan-2610 row 2; D13): the `#!anvs` line below is not a dialect line the reader knows; the implemented dialect line is `#!asl`. `.anvs` stays the extension of shipped library sources. Which dialect line a `.anvs` library carries is not decided by D13 (see the unresolved list in the SR-2610-anvl-asl-003 report).]**

```anvs
#!anvs

import "c:anvil.std.math";

abs (x) => {
    return math._abs(x);
};

floor (x) => {
    return math._floor(x);
};

min (a, b) => {
    if (a < b) { return a; }
    return b;
};

max (a, b) => {
    if (a > b) { return a; }
    return b;
};
```

The `_abs` and `_floor` functions are host callbacks registered from the C standard math library. The public functions are ordinary AnvilScript wrappers so arity, error messages, and future behavior live in source.

## `time.anvs`

> **[SUPERSEDED 2026-12-23 (plan-2610 row 2; D13): the `#!anvs` line: see the note under `math.anvs`.]**

```anvs
#!anvs

import "c:anvil.std.time";

now () => {
    return time._monotonic_now();
};

elapsed (start) => {
    return time._monotonic_now() - start;
};
```

`time.now` returns a duration-compatible numeric value. A future `time.utc_now` would return an object with calendar fields.

## `io.anvs`

> **[SUPERSEDED 2026-12-23 (plan-2610 row 2; D13): the `#!anvs` line: see the note under `math.anvs`.]**

```anvs
#!anvs

import "c:anvil.std.io";

print (value) => {
    io._print(value.as_string());
};

print_line (value) => {
    io._print(value.as_string() + "\n");
};
```

`io.print` is host-dependent; it delegates to a registered callback that knows how to emit output in the current process.

## `list.anvs`

> **[SUPERSEDED 2026-12-23 (plan-2610 row 2; D13): the `#!anvs` line: see the note under `math.anvs`.]**

```anvs
#!anvs

import "c:anvil.std.collections";

new () => {
    return list._new();
};

from_array (arr) => {
    var l = list.new();
    var i = 0;
    while (i < array.length(arr)) {
        list.append(l, array.at(arr, i));
        i = i + 1;
    }
    return l;
};

append (l, value) => {
    return list._append(l, value);
};

size (l) => {
    return list._size(l);
};

at (l, index) => {
    return list._at(l, index);
};
```

## `dict.anvs`

> **[SUPERSEDED 2026-12-23 (plan-2610 row 2; D13): the `#!anvs` line: see the note under `math.anvs`.]**

```anvs
#!anvs

import "c:anvil.std.collections";

new () => {
    return dict._new();
};

set (d, key, value) => {
    return dict._set(d, key, value);
};

get (d, key) => {
    return dict._get(d, key);
};

has (d, key) => {
    return dict._has(d, key);
};

to_object (d) => {
    // produces an AML object whose keys are the dict keys
    return dict._to_object(d);
};
```

## Extension method example

```anvs
extend array {
    first_where(pred) => {
        var i = 0;
        while (i < array.length(this)) {
            var v = array.at(this, i);
            if (pred(v)) { return v; }
            i = i + 1;
        }
        return null;
    };

    any(pred) => {
        return this.first_where(pred) != null;
    };
} // SUPERSEDED 2026-12-23 (plan-2610 row 12; D9): the closing brace takes a `;`: `};`

extend string {
    starts_with(prefix) => {
        if (string.length(prefix) > string.length(this)) {
            return false;
        }
        return string.slice(this, 0, string.length(prefix)) == prefix;
    };
} // SUPERSEDED 2026-12-23 (plan-2610 row 12; D9): the closing brace takes a `;`: `};`
```

Usage:

```anvs
var nums = [1, 2, 3, 4];
var has_even = nums.any(x => x % 2 == 0); // CONFIRMED 2026-12-23 (plan-2610 row 11; D7): lambdas are in the first grammar, built last
var greeting = "hello world";
var is_hello = greeting.starts_with("hello");
```

## Host callback registration (C)

```c
#include <anvil.h>
#include <sigma/math.h>

static anvil_value host_math_abs(anvil_document doc,
                                 anvil_value *args, usize arg_count) {
    if (arg_count != 1) {
        anvil_set_error(doc, ANVL_ERR_ASL_ARITY_MISMATCH, ...);
        return anvil_null();
    }
    double x = anvil_value_as_number(args[0]);
    return anvil_number(fabs(x));
}

void anvil_register_std_math(anvil_document doc) {
    anvil_register_function(doc, "math._abs", host_math_abs);
}
```

## Compiled `.anvlo` sketch

AnvilScript source can be precompiled to `.anvlo` in the same way ANVL documents can. The compiled object contains:

- the module's function registry entries;
- a serialized runtime AST for each function body;
- the namespace bindings produced by `include`/`import`;
- source-span metadata for error reporting.

Loading an `.anvlo` bypasses parsing for the body AST but still requires the runtime to set up the same registry and stack state. Built-in modules can therefore ship either as `.anvs` source or as `.anvlo` compiled objects without changing how callers use them. **[CONFIRMED 2026-12-23 (plan-2610 row 2; D13): `.anvs` for shipped library sources stands]**
