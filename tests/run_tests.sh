#!/usr/bin/env bash
set -u
cd "$(dirname "$0")/.."
BIN="${LAILANG_BIN:-./lailang}"
pass=0; fail=0
for t in tests/test_*.lai; do
  if timeout 60 "$BIN" "$t"; then pass=$((pass+1)); else echo "FAIL: $t"; fail=$((fail+1)); fi
done
echo "tests: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
