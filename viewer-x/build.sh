#!/bin/bash
set -eu
if [[ $# != 5 ]]; then echo 'Usage: build.sh OUTPUT_DIRECTORY RENDERER OGRE_MEDIA CATALOG PACK_TOOL' >&2; exit 2; fi
cd "$(dirname "$0")"
app="$1/Finalverse Viewer X.app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
xcrun clang++ -std=c++17 -mmacosx-version-min=13.0 -fobjc-arc -O2 -c Surface.mm -o "$tmp/surface.o"
objects=("$tmp/surface.o")
if [[ -n "${STORM_RADIANCE_SOURCE:-}" ]]; then
    xcrun clang++ -std=c++17 -mmacosx-version-min=13.0 -fobjc-arc -O2 -c "$STORM_RADIANCE_SOURCE/StormSurface.mm" -o "$tmp/radiance.o"
    objects+=("$tmp/radiance.o" -framework MetalFX)
    cp "$STORM_RADIANCE_SOURCE/surface.metal" "$app/Contents/Resources/"
fi
if [[ -n "${STORM_NEBULA_SOURCE:-}" ]]; then
    xcrun clang++ -std=c++20 -mmacosx-version-min=13.0 -fobjc-arc -O2 -c "$STORM_NEBULA_SOURCE/StormNebula.mm" -o "$tmp/nebula.o"
    objects+=("$tmp/nebula.o")
    cp "$STORM_NEBULA_SOURCE/nebula.metal" "$app/Contents/Resources/"
    # HORIZON: the offline engine runner INFINITY uses for collision probes (same engine source, separate process)
    xcrun clang++ -std=c++20 -mmacosx-version-min=13.0 -fobjc-arc -O2 -Wno-deprecated-anon-enum-enum-conversion "$STORM_NEBULA_SOURCE/StormNebula.mm" "$STORM_NEBULA_SOURCE/nebula_bench.mm" \
        -framework Foundation -framework Metal -framework QuartzCore -framework CoreGraphics -framework ImageIO -framework UniformTypeIdentifiers \
        -o "$app/Contents/MacOS/nebula-bench"
fi
if [[ -n "${FINALVERSE_INFINITY_SOURCE:-}" ]]; then   # tools/infinity of the finalverse repository: the Ask INFINITY assistant
    mkdir -p "$app/Contents/Resources/infinity/tools/infinity"
    for f in __init__ assist reality planner; do cp "$FINALVERSE_INFINITY_SOURCE/$f.py" "$app/Contents/Resources/infinity/tools/infinity/"; done
fi
testOptions=()
if [[ -n "${STORM_ECHO_SOURCE:-}" ]]; then
    testOptions=(-D TERRA_NOVA Echo*.swift "$STORM_ECHO_SOURCE/Echo.swift")
    cp "$ECHO_CONTENT"/Echo.{vertex,index,metal,sha} "$app/Contents/Resources/"
fi
if [[ "${WG_BUILD_REHEARSAL:-0}" == "1" ]]; then
    testOptions+=(-D WG_REHEARSAL Rehearsal.swift -framework ScreenCaptureKit -framework CoreMedia)
fi
cp "$STORM_RADIANCE_SOURCE/../gaia/Atlas.metal" "$app/Contents/Resources/"
cp "$STORM_RADIANCE_SOURCE/../aether/Street.metal" "$app/Contents/Resources/"
cp "$STORM_RADIANCE_SOURCE/../aletheia/Capture.metal" "$app/Contents/Resources/"
if [[ -n "${FINALVERSE_FIRST_LIGHT_LIBRARY:-}" ]]; then
    testOptions+=(-D FIRST_LIGHT -Xcc -DFINALVERSE_FIRST_LIGHT)
    objects+=("$FINALVERSE_FIRST_LIGHT_LIBRARY" -Xlinker -rpath -Xlinker "$(dirname "$FINALVERSE_FIRST_LIGHT_LIBRARY")")
fi
xcrun swiftc -O -parse-as-library -target "$(uname -m)-apple-macos13.0" -import-objc-header Surface.h Library.swift Viewer.swift Worldseed.swift WorldseedNavigation.swift Nebula.swift Infinity.swift Ask.swift Sanctuary.swift Gaia.swift Dreams.swift Decision.swift CaptureLab.swift PraxisSession.swift PraxisRoute.swift PraxisWalk.swift Survey.swift Praxis.swift IndustrySession.swift -framework ScreenCaptureKit -framework CoreMedia "$STORM_RADIANCE_SOURCE/../aletheia/Capture.swift" "$STORM_RADIANCE_SOURCE/../aether/Street.swift" "$STORM_RADIANCE_SOURCE/../gaia/Atlas.swift" ${testOptions[@]+"${testOptions[@]}"} "${objects[@]}" -framework ImageIO -framework QuartzCore -lc++ -framework Metal -framework MetalKit -o "$app/Contents/MacOS/Finalverse Viewer X"
cp -R art "$app/Contents/Resources/"
cp "$5" "$app/Contents/Resources/realitypack.py"
python3 - "$app/Contents" "$2" "$3" "$4" <<'PY'
import json,plistlib,sys
from pathlib import Path
contents=Path(sys.argv[1]);r=contents/"Resources"
for p in sys.argv[2:]: assert Path(p).is_absolute() and Path(p).exists(),p
(r/"runtime.json").write_text(json.dumps(dict(zip(("renderer","media","catalog"),sys.argv[2:]))))
with (contents/"Info.plist").open("wb") as f:
 plistlib.dump(dict(CFBundleName="Finalverse Viewer X",CFBundleIdentifier="org.finalverse.noesis",CFBundleExecutable="Finalverse Viewer X",CFBundlePackageType="APPL",CFBundleVersion="1",CFBundleShortVersionString="0.1",NSHighResolutionCapable=True,LSMinimumSystemVersion="13.0"),f)
PY
if [[ -x "${STORM_REFERENCE_RENDERER:-}" ]]; then cp "$STORM_REFERENCE_RENDERER" "$app/Contents/MacOS/storm-renderlab"; fi
codesign --force --sign - "$app"
