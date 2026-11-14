#!/usr/bin/env bash
set -e
SRC_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SRC_DIR"

if [ "$1" = "clean" ]; then
    rm -f iconv iconv.exe *.o *.obj *.pdb *.ilk
    echo "[iconv] Clean complete."
    exit 0
fi

if ! command -v clang++ >/dev/null 2>&1; then
    echo "[iconv] Error: clang++ not found in PATH." >&2
    exit 1
fi

echo "[iconv] Compiling with clang++..."
if [[ "$OSTYPE" != "msys" && "$OSTYPE" != "cygwin" && "$OSTYPE" != "win32" ]]; then
    echo "[iconv] Error: this utility requires the Windows API." >&2
    exit 1
fi

clang++ -std=c++17 -O2 iconv.cpp iconv_app.cpp iconv_codec.cpp iconv_options.cpp iconv_reporter.cpp -Wl,/subsystem:console -o iconv.exe
TARGET="iconv.exe"

echo "[iconv] Build successful: $TARGET"

if [ "$1" != "noinstall" ]; then
    mkdir -p "../../bin"
    cp -f "$TARGET" "../../bin/"
    echo "[iconv] Installed to ../../bin/$TARGET"
fi
