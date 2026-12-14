#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

if [[ "$OSTYPE" == "darwin"* ]]; then
  cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
  cmake --build build --config Release
  DST="$HOME/Library/Audio/Plug-Ins/VST3"
  SRC="build/TubeAmp_artefacts/Release/VST3/Tube Amp.vst3"
  [ -d "$SRC" ] || SRC="build/TubeAmp_artefacts/VST3/Tube Amp.vst3"
else
  cmake -B build -DCMAKE_BUILD_TYPE=Release
  cmake --build build --config Release -j
  DST="$HOME/.vst3"
  SRC="build/TubeAmp_artefacts/VST3/Tube Amp.vst3"
  [ -d "$SRC" ] || SRC="build/TubeAmp_artefacts/Release/VST3/Tube Amp.vst3"
fi

mkdir -p "$DST"
rm -rf "$DST/Tube Amp.vst3"
cp -R "$SRC" "$DST/"
echo "Installed to $DST. In REAPER: Options > Preferences > Plug-ins > VST > Re-scan."
