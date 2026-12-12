#!/usr/bin/env python3
"""Seeds the document-identity reader cases (BR-2611-anvl-include-002): inputs under conformance/cases/identity/.

A resolved document is shared only when it is the same file (or the same buffer). Two files with identical
bytes are two documents, and each resolves its own relative includes from its own directory; content equality alone
never shares. A diamond (one file reached through two include paths, however they are spelled) is still one document,
dumped once and referenced by `resolved=<n>` afterwards. The corpus runs every input from conformance/cases by its
relative path, so every spelling here is a relative one; a symbolic or hard link is not a regular file the corpus can
hold, so those spellings are covered by native's unit tests (ANV100), not by corpus files.
Usage: gen_identity.py <repo-root>   (writes the inputs; the dumps are native's, from `make update-conformance`)
"""
import os, sys

out = os.path.join(sys.argv[1], "conformance", "cases")
files = {
    # two files with identical bytes include a file of the same name each: both are read, from their own directories
    "identity_two_copies.anvl": 'include "identity/d1/a.anvl";\ninclude "identity/d2/a.anvl";\nr := 1;\n',
    "identity/d1/a.anvl": 'include "x.anvl";\n',
    "identity/d2/a.anvl": 'include "x.anvl";\n',
    "identity/d1/x.anvl": 'p := 1;\n',
    "identity/d2/x.anvl": 'q := 2;\n',
    # the same two copies, each declaring `a`: two declarations of `a`, a duplicate identifier (it used to read one file)
    "identity_two_copies_declaring.anvl": 'include "identity/e1/a.anvl";\ninclude "identity/e2/a.anvl";\nr := 1;\n',
    "identity/e1/a.anvl": 'include "x.anvl";\na := 1;\n',
    "identity/e2/a.anvl": 'include "x.anvl";\na := 1;\n',
    "identity/e1/x.anvl": 'p := 1;\n',
    "identity/e2/x.anvl": 'q := 2;\n',
    # a tree that does not contain itself: the copy in s/ includes s/s/, which is a different file
    "identity/t/a.anvl": 'include "s/a.anvl";\n',
    "identity/t/s/a.anvl": 'include "s/a.anvl";\n',
    "identity/t/s/s/a.anvl": 'z := 1;\n',
    # identical siblings: ../shared.anvl is one file (shared), x.anvl is two files
    "identity_siblings.anvl": 'include "identity/u1/a.anvl";\ninclude "identity/u2/a.anvl";\n',
    "identity/u1/a.anvl": 'include "../shared.anvl";\ninclude "x.anvl";\n',
    "identity/u2/a.anvl": 'include "../shared.anvl";\ninclude "x.anvl";\n',
    "identity/shared.anvl": 's := 1;\n',
    "identity/u1/x.anvl": 'p := 1;\n',
    "identity/u2/x.anvl": 'q := 2;\n',
    # one file by three spellings: still one document
    "identity_diamond_spellings.anvl":
        'include "identity/dia/b.anvl";\ninclude "./identity/dia/../dia/b.anvl";\ninclude "identity//dia/./b.anvl";\nr := 1;\n',
    "identity/dia/b.anvl": 'b := 1;\n',
}
for name, text in files.items():
    path = os.path.join(out, name)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(text.encode("ascii"))
