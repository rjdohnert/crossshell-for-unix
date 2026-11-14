#!/usr/bin/env bash
set -e
SRC_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SRC_DIR"

if [ "$1" = "clean" ]; then
    rm -f id id.exe *.o *.obj *.pdb *.ilk
    echo "[id] Clean complete."
    exit 0
fi

if ! command -v clang++ >/dev/null 2>&1; then
    echo "[id] Error: clang++ not found in PATH." >&2
    exit 1
fi

echo "[id] Compiling with clang++..."
if [[ "$OSTYPE" != "msys" && "$OSTYPE" != "cygwin" && "$OSTYPE" != "win32" ]]; then
    echo "[id] Error: this utility requires the Windows API." >&2
    exit 1
fi

clang++ -std=c++17 -O2 id.cpp id_app.cpp id_identity.cpp id_options.cpp id_reporter.cpp -ladvapi32 -lnetapi32 -Wl,/subsystem:console -o id.exe
TARGET="id.exe"

echo "[id] Build successful: $TARGET"

if [ "$1" != "noinstall" ]; then
    mkdir -p "../../bin"
    cp -f "$TARGET" "../../bin/"
    echo "[id] Installed to ../../bin/$TARGET"
fi
