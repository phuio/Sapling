#!/bin/bash
# Builds Sapling.app next to this script. Needs Xcode or Apple's Command Line Tools
# (install those with: xcode-select --install).
set -e
cd "$(dirname "$0")"

if [ "$(uname)" != Darwin ]; then
    echo "This builds the Mac app, so it needs to run on a Mac. For the test tools, run make."
    exit 1
fi
if ! xcrun --find clang++ >/dev/null 2>&1; then
    echo "Apple's Command Line Tools are needed. Run: xcode-select --install"
    exit 1
fi

out=build/mac
mkdir -p "$out"
flags=(-std=c++17 -O2 -Wall -mmacosx-version-min=11.0 -Wno-deprecated-declarations)
[ "$1" = universal ] && flags+=(-arch arm64 -arch x86_64)

echo "Compiling..."
pids=()
objs=()
for f in core/*.cpp mac/emu.cpp mac/main.mm mac/KeyboardView.mm mac/DevicesView.mm mac/ArchiveWindow.mm mac/audio.mm; do
    o="$out/$(basename "$f").o"
    objs+=("$o")
    extra=()
    case "$f" in *.mm) extra=(-fobjc-arc) ;; esac
    xcrun clang++ "${flags[@]}" ${extra[@]+"${extra[@]}"} -c "$f" -o "$o" &
    pids+=($!)
done
for p in "${pids[@]}"; do wait "$p"; done

app="$out/Sapling.app"
rm -rf "$app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
xcrun clang++ "${flags[@]}" "${objs[@]}" -lz \
    -framework Cocoa -framework QuartzCore -framework AudioToolbox -framework WebKit -o "$app/Contents/MacOS/Sapling"
cp mac/Info.plist "$app/Contents/"
cp mac/Sapling.icns "$app/Contents/Resources/"
codesign --force --sign - "$app"

rm -rf Sapling.app
mv "$app" Sapling.app
echo "Built $(pwd)/Sapling.app"
echo "Drag it to your Applications folder, or open it now with: open Sapling.app"
