#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
COMPILER="${ROOT_DIR}/build/c-compiler"
TMP_DIR="$(mktemp -d "${TMPDIR:-/tmp}/c_compiler_tests.XXXXXX")"
trap 'rm -rf "${TMP_DIR}"' EXIT

PASS=0
FAIL=0

pass() {
    printf "  [PASS] %s\n" "$1"
    PASS=$((PASS + 1))
}

fail() {
    printf "  [FAIL] %s\n" "$1" >&2
    FAIL=$((FAIL + 1))
}

expect_error() {
    local name="$1"
    local mode="$2"
    local src="$3"
    local file="${TMP_DIR}/${name}.c"
    printf "%s\n" "${src}" > "${file}"
    if "${COMPILER}" "${mode}" "${file}" >/dev/null 2>&1; then
        fail "${name} (expected failure, got exit 0)"
    else
        pass "${name}"
    fi
}

echo "==> Running example equivalence tests (AST / JSON / interp / ARM64 / clang)"
for src in "${ROOT_DIR}"/examples/*.c; do
    base="$(basename "${src}" .c)"

    "${COMPILER}" --ast "${src}" >/dev/null
    "${COMPILER}" --ast-json "${src}" | python3 -m json.tool >/dev/null
    "${COMPILER}" --check "${src}"

    interp_out="$("${COMPILER}" --run "${src}")"

    native_bin="${TMP_DIR}/${base}_cc"
    "${COMPILER}" "${src}" -o "${native_bin}"
    native_out="$("${native_bin}")"

    ref_bin="${TMP_DIR}/${base}_clang"
    clang -Wno-dangling-else "${src}" -o "${ref_bin}"
    ref_out="$("${ref_bin}")"

    if [[ "${interp_out}" == "${ref_out}" && "${native_out}" == "${ref_out}" ]]; then
        pass "examples/${base}.c"
    else
        fail "examples/${base}.c output mismatch"
        printf "interp:\n%s\nnative:\n%s\nclang:\n%s\n" "${interp_out}" "${native_out}" "${ref_out}" >&2
    fi
done

echo "==> Running negative diagnostic tests"
expect_error "syntax_error"      "--check" "int main(void) { int x = ; return 0; }"
expect_error "undeclared_var"    "--check" "int main(void) { return unknown_var; }"
expect_error "redeclared_var"    "--check" "int main(void) { int a = 1; int a = 2; return a; }"
expect_error "wrong_arity"       "--check" "int f(int a) { return a; } int main(void) { return f(1, 2); }"
expect_error "missing_main"      "--check" "int helper(int x) { return x + 1; }"
expect_error "void_return_val"   "--check" "void f(void) { return 1; } int main(void) { f(); return 0; }"
expect_error "static_div_zero"   "--check" "int main(void) { return 42 / 0; }"
expect_error "runtime_div_zero"  "--run"   "int main(void) { int z = 0; return 42 / z; }"

echo "==> Summary: ${PASS} passed, ${FAIL} failed"
[[ "${FAIL}" -eq 0 ]]
