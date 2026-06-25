#!/usr/bin/env bash
# Test runner for the C++23 Lua implementation.
#
# Runs every tests/lua/*.lua program through the local ./lua interpreter.  When
# a reference `lua` is on PATH, it differential-tests by diffing the output
# (ignoring pointer addresses, which legitimately differ between runtimes).
set -u

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
MINE="$ROOT/lua"
REF="$(command -v lua || true)"

if [[ ! -x "$MINE" ]]; then
    echo "error: $MINE not built; run 'make' first" >&2
    exit 1
fi

pass=0
fail=0
failed_names=()

for f in "$ROOT"/tests/lua/*.lua; do
    name="$(basename "$f")"
    mine_out="$("$MINE" "$f" </dev/null 2>&1 | grep -v '0x')"
    if [[ -n "$REF" ]]; then
        ref_out="$("$REF" "$f" </dev/null 2>&1 | grep -v '0x')"
        if [[ "$mine_out" == "$ref_out" ]]; then
            echo "  PASS  $name"
            pass=$((pass + 1))
        else
            echo "  FAIL  $name (differs from reference $REF)"
            fail=$((fail + 1))
            failed_names+=("$name")
        fi
    else
        # No reference available: just check it runs without a crash.
        if "$MINE" "$f" </dev/null >/dev/null 2>&1; then
            echo "  RUN   $name (no reference to diff against)"
            pass=$((pass + 1))
        else
            echo "  FAIL  $name (interpreter error)"
            fail=$((fail + 1))
            failed_names+=("$name")
        fi
    fi
done

echo
echo "=== $pass passed, $fail failed ==="
if [[ $fail -gt 0 ]]; then
    printf '  - %s\n' "${failed_names[@]}"
    exit 1
fi

# Also run the JSON conformance corpus if present and python3 is available.
if [[ -f "$ROOT/tests/corpus.json" ]] && command -v python3 >/dev/null; then
    echo
    echo "=== conformance corpus ==="
    python3 "$ROOT/tests/run_corpus.py" "$ROOT/tests/corpus.json" 2>&1 | tail -1
fi
