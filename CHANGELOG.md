# Changelog

## 2026-12-25 — VM imports + VM by default
- VM: `jib` imports fully supported (`jib mod`, `jib mod bhal alias`,
  `mn mod jib a, b`), same search paths (`.`, `./libs`, `~/.lailang/libs`),
  module caching, circular imports (partial module), and Darija
  "wach qsedti" suggestions as the interpreter. Imported modules run on
  the VM too; function-local imports tree-walk that function.
- VM is now the default execution path (`--no-vm` for the tree-walk
  interpreter). A construct the VM cannot compile falls back to the
  interpreter automatically with a clear stderr note.
- Tests: `tests/test_vm_import.lai`; `tests/run_tests.sh` now runs every
  test on both VM and interpreter (6/6).

## Unreleased — audit fix round (2026-12-25)
- Security: removed shell/popen HTTP path, unified HTTP/HTTPS on fork/execvp curl;
  arduino-cli and win_show now argv-exec (no command injection);
  `amri()` shell builtin disabled by default, requires `--allow-shell`;
  `lailang build` compiles via execvp argv (paths with spaces safe).
- JSON: scientific-notation numbers, full escapes incl. `\uXXXX` surrogate pairs,
  guarded number parsing (no crash on out-of-range).
- Language: default parameters, `*args`, `**kwargs`, keyword call arguments.
- VM: `--vm` whole-program bytecode execution (opt-in; imports still need the
  interpreter), `--no-vm` escape hatch; top-level loops ~5x faster.
- AI tensors: `tensor_attention` (multi-head), `tensor_rope`, `tensor_swiglu`,
  `tensor_adamw`; tensor registry uses shared_mutex for parallel reads.
- Quality: GitHub Actions CI (build + tests + ASan/UBSan), one-line installer,
  English README section, tests/ suite.
