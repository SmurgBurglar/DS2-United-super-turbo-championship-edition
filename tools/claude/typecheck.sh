#!/bin/bash
# Type-checks both DLL halves (coop_plugin.cpp, observer.cpp) with MinGW on Linux.
# MSVC-only __try/__except are rewritten in a temp copy. Prints only real errors; no output = clean.
# Usage (from the repository root): tools/claude/typecheck.sh
set -u
export LC_ALL=C LANG=C
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
TMP=$(mktemp -d)
cp -r "$ROOT/src" "$TMP/src"
(cd "$TMP/src" && find . \( -name '*.cpp' -o -name '*.inc' -o -name '*.h' \) -print0 | xargs -0 sed -i -E 's/\b__try\b/if (1)/g; s/\b__except\b/else if/g')
for f in coop_plugin.cpp observer.cpp; do
  echo "== $f"
  i686-w64-mingw32-g++ -std=c++23 -fsyntax-only -w -fpermissive -fms-extensions \
    -I"$TMP/src" -I"$ROOT/third_party" -I"$ROOT/third_party/safetyhook/include" -I"$ROOT/tools/claude/fakeinc" \
    "$TMP/src/$f" 2>&1 | grep -E "error" | \
    grep -vE "voices.inc|_ReturnAddress|expected '\(' before '\{'|'(mov|jmp|push|pop|call|ret|add|sub|lea|xor|cmp|je|jne|test|and|or|fld|fstp)' was not"
done
rm -rf "$TMP"
exit 0
