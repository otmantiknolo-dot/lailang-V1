#!/usr/bin/env bash
# Lailang one-line installer:
#   curl -fsSL https://raw.githubusercontent.com/otmantiknolo-dot/lailang-V1/main/install.sh | bash
set -e
REPO="https://github.com/otmantiknolo-dot/lailang-V1.git"
DEST="${LAILANG_HOME:-$HOME/.local/share/lailang}"
BIN_DIR="$HOME/.local/bin"

if ! command -v g++ >/dev/null 2>&1; then
  echo "[!] g++ not found. Install a C++20 compiler first (e.g. sudo apt install g++)."
  exit 1
fi

# If run inside a clone, build here; otherwise clone-or-update.
if [ -f "src/main.cpp" ] && [ -f "Makefile" ]; then
  SRC_DIR="$(pwd)"
else
  if [ -d "$DEST/.git" ]; then
    git -C "$DEST" pull --ff-only
  else
    git clone --depth 1 "$REPO" "$DEST"
  fi
  SRC_DIR="$DEST"
fi

echo "=== Building Lailang ==="
make -C "$SRC_DIR" -j"$(nproc 2>/dev/null || echo 2)"
mkdir -p "$BIN_DIR"
cp "$SRC_DIR/lailang" "$BIN_DIR/lailang"
echo "Installed: $BIN_DIR/lailang"
case ":$PATH:" in
  *":$BIN_DIR:"*) ;;
  *) echo "Add to PATH: export PATH=\"$BIN_DIR:\$PATH\"" ;;
esac
"$BIN_DIR/lailang" --version
