#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."

COMPILER=./build/c-compiler
[[ -x "$COMPILER" ]] || { echo "error: $COMPILER not found (run 'make' first)" >&2; exit 1; }

TMP_DIR="$(mktemp -d "${TMPDIR:-/tmp}/c_compiler_tests.XXXXXX")"
trap 'rm -rf "$TMP_DIR"' EXIT

PASS=0
FAIL=0

pass() { printf "  [PASS] %s\n" "$1"; PASS=$((PASS + 1)); }
fail() { printf "  [FAIL] %s\n" "$1" >&2; FAIL=$((FAIL + 1)); }

check_equiv() {
    local label="$1" src="$2"
    local tag="${label//[^a-zA-Z0-9_]/_}"

    if ! "$COMPILER" --ast "$src" >/dev/null ||
       ! "$COMPILER" --ast-json "$src" | python3 -m json.tool >/dev/null ||
       ! "$COMPILER" -S "$src" >/dev/null ||
       ! "$COMPILER" --check "$src"; then
        fail "$label (frontend/check failed)"
        return
    fi

    local interp_out native_out ref_out
    interp_out="$("$COMPILER" --run "$src")"
    "$COMPILER" "$src" -o "$TMP_DIR/${tag}_cc"
    native_out="$("$TMP_DIR/${tag}_cc")"
    clang -Wno-dangling-else "$src" -o "$TMP_DIR/${tag}_clang"
    ref_out="$("$TMP_DIR/${tag}_clang")"

    if [[ "$interp_out" == "$ref_out" && "$native_out" == "$ref_out" ]]; then
        pass "$label"
    else
        fail "$label (output mismatch)"
        printf "interp:\n%s\nnative:\n%s\nclang:\n%s\n" "$interp_out" "$native_out" "$ref_out" >&2
    fi
}

expect_error() {
    local name="$1" mode="$2" expected="$3" src="$4"
    local file="$TMP_DIR/${name}.c" out
    printf "%s\n" "$src" > "$file"
    if out="$("$COMPILER" "$mode" "$file" 2>&1)"; then
        fail "$name (expected failure, got exit 0)"
    elif [[ "$out" != *"$expected"* ]]; then
        fail "$name (unexpected error: $out)"
    else
        pass "$name"
    fi
}

echo "==> Equivalence tests (AST / JSON / -S / interp / ARM64 / clang)"
for src in examples/*.c; do
    check_equiv "$src" "$src"
done

cat << 'EOF' > "$TMP_DIR/operators.c"
#include <stdio.h>
int sum9(int a, int b, int c, int d, int e, int f, int g, int h, int i) {
    return a + b + c + d + e + f + g + h + i;
}
int main(void) {
    int x = 5;
    int a = x++;
    int b = ++x;
    int c = 10 + x-- * 2;
    printf("%d %d %d %d %.3d\n", a, b, c, x, sum9(1,2,3,4,5,6,7,8,9));
    return 0;
}
EOF
check_equiv "operators_and_abi" "$TMP_DIR/operators.c"

echo "==> Diagnostic tests"
expect_error "syntax_error"      "--check" "syntax error"            "int main(void) { int x = ; return 0; }"
expect_error "undeclared_var"    "--check" "undeclared identifier"   "int main(void) { return unknown_var; }"
expect_error "redeclared_var"    "--check" "redefinition"            "int main(void) { int a = 1; int a = 2; return a; }"
expect_error "void_param"        "--check" "cannot have type 'void'" "int f(void x) { return 0; } int main(void) { return 0; }"
expect_error "wrong_arity"       "--check" "expects 1 argument"      "int f(int a) { return a; } int main(void) { return f(1, 2); }"
expect_error "bad_printf_fmt"    "--check" "printf"                  "int main(void) { printf(\"%d %d\", 1); return 0; }"
expect_error "missing_main"      "--check" "missing entry point"     "int helper(int x) { return x + 1; }"
expect_error "void_return_val"   "--check" "void function"           "void f(void) { return 1; } int main(void) { f(); return 0; }"
expect_error "static_div_zero"   "--check" "division by zero"        "int main(void) { return 42 / 0; }"
expect_error "runtime_div_zero"  "--run"   "division by zero"        "int main(void) { int z = 0; return 42 / z; }"

echo "==> Summary: $PASS passed, $FAIL failed"
[[ "$FAIL" -eq 0 ]]
