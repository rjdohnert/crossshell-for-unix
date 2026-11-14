#!/usr/bin/env bash
set -e
SRC_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SRC_DIR"

if [ "$1" = "clean" ]; then
    rm -f groups.exe *.o *.obj *.pdb *.ilk
    echo "[groups] Clean complete."
    exit 0
fi

if [ -n "$1" ] && [ "$1" != "build" ] && [ "$1" != "noinstall" ]; then
    echo "[groups] Error: unknown action '$1'." >&2
    exit 1
fi

if ! command -v clang++ >/dev/null 2>&1; then
    echo "[groups] Error: clang++ not found in PATH." >&2
    exit 1
fi

if [[ "$OSTYPE" != "msys" && "$OSTYPE" != "cygwin" && "$OSTYPE" != "win32" ]]; then
    echo "[groups] Error: groups requires the Windows NetAPI." >&2
    exit 1
fi
echo "[groups] Compiling with clang++..."
clang++ -std=c++17 -O2 groups.cpp groups_cli.cpp groups_input.cpp groups_query.cpp groups_app.cpp -lnetapi32 -ladvapi32 -Wl,/subsystem:console -o groups.exe
TARGET="groups.exe"

echo "[groups] Build successful: $TARGET"

if [ "$1" != "noinstall" ]; then
    mkdir -p "../../bin"
    cp -f "$TARGET" "../../bin/"
    echo "[groups] Installed to ../../bin/$TARGET"
fi
