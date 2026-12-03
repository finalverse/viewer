# Ω-XXX.1 Viewer integration

The existing native reality scene supports on-demand terrain through `planet.delivery`:

```json
{"manifest":"/absolute/delivery.json","sha256":"64-lowercase-hex","cache":"/absolute/cache","principal":"local-preview","disk_budget_bytes":5368709120,"concurrency":2}
```

The launcher must set `FINALVERSE_GEOGRAPHIC_PRINCIPAL` to the same trusted principal. This is a local preview trust boundary, **not an identity authentication service**. Production grants must come from an authenticated session and pinned authority export. Remote manifests and bytes are validated by Storm. Loopback fixtures additionally require `allow_loopback:true` and `FINALVERSE_ALLOW_LOOPBACK_FIXTURES=1`; public delivery remains HTTPS.

`planet.history` adds `catalog`, `catalog_sha256`, `world`, `revision`, `entity`, `cell`, and `principal`. Optional `revisions` supplies at most 64 choices to the native selector; it grants no access. Core's pinned temporal resolver validates the actual choice. Historical scenes currently require no `base` and empty `representations`/`proxies`, preventing unbound present-day geometry from being shown over a historical terrain representation. Missing, unauthorized, or corrupt revisions fail closed. Old terrain workers are stopped before replacement; a failed replacement clears the published frame.

The shell persists the requested revision at `FINALVERSE_HISTORY_SESSION` (absolute), defaulting to `frames/history-session.json`. Its parent must already exist, be owned by the launching user, and not be writable by others. Reads reject symlinks, non-private permissions, oversized or malformed state, and changed catalog pins for the same scene. Writes use exclusive private temporary files, fsync and atomic replacement. This is client presentation state; it never mutates MutSea.

Timed native commands:

- `rgoto <longitude_deg> <latitude_deg> <ellipsoid_height_m>`: validated geographic overview flight, height 1–15,000,000m. The adapter converts through Storm's double-precision WGS84/ECEF/ENU functions. Flights use a bounded altitude arc and shortest longitude crossing, with a local downward camera. These are geographic overview flights, not ground routes or terrain-clearance certification.
- `rhistory <revision>`: request a pinned historical revision. The selector and keyboard-focusable “Next revision” action use the same path.

The scene remains primary; loading and historical status appear in a compact dock. Network/cache counters, CPU reservations, GPU payload estimates, and separately observed adapter process resident/physical footprint bytes are in `planet-status.json`, not ordinary UI labels. Physical process footprint includes allocations outside streaming reservations; CPU/GPU payload estimates are not independent physical memory pools on Apple Silicon. Actual device allocation and whole-Viewer RSS still require native measurement.

Remote scenes start with an ellipsoid-height-zero anchor, explicitly reported `anchor_observed:false`, and keep that frame stable across cache admission and historical switches. This is not a surveyed vertical registration. Existing local scenes retain their observed store-height behavior. Terrain-only scenes use Storm's atmosphere presentation.

## Reproduction

Build `spatial-render` using its existing CMake arguments. `storm-adapter.lock.json` and `temporal-adapter.lock.json` verify dependency source bytes; immutable OGRE archive pins remain enforced. The existing dependency build can be reused.

`fv-planet-preflight ABSOLUTE_SCENE TRUSTED_PRINCIPAL [REVISION]` validates the delivery/history configuration without a GPU. It does not claim network or visual acceptance. Run CTests `viewer_planet_delivery`, `viewer_planet_navigation`, and `temporal_*`; existing Storm CPU suites remain applicable. `tools/experiencelab/history_session_test.cpp`, `layout_test.cpp` and `check_strings.py` cover session security, layout calculations and bilingual coverage.

Compile `tools/experiencelab/native_probe.mm` with `clang++ -std=c++17 -fobjc-arc -framework AppKit -framework Metal`. The probe exits2 if Metal, display, or shared-memory access is unavailable. The supported native acceptance runner is maintained with Core's Ω-XXX.1 integration tools. Execute it from the owner's desktop session when the probe succeeds, then inspect newly captured English/Chinese typography, keyboard navigation, thermal result overlap, resizing and actual journeys. No previous captures qualify for the new binaries. Source/build success is not native visual acceptance.
