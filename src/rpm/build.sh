#!/bin/sh
set -eu
cd "$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
TOOL_NAME="rpm"
while IFS='=' read -r key value; do
    case "$key" in
        CPP_STANDARD) CPP_STANDARD=$value ;;
        OPTIMIZATION) OPTIMIZATION=$value ;;
        DEFINES) DEFINES=$value ;;
        LIBRARIES) LIBRARIES=$value ;;
    esac
done < build_config.txt
SOURCE_FILES=""
while IFS= read -r source; do
    [ -n "$source" ] && SOURCE_FILES="$SOURCE_FILES $source"
done < build_sources.txt
GNU_DEFINES=""
MSVC_DEFINES=""
for define in $DEFINES; do
    GNU_DEFINES="$GNU_DEFINES -D$define"
    MSVC_DEFINES="$MSVC_DEFINES /D$define"
done
GNU_LIBS=""
MSVC_LIBS=""
for library in $LIBRARIES; do
    GNU_LIBS="$GNU_LIBS -l$library"
    MSVC_LIBS="$MSVC_LIBS $library.lib"
done
NO_INSTALL=0
for arg in "$@"; do
    case "$arg" in
        clean|--clean) rm -f *.obj *.o "$TOOL_NAME.exe" *.pdb *.ilk; exit 0 ;;
        --no-install) NO_INSTALL=1 ;;
        *) echo "Unknown option: $arg" >&2; exit 1 ;;
    esac
done
if command -v clang++ >/dev/null 2>&1; then
    clang++ -std=c++"$CPP_STANDARD" -"$OPTIMIZATION" $GNU_DEFINES -o "$TOOL_NAME.exe" $SOURCE_FILES $GNU_LIBS
elif command -v g++ >/dev/null 2>&1; then
    g++ -std=c++"$CPP_STANDARD" -"$OPTIMIZATION" $GNU_DEFINES -o "$TOOL_NAME.exe" $SOURCE_FILES $GNU_LIBS
elif command -v cl.exe >/dev/null 2>&1; then
    export MSYS_NO_PATHCONV=1
    cl.exe /nologo /std:c++"$CPP_STANDARD" /"$OPTIMIZATION" /EHsc $MSVC_DEFINES "/Fe:$TOOL_NAME.exe" $SOURCE_FILES $MSVC_LIBS
else
    echo "No suitable Windows C++ compiler found (clang++, g++, or cl.exe required)." >&2
    exit 1
fi
if [ "$NO_INSTALL" -eq 0 ]; then
    mkdir -p ../../bin
    cp -f "$TOOL_NAME.exe" "../../bin/$TOOL_NAME.exe"
fi
