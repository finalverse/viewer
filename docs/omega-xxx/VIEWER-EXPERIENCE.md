# Ω-XXX Viewer implementation and validation

The resumed Viewer replaces the overlapping thermal answer overlay with a bounded analysis panel. It reads the existing Infinity `InspectThermalResult` answer and evidence; it does not embed example temperatures, displacements or stresses. Every answer/fact remains available through pagination. Copy report exports the complete received evidence, including facts omitted from the on-screen catalog section. Existing field controls and world navigation retain their original engine commands and authority semantics.

The analysis panel occupies the right side below the top navigation and above the representation dock. Its width is bounded by the actual window; page capacity derives from the current native font line height. Long Latin identifiers and Chinese text wrap at UTF-8 cluster boundaries; common combining marks, variation selectors and ZWJ emoji remain together. This is not a claim of complete Unicode grapheme segmentation, bidirectional layout or mathematical typesetting. Native keyboard focus rings cover dismiss/copy/paging controls. The top navigation uses icon-only controls when space is limited or text is enlarged; optional renderer and connection diagnostics are bounded. The representation dock measures localized labels and clips only when the available screen width requires it.

## Typography diagnosis

The shell draws scene imagery first, then calls `LLFontGL::renderUTF8` for its navigation, answer cards, inspectors, legends and diagnostics. Text is not part of Storm's lower-resolution scene framebuffer. The ask field is an inherited native `LLLineEditor`; native dialogs use the existing XUI framework. `LLViewerWindow::initFonts` supplies the actual display scale to `LLFontGL::initClass`; `LLFontGL` scales glyph placement and metrics, and FreeType rasterizes faces with `FT_Set_Char_Size`. macOS backing rectangles come from `convertRectToBacking`. These code paths already support native resolution; no unjustified offscreen text renderer replacement was introduced.

The inherited face configuration uses licensed Inter with DejaVu fallbacks. macOS CJK fallback names include Hiragino Sans GB, STHeiti and PingFang. This update retains those system fonts instead of bundling proprietary faces. Body/secondary roles remain inherited native font roles (9–16 nominal points in `fonts.xml`). Source-level HiDPI support is established; sharpness and actual backing scale must be judged from this milestone's native capture and runtime evidence. The three existing shell text sizes are discrete roles, not proof of 100/125/150/200% UI scale coverage.

The original defects had concrete causes: fixed overlay height and line spacing; whitespace-only wrapping (Chinese paragraphs or long tokens could exceed the panel); truncation that could leave an incomplete UTF-8 leading byte; and a centered mode control competing with right-aligned status pills. This change fixes those paths without changing renderer output or computed values.

## Localization and design boundaries

`app_settings/finalverse_strings.json` externalizes 84 paired English and Simplified Chinese strings. The runtime selects `zh-Hans` for `FINALVERSE_LANG=zh` or `zh-Hans`, otherwise English, with per-key English fallback. Packaging includes this file explicitly. Existing scene provenance names and numerical evidence retain their original source language. Workspace labels, analysis controls, representation selectors and connection labels use the catalog. Numerous inherited creation/help/tool dialogs still contain English source strings; full application localization is PARTIAL.

The shell retains shared semantic `Tokens` for neutral surfaces, ink, accent, warning, derived/authentic classifications and keyboard focus. The new panel uses these tokens. Light appearance, all five independently developed workspaces, a full analysis chart/export workbench, full UAX text shaping and application-wide measured layout remain open. Human aesthetic acceptance has not been claimed.

## Reproduction

On the evidence host, the dependency build in `dev/worktrees/viewer-ai-world` is reused. The baseline shell differences through Ω-XXIX are compiled from the current source; the other Viewer binary objects are unchanged between the dependency tree and the merged Viewer baseline. Storm's `spatial-render` process is built separately by the integration workstream. This does not constitute a clean-room or signed distributable build.

```sh
cd ~/Finalverse/dev/worktrees/viewer-omega-xxx
python3 tools/experiencelab/relink_viewer.py \
  --baseline-log ~/Finalverse/dev/omega-xxvii-20261130/logs-viewer-build.txt \
  --baseline-tree ~/Finalverse/dev/worktrees/viewer-ai-world \
  --output ~/Finalverse/dev/omega-xxx-20261203
clang++ -std=c++17 -I indra/newview tools/experiencelab/layout_test.cpp \
  -o ~/Finalverse/dev/omega-xxx-20261203/layout-test
~/Finalverse/dev/omega-xxx-20261203/layout-test
python3 tools/experiencelab/check_strings.py
```

The portable layout test passed 30 panel combinations spanning 900×600, 1024×768, 1280×800, 1440×900, 1920×1080 and 2560×1440 with five line heights. It verifies the panel's safe areas and page baselines. Text tests cover Chinese, scientific symbols, long identifiers, explicit newlines and lossless pagination input. The catalog test verifies paired key coverage and Unicode. These tests do not substitute for native font metrics, clicks or visual acceptance.

