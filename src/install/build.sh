#!/usr/bin/env bash
set -e
SRC_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SRC_DIR"

if [ "$1" = "clean" ]; then
    rm -f install install.exe *.o *.obj *.pdb *.ilk
    echo "[install] Clean complete."
    exit 0
fi

if ! command -v clang++ >/dev/null 2>&1; then
    echo "[install] Error: clang++ not found in PATH." >&2
    exit 1
fi

echo "[install] Compiling with clang++..."
if [[ "$OSTYPE" != "msys" && "$OSTYPE" != "cygwin" && "$OSTYPE" != "win32" ]]; then
    echo "[install] Error: this utility requires the Windows API." >&2
    exit 1
fi

clang++ -std=c++17 -O2 install.cpp install_engine.cpp install_matcher.cpp install_manual.cpp install_options.cpp install_reporter.cpp -Wl,/subsystem:console -o install.exe
TARGET="install.exe"

echo "[install] Build successful: $TARGET"

if [ "$1" != "noinstall" ]; then
    mkdir -p "../../bin"
    cp -f "$TARGET" "../../bin/"
    echo "[install] Installed to ../../bin/$TARGET"
fi
