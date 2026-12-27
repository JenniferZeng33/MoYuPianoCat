#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
app="build/摸鱼弹琴猫.app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
cp Info.plist "$app/Contents/"
python3 ../build_scene.py
cp ../build/Desktop.html ../assets/icons/Cat.icns "$app/Contents/Resources/"
xcrun swiftc -swift-version 5 -O -framework JavaRuntimeSupport -target "$(uname -m)-apple-macosx13.0" Desktop.swift -o "$app/Contents/MacOS/MoYuCat"
codesign --force --sign - --identifier local.moyu.PianoCat "$app"
codesign --verify --strict "$app"
mkdir -p build/release
ditto --norsrc "$app" build/release/摸鱼弹琴猫.app
cp 使用说明.txt ../LICENSE ../ART-LICENSE.md ../THIRD-PARTY.md build/release/
ditto -c -k --norsrc build/release build/摸鱼弹琴猫-macOS.zip
