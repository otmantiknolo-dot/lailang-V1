#!/usr/bin/env bash
# Run every tests/test_*.lai twice: on the bytecode VM (default) and on
# the tree-walk interpreter (--no-vm), so parity regressions fail loudly.
set -u
cd "$(dirname "$0")/.."
BIN="${LAILANG_BIN:-./lailang}"
pass=0; fail=0
for mode in "" "--no-vm"; do
  for t in tests/test_*.lai; do
    if timeout 60 "$BIN" $mode "$t"; then
      pass=$((pass+1))
    else
      echo "FAIL: $t (mode: ${mode:-vm})"; fail=$((fail+1))
    fi
  done
done
echo "tests: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
