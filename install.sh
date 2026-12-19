#!/usr/bin/env bash
set -e

echo "=== تثبيت Lailang 8.0 ==="

if ! command -v g++ >/dev/null 2>&1; then
  echo "[!] g++ غير موجود. جاري التثبيت..."
  if command -v apt >/dev/null 2>&1; then
    sudo apt update && sudo apt install -y g++
  else
    echo "[خطأ] يرجى تثبيت g++ يدويا (يدعم C++20) ثم إعادة المحاولة."
    exit 1
  fi
fi

SRCS="src/lexer.cpp src/parser.cpp src/interpreter.cpp src/stdlib_web.cpp src/sqlaing.cpp src/stdlib_gfx_gpu.cpp src/stdlib_core_pro.cpp src/vm.cpp src/main.cpp"
if [ -f "src/stdlib_ai.cpp" ]; then
  SRCS="$SRCS src/stdlib_ai.cpp"
fi

echo "[*] جاري ترجمة Lailang بـ C++20..."
g++ -std=c++20 -O2 -Isrc $SRCS -lpthread -o /tmp/lailang

echo "[*] جاري التثبيت في /usr/local/bin/lailang..."
sudo mv /tmp/lailang /usr/local/bin/lailang
sudo chmod +x /usr/local/bin/lailang

echo "[OK] تم التثبيت بنجاح!"
lailang --version
