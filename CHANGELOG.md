# Changelog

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