A native `layoutcheck` script command inspects actual rendered control hit rectangles for workspace navigation, renderer/quality selection, analysis controls and representation selection. It logs a JSON `LAYOUT` record and writes `experience-layout.json` into the current frame directory. An empty `violations` array means that these controls are within the current window and do not intersect each other. It deliberately does not claim coverage of every legacy scene/popup overlay. The integration agent owns native captures, window sizes, recordings, performance and visual acceptance.

The build emits existing deployment-target warnings: several native dylibs were built for macOS 27.2 while the executable targets macOS 12, and several dependency objects target macOS 15.5. No older macOS compatibility claim is made. The build receipt includes source/resource hashes, executable hash, compiler/link arguments and its dependency-reuse limitation.

## Audited Storm adapter

The Ω-XXX adapter lock pins Storm `d5a8822ce3bc086d06786f0bd78aa0de75b5fb3f`, including the deterministic pending scheduler and its test. Configure still checks every listed source digest and every original OGRE archive digest; no validation was disabled. Build from the evidence host with:

```sh
cmake -S spatial-render -B ~/Finalverse/dev/omega-xxx-20261203/spatial-render-build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DSTORM_SOURCE_ROOT="$HOME/Finalverse/dev/worktrees/storm-omega-xxx" \
  -DSTORM_OGRE_BUILD_DIR="$HOME/Finalverse/dev/omega-xxii-20261126/ogre-build" \
  -DFINALVERSE_CORE_INCLUDE="$HOME/Finalverse/dev/worktrees/core-omega-xxx/spatial/include" \
  -DCMAKE_PREFIX_PATH="$HOME/Finalverse/dev/omega-xxiii-20261129/fwd-prefix;/opt/homebrew"
cmake --build ~/Finalverse/dev/omega-xxx-20261203/spatial-render-build -j 6
ctest --test-dir ~/Finalverse/dev/omega-xxx-20261203/spatial-render-build --output-on-failure
```

`planet-status.json` adds `pending` (the same queued/decoding/ready tile count as `loading`), `peak_pending`, `max_pending`, `cancelled`, `predicted_requests`, `missing`, `loads`, `gpu_mesh_bytes`, `gpu_texture_bytes`, `gpu_payload_bytes`, `peak_gpu_payload_bytes`, `gpu_payload_budget_bytes`, `budget_deferred`, `max_resident`, `last_upload_ms`, `max_upload_ms` and `select_ms`. Existing keys and schema remain compatible. `missing` counts wanted refinement tiles and is not a measurement of visible holes. GPU payload counts mesh/index and mipmapped texture data; it excludes driver allocations and unrelated renderer resources. It is not process RSS, decoded CPU memory or an entire-device VRAM measurement. Budget deferrals report admissions postponed by the configured residency/payload bounds; cancellation counts obsolete jobs removed before decoding.

The integration build passed. Six of seven CPU tests passed (Genesis, LOD, splats, streaming scheduler, geodesy, and FWD rejection/geometry). Frame transport could not initialize because this agent sandbox denied `shm_open`; this is an environment-blocked verification, not a transport pass. Its inherited readiness pipe retained both ends, causing a failed producer to hang the parent. The test now closes unused ends, checks EOF, cleans up and fails promptly; CTest additionally imposes a 30-second timeout. The transport conformance assertions remain unchanged. Evidence: `spatial-render-tests-bounded.log` in the milestone evidence directory.

Planetary attribution now comes from the reality scene's optional `planet.attribution` string (1–2048 UTF-8 bytes). If absent it states `See scene source manifest; source attribution unverified`. The adapter no longer asserts HLS/Copernicus use for every tile store. RapidJSON serializes the value with an explicit byte length, escaping quotes, backslashes and control characters before it enters the status JSON. The scene author must supply attribution matching the actual pinned raster sources; this display text alone does not verify licensing or provenance.

Scene classification follows declared evidence: scalar-field metadata or a simulated representation produces a simulated label; a captured splat/point representation must explicitly declare capture; substitute captures remain marked as nonlocal evidence; a geographic base with evidence produces mapped footprints with illustrative surfaces. An unknown splat does not establish capture. Scene registration descriptions beyond the existing registered/approximate/unregistered tokens are retained as bounded declared text (160 text clusters), not silently converted into a stronger claim. Seven CPU classification cases cover these distinctions.

CPU streaming telemetry adds `cpu_reserved_bytes`, `peak_cpu_reserved_bytes`, `cpu_payload_budget_bytes`, `cpu_pending_limit`, `tile_metadata`, `peak_tile_metadata`, `max_tile_metadata` and `metadata_pruned`. CPU reservations conservatively cover encoded/decoded tile payload and scratch buffers plus configured resident height fields. These are admission-accounting bounds, not sampled process RSS or whole-application memory measurements. Metadata counts refer to terrain tile records, with a separate configured ceiling and pruning counter.

Final resource integration verification uses Storm `d5a8822ce3bc086d06786f0bd78aa0de75b5fb3f`: all eight CPU suites pass, including predecode image limits and a real terrain/worker lifecycle exercised with a counting renderer. Frame transport remains environment-blocked by sandbox `shm_open`. This supersedes the earlier six-suite run; see `spatial-render-resource-tests.log`. The lifecycle test is CPU evidence, not native GPU or visual acceptance.
