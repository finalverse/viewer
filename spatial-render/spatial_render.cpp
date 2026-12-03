// Copyright 2026 Finalverse contributors. SPDX-License-Identifier: LGPL-2.1-only
// FINALVERSE Viewer spatial renderer (Ω-XVIII): one Storm/Metal process that switches
// between admitted scene contexts (a geographic tile in metres, a building interior,
// an engineering assembly in millimetres...) on request from the Viewer, keeps live
// MutSea residents moving in the city context, and streams captured frames back.
//
//   finalverse-spatial-render MEDIA NEW_OUTPUT FRAMES visible|hidden [REGION_UUID]
//
// Control: owner-private OUTPUT/context.json (finalverse.storm-scene-context/0.1),
// residents: OUTPUT/scene-update.json (finalverse.scene-update/0.1, Ω-XV contract).
// Output (Ω-XIX, default): native shared-memory frames, finalverse.storm-frame-transport/1
// (frame_transport.h; discovery OUTPUT/transport.json). FINALVERSE_STORM_TRANSPORT=file
// keeps the Ω-XVIII fallback: frame.ppm + frame.json (finalverse.storm-view-frame/0.2);
// "both" writes both. No world token, no model, no persistent writer: presentation only.
#include "storm/fwd_scene.h"
#include "storm/render/renderer.h"
#include "storm/scene_context.h"
#include "bridge.h"
#include "frame_transport.h"
#include "shadows.h"
#include "styles.h"
#include "storm/genesis/runtime.h"
#include "native_contexts.h"
#include "reality_context.h"
#include <limits>
#include <mach/mach.h>
#include "storm/planet/terrain.h"
#include "planet_navigation.h"
#include <deque>
#include <SDL3/SDL.h>
#include <openssl/sha.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>
#include <chrono>
#include <cstring>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <set>
#include <tuple>
#include <csignal>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;
using living::Vec;
using Clock = std::chrono::steady_clock;

namespace {
void need(bool b, const std::string &s) {
  if (!b) throw std::runtime_error(s);
}
std::string read(const fs::path &p, size_t bound, bool private_file = false) {
  struct D {
    int fd;
    ~D() { if (fd >= 0) ::close(fd); }
  } f{::open(p.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK)};
  struct stat st{};
  need(f.fd >= 0 && ::fstat(f.fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0 && uint64_t(st.st_size) <= bound, "bounded regular file " + p.filename().string());
  if (private_file) need(st.st_uid == getuid() && (st.st_mode & 077) == 0, "private same-user control file");
  std::string raw(size_t(st.st_size), '\0');
  size_t got = 0;
  while (got < raw.size()) {
    auto n = ::read(f.fd, raw.data() + got, raw.size() - got);
    need(n > 0, "complete read");
    got += size_t(n);
  }
  return raw;
}
std::string sha(const std::string &s) {
  unsigned char d[32];
  SHA256(reinterpret_cast<const unsigned char *>(s.data()), s.size(), d);
  std::string o;
  for (auto b : d) { o += "0123456789abcdef"[b >> 4]; o += "0123456789abcdef"[b & 15]; }
  return o;
}
void save(const fs::path &p, const std::string &s) {
  auto part = p.string() + ".part";
  { std::ofstream f(part, std::ios::binary); f.write(s.data(), std::streamsize(s.size())); need(f.good(), "atomic write"); }
  fs::rename(part, p);
}

// Ω-XXIV Storm Compose: a progressive Cycles/Eevee refinement of exactly the view Storm is
// presenting (same scene definition, same control sequence, camera settled). Presented through
// the same frame transport with a short CPU cross-fade; dropped the moment the camera moves or
// the control changes. finalverse.storm-refinement/1 in OUTPUT/refine.json (owner-private):
//   {schema, control_sequence, definition_sha256, image (abs P6 PPM, frame size), sha256,
//    engine, pass, samples, request}
struct Refinement {
  bool valid = false;
  uint64_t sequence = 0;
  std::string definition, engine, request, sha;
  int pass = -1, samples = 0;
  bool accumulated = false;  // Ω-XXV: samples merged into one estimate (not an independent pass)
  uint32_t w = 0, h = 0;
  std::vector<uint8_t> rgb;
  std::chrono::steady_clock::time_point arrived{};
  std::string raw;
  uint64_t presented = 0, dropped = 0;
};

struct Control {
  std::string context, fwd, cas, definition, transition = "semantic", lighting = "daylight", target, presentation = "realistic";
  bool frameSelection = false;
  // Ω-XX (context 0.3): visual style and an explicit sun (geographic contexts)
  std::string style;
  bool has_sun = false;
  double sunElevation = 24, sunAzimuth = 225;
  // Ω-XX Genesis: append-only op stream of a world being generated on top of this context
  std::string genesisStream, genesisWorld;
  // Ω-XX native contexts (no FWD): "astronomical" | "scientific"; empty = FWD context
  std::string kind;
  living::AstroParams astro;
  living::ScienceParams science;
  std::string nativeKey, graphFile;
  // Ω-XXVI reality context: a captured scene (finalverse.reality-scene/1) and a first-person camera
  std::string realityScene, realityMode = "auto", worldlineRevision;
  bool realityGeodetic = false;
  std::array<double, 3> geographicDestination{};
  std::array<double, 3> realityEye{};
  bool realityHasEye = false;
  double realityYaw = 0, realityPitch = 0, realityFov = 60, realityFadeMs = 450, realityFlightS = 0;
  uint64_t pickSeq = 0;
  double pickNdc[2]{};
  bool native() const { return !kind.empty() && kind != "fwd"; }
  bool live = false, orbit = false, has_camera = false, reduced_motion = false;
  std::string quality;  // Ω-XXII rendering quality profile (empty: keep the current one)
  // Ω-XXIV Universal Scene Fabric photometry (finalverse.reality.*): physical, pre-exposed
  // lighting shared with the Eevee/Cycles backends. Replaces the style's eye-adaptation curves.
  struct Photometry {
    bool on = false, neutral = true;
    double exposure_ev = 0, sun_radiance = 20, light_scale = 1, emissive_scale = 1;
    double moon_irradiance = 0, night_sky = 0, moon_el = 38, moon_az = 35;
    // Ω-XXIV Cycles-baked irradiance probes (finalverse.reality.lighting-asset/1)
    std::string asset_path, asset_sha;
    double asset_scale = 0;
    // Ω-XXV Cycles-baked irradiance volume (finalverse.reality.lighting-volume/1)
    std::string volume_path, volume_sha;
    double volume_scale = 0;
  } photo;
  Vec center{}, extent{};
  double yaw = .6, pitch = -.45, distance = 0;
  std::set<std::string> highlight;
  struct Overlay { Vec position; double radius; };
  std::vector<Overlay> overlays;
  uint64_t sequence = 0;
};

Control control(const std::string &raw) {
  using namespace living;
  auto d = parse(raw);
  const std::string schema = text(d["schema"]);
  require(schema == "finalverse.storm-scene-context/0.1" || schema == "finalverse.storm-scene-context/0.2" || schema == "finalverse.storm-scene-context/0.3", "context schema");
  {
  Control c;
  if (schema.ends_with("/0.3") && d.HasMember("kind") && text(d["kind"]) != "fwd") {
    // Ω-XX native context: astronomical or scientific, built by the renderer from an
    // identified model (no FWD, no CAS). Same sequence/context/transition semantics.
    keys(d, {"schema", "sequence", "context", "kind", "transition"}, {"camera", "style", "sun", "astronomical", "scientific", "abstract", "reality", "reduced_motion", "quality"});
    c.sequence = integer(d["sequence"]);
    c.context = text(d["context"]);
    require(uuid(c.context), "context must be a UUID");
    c.kind = text(d["kind"]);
    c.transition = text(d["transition"]);
    require(c.transition == "semantic" || c.transition == "geometric" || c.transition == "none", "transition kind");
    if (d.HasMember("reduced_motion")) { require(d["reduced_motion"].IsBool(), "reduced_motion boolean"); c.reduced_motion = d["reduced_motion"].GetBool(); }
    if (d.HasMember("quality")) { c.quality = text(d["quality"]); require(c.quality == "cinematic" || c.quality == "high" || c.quality == "balanced" || c.quality == "performance", "quality profile"); }
    if (d.HasMember("style")) { c.style = text(d["style"], 32); require(living::style_for(c.style, false).known, "visual style"); }
    if (c.kind == "astronomical") {
      require(d.HasMember("astronomical"), "astronomical parameters");
      const auto &a = d["astronomical"];
      keys(a, {"time_unix"}, {"time_scale", "distance_km", "yaw", "pitch", "descend", "lat", "lon", "sun_relative"});
      c.astro.unix0 = number(a["time_unix"], 0, 1e11);
      if (a.HasMember("time_scale")) c.astro.scale = number(a["time_scale"], 0, 1e7);
      if (a.HasMember("distance_km")) c.astro.distance_km = number(a["distance_km"], 7000, 2e6);
      if (a.HasMember("yaw")) c.astro.yaw = number(a["yaw"], -100, 100);
      if (a.HasMember("pitch")) c.astro.pitch = number(a["pitch"], -1.5, 1.5);
      if (a.HasMember("descend")) { require(a["descend"].IsBool(), "descend boolean"); c.astro.descend = a["descend"].GetBool(); }
      if (a.HasMember("sun_relative")) { require(a["sun_relative"].IsBool(), "sun_relative boolean"); c.astro.sun_relative = a["sun_relative"].GetBool(); }
      if (a.HasMember("lat")) c.astro.lat = number(a["lat"], -90, 90);
      if (a.HasMember("lon")) c.astro.lon = number(a["lon"], -180, 180);
      c.nativeKey = "astro|" + std::to_string(c.astro.unix0) + "|" + std::to_string(c.astro.scale) + "|" + (c.astro.descend ? "d" : "o");
    } else if (c.kind == "scientific") {
      require(d.HasMember("scientific"), "scientific parameters");
      const auto &sc = d["scientific"];
      keys(sc, {"model"}, {"cells", "lattice_a_angstrom"});
      c.science.model = text(sc["model"], 32);
      require(c.science.model == "bcc-iron" || c.science.model == "microstructure", "scientific model");
      if (sc.HasMember("cells")) c.science.cells = int(number(sc["cells"], 1, 8));
      if (sc.HasMember("lattice_a_angstrom")) c.science.a = number(sc["lattice_a_angstrom"], 1, 20);
      c.nativeKey = "science|" + c.science.model + "|" + std::to_string(c.science.cells) + "|" + std::to_string(c.science.a);
    } else if (c.kind == "abstract") {
      require(d.HasMember("abstract"), "abstract parameters");
      keys(d["abstract"], {"graph"});
      c.graphFile = text(d["abstract"]["graph"], 1024);
      require(fs::path(c.graphFile).is_absolute(), "absolute graph path");
      c.nativeKey = "abstract|" + c.graphFile;
    } else if (c.kind == "reality") {
      require(d.HasMember("reality"), "reality parameters");
      const auto &rp = d["reality"];
      keys(rp, {"scene"}, {"mode", "eye", "yaw", "pitch", "fov_deg", "pick", "fade_ms", "flight_s", "revision", "worldline_revision", "geodetic"});
      if (rp.HasMember("worldline_revision")) c.worldlineRevision = text(rp["worldline_revision"], 256);
      if (rp.HasMember("geodetic")) {
        const auto& g = rp["geodetic"];
        require(g.IsArray() && g.Size() == 3, "geodetic [longitude, latitude, ellipsoid height]");
        c.geographicDestination = {number(g[0], -180, 180), number(g[1], -90, 90), number(g[2], 1, 15000000)};
        c.realityGeodetic = true;
      }
      c.realityScene = text(rp["scene"], 1024);
      require(fs::path(c.realityScene).is_absolute(), "absolute reality scene path");
      if (rp.HasMember("mode")) {
        c.realityMode = text(rp["mode"], 16);
        require(c.realityMode == "auto" || c.realityMode == "photographic" || c.realityMode == "procedural" || c.realityMode == "engineering" ||
                    c.realityMode == "evidence" || c.realityMode == "massing", "reality mode");
      }
      if (rp.HasMember("eye")) { auto e = point(rp["eye"], 2e7); c.realityEye = {e[0], e[1], e[2]}; c.realityHasEye = true; }   // Ω-XXVII: up to orbit
      if (rp.HasMember("flight_s")) c.realityFlightS = number(rp["flight_s"], 0, 120);
      if (rp.HasMember("yaw")) c.realityYaw = number(rp["yaw"], -100, 100);
      if (rp.HasMember("pitch")) c.realityPitch = number(rp["pitch"], -1.55, 1.55);
      if (rp.HasMember("fov_deg")) c.realityFov = number(rp["fov_deg"], 15, 120);
      if (rp.HasMember("fade_ms")) c.realityFadeMs = number(rp["fade_ms"], 0, 5000);
      if (rp.HasMember("pick")) {
        keys(rp["pick"], {"ndc", "sequence"});
        require(rp["pick"]["ndc"].IsArray() && rp["pick"]["ndc"].Size() == 2, "pick ndc");
        c.pickNdc[0] = number(rp["pick"]["ndc"][0], -1, 1);
        c.pickNdc[1] = number(rp["pick"]["ndc"][1], -1, 1);
        c.pickSeq = integer(rp["pick"]["sequence"]);
      }
      c.nativeKey = "reality|" + c.realityScene + "|" + c.worldlineRevision + (rp.HasMember("revision") ? "|" + std::to_string(int(number(rp["revision"], 0, 1e9))) : std::string());   // Ω-XXVII: a new scene revision reloads
    } else {
      throw std::runtime_error("context kind must be fwd, astronomical, scientific, abstract or reality");
    }
    if (d.HasMember("camera")) {
      keys(d["camera"], {"yaw", "pitch"}, {"distance_m"});
      c.yaw = number(d["camera"]["yaw"], -100, 100);
      c.pitch = number(d["camera"]["pitch"], -1.5, 1.5);
      if (d["camera"].HasMember("distance_m")) c.distance = number(d["camera"]["distance_m"], 1e-9, 5000);
      c.has_camera = true;
    }
    return c;
  }
  }
  // 0.2 (Ω-XIX) adds presentation presets and frame-the-selection; 0.1 stays accepted.
  if (schema.ends_with("/0.1"))
    keys(d, {"schema", "sequence", "context", "fwd", "cas", "definition_sha256", "focus", "transition"},
         {"live", "camera", "highlight", "overlays", "lighting", "orbit", "target_resident", "reduced_motion"});
  else if (schema.ends_with("/0.2"))
    keys(d, {"schema", "sequence", "context", "fwd", "cas", "definition_sha256", "focus", "transition"},
         {"live", "camera", "highlight", "overlays", "lighting", "orbit", "target_resident", "reduced_motion", "presentation", "frame"});
  else  // 0.3 (Ω-XX) adds the visual style and an explicit sun
    keys(d, {"schema", "sequence", "context", "fwd", "cas", "definition_sha256", "focus", "transition"},
         {"live", "camera", "highlight", "overlays", "lighting", "orbit", "target_resident", "reduced_motion", "presentation", "frame", "style", "sun", "genesis", "quality", "photometry"});
  Control c;
  c.sequence = integer(d["sequence"]);
  c.context = text(d["context"]);
  require(uuid(c.context), "context must be a scene-manifest UUID");
  c.fwd = text(d["fwd"], 1024);
  c.cas = text(d["cas"], 1024);
  require(fs::path(c.fwd).is_absolute() && fs::path(c.cas).is_absolute(), "absolute FWD/CAS paths");
  c.definition = text(d["definition_sha256"]);
  require(hex(c.definition, 64), "definition digest");
  keys(d["focus"], {"center", "extent"});
  c.center = point(d["focus"]["center"], 1e9);
  c.extent = point(d["focus"]["extent"], 1e9);
  c.transition = text(d["transition"]);
  require(c.transition == "semantic" || c.transition == "geometric" || c.transition == "none", "transition kind");
  if (d.HasMember("live")) { require(d["live"].IsBool(), "live boolean"); c.live = d["live"].GetBool(); }
  if (d.HasMember("orbit")) { require(d["orbit"].IsBool(), "orbit boolean"); c.orbit = d["orbit"].GetBool(); }
  if (d.HasMember("reduced_motion")) { require(d["reduced_motion"].IsBool(), "reduced_motion boolean"); c.reduced_motion = d["reduced_motion"].GetBool(); }
    if (d.HasMember("quality")) { c.quality = text(d["quality"]); require(c.quality == "cinematic" || c.quality == "high" || c.quality == "balanced" || c.quality == "performance", "quality profile"); }
  if (d.HasMember("lighting")) {
    c.lighting = text(d["lighting"]);
    require(c.lighting == "daylight" || c.lighting == "sunset" || c.lighting == "studio", "lighting preset");
  }
  if (d.HasMember("camera")) {
    keys(d["camera"], {"yaw", "pitch"}, {"distance_m"});
    c.yaw = number(d["camera"]["yaw"], -100, 100);
    c.pitch = number(d["camera"]["pitch"], -1.5, -.02);
    if (d["camera"].HasMember("distance_m")) c.distance = number(d["camera"]["distance_m"], .005, 5000);
    c.has_camera = true;
  }
  if (d.HasMember("highlight")) {
    require(d["highlight"].IsArray() && d["highlight"].Size() <= 64, "highlight list");
    for (auto &h : d["highlight"].GetArray()) { auto s = text(h); require(hex(s, 64), "highlight digest"); c.highlight.insert(s); }
  }
  if (d.HasMember("overlays")) {
    require(d["overlays"].IsArray() && d["overlays"].Size() <= 16, "overlay list");
    for (auto &o : d["overlays"].GetArray()) {
      keys(o, {"position", "radius"}, {"label"});
      c.overlays.push_back({point(o["position"], 1e9), number(o["radius"], .01, 500)});
    }
  }
  if (d.HasMember("presentation")) {
    c.presentation = text(d["presentation"]);
    require(c.presentation == "realistic" || c.presentation == "technical" || c.presentation == "inspection" || c.presentation == "xray" || c.presentation == "exploded", "presentation preset");
  }
  if (d.HasMember("frame")) {
    require(text(d["frame"]) == "selection" || text(d["frame"]) == "context", "frame target");
    c.frameSelection = text(d["frame"]) == "selection";
  }
  if (d.HasMember("style")) {
    c.style = text(d["style"], 32);
    require(living::style_for(c.style, false).known, "visual style");
  }
  if (d.HasMember("sun")) {
    keys(d["sun"], {"elevation_deg", "azimuth_deg"});
    c.sunElevation = number(d["sun"]["elevation_deg"], -90, 90);
    c.sunAzimuth = number(d["sun"]["azimuth_deg"], -360, 720);
    c.has_sun = true;
  }
  if (d.HasMember("photometry")) {
    const auto &p = d["photometry"];
    keys(p, {"exposure_ev", "sun_radiance", "per_candela", "emissive_scale"}, {"ev100", "pre_exposure", "moon_irradiance", "night_sky_irradiance", "moon_dir", "look", "sky_scale_clamped", "calibration", "lighting_asset", "lighting_volume"});
    c.photo.on = true;
    c.photo.exposure_ev = number(p["exposure_ev"], -10, 10);
    c.photo.sun_radiance = number(p["sun_radiance"], 1e-3, 200);
    c.photo.light_scale = number(p["per_candela"], 0, 10);
    c.photo.emissive_scale = number(p["emissive_scale"], 0, 16);
    if (p.HasMember("moon_irradiance")) c.photo.moon_irradiance = number(p["moon_irradiance"], 0, 16);
    if (p.HasMember("night_sky_irradiance")) c.photo.night_sky = number(p["night_sky_irradiance"], 0, 16);
    if (p.HasMember("moon_dir")) {
      require(p["moon_dir"].IsArray() && p["moon_dir"].Size() == 2, "moon_dir [elevation, azimuth]");
      c.photo.moon_el = number(p["moon_dir"][0], -90, 90);
      c.photo.moon_az = number(p["moon_dir"][1], -360, 720);
    }
    if (p.HasMember("look")) { const auto l = text(p["look"], 16); require(l == "neutral" || l == "style", "photometry look"); c.photo.neutral = l == "neutral"; }
    if (p.HasMember("lighting_asset")) {
      const auto &la = p["lighting_asset"];
      keys(la, {"path", "sha256", "scale"});
      c.photo.asset_path = text(la["path"], 1024);
      require(fs::path(c.photo.asset_path).is_absolute(), "absolute lighting asset path");
      c.photo.asset_sha = text(la["sha256"]);
      require(hex(c.photo.asset_sha, 64), "lighting asset digest");
      c.photo.asset_scale = number(la["scale"], 0, 10);
    }
    if (p.HasMember("lighting_volume")) {
      const auto &lv = p["lighting_volume"];
      keys(lv, {"path", "sha256", "scale"});
      c.photo.volume_path = text(lv["path"], 1024);
      require(fs::path(c.photo.volume_path).is_absolute(), "absolute lighting volume path");
      c.photo.volume_sha = text(lv["sha256"]);
      require(hex(c.photo.volume_sha, 64), "lighting volume digest");
      c.photo.volume_scale = number(lv["scale"], 0, 10);
    }
  }
  if (d.HasMember("genesis")) {
    keys(d["genesis"], {"stream", "world"});
    c.genesisStream = text(d["genesis"]["stream"], 1024);
    c.genesisWorld = text(d["genesis"]["world"]);
    require(fs::path(c.genesisStream).is_absolute(), "absolute Genesis stream path");
    require(uuid(c.genesisWorld), "Genesis world must be a UUID");
  }
  if (d.HasMember("target_resident") && !d["target_resident"].IsNull()) {
    c.target = text(d["target_resident"]);
    require(uuid(c.target), "target resident");
  }
  return c;
}

struct Body {
  std::string entity, sha, resident;
  Vec original{}, shown{}, target{};
  bool present = true;
};

std::map<std::string, Body> bindings(const std::string &raw) {
  rapidjson::Document d;
  d.Parse<rapidjson::kParseIterativeFlag>(raw.data(), raw.size());
  need(!d.HasParseError(), "admitted FWD document");
  std::map<std::string, Body> out;
  if (!d.HasMember("simulation_bindings")) return out;
  for (const auto &b : d["simulation_bindings"].GetArray()) {
    const auto &assets = d["assets"].GetArray();
    auto a = std::find_if(assets.begin(), assets.end(), [&](const auto &v) { return std::string(v["id"].GetString()) == b["asset_id"].GetString(); });
    need(a != assets.end(), "binding asset");
    bool resident = false;
    for (const auto &s : (*a)["source_ids"].GetArray()) resident = resident || std::string(s.GetString()).starts_with("resident-");
    if (!resident) continue;
    Body body;
    body.entity = b["entity_id"].GetString();
    body.sha = (*a)["sha256"].GetString();
    body.original = living::point((*a)["transform"]["translation"]);
    body.shown = body.target = body.original;
    out.emplace(body.entity, body);
  }
  return out;
}

void lighting(storm::Renderer &r, const std::string &p) {
  const float day[] = {-.35f, -.85f, -.28f}, eve[] = {-.85f, -.25f, .3f}, studio[] = {-.45f, -.8f, -.4f};
  const float dayC[] = {1.f, .96f, .88f}, eveC[] = {1.f, .65f, .35f}, studioC[] = {1.f, .98f, .95f};
  const float dayA[] = {.65f, .72f, .85f}, eveA[] = {.28f, .26f, .36f}, studioA[] = {.78f, .8f, .86f};
  const bool s = p == "sunset", st = p == "studio";
  r.set_sun_direction(st ? studio : s ? eve : day);
  r.set_sun_colour(st ? studioC : s ? eveC : dayC);
  r.set_sun_intensity(st ? 3.4f : s ? 2.f : 3.f);
  r.set_ambient(st ? studioA : s ? eveA : dayA);
}

std::vector<storm::RenderObjectId> sky(storm::Renderer &r) {
  constexpr unsigned rings = 48, segments = 96;
  std::vector<storm::RenderObjectId> ids;
  for (unsigned band = 0; band < rings; band++) {
    std::vector<float> v;
    std::vector<uint32_t> idx;
    const double a = -M_PI / 2 + M_PI * band / rings, b = -M_PI / 2 + M_PI * (band + 1) / rings;
    for (unsigned j = 0; j <= segments; j++)
      for (double e : {a, b}) {
        const double ang = 2 * M_PI * j / segments;
        v.insert(v.end(), {float(3500 * std::cos(e) * std::sin(ang)), float(3500 * std::sin(e)), float(3500 * std::cos(e) * std::cos(ang))});
      }
    for (unsigned j = 0; j < segments; j++) { uint32_t n = j * 2; idx.insert(idx.end(), {n, n + 1, n + 2, n + 1, n + 3, n + 2}); }
    const float t = float(band) / rings, c[] = {.20f + .28f * (1 - t), .38f + .25f * (1 - t), .63f + .16f * (1 - t)};
    ids.push_back(r.add_surface(v.data(), v.size() / 3, idx.data(), idx.size(), c, true, 1, 0));
  }
  return ids;
}

// Ω-XIX studio backdrop for engineering contexts: a graded dark dome (presentation only).
std::vector<storm::RenderObjectId> studio_dome(storm::Renderer &r) {
  constexpr unsigned rings = 40, segments = 96;
  std::vector<storm::RenderObjectId> ids;
  for (unsigned band = 0; band < rings; band++) {
    std::vector<float> v;
    std::vector<uint32_t> idx;
    const double a = -M_PI / 2 + M_PI * band / rings, b = -M_PI / 2 + M_PI * (band + 1) / rings;
    for (unsigned j = 0; j <= segments; j++)
      for (double e : {a, b}) {
        const double ang = 2 * M_PI * j / segments;
        v.insert(v.end(), {float(1500 * std::cos(e) * std::sin(ang)), float(1500 * std::sin(e)), float(1500 * std::cos(e) * std::cos(ang))});
      }
    for (unsigned j = 0; j < segments; j++) { uint32_t n = j * 2; idx.insert(idx.end(), {n, n + 2, n + 1, n + 1, n + 2, n + 3}); }
    const float t = float(band) / rings;  // 0 = nadir, 1 = zenith
    const float g = t < .5f ? .035f + .05f * t : .06f + .10f * (t - .5f);
    const float c[] = {g, g * 1.04f, g * 1.16f};
    ids.push_back(r.add_surface(v.data(), v.size() / 3, idx.data(), idx.size(), c, true, 1, 0));
  }
  return ids;
}

// Ω-XIX presentation stage under an engineering model (receives light and reflections;
// never part of the publication, never a measurement).
storm::RenderObjectId stage(storm::Renderer &r, double radius) {
  std::vector<float> v{0, 0, 0};
  std::vector<uint32_t> idx;
  const unsigned seg = 128;
  for (unsigned i = 0; i <= seg; i++) {
    const double a = 2 * M_PI * i / seg;
    v.insert(v.end(), {float(radius * std::cos(a)), 0.f, float(radius * std::sin(a))});
  }
  for (unsigned i = 1; i <= seg; i++) idx.insert(idx.end(), {0u, i + 1, i});
  // Ω-XX: a darker, semi-polished stage so the HDR softbox reflections and the contact
  // shadow ground the model (presentation only)
  const float colour[] = {.022f, .024f, .03f};
  return r.add_surface(v.data(), v.size() / 3, idx.data(), idx.size(), colour, false, r.cinematic() ? .32f : .62f, 0);
}

// A presentation-only beacon (ring + pillar) for an overlay marker, render-space metres.
storm::RenderObjectId beacon(storm::Renderer &r, double radius) {
  std::vector<float> v;
  std::vector<uint32_t> idx;
  const unsigned seg = 48;
  const float R = float(radius), w = float(std::max(radius * .12, .2)), h = float(std::max(radius * 2.5, 6.0));
  auto quad = [&](float x0, float y0, float z0, float x1, float y1, float z1, float x2, float y2, float z2, float x3, float y3, float z3) {
    uint32_t n = uint32_t(v.size() / 3);
    v.insert(v.end(), {x0, y0, z0, x1, y1, z1, x2, y2, z2, x3, y3, z3});
    idx.insert(idx.end(), {n, n + 1, n + 2, n, n + 2, n + 3});
  };
  for (unsigned i = 0; i < seg; i++) {
    const float a0 = float(2 * M_PI * i / seg), a1 = float(2 * M_PI * (i + 1) / seg);
    const float c0 = std::cos(a0), s0 = std::sin(a0), c1 = std::cos(a1), s1 = std::sin(a1);
    quad(R * c0, .3f, R * s0, R * c1, .3f, R * s1, (R - w) * c1, .3f, (R - w) * s1, (R - w) * c0, .3f, (R - w) * s0);   // ground ring
    const float p = w * .8f;
    quad(p * c0, 0, p * s0, p * c1, 0, p * s1, p * c1, h, p * s1, p * c0, h, p * s0);                                   // pillar
  }
  const float colour[] = {.32f, .62f, 1.f};
  return r.add_surface(v.data(), v.size() / 3, idx.data(), idx.size(), colour, true, .35f, 0);
}

double geographic_far(const std::string &axes) { return axes == "x,y,z" ? 50.0 : 6000.0; }

// ---------------------------------------------------------------- Ω-XX Genesis ops
// finalverse.genesis-op/1: one JSON object per line, append-only, written by the Genesis
// service into a private file named by the Viewer's context control. Every op is validated
// here; a refused op is counted and reported, never partially applied.
struct GenesisFeed {
  std::string path, world;
  uint64_t offset = 0, seq = 0, applied = 0, refused = 0;
  std::string partial, lastError, title, style;
  Vec anchor{};  // world origin, context declared units
  bool haveWorld = false;
};

std::array<double, 3> triple(const rapidjson::Value &v, double bound) {
  living::require(v.IsArray() && v.Size() == 3, "3-vector");
  std::array<double, 3> o{};
  for (int i = 0; i < 3; i++) { living::require(v[i].IsNumber() && std::isfinite(v[i].GetDouble()) && std::abs(v[i].GetDouble()) <= bound, "finite bounded number"); o[i] = v[i].GetDouble(); }
  return o;
}

std::vector<std::array<double, 2>> polyline(const rapidjson::Value &v, size_t max) {
  living::require(v.IsArray() && v.Size() <= max, "point list");
  std::vector<std::array<double, 2>> out;
  for (auto &p : v.GetArray()) {
    living::require(p.IsArray() && p.Size() == 2 && p[0].IsNumber() && p[1].IsNumber(), "2D point");
    const double x = p[0].GetDouble(), z = p[1].GetDouble();
    living::require(std::isfinite(x) && std::isfinite(z) && std::abs(x) < 1e5 && std::abs(z) < 1e5, "finite point");
    out.push_back({x, z});
  }
  return out;
}


// ---------------------------------------------------------------------- Ω-XXV cell streaming
// Genesis 4 spatial cells streamed as Storm overlays on top of the active context (same frame).
// OUTPUT/cells.json (finalverse.storm-cells/1, owner-private), written by the streaming runtime:
//   {schema, revision, cells: [{id, fwd, cas, replaces?: [ids]}]}   (order = priority)
// A loader thread decodes FWD cells (storm::load_fwd_scene: digest-checked CAS, textures); the
// render thread adopts them and uploads surfaces within a per-frame budget. A cell listed with
// `replaces` keeps the replaced overlays visible until it is fully resident, then swaps them out
// in the same frame (no holes, e.g. massing -> procedural, or one building's new representation).
struct CellStream {
  struct Want { std::string id, fwd, cas, group; std::vector<std::string> replaces; size_t order = 0; };
  struct Ready { Want want; storm::FwdScene scene; std::string error; double load_ms = 0; };
  std::string raw;
  uint64_t revision = 0;
  std::map<std::string, Want> want;
  std::mutex m;
  std::condition_variable cv;
  std::deque<Want> queue;
  std::deque<Ready> ready;
  std::set<std::string> loading, uploading, evict, hidden;
  uint64_t groupSwaps = 0;
  std::map<std::string, double> groupSwapMs;
  std::map<std::string, std::chrono::steady_clock::time_point> requested;
  std::map<std::string, double> requestToResidentMs, loadMs;
  uint64_t loads = 0, refused = 0, removed = 0, swaps = 0, cancelled = 0, budgetFrames = 0;
  double budgetMs = 4.0, lastStepMs = 0, maxStepMs = 0;
  std::string lastError;
  bool stop = false;
  std::thread th, th2;
  void start() {
    th = std::thread([this] { loop(); });
    th2 = std::thread([this] { loop(); });   // two decoders: PNG decode dominates a cell load
  }
  void loop() {
    {
      for (;;) {
        Want w;
        {
          std::unique_lock<std::mutex> lk(m);
          cv.wait(lk, [this] { return stop || !queue.empty(); });
          if (stop) return;
          w = std::move(queue.front());
          queue.pop_front();
        }
        Ready r;
        r.want = w;
        const auto t0 = std::chrono::steady_clock::now();
        std::string err;
        if (!storm::load_fwd_scene(w.fwd, w.cas, r.scene, err)) r.error = err.empty() ? "refused" : err;
        r.load_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        std::lock_guard<std::mutex> lk(m);
        ready.push_back(std::move(r));
      }
    }
  }
  ~CellStream() {
    { std::lock_guard<std::mutex> lk(m); stop = true; }
    cv.notify_all();
    if (th.joinable()) th.join();
    if (th2.joinable()) th2.join();
  }
};

volatile std::sig_atomic_t gStop = 0;
void on_signal(int) { gStop = 1; }

using Writer = rapidjson::Writer<rapidjson::StringBuffer>;
void str(Writer &w, const char *k, const std::string &s) { w.Key(k); w.String(s.c_str()); }
}  // namespace

int main(int argc, char **argv) {
  try {
    umask(0077);
    need(argc == 5 || argc == 6, "usage: finalverse-spatial-render MEDIA NEW_OUTPUT FRAMES visible|hidden [REGION_UUID]");
    const int frames = std::stoi(argv[3]);
    need(frames >= 2 && frames <= 2000000, "frame budget");
    fs::path out = argv[2];
    need(!fs::exists(out), "new private output directory required");
    fs::create_directories(out);
    fs::permissions(out, fs::perms::owner_all);
    const std::string region = argc == 6 ? argv[5] : "";
    need(region.empty() || living::uuid(region), "region UUID");
    std::signal(SIGTERM, on_signal);
    std::signal(SIGINT, on_signal);
    const std::string transportMode = std::getenv("FINALVERSE_STORM_TRANSPORT") ? std::getenv("FINALVERSE_STORM_TRANSPORT") : "shm";
    need(transportMode == "shm" || transportMode == "file" || transportMode == "both", "FINALVERSE_STORM_TRANSPORT must be shm, file or both");
    const bool useShm = transportMode != "file", useFile = transportMode != "shm";
    uint32_t captureW = 1280, captureH = 720;
    if (const char *size = std::getenv("FINALVERSE_STORM_SIZE")) {
      need(std::sscanf(size, "%ux%u", &captureW, &captureH) == 2 && captureW >= 320 && captureH >= 180 && captureW <= fvft::kMaxWidth && captureH <= fvft::kMaxHeight, "FINALVERSE_STORM_SIZE WxH");
      need(!useFile || (captureW == 1280 && captureH == 720), "the file fallback carries 1280x720 only");
    }
    const int msaa = std::getenv("FINALVERSE_STORM_MSAA") ? std::atoi(std::getenv("FINALVERSE_STORM_MSAA")) : 1;
    need(msaa == 1 || msaa == 2 || msaa == 4 || msaa == 8, "FINALVERSE_STORM_MSAA must be 1, 2, 4 or 8");
    storm::RendererConfig cfg;
    cfg.title = "FINALVERSE · Storm spatial renderer";
    cfg.media_root = argv[1];
    cfg.capture_width = captureW;
    cfg.capture_height = captureH;
    cfg.capture_samples = uint8_t(msaa);
    // Ω-XX Visual Renaissance: Storm's cinematic HDR pipeline is the default presentation;
    // FINALVERSE_STORM_CINEMATIC=0 keeps the Ω-XIX direct path for comparison.
    const char *cinematicSetting = std::getenv("FINALVERSE_STORM_CINEMATIC");
    const bool cinematic = !(cinematicSetting && std::string(cinematicSetting) == "0");
    const char *shadowEnv = std::getenv("FINALVERSE_STORM_SHADOWS");
    const bool wantShadows = shadowEnv && std::string(shadowEnv) == "1";
    cfg.cinematic = cinematic;
    cfg.shadows = cinematic && wantShadows;
    const std::string defaultStyle = std::getenv("FINALVERSE_STORM_STYLE") ? std::getenv("FINALVERSE_STORM_STYLE") : "cinematic";
    need(living::style_for(defaultStyle, false).known, "FINALVERSE_STORM_STYLE names an unknown style");
    const bool hidden = std::string(argv[4]) == "hidden";
    if (hidden) cfg.vsync = false;  // nothing is presented on screen; pacing is the loop's own
    storm::Renderer renderer;
    need(renderer.initialize(cfg), renderer.error());
    // Ω-XXII quality profile (presentation only, reported with every frame) and pipelined readback.
    std::string qualityName = std::getenv("FINALVERSE_STORM_QUALITY") ? std::getenv("FINALVERSE_STORM_QUALITY") : "high";
    need(qualityName == "cinematic" || qualityName == "high" || qualityName == "balanced" || qualityName == "performance", "FINALVERSE_STORM_QUALITY must be cinematic, high, balanced or performance");
    auto profileFor = [&](const std::string &name) {
      storm::QualityProfile q = storm::QualityProfile::preset(name);
      if (std::getenv("FINALVERSE_STORM_MSAA")) q.msaa = msaa >= 4 ? 4 : 1;  // an explicit MSAA setting wins
      if (const char *lod = std::getenv("FINALVERSE_STORM_LOD")) q.lod_enabled = std::string(lod) != "0";
      return q;
    };
    need(renderer.set_quality(profileFor(qualityName)), renderer.error());
    // Ω-XXIII: V3 street representations carry ~1.7 M triangles in ~1.4 k PBR surfaces.
    need(renderer.set_budget(32768, 24000000), renderer.error());   // Ω-XXVII: planetary terrain + district + captures
    {
      // Ω-XXVI interactive splat ordering: wait at most 3 ms for this frame's sort, else draw with the previous
      // frame's order (same cloud layout only; counted as stale-order frames). FINALVERSE_SPLAT_SORT_WAIT_MS overrides.
      storm::SplatSettings ss;
      ss.sort_wait_ms = uint32_t(std::clamp(std::atoi(std::getenv("FINALVERSE_SPLAT_SORT_WAIT_MS") ? std::getenv("FINALVERSE_SPLAT_SORT_WAIT_MS") : "3"), 0, 1000));
      need(renderer.set_splat_settings(ss), renderer.error());
    }
    const uint32_t captureLatency = uint32_t(std::clamp(std::atoi(std::getenv("FINALVERSE_STORM_CAPTURE_LATENCY") ? std::getenv("FINALVERSE_STORM_CAPTURE_LATENCY") : "2"), 0, 2));
    need(renderer.set_capture_latency(captureLatency), renderer.error());
    auto qualityCode = [](const std::string &n) { return n == "cinematic" ? 1u : n == "high" ? 2u : n == "balanced" ? 3u : n == "performance" ? 4u : 0u; };
    // control sequence / settled flags of recent frames, so a pipelined frame carries the
    // metadata of the frame its pixels came from (not of the frame just submitted)
    struct FrameTag { uint64_t sequence = 0; uint32_t flags = 0; };
    std::array<FrameTag, 8> frameTags{};
    std::deque<double> readbackMs, publishTimes;
    // Ω-XXII frame pacing on an absolute 60 Hz schedule (a sleep relative to each frame's start
    // drifts to ~54 fps from timer slack). FINALVERSE_STORM_UNCAPPED=1 renders as fast as the GPU
    // allows, for throughput measurements only.
    const bool uncapped = std::getenv("FINALVERSE_STORM_UNCAPPED") && std::string(std::getenv("FINALVERSE_STORM_UNCAPPED")) == "1";
    auto nextFrame = std::chrono::steady_clock::now();
    // Ω-XXIV resource-aware scheduling: while the camera is settled and a refinement backend is
    // rendering this exact view on the same GPU, Storm presents at 15 fps instead of 60 (the
    // frames are identical); full rate resumes on the first frame after any control change.
    // Ω-XXV: the idle is interruptible. Ω-XXIV slept a whole 66.7 ms period, so the first frame
    // after the user touched the camera could start up to 66 ms late (input latency, not GPU
    // contention, was the cost of the 15 fps idle). Now the sleep polls the control file every
    // 2 ms and the frame loop restarts at once when it changes.
    bool yieldGpu = false;
    uint64_t yieldedFrames = 0, idleWakeups = 0;
    auto lastControlChange = std::chrono::steady_clock::now();
    uint64_t controlStampRead = 0;
    auto controlStamp = [&]() -> uint64_t {
      struct stat st{};
      if (::stat((out / "context.json").c_str(), &st) != 0) return 0;
      return uint64_t(st.st_mtimespec.tv_sec) * 1000000000ull + uint64_t(st.st_mtimespec.tv_nsec) + (uint64_t(st.st_size) << 1);
    };
    auto pace = [&]() {
      if (uncapped) return;
      const auto period = std::chrono::nanoseconds(yieldGpu ? 66666667 : 16666667);
      if (yieldGpu) yieldedFrames++;
      nextFrame += period;
      const auto now = std::chrono::steady_clock::now();
      if (now > nextFrame + period) nextFrame = now;  // fell behind: resynchronise, never burst
      if (!yieldGpu) { std::this_thread::sleep_until(nextFrame); return; }
      // compare with the control file as it was when this frame read it: a control written
      // during the frame (before the sleep began) also ends the idle at once
      while (std::chrono::steady_clock::now() < nextFrame) {
        if (controlStamp() != controlStampRead) { idleWakeups++; nextFrame = std::chrono::steady_clock::now(); break; }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
      }
    };
    if (hidden) {
      int n = 0;
      SDL_Window **ws = SDL_GetWindows(&n);
      for (int i = 0; i < n; i++) SDL_HideWindow(ws[i]);
      SDL_free(ws);
      renderer.set_window_presentation(false);  // draw each frame once, into the capture target
    }
    fvft::Producer transport;
    if (useShm) {
      std::string e;
      need(transport.create(captureW, captureH, e), e);
      save(out / "transport.json", transport.discovery());
    }
    storm::SceneContexts contexts(renderer);
    CellStream cells;
    cells.start();
    if (const char *b = std::getenv("FINALVERSE_STORM_CELL_BUDGET_MS")) cells.budgetMs = std::clamp(std::atof(b), .5, 16.0);
    double lastCellStatus = -1;
    const float lightUnits = std::getenv("FINALVERSE_STORM_LIGHT_UNITS") ? float(std::atof(std::getenv("FINALVERSE_STORM_LIGHT_UNITS"))) : 1.6f;
    contexts.set_light_units(lightUnits);  // Ω-XXIII: glTF candela -> Storm HDR light units (calibrated on the lantern street)
    // Ω-XX Genesis runtime: worker-thread generation, frame-budgeted uploads, materialisation
    std::string previousControl, previousUpdate, updateHash, sync = "none", lastError;
    storm::genesis::Runtime genesis(renderer);
    living::NativeScene native;  // Ω-XX astronomical / scientific contexts
    bool nativeActive = false;
    std::string nativeKey;
    std::array<double, 3> nativeFocus{};
    // Ω-XXVI reality context state
    living::RealityScene reality;
    bool realityActive = false;
    uint64_t realityGeneration = 0;
    std::string requestedWorldline;
    bool geographicCamera = false;
    std::array<double, 3> realityEye{0, 1.6, 0};
    double realityYaw = 0, realityPitch = 0, realityFov = 60;
    uint64_t lastPickSeq = 0;
    double lastRealityStatus = -1;
    // Ω-XXVII Living Earth: planetary terrain under a reality scene, and the scripted flight between poses
    std::unique_ptr<storm::planet::PlanetTerrain> planet;
    storm::planet::TerrainFrame planetFrame;
    struct Flight { bool on = false, geographic = false; double t0 = 0, dur = 0; std::array<double, 3> e0{}, e1{}; double y0 = 0, y1 = 0, p0 = 0, p1 = 0; } flight;
    bool planetContentShown = true, planetRingShown = true;
    double planetLightAlt = -1;
    // Ω-XXVII: visibility of the Genesis base under a reality scene. Massing (diagnostic) shows the semantic proxies
    // alone; otherwise generated surfaces wholly inside a capture's suppression radius are hidden (the capture
    // represents that place) and everything else is shown.
    auto applyBase = [&]() {
      auto *surfaces = contexts.surfaces();
      if (!surfaces) return;
      const bool massing = reality.effective == "massing";
      size_t hidden = 0;
      for (auto &sf : *surfaces) {
        if (sf.id == storm::RenderObjectId{}) continue;
        bool hide = massing;
        if (!hide) {
          float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
          for (size_t k = 0; k + 2 < sf.mesh.positions.size(); k += 3)
            for (int j = 0; j < 3; j++) { lo[j] = std::min(lo[j], sf.mesh.positions[k + j]); hi[j] = std::max(hi[j], sf.mesh.positions[k + j]); }
          for (auto &rep : reality.reps) {
            if (rep.suppressRadius <= 0.f || !(living::RealityScene::serves(rep.modes, reality.mode) || living::RealityScene::serves(rep.modes, reality.effective))) continue;
            bool inside = true;
            for (float x : {lo[0], hi[0]})
              for (float z : {lo[2], hi[2]}) inside = inside && std::hypot(x - rep.lodCentre[0], z - rep.lodCentre[2]) <= rep.suppressRadius;
            if (inside) { hide = true; break; }
          }
          if (hide) ++hidden;
          if (std::getenv("FINALVERSE_REALITY_BASE_DEBUG"))
            for (auto &rep : reality.reps)
              if (rep.suppressRadius > 0.f) {
                const float cx = std::clamp(rep.lodCentre[0], lo[0], hi[0]), cz = std::clamp(rep.lodCentre[2], lo[2], hi[2]);
                if (std::hypot(cx - rep.lodCentre[0], cz - rep.lodCentre[2]) <= rep.suppressRadius)
                  std::cerr << "base surface near capture: " << sf.mesh.asset_sha256.substr(0, 10) << " tris " << sf.mesh.indices.size() / 3 << " x[" << lo[0] << "," << hi[0]
                            << "] y[" << lo[1] << "," << hi[1] << "] z[" << lo[2] << "," << hi[2] << "]" << (hide ? " HIDDEN" : "") << "\n";
              }
        }
        renderer.set_visible(sf.id, !hide);
      }
      reality.baseSuppressed = hidden;
      reality.baseSurfaces = surfaces->size();
    };
    const std::string earthTexture = std::getenv("FINALVERSE_EARTH_TEXTURE") ? std::getenv("FINALVERSE_EARTH_TEXTURE") : "";
    GenesisFeed feed;
    std::deque<double> frameMs;
    double lastStatus = -1;
    std::string genesisStyle;
    bool genesisSun = false;
    double genesisSunEl = 24, genesisSunAz = 225;
    const double genesisBudget = std::getenv("FINALVERSE_GENESIS_BUDGET_MS") ? std::atof(std::getenv("FINALVERSE_GENESIS_BUDGET_MS")) : 4.0;
    need(genesisBudget >= .5 && genesisBudget <= 50, "FINALVERSE_GENESIS_BUDGET_MS in [0.5, 50]");
    auto applyGenesis = [&](const std::string &line) {
      using namespace living;
      rapidjson::Document d;
      d.Parse(line.data(), line.size());
      need(!d.HasParseError() && d.IsObject(), "Genesis op is not a JSON object");
      need(d.HasMember("op") && d["op"].IsString() && d.HasMember("seq") && d["seq"].IsUint64(), "Genesis op needs op and seq");
      const uint64_t seq = d["seq"].GetUint64();
      need(seq > feed.seq, "Genesis seq must increase");
      const std::string op = d["op"].GetString();
      if (op == "world") {
        need(d.HasMember("world") && d["world"].IsString() && feed.world == d["world"].GetString(), "Genesis world does not match the context");
        feed.anchor = triple(d["anchor"], 1e7);
        if (d.HasMember("title")) feed.title = text(d["title"], 160);
        if (d.HasMember("style")) { genesisStyle = text(d["style"], 32); need(living::style_for(genesisStyle, false).known, "Genesis style"); previousControl.clear(); }
        feed.haveWorld = true;
      } else {
        need(feed.haveWorld, "Genesis: world op first");
        if (op == "node") {
          storm::genesis::Request r;
          r.node.id = text(d["id"], 128);
          r.node.kind = text(d["kind"], 32);
          const auto &k = storm::genesis::kinds();
          need(std::find(k.begin(), k.end(), r.node.kind) != k.end(), "Genesis node kind");
          if (d.HasMember("seed")) { need(d["seed"].IsUint64(), "seed"); r.node.seed = d["seed"].GetUint64(); }
          if (d.HasMember("priority")) r.priority = int(number(d["priority"], 0, 5));
          if (d.HasMember("at")) r.at.position = triple(d["at"], 1e5);
          if (d.HasMember("yaw_deg")) r.at.yaw = number(d["yaw_deg"], -720, 720) * M_PI / 180;
          if (d.HasMember("on_ground")) { need(d["on_ground"].IsBool(), "on_ground"); r.at.on_ground = d["on_ground"].GetBool(); }
          if (d.HasMember("num")) {
            need(d["num"].IsObject() && d["num"].MemberCount() <= 64, "num object");
            for (auto &m : d["num"].GetObject()) { need(m.value.IsNumber() && std::isfinite(m.value.GetDouble()), "numeric parameter"); r.node.num[m.name.GetString()] = m.value.GetDouble(); }
          }
          if (d.HasMember("text")) {
            need(d["text"].IsObject() && d["text"].MemberCount() <= 16, "text object");
            for (auto &m : d["text"].GetObject()) r.node.text[m.name.GetString()] = text(m.value, 32);
          }
          if (d.HasMember("points")) r.node.points = polyline(d["points"], 4096);
          if (d.HasMember("replaces")) r.replaces = text(d["replaces"], 128);
          if (r.node.kind == "asset") {
            // Mode B refinement: a validated FWD + CAS; the FWD bytes must match the stated digest
            need(d.HasMember("asset"), "asset node needs an asset object");
            keys(d["asset"], {"fwd", "cas", "sha256"});
            const std::string fwd = text(d["asset"]["fwd"], 1024), cas = text(d["asset"]["cas"], 1024), digest = text(d["asset"]["sha256"]);
            need(fs::path(fwd).is_absolute() && fs::path(cas).is_absolute() && hex(digest, 64), "absolute asset paths and a digest");
            need(sha(read(fwd, 1 << 20)) == digest, "asset FWD bytes do not match the stated digest");
            r.node.text["fwd"] = fwd;
            r.node.text["cas"] = cas;
          }
          if (d.HasMember("reveal_s")) r.reveal_seconds = number(d["reveal_s"], 0, 10);
          genesis.submit(std::move(r));
        } else if (op == "footprint") {
          storm::genesis::Placement at;
          at.position = triple(d["at"], 1e5);
          std::array<float, 3> glow{.25f, .75f, 1.f};
          if (d.HasMember("glow")) { auto g = triple(d["glow"], 16); glow = {float(g[0]), float(g[1]), float(g[2])}; }
          genesis.footprint(text(d["id"], 128), at, number(d["w"], .5, 2000), number(d["d"], .5, 2000), number(d["h"], .1, 500),
                            d.HasMember("yaw_deg") ? number(d["yaw_deg"], -720, 720) * M_PI / 180 : 0, glow);
        } else if (op == "move") {
          storm::genesis::Mover m;
          m.id = text(d["id"], 128);
          m.path = polyline(d["path"], 4096);
          need(m.path.size() >= 2, "mover path needs 2 points");
          if (d.HasMember("speed")) m.speed = number(d["speed"], 0, 60);
          if (d.HasMember("phase")) m.phase = number(d["phase"], 0, 1e6);
          if (d.HasMember("loop")) { need(d["loop"].IsBool(), "loop"); m.loop = d["loop"].GetBool(); }
          genesis.move(std::move(m));
        } else if (op == "remove") {
          genesis.remove(text(d["id"], 128));
        } else if (op == "style") {
          genesisStyle = text(d["style"], 32);
          need(living::style_for(genesisStyle, false).known, "Genesis style");
          if (d.HasMember("sun")) {
            keys(d["sun"], {"elevation_deg", "azimuth_deg"});
            genesisSunEl = number(d["sun"]["elevation_deg"], -90, 90);
            genesisSunAz = number(d["sun"]["azimuth_deg"], -360, 720);
            genesisSun = true;
          }
          previousControl.clear();  // re-derive the presentation from the active control
        } else if (op == "clear") {
          genesis.clear();
        } else if (op == "phase") {
          // progress marker for the Viewer; the renderer only counts it
        } else {
          throw std::runtime_error("unknown Genesis op " + op);
        }
      }
      feed.seq = seq;
    };
    living::Shadows shadows(!cinematic && wantShadows);  // cinematic: Storm configures its own shadow pass
    std::string lookFor;  // style|sun|context the presentation was last derived for
    std::vector<storm::RenderObjectId> skyIds, beacons;
    storm::RenderObjectId stageId{};
    std::map<std::string, Vec> explode;  // Ω-XIX exploded-view offsets per surface (render space)
    std::string presentationActive = "realistic";
    bool frameOverride = false;
    Vec frameFocus{};
    double frameDistance = 0;
    double stageY = 0, stageX = 0, stageZ = 0;
    std::string environmentFor;
    const bool fidelity = !(std::getenv("FINALVERSE_STORM_FIDELITY") && std::string(std::getenv("FINALVERSE_STORM_FIDELITY")) == "0");
    std::vector<Vec> beaconPositions;
    Control active;
    bool haveContext = false;
    std::map<std::string, Body> bodies;
    living::Gate gate;
    uint64_t sourceRevision = 0, captures = 0, switches = 0, refusals = 0;
    double yaw = .6, pitch = -.45, distance = 50, transitionStart = 0;
    Vec focus{}, origin{};
    double unit = 1;
    double desiredYaw = yaw, desiredPitch = pitch, desiredDistance = distance;
    Vec desiredFocus{};
    double lastSwitchMs = 0, lastCaptureMs = 0;
    const auto started = Clock::now();
    std::vector<uint8_t> rgba;
    auto previous = Clock::now();
    const int captureEvery = std::max(1, std::atoi(std::getenv("FINALVERSE_STORM_CAPTURE_EVERY") ? std::getenv("FINALVERSE_STORM_CAPTURE_EVERY") : useShm ? "1" : "2"));
    uint64_t published = 0, dropped = 0;
    Refinement refine;
    // Ω-XXIV baked irradiance probes at the view position
    struct Probe { double x, y; float up[3], low[3]; };
    std::vector<Probe> probes;
    std::string probeKey, probeState = "none";
    // Ω-XXV Cycles-baked irradiance volume: header JSON (digest-pinned) + float32 data (digest-pinned)
    std::string volumeKey, volumeState = "none";
    auto loadVolume = [&](const Control &c, const living::RealityBase *pack = nullptr, float ambientKey = 1.f) {
      const std::string digest = pack ? pack->lightingDigest : c.photo.volume_sha;
      const fs::path header = pack ? fs::path(pack->cas) / digest : fs::path(c.photo.volume_path);
      const float power = pack ? 1.f : float(c.photo.volume_scale);
      const auto key = header.string() + "|" + digest + "|" + (pack ? pack->definition : "") + "|" +
          std::to_string(power) + "|" + std::to_string(c.sunElevation) + "|" + std::to_string(c.sunAzimuth);
      if (key == volumeKey) return;
      volumeKey = key;
      if (digest.empty() || (!pack && !c.photo.on)) {
        if (renderer.irradiance_volume_active()) renderer.clear_irradiance_volume();
        volumeState = "none";
        return;
      }
      try {
        const auto raw = read(header, 1u << 20);
        need(sha(raw) == digest, "lighting volume digest");
        auto d = living::parse(raw);
        auto field = [](const auto &object, const char *key) -> const rapidjson::Value & {
          need(object.IsObject() && object.HasMember(key), std::string("lighting volume field ") + key);
          return object[key];
        };
        need(living::text(field(d, "schema")) == "finalverse.reality.lighting-volume/1", "lighting volume schema");
        if (pack) need(living::text(field(d, "definition_sha256")) == pack->definition, "stale lighting geometry");
        const auto &g = field(d, "grid");
        const auto &dims = field(g, "dims"), &origin = field(g, "corner_render"), &step = field(g, "cell");
        for (auto v : {&dims, &origin, &step}) need(v->IsArray() && v->Size() == 3, "lighting volume grid");
        float corner[3], cell[3];
        for (unsigned k = 0; k < 3; ++k) {
          need(dims[k].IsUint(), "lighting volume integer dims");
          corner[k] = float(living::number(origin[k], -1e8, 1e8));
          cell[k] = float(living::number(step[k], 1e-9, 1e8));
        }
        const uint32_t nx = dims[0].GetUint(), ny = dims[1].GetUint(), nz = dims[2].GetUint();
        need(nx >= 2 && nx <= 512 && ny >= 3 && ny <= 64 && nz >= 2 && nz <= 512, "lighting volume dims");
        const size_t n = size_t(nx) * ny * nz * 18;
        if (pack) need(n <= (16u << 20) / sizeof(float), "pack lighting volume exceeds 16 MiB");
        const auto &env = field(field(d, "environment"), "sun");
        const double tol = living::number(field(field(d, "validity"), "sun_tolerance_deg"), 0, 180);
        const double el = living::number(field(env, "elevation_deg"), -90, 90);
        const double az = living::number(field(env, "azimuth_deg"), -360, 360);
        need(std::abs(el - c.sunElevation) <= tol && std::abs(std::remainder(az - c.sunAzimuth, 360.0)) <= tol,
             "stale lighting volume: sun moved");
        const auto &record = field(d, "data");
        const auto dataSha = living::text(field(record, "sha256"));
        need(living::hex(dataSha, 64), "invalid lighting volume data digest");
        const fs::path path = pack ? fs::path(pack->cas) / dataSha : fs::path(living::text(field(record, "path"), 1024));
        need(path.is_absolute(), "absolute volume data path");
        const auto bytes = read(path, n * sizeof(float));
        need(bytes.size() == n * sizeof(float) && sha(bytes) == dataSha, "volume data digest/size");
        std::vector<float> data(n);
        std::memcpy(data.data(), bytes.data(), n * 4);
        if (!renderer.set_irradiance_volume(corner, cell, nx, ny, nz, data.data(), power)) throw std::runtime_error(renderer.error());
        volumeState = "active (" + std::to_string(nx) + "x" + std::to_string(ny) + "x" + std::to_string(nz) + " ambient cubes)";
        if (pack && d.HasMember("reflection")) {
          const auto &probe = d["reflection"];
          need(living::text(field(probe, "format")) == "cube-rgb32f-le-ggx/1", "reflection probe format");
          const auto &sizeField = field(probe, "size");
          need(sizeField.IsUint(), "reflection probe face size");
          const auto size = sizeField.GetUint();
          need(size >= 2 && size <= 128 && !(size & (size - 1)), "reflection probe dimensions");
          size_t count = 0;
          for (auto side = size; side; side >>= 1) count += 18u * side * side;
          const auto probeSha = living::text(field(probe, "sha256"));
          need(living::hex(probeSha, 64), "reflection probe digest");
          const auto rawProbe = read(fs::path(pack->cas) / probeSha, count * sizeof(float));
          need(rawProbe.size() == count * sizeof(float) && sha(rawProbe) == probeSha, "reflection probe data digest/size");
          std::vector<float> radiance(count);
          std::memcpy(radiance.data(), rawProbe.data(), rawProbe.size());
          need(renderer.set_reflection_probe(size, radiance.data(), count), renderer.error());
          volumeState += " + local reflections";
        }
      } catch (const std::exception &e) {
        if (renderer.irradiance_volume_active()) {
          renderer.clear_irradiance_volume();
          if (pack) renderer.apply_atmospheric_lighting(ambientKey);
        }
        volumeState = std::string("refused: ") + e.what();
        refusals++;
        lastError = volumeState;
      }
    };
    auto loadProbes = [&](const Control &c) {
      const std::string key = c.photo.asset_path + "|" + c.photo.asset_sha + "|" + std::to_string(c.photo.asset_scale) + "|" + c.definition + "|" + std::to_string(c.sunElevation);
      if (key == probeKey) return;
      probeKey = key;
      probes.clear();
      if (!c.photo.on || c.photo.asset_path.empty()) { probeState = "none"; return; }
      try {
        const auto raw = read(c.photo.asset_path, 8u << 20);
        living::require(sha(raw) == c.photo.asset_sha, "lighting asset digest");
        auto d = living::parse(raw);
        living::require(living::text(d["schema"]) == "finalverse.reality.lighting-asset/1", "lighting asset schema");
        // validity: same scene definition and sun position (else the bake is stale)
        living::require(living::text(d["definition_sha256"]) == c.definition, "stale lighting asset: scene definition changed");
        const auto &sun = d["environment"]["sun"];
        const double tol = d.HasMember("validity") && d["validity"].HasMember("sun_tolerance_deg") ? d["validity"]["sun_tolerance_deg"].GetDouble() : .5;
        living::require(std::abs(sun["elevation_deg"].GetDouble() - c.sunElevation) <= tol && std::abs(std::remainder(sun["azimuth_deg"].GetDouble() - c.sunAzimuth, 360.0)) <= tol,
                        "stale lighting asset: sun moved");
        const auto &arr = d["probes"];
        living::require(arr.IsArray() && arr.Size() > 0 && arr.Size() <= 4096, "probe count");
        for (auto &pr : arr.GetArray()) {
          Probe q{};
          q.x = pr["position"][0].GetDouble(); q.y = pr["position"][1].GetDouble();
          const auto &ir = pr["irradiance_rgb_lux"];
          for (int k = 0; k < 3; k++) {
            q.up[k] = float(ir["+z"][k].GetDouble() / M_PI * c.photo.asset_scale);
            q.low[k] = float(ir["-z"][k].GetDouble() / M_PI * c.photo.asset_scale);
          }
          probes.push_back(q);
        }
        probeState = "active (" + std::to_string(probes.size()) + " probes)";
      } catch (const std::exception &e) {
        probes.clear();
        probeState = std::string("refused: ") + e.what();
        refusals++;
        lastError = probeState;
      }
    };
    double refineBlend = 0.0;
    Clock::time_point composeStart{};
    std::string presentationNow = "storm";
    auto loadRefinement = [&](const fs::path &f) {
      // bounded, private, digest-checked; a refusal keeps Storm presenting
      const auto raw = read(f, 65536, true);
      if (raw == refine.raw) return;
      refine.raw = raw;
      auto d = living::parse(raw);
      living::require(living::text(d["schema"]) == "finalverse.storm-refinement/1", "refinement schema");
      living::keys(d, {"schema", "control_sequence", "definition_sha256", "image", "sha256", "engine", "pass", "samples"}, {"request", "progressive", "compat"});
      Refinement r;
      r.raw = raw;
      r.sequence = living::integer(d["control_sequence"]);
      r.definition = living::text(d["definition_sha256"]);
      r.engine = living::text(d["engine"], 16);
      living::require(r.engine == "cycles" || r.engine == "eevee", "refinement engine");
      r.pass = int(living::integer(d["pass"]));
      r.samples = int(living::integer(d["samples"]));
      if (d.HasMember("request")) r.request = living::text(d["request"], 128);
      if (d.HasMember("progressive")) r.accumulated = living::text(d["progressive"], 32) == "accumulated";
      const std::string img = living::text(d["image"], 1024);
      living::require(fs::path(img).is_absolute(), "absolute refinement image");
      const std::string bytes = read(img, size_t(fvft::kMaxWidth) * fvft::kMaxHeight * 3 + 64);
      r.sha = living::text(d["sha256"]);
      living::require(sha(bytes) == r.sha, "refinement digest");
      unsigned w = 0, h = 0, mx = 0;
      int consumed = 0;
      living::require(std::sscanf(bytes.c_str(), "P6 %u %u %u%n", &w, &h, &mx, &consumed) == 3 && mx == 255, "P6 refinement image");
      const size_t off = size_t(consumed) + 1;
      living::require(bytes.size() >= off + size_t(w) * h * 3, "refinement pixels");
      r.w = w; r.h = h;
      r.rgb.assign(bytes.begin() + long(off), bytes.begin() + long(off + size_t(w) * h * 3));
      r.valid = true;
      r.arrived = Clock::now();
      r.presented = refine.presented; r.dropped = refine.dropped;
      refine = std::move(r);
    };
    for (int i = 0; i < frames && !gStop; i++) {
      const auto t0 = Clock::now();
      const uint64_t t0ns = fvft::now_ns();
      const double dt = std::clamp(std::chrono::duration<double>(t0 - previous).count(), 1. / 240., .1);
      previous = t0;
      SDL_Event ev;
      while (SDL_PollEvent(&ev)) if (ev.type == SDL_EVENT_QUIT) i = frames;
      if (useShm) transport.heartbeat();
      // ---------------------------------------------------------- control
      try {
        if (fs::exists(out / "context.json")) {
          controlStampRead = controlStamp();
          auto raw = read(out / "context.json", 65536, true);
          if (raw != previousControl) {
            previousControl = raw;
            lastControlChange = Clock::now();
            yieldGpu = false;
            Control c = control(raw);
            // Ω-XXII: the Viewer's quality selector (presentation only)
            if (!c.quality.empty() && c.quality != renderer.quality().name) {
              if (renderer.set_quality(profileFor(c.quality))) qualityName = c.quality;
              else { refusals++; lastError = renderer.error(); }
            }
            if (c.native() && c.kind == "reality") {
              const auto s0 = Clock::now();
              if (!realityActive || c.nativeKey != nativeKey || c.context != active.context) {
                // leave any other context: FWD contexts, native scenes, Genesis feed
                contexts.release();
                for (auto id : skyIds) renderer.remove_object(id);
                skyIds.clear();
                if (!(stageId == storm::RenderObjectId{})) { renderer.remove_object(stageId); stageId = {}; }
                for (auto id : beacons) renderer.remove_object(id);
                beacons.clear(); beaconPositions.clear(); bodies.clear(); explode.clear(); frameOverride = false;
                feed = GenesisFeed{}; genesisStyle.clear(); genesisSun = false;
                genesis.clear();
                nativeActive = false;
                native.kind = living::NativeScene::Kind::None;
                realityActive = false;
                haveContext = false;
                planet.reset(); // joins/cancels old provider before resolving another revision
                flight = Flight{};
                geographicCamera = false;
                requestedWorldline = c.worldlineRevision;
                volumeKey.clear();
                if (renderer.irradiance_volume_active()) renderer.clear_irradiance_volume();
                const float zeroOffset[3]{};
                renderer.set_irradiance_volume_offset(zeroOffset);
                reality.mode = c.realityMode;
                reality.load(renderer, c.realityScene, c.worldlineRevision, ++realityGeneration);
                planetContentShown = true;
                if (reality.planet.present) {
                  storm::planet::TerrainConfig tc;
                  tc.store = reality.planet.store;
                  tc.imagery_layer = reality.planet.imageryLayer;
                  const auto& delivery = reality.planet.delivery;
                  tc.remote_manifest = delivery.manifest; tc.remote_manifest_sha256 = delivery.sha256;
                  tc.remote_cache = delivery.cache; tc.remote_principal = delivery.principal;
                  tc.remote_disk_budget = delivery.diskBudget; tc.remote_concurrency = delivery.concurrency;
                  const char* fixture = std::getenv("FINALVERSE_ALLOW_LOOPBACK_FIXTURES");
                  need(!delivery.loopback || (fixture && std::string(fixture) == "1"), "loopback needs explicit fixture launch");
                  tc.remote_allow_loopback = delivery.loopback;
                  const double observedSeat = delivery.manifest.empty() ? storm::planet::store_height(tc.store, reality.planet.lon, reality.planet.lat) : std::numeric_limits<double>::quiet_NaN();
                  reality.planet.anchorObserved = std::isfinite(observedSeat);
                  need(reality.planet.anchorObserved || !delivery.manifest.empty(), "planet store has no elevation at the reality anchor");
                  // Keep the frame fixed as data arrives; this fallback is explicitly not surveyed elevation.
                  const double seat = reality.planet.anchorObserved ? observedSeat : 0.0;
                  tc.anchor = {reality.planet.lon, reality.planet.lat, seat};
                  tc.sse_px = float(reality.planet.ssePx);
                  tc.site.on = reality.base.present && reality.planet.anchorObserved;
                  tc.site.x0 = reality.planet.site[0]; tc.site.z0 = reality.planet.site[1]; tc.site.x1 = reality.planet.site[2]; tc.site.z1 = reality.planet.site[3];
                  tc.site.y = -0.3; tc.site.margin = 120;
                  planet = std::make_unique<storm::planet::PlanetTerrain>(renderer, tc);
                  std::string pe;
                  need(planet->open(pe), "planet: " + pe);
                  std::cerr << "FINALVERSE spatial render: planet terrain anchored at " << reality.planet.lon << "," << reality.planet.lat << " seated " << seat << " m\n";
                }
                realityEye = reality.startEye;
                realityYaw = reality.startYaw;
                realityPitch = reality.startPitch;
                realityFov = reality.startFov;
                nativeKey = c.nativeKey;
                switches++;
                lastSwitchMs = std::chrono::duration<double, std::milli>(Clock::now() - s0).count();
                if (reality.base.present) {
                  // Ω-XXVII Living Neighborhood: the district's Genesis architecture around the capture, in the same
                  // ENU frame, under the geographic sun/sky/atmosphere look of the FWD path (presentation only)
                  const auto definition = read(reality.base.fwd, 1 << 20);
                  need(sha(definition) == reality.base.definition, "reality base FWD bytes do not match definition_sha256");
                  std::string e;
                  need(contexts.load(reality.base.context, reality.base.fwd, reality.base.cas, e), e);
                  need(contexts.activate(reality.base.context, e), e);
                  auto st = living::style_for(reality.base.style, false);
                  st.sun_elevation_deg = reality.base.sunElevation;
                  st.sun_azimuth_deg = reality.base.sunAzimuth;
                  st.look.ground_colour[0] = .072f; st.look.ground_colour[1] = .068f; st.look.ground_colour[2] = .062f;
                  st.look.shadow_desaturate = std::max(st.look.shadow_desaturate, .22f);
                  st.look.aerial_scale = std::min(st.look.aerial_scale, 1.6f);
                  st.look.temperature += .05f;
                  if (st.sun_elevation_deg > 10.0) st.look.exposure_ev += .45f;
                  st.look.exposure_ev += float(std::clamp((12.0 - st.sun_elevation_deg) / 16.0, 0.0, 1.0) * 1.4);
                  if (const char *ao = std::getenv("FINALVERSE_STORM_SSAO")) st.look.ambient_occlusion = float(std::clamp(std::atof(ao), 0.0, 1.0));
                  if (reality.planet.present) {
                    // Ω-XXVII: across planetary distances only the physical atmosphere (the artistic haze and screen-space
                    // AO are tuned for street scale: haze saturates within tens of km, AO darkens kilometre-scale depth)
                    st.look.aerial_scale = 0.f; st.look.fog_density = 0.f; st.look.ambient_occlusion = 0.f;
                    st.look.turbidity = std::min(st.look.turbidity, 1.0f);   // clear-day Mie: the styles' street haze hides a region from the air
                  }
                  if (reality.weather == "rain") {
                    st.look.fog_density = .007f;
                    st.look.fog_max = .68f;
                    st.look.turbidity = 2.1f;
                    st.key_intensity *= .42f;
                  } else if (reality.weather == "dusk") {
                    st.sun_elevation_deg = 2.5;
                    st.sun_azimuth_deg = 265.0;
                    st.look.exposure_ev -= .2f;
                  }
                  need(renderer.set_presentation(st.look), renderer.error());
                  float travel[3];
                  living::sun_vector(st.sun_elevation_deg, st.sun_azimuth_deg, travel);
                  renderer.set_sun_direction(travel);
                  const double centre[3] = {0, -6371000.0, 0};
                  renderer.set_planet_frame(centre, 6371.0, .001);
                  renderer.apply_atmospheric_lighting(st.key_intensity);

                  const float night = float(std::clamp((4.0 - st.sun_elevation_deg) / 8.0, 0.0, 1.0));
                  renderer.set_physical_light_falloff(false);
                  renderer.set_local_light_scale(night);
                  renderer.set_emissive_scale(night);
                  applyBase();
                  if (reality.wetness > 0.f) {
                    std::vector<float> water;
                    std::vector<uint32_t> waterIndices;
                    for (const auto &surface : *contexts.surfaces()) {
                      const auto &mesh = surface.mesh;
                      if (mesh.material_name.find("road") == std::string::npos &&
                          mesh.material_name.find("paving") == std::string::npos &&
                          mesh.material_name.find("asphalt") == std::string::npos) continue;
                      auto colour = mesh.colour;
                      for (float &component : colour) component *= 1.f - .4f * reality.wetness;
                      if (renderer.set_material(surface.id, colour.data(), .24f, mesh.metallic))
                        ++reality.wetSurfaces;
                      // Illustrative shallow water contained inside actual ground triangles.
                      // This is a surface material preview, independent of the DEM runoff analysis.
                      for (size_t i = 0; i + 2 < mesh.indices.size() && reality.waterPatches < 96; i += 3) {
                        const float *a = mesh.positions.data() + 3 * size_t(mesh.indices[i]);
                        const float *b = mesh.positions.data() + 3 * size_t(mesh.indices[i + 1]);
                        const float *c = mesh.positions.data() + 3 * size_t(mesh.indices[i + 2]);
                        const float x = (a[0] + b[0] + c[0]) / 3.f, z = (a[2] + b[2] + c[2]) / 3.f;
                        if (std::hypot(x - reality.startEye[0], z - reality.startEye[2]) > 55.0 ||
                            std::abs(a[1] - b[1]) + std::abs(a[1] - c[1]) > .04f) continue;
                        const float area2 = std::abs((b[0] - a[0]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[0] - a[0]));
                        const float longest = std::max({std::hypot(b[0]-a[0],b[2]-a[2]),
                            std::hypot(c[0]-b[0],c[2]-b[2]), std::hypot(a[0]-c[0],a[2]-c[2])});
                        if (longest < .1f) continue;
                        const float radius = std::min(.85f, area2 / (4.f * longest));
                        if (radius < .17f) continue;
                        const float y = std::max({a[1], b[1], c[1]}) + .009f;
                        const uint32_t index = uint32_t(water.size() / 3);
                        water.insert(water.end(), {x, y, z});
                        constexpr uint32_t sides = 9;
                        for (uint32_t j = 0; j < sides; ++j) {
                          const float angle = float(2 * M_PI * j / sides);
                          water.insert(water.end(), {x + std::cos(angle)*radius, y, z + std::sin(angle)*radius*.61f});
                          waterIndices.insert(waterIndices.end(), {index, index + 1 + (j + 1) % sides, index + 1 + j});
                        }
                        ++reality.waterPatches;
                      }
                    }
                    if (!waterIndices.empty()) {
                      const float poolColour[]{.11f, .165f, .195f};
                      reality.waterMesh = renderer.add_surface(water.data(), water.size()/3, waterIndices.data(),
                          waterIndices.size(), poolColour, true, .12f, .32f);
                      need(!(reality.waterMesh == storm::RenderObjectId{}), "water surface batch");
                    }
                  }
                  const bool ok = renderer.set_environment_from_atmosphere();
                  if (!reality.base.lightingDigest.empty() && reality.weather != "rain" && reality.weather != "dusk") {
                    Control lighting;
                    lighting.sunElevation = st.sun_elevation_deg;
                    lighting.sunAzimuth = st.sun_azimuth_deg;
                    loadVolume(lighting, &reality.base, st.key_intensity);
                    reality.base.lightingStatus = volumeState;
                  }
                  std::cerr << "FINALVERSE spatial render: reality base " << reality.base.context << " (" << contexts.surfaces()->size() << " surfaces, " << reality.baseSuppressed << " hidden under captures), atmosphere "
                            << (ok ? "ready" : renderer.error()) << "\n";
                  environmentFor = renderer.environment() == storm::Renderer::Environment::LocalProbe ? "local probe" : "atmosphere";
                  lookFor.clear();
                  realityActive = true;
                } else if (planet) {
                  auto st = living::style_for("cinematic", false);
                  st.look.backdrop = storm::Presentation::Backdrop::Atmosphere;
                  st.look.vignette = 0.f; st.look.grain = 0.f;
                  st.look.aerial_scale = 0.f; st.look.fog_density = 0.f;
                  need(renderer.set_presentation(st.look), renderer.error());
                  float travel[3]; living::sun_vector(reality.planet.sunElevation, reality.planet.sunAzimuth, travel);
                  renderer.set_sun_direction(travel);
                  const auto centre = planet->frame().to_render({0, 0, 0});
                  renderer.set_planet_frame(centre.data(), 6371.0, .001);
                  renderer.apply_atmospheric_lighting(1.f);
                  renderer.set_environment_from_atmosphere();
                  environmentFor = "atmosphere";
                  realityActive = true;
                } else {
                // captured appearance is presented as captured: neutral grade, no artistic haze;
                // procedural/engineering meshes get a soft studio light so they read as models
                auto st = living::style_for("cinematic", false);
                st.look.backdrop = storm::Presentation::Backdrop::Colour;
                st.look.background[0] = .035f; st.look.background[1] = .037f; st.look.background[2] = .042f;
                st.look.vignette = 0.f; st.look.grain = 0.f; st.look.bloom_strength = .02f; st.look.aerial_scale = 0.f; st.look.fog_density = 0.f;
                st.look.exposure_ev = 0.f; st.look.chromatic = 0.f; st.look.outline = 0.f;
                need(renderer.set_presentation(st.look), renderer.error());
                lighting(renderer, "studio");
                const float key[] = {-.35f, -.9f, -.25f}, amb[] = {.32f, .32f, .34f};
                renderer.set_sun_direction(key);
                renderer.set_sun_intensity(2.2f);
                renderer.set_ambient(amb);
                if (environmentFor != "studio") { renderer.set_environment(storm::Renderer::Environment::Studio); environmentFor = "studio"; }
                realityActive = true;
                }
              } else if (c.realityMode != reality.mode) {
                reality.set_mode(renderer, c.realityMode, c.reduced_motion);
                if (reality.base.present) applyBase();
              }
              if (c.realityGeodetic) {
                need(bool(planet), "geographic destination needs planetary scene");
                const auto& g = c.geographicDestination;
                c.realityEye = planet->frame().to_render(storm::planet::geodetic_to_ecef({g[0], g[1], g[2]}));
                if (c.realityFlightS <= 0 && !c.reduced_motion && storm::planet::norm(storm::planet::sub(c.realityEye, realityEye)) > 1e-3)
                  c.realityFlightS = 4; // direct geographic controls also avoid interpolation through the ellipsoid
                c.realityHasEye = true;
                geographicCamera = true;
              } else if (c.realityHasEye && c.realityFlightS > 0) geographicCamera = false;
              if (c.realityHasEye) {
                flight.geographic = geographicCamera;
                if (c.realityFlightS > 0 && !c.reduced_motion) {
                  flight.on = false;   // started below from the currently shown pose
                  flight.dur = c.realityFlightS;
                  flight.t0 = -1;
                }
                realityEye = c.realityEye; realityYaw = c.realityYaw; realityPitch = c.realityPitch; realityFov = c.realityFov;
              }
              if (c.pickSeq && c.pickSeq != lastPickSeq) {
                lastPickSeq = c.pickSeq;
                // the pick uses the camera of the frame the user clicked on (the latest presented one)
                const std::string res = reality.pick(renderer, c.pickNdc[0], c.pickNdc[1], c.pickSeq);
                try { save(out / "reality-pick.json", res); } catch (const std::exception &) {}
              }
              active = c;
              haveContext = true;
              lastError.clear();
            } else if (c.native()) {
              if (realityActive) { if (reality.base.present) contexts.release(); reality.release(renderer); realityActive = false; }
              const double nowS = std::chrono::duration<double>(Clock::now() - started).count();
              if (!nativeActive || c.nativeKey != nativeKey || c.context != active.context) {
                const auto s0 = Clock::now();
                contexts.release();
                for (auto id : skyIds) renderer.remove_object(id);
                skyIds.clear();
                if (!(stageId == storm::RenderObjectId{})) { renderer.remove_object(stageId); stageId = {}; }
                for (auto id : beacons) renderer.remove_object(id);
                beacons.clear(); beaconPositions.clear(); bodies.clear(); explode.clear(); frameOverride = false;
                feed = GenesisFeed{}; genesisStyle.clear(); genesisSun = false;
                if (c.kind == "astronomical") native.start_astro(genesis, c.astro, earthTexture, nowS);
                else if (c.kind == "abstract") {
                  // finalverse.civilization-graph/1 (Core knowledge); layout only
                  rapidjson::Document g;
                  const auto raw = read(c.graphFile, 1 << 20);
                  g.Parse(raw.data(), raw.size());
                  need(!g.HasParseError() && g.HasMember("nodes") && g.HasMember("edges"), "civilization graph");
                  std::vector<living::NativeScene::GraphNode> nodes;
                  std::vector<living::NativeScene::GraphEdge> edges;
                  for (auto &n : g["nodes"].GetArray()) nodes.push_back({n["id"].GetString(), n["type"].GetString(), n["reality"].GetString()});
                  for (auto &e : g["edges"].GetArray()) edges.push_back({e["from"].GetString(), e["to"].GetString(), e["status"].GetString()});
                  need(nodes.size() <= 512 && edges.size() <= 2048, "graph bounds");
                  native.start_abstract(genesis, nodes, edges);
                } else native.start_science(genesis, c.science);
                nativeKey = c.nativeKey;
                nativeFocus = native.focus;
                switches++;
                lastSwitchMs = std::chrono::duration<double, std::milli>(Clock::now() - s0).count();
                if (c.transition == "semantic") { distance = native.distance * 2.6; yaw = c.astro.yaw - .5; pitch = -.3; transitionStart = nowS; }
              }
              const bool astro = c.kind == "astronomical";
              auto st = living::style_for(c.style.empty() ? (astro ? "cinematic" : c.kind == "abstract" ? "abstract" : "scientific") : c.style, !astro);
              if (c.kind == "abstract") {
                // colour carries meaning here (reality profile, relationship status): keep it
                st.look.saturation = 1.15f; st.look.outline = .25f; st.look.exposure_ev = -.2f; st.look.bloom_strength = .35f;
              }
              if (astro) {
                // space: physical atmosphere around the Earth (limb, blue haze over the disc),
                // stars, sun disk; no artistic aerial haze; sunlight unattenuated in space
                st.look.backdrop = std::getenv("FINALVERSE_ASTRO_NO_ATMOSPHERE") ? storm::Presentation::Backdrop::Colour : storm::Presentation::Backdrop::Atmosphere;
                st.look.aerial_scale = 0;
                st.look.star_brightness = 1.6f;
                st.look.exposure_ev = -1.1f;
                st.look.turbidity = 1.f;
                st.look.bloom_strength = .1f;
                st.look.vignette = .32f;
              }
              if (const char *ao = std::getenv("FINALVERSE_STORM_SSAO")) st.look.ambient_occlusion = float(std::clamp(std::atof(ao), 0.0, 1.0));
              need(renderer.set_presentation(st.look), renderer.error());
              if (astro) {
                const float white[] = {1.f, .98f, .95f}, space[] = {.011f, .013f, .019f};  // Ω-XXI: night side faintly lifted for legibility (presentation)
                renderer.set_sun_colour(white);
                renderer.set_sun_intensity(float(st.look.sun_radiance / M_PI));
                renderer.set_ambient(space);
                renderer.set_environment(storm::Renderer::Environment::None);
                environmentFor = "space";
              } else {
                lighting(renderer, "studio");
                const float key[] = {-.45f, -.8f, -.4f}, amb[] = {.14f, .15f, .18f};
                renderer.set_sun_direction(key);
                renderer.set_sun_intensity(2.6f);
                renderer.set_ambient(amb);
                if (environmentFor != "studio") { renderer.set_environment(storm::Renderer::Environment::Studio); environmentFor = "studio"; }
              }
              active = c;
              haveContext = true;
              nativeActive = true;
              lastError.clear();
            } else {
            if (nativeActive) { genesis.clear(); nativeActive = false; nativeKey.clear(); native.kind = living::NativeScene::Kind::None; }
            if (realityActive) { if (reality.base.present) contexts.release(); reality.release(renderer); realityActive = false; nativeKey.clear(); }
            const bool newContext = !haveContext || c.context != active.context;
            if (newContext) {
              const auto s0 = Clock::now();
              const auto definition = read(c.fwd, 1 << 20);
              need(sha(definition) == c.definition, "FWD bytes do not match the scene manifest's world_definition digest");
              std::string e;
              need(contexts.load(c.context, c.fwd, c.cas, e), e);
              need(contexts.activate(c.context, e), e);
              for (auto id : skyIds) renderer.remove_object(id);
              skyIds.clear();
              if (!(stageId == storm::RenderObjectId{})) { renderer.remove_object(stageId); stageId = {}; }
              const auto *info = contexts.info(c.context);
              unit = info->unit_to_metre;
              origin = info->origin;
              const bool geographic = info->axes != "x,y,z";
              if (geographic && !cinematic) skyIds = sky(renderer);
              else if (!geographic && fidelity) {
                // Ω-XIX: studio dome + stage under the model, framed from its declared bounds.
                // Ω-XX cinematic: the compose pass draws the cyclorama, so no dome geometry.
                if (!cinematic) skyIds = studio_dome(renderer);
                double span = 0;
                for (int k = 0; k < 2; k++) span = std::max(span, (info->maximum[k] - info->minimum[k]) * unit);
                stageId = stage(renderer, std::max(span * 1.6, .02));
                stageY = (info->minimum[2] - origin[2]) * unit - std::max(span * .004, .00005);
                stageX = ((info->minimum[0] + info->maximum[0]) / 2 - origin[0]) * unit;
                stageZ = ((info->minimum[1] + info->maximum[1]) / 2 - origin[1]) * unit;
              }
              // Without image-based lighting fully metallic PBR reads almost black, so the
              // Ω-XVIII path capped metallic (display only). With the Ω-XIX environment map the
              // authored GLB material is shown as authored.
              if (!geographic && !fidelity)
                for (auto &surface : *contexts.surfaces())
                  if (surface.mesh.metallic > .35f) {
                    surface.mesh.metallic = .35f;
                    surface.mesh.roughness = std::max(surface.mesh.roughness, .4f);
                    renderer.set_material(surface.id, surface.mesh.colour.data(), surface.mesh.roughness, surface.mesh.metallic);
                  }
              bodies = c.live ? bindings(definition) : std::map<std::string, Body>{};
              gate = living::Gate{};
              switches++;
              lastSwitchMs = std::chrono::duration<double, std::milli>(Clock::now() - s0).count();
            }
            // Overlays (presentation-only markers) are rebuilt on every control change.
            for (auto id : beacons) renderer.remove_object(id);
            beacons.clear();
            beaconPositions.clear();
            for (const auto &o : c.overlays) {
              beacons.push_back(beacon(renderer, o.radius * unit));
              beaconPositions.push_back(o.position);
            }
            const float tint[] = {.25f, .7f, 1.f};
            contexts.highlight(c.highlight, tint);
            // Ω-XIX presentation presets (display only; authored materials are restored by
            // highlight() above on every control change, so presets never accumulate).
            const bool engineering = contexts.info(c.context)->axes == "x,y,z";
            const std::string presentation = engineering ? c.presentation : "realistic";
            explode.clear();
            if (auto *surfaces = contexts.surfaces()) {
              Vec lo{1e30, 1e30, 1e30}, hi{-1e30, -1e30, -1e30}, mid{};
              std::vector<Vec> centres;
              for (auto &sf : *surfaces) {
                Vec a{1e30, 1e30, 1e30}, b{-1e30, -1e30, -1e30};
                for (size_t k = 0; k + 2 < sf.mesh.positions.size(); k += 3)
                  for (int j = 0; j < 3; j++) { a[j] = std::min(a[j], double(sf.mesh.positions[k + j])); b[j] = std::max(b[j], double(sf.mesh.positions[k + j])); }
                Vec cc{(a[0] + b[0]) / 2, (a[1] + b[1]) / 2, (a[2] + b[2]) / 2};
                centres.push_back(cc);
                for (int j = 0; j < 3; j++) { lo[j] = std::min(lo[j], a[j]); hi[j] = std::max(hi[j], b[j]); }
              }
              for (int j = 0; j < 3; j++) mid[j] = (lo[j] + hi[j]) / 2;
              size_t si = 0;
              for (auto &sf : *surfaces) {
                const Vec cc = centres[si++];
                if (presentation == "technical" && !sf.highlighted) {
                  const float neutral[] = {.74f, .76f, .79f};
                  renderer.set_material(sf.id, neutral, .55f, 0.f);
                } else if (presentation == "inspection" && !sf.highlighted && !c.highlight.empty()) {
                  const float dim[] = {.16f, .17f, .19f};
                  renderer.set_material(sf.id, dim, .85f, 0.f);
                }
                renderer.set_opacity(sf.id, presentation == "xray" && !sf.highlighted ? .22f : 1.f);
                if (presentation == "exploded") {
                  // Separation along each part's offset from the assembly centre (render space;
                  // parts sharing the centre, e.g. concentric rings, stay in place).
                  Vec off{};
                  for (int j = 0; j < 3; j++) off[j] = (cc[j] - mid[j]) * .55;
                  explode[sf.mesh.asset_sha256 + "#" + std::to_string(si)] = off;
                }
              }
              if (c.frameSelection && !c.highlight.empty()) {
                // Frame the highlighted parts: their render-space bounds become the focus.
                Vec a{1e30, 1e30, 1e30}, b{-1e30, -1e30, -1e30};
                bool any = false;
                for (auto &sf : *surfaces)
                  if (sf.highlighted)
                    for (size_t k = 0; k + 2 < sf.mesh.positions.size(); k += 3) {
                      any = true;
                      for (int j = 0; j < 3; j++) { a[j] = std::min(a[j], double(sf.mesh.positions[k + j])); b[j] = std::max(b[j], double(sf.mesh.positions[k + j])); }
                    }
                if (any) {
                  // render (x, up, -north) -> declared-axis metres relative to the origin
                  frameOverride = true;
                  frameFocus = {(a[0] + b[0]) / 2, -(a[2] + b[2]) / 2, (a[1] + b[1]) / 2};
                  frameDistance = std::max({b[0] - a[0], b[1] - a[1], b[2] - a[2]}) * 1.9;
                }
              } else frameOverride = false;
            }
            presentationActive = presentation;
            const std::string preset = c.lighting == "daylight" && contexts.info(c.context)->axes == "x,y,z" ? "studio" : c.lighting;
            lighting(renderer, preset);
            if (cinematic) {
              // Ω-XX: style -> presentation; geographic contexts get a physical sun, sky,
              // aerial perspective and image-based lighting from the same atmosphere.
              const bool eng = contexts.info(c.context)->axes == "x,y,z";
              const std::string styleName = !genesisStyle.empty() && c.genesisStream == feed.path ? genesisStyle : c.style.empty() ? defaultStyle : c.style;
              auto st = living::style_for(styleName, eng);
              if (c.lighting == "sunset" && !c.has_sun) st.sun_elevation_deg = 3.5;
              if (c.has_sun) { st.sun_elevation_deg = c.sunElevation; st.sun_azimuth_deg = c.sunAzimuth; }
              if (genesisSun && !genesisStyle.empty()) { st.sun_elevation_deg = genesisSunEl; st.sun_azimuth_deg = genesisSunAz; }
              // eye adaptation for low sun: twilight scenes are shown about 1.4 EV brighter
              // (a fixed curve on the sun elevation, documented; not a metered auto-exposure)
              const bool photometric = c.photo.on && !eng;
              if (!eng && !photometric) st.look.exposure_ev += float(std::clamp((12.0 - st.sun_elevation_deg) / 16.0, 0.0, 1.0) * 1.4);
              if (const char *ao = std::getenv("FINALVERSE_STORM_SSAO")) st.look.ambient_occlusion = float(std::clamp(std::atof(ao), 0.0, 1.0));
              if (!eng) {
                // Ω-XXIII geographic look: a neutral urban ground beyond the tile (the Ω-XXI olive
                // planet albedo read as a muddy background) and slightly desaturated shadows.
                st.look.ground_colour[0] = .072f; st.look.ground_colour[1] = .068f; st.look.ground_colour[2] = .062f;
                st.look.shadow_desaturate = std::max(st.look.shadow_desaturate, .22f);
                st.look.aerial_scale = std::min(st.look.aerial_scale, 1.6f);
                st.look.temperature += .05f;
                if (!photometric) {
                  if (st.sun_elevation_deg > 10.0) st.look.exposure_ev += .45f;  // RenderLab: Storm daylight read ~0.5 EV darker than Eevee/Cycles on identical content
                  // night presentation: eyes adapt to lantern light (a fixed, documented curve)
                  st.look.exposure_ev += float(std::clamp((-2.0 - st.sun_elevation_deg) / 6.0, 0.0, 1.0) * 2.2);
                }
              }
              if (photometric) {
                // Ω-XXIV: one physical exposure (EV100 -> Storm EV, pre-exposed sources) and, for
                // RenderLab, a neutral look so engines are compared before any grading.
                st.look.exposure_ev = float(c.photo.exposure_ev);
                st.look.sun_radiance = float(c.photo.sun_radiance);
                st.key_intensity = 1.f;
                if (c.photo.neutral) {
                  st.look.contrast = 1.f; st.look.saturation = 1.f; st.look.temperature = 0.f; st.look.tint = 0.f;
                  for (int k = 0; k < 3; k++) { st.look.lift[k] = 0.f; st.look.gamma[k] = 1.f; st.look.gain[k] = 1.f; }
                  st.look.vignette = 0.f; st.look.grain = 0.f; st.look.chromatic = 0.f; st.look.shadow_desaturate = 0.f;
                  st.look.sepia = 0.f; st.look.posterize = 0.f; st.look.outline = 0.f;
                  st.look.tone_curve = storm::Presentation::ToneCurve::AgX;
                  // physical aerial perspective (the geographic look multiplies haze for mood)
                  st.look.aerial_scale = 1.f; st.look.fog_density = 0.f;
                }
              }
              need(renderer.set_presentation(st.look), renderer.error());
              const std::string key = styleName + "|" + std::to_string(st.sun_elevation_deg) + "|" + std::to_string(st.sun_azimuth_deg) + "|" + c.context + "|" + std::to_string(st.look.sun_radiance);
              if (eng) {
                // HDR studio: a dimmer fill so the cyclorama, the stage and the reflections of
                // the softboxes carry the form (the Ω-XIX values were tuned for an LDR target)
                const float key[] = {-.45f, -.8f, -.4f}, keyC[] = {1.f, .97f, .93f}, amb[] = {.16f, .17f, .19f};
                renderer.set_sun_direction(key);
                renderer.set_sun_colour(keyC);
                renderer.set_sun_intensity(2.6f * st.key_intensity);
                renderer.set_ambient(amb);
              }
              if (!eng) {
                float travel[3];
                living::sun_vector(st.sun_elevation_deg, st.sun_azimuth_deg, travel);
                renderer.set_sun_direction(travel);
                const double centre[3] = {0, -6371000.0, 0};
                renderer.set_planet_frame(centre, 6371.0, .001);
                renderer.apply_atmospheric_lighting(st.key_intensity);
                // Ω-XXIII day/night presentation: lantern lights and emissive silk/paper fade in as
                // the sun sets (fully on 4 degrees below the horizon); below -2 degrees a dim cool
                // moon fill replaces the absent sun. Presentation only, never world state.
                const double el = st.sun_elevation_deg;
                const float night = float(std::clamp((4.0 - el) / 8.0, 0.0, 1.0));
                if (photometric) {
                  // physical: lanterns and emissive surfaces are always on, at their measured
                  // candela / nits in the shared unit system (negligible beside the sun by day)
                  // cut where a 14 cd lantern falls below 0.02 lx (~1/50 of lantern-lit paving; below
                  // what the night exposure resolves); by day lamps add < 0.1 % of the sky's light and
                  // are switched off (Forward+ cost without a visible contribution)
                  renderer.set_physical_light_falloff(true, 28.f);
                  renderer.set_local_light_scale(el > 2.0 ? 0.f : float(c.photo.light_scale / lightUnits));
                  renderer.set_emissive_scale(float(c.photo.emissive_scale));
                  if (el < -2.0 && c.photo.moon_irradiance > 0) {
                    float moon[3];
                    living::sun_vector(c.photo.moon_el, c.photo.moon_az, moon);
                    const float mc[] = {.80f, .86f, 1.f};
                    const float sky = float(c.photo.night_sky / M_PI);
                    const float amb[] = {sky * .55f, sky * .70f, sky};
                    need(renderer.set_key_light(moon, mc, float(c.photo.moon_irradiance)), renderer.error());  // the sky keeps the real sun
                    renderer.set_ambient(amb);
                  }
                } else {
                renderer.set_physical_light_falloff(false);
                renderer.set_local_light_scale(night);
                renderer.set_emissive_scale(night);
                }
                if (!photometric && el < -2.0) {
                  float moon[3];
                  living::sun_vector(38.0, std::fmod(st.sun_azimuth_deg + 160.0, 360.0), moon);
                  renderer.set_night_fill(float(std::clamp((-2.0 - el) / 6.0, 0.0, 1.0)), moon);
                }
                if (key != lookFor) {
                  const auto e0 = Clock::now();
                  const bool ok = renderer.set_environment_from_atmosphere();
                  std::cerr << "FINALVERSE spatial render: atmosphere environment " << (ok ? "ready in " + std::to_string(std::chrono::duration<double, std::milli>(Clock::now() - e0).count()) + " ms" : renderer.error()) << "\n";
                  environmentFor = "atmosphere";
                }
              }
              lookFor = key;
              loadProbes(c);
              loadVolume(c);
            }
            if (fidelity && preset != environmentFor && !(cinematic && contexts.info(c.context)->axes != "x,y,z")) {
              const auto e0 = Clock::now();
              const bool ok = renderer.set_environment(preset == "studio" ? storm::Renderer::Environment::Studio : preset == "sunset" ? storm::Renderer::Environment::Sunset : storm::Renderer::Environment::Daylight);
              std::cerr << "FINALVERSE spatial render: environment " << preset << (ok ? " ready in " : " refused: ") << (ok ? std::to_string(std::chrono::duration<double, std::milli>(Clock::now() - e0).count()) + " ms" : renderer.error()) << "\n";
              environmentFor = preset;
            }
            // Camera: focus in declared units -> metres relative to the context origin.
            for (int k = 0; k < 3; k++) desiredFocus[k] = (c.center[k] - origin[k]) * unit;
            double extentM = 0;
            for (auto e : c.extent) extentM = std::max(extentM, e * unit);
            desiredDistance = c.has_camera && c.distance > 0 ? c.distance : std::max(extentM * 1.7, .06);
            if (frameOverride) {
              desiredFocus = frameFocus;
              if (!(c.has_camera && c.distance > 0)) desiredDistance = std::max(frameDistance, .02);
            }
            desiredYaw = c.yaw;
            desiredPitch = c.pitch;
            if (newContext && c.transition == "semantic") {
              // Semantic transition: start wide and settle, so the new dataset reads as a
              // separate context rather than a continuation of the previous geometry.
              focus = desiredFocus;
              distance = desiredDistance * 3.2;
              pitch = std::max(desiredPitch - .25, -1.35);
              yaw = desiredYaw - .55;
              transitionStart = std::chrono::duration<double>(Clock::now() - started).count();
            } else if (newContext || c.reduced_motion) {
              // Reduced motion: every camera change (geometric zoom, keys, reset) is applied
              // at once instead of eased.
              focus = desiredFocus;
              distance = desiredDistance;
              pitch = desiredPitch;
              yaw = desiredYaw;
            }
            renderer.set_clip_distances(float(std::max(desiredDistance / 4000., .0004)), float(std::max(desiredDistance * 60., fidelity ? 3200. : geographic_far(contexts.info(c.context)->axes))));
            }  // FWD context
            if (c.genesisStream != feed.path || c.genesisWorld != feed.world) {
              genesis.clear();
              feed = GenesisFeed{};
              feed.path = c.genesisStream;
              feed.world = c.genesisWorld;
              genesisStyle.clear();
              genesisSun = false;
            }
            active = c;
            haveContext = true;
            lastError.clear();
          }
        }
      } catch (const std::exception &e) {
        refusals++;
        lastError = e.what();
        if (!realityActive && realityGeneration > 0) {
          // Replace the previous frame on refusal: a historical selection must never leave current imagery visible.
          reality.release(renderer);
          planet.reset();
          if (useShm) {
            const auto stride = transport.stride_for(captureW);
            std::memset(transport.back_pixels(), 0, size_t(stride) * captureH);
            auto& m = transport.back_meta(); m = {};
            m.width = captureW; m.height = captureH; m.stride = stride;
            m.refusals = refusals; m.flags = fvft::SETTLED;
            fvft::copy_text(m.last_error, sizeof m.last_error, lastError);
            fvft::copy_text(m.synchronization, sizeof m.synchronization, "refused");
            transport.publish();
          }
          rapidjson::StringBuffer b; Writer w(b); w.StartObject();
          w.Key("schema"); w.String("finalverse.planet-status/1");
          w.Key("history_status"); w.String("unavailable");
          w.Key("requested_revision"); w.String(requestedWorldline.c_str());
          w.Key("error"); w.String(lastError.c_str()); w.EndObject();
          try { save(out / "planet-status.json", b.GetString()); } catch (...) {}
        }
        std::cerr << "FINALVERSE spatial render: control refused: " << e.what() << "\n";
      }
      // ---------------------------------------------------------- Ω-XX Genesis stream
      if (haveContext && !feed.path.empty()) {
        try {
          struct stat st{};
          if (::stat(feed.path.c_str(), &st) == 0) {
            need(S_ISREG(st.st_mode) && st.st_uid == getuid() && (st.st_mode & 077) == 0, "private same-user Genesis stream");
            need(uint64_t(st.st_size) <= (64ull << 20), "Genesis stream larger than 64 MiB");
            if (uint64_t(st.st_size) > feed.offset) {
              std::ifstream f(feed.path, std::ios::binary);
              f.seekg(std::streamoff(feed.offset));
              const size_t n = size_t(std::min<uint64_t>(uint64_t(st.st_size) - feed.offset, 1u << 20));
              std::string chunk(n, '\0');
              f.read(chunk.data(), std::streamsize(n));
              chunk.resize(size_t(f.gcount()));
              feed.offset += chunk.size();
              feed.partial += chunk;
              size_t nl;
              while ((nl = feed.partial.find('\n')) != std::string::npos) {
                const std::string line = feed.partial.substr(0, nl);
                feed.partial.erase(0, nl + 1);
                if (line.empty()) continue;
                try { applyGenesis(line); feed.applied++; }
                catch (const std::exception &e) { feed.refused++; feed.lastError = e.what(); }
              }
              need(feed.partial.size() < 65536, "Genesis op line longer than 64 KiB");
            }
          }
        } catch (const std::exception &e) {
          feed.refused++;
          feed.lastError = e.what();
        }
      }
      // ---------------------------------------------------------- live residents (city context)
      if (haveContext && active.live && !region.empty()) {
        try {
          if (fs::exists(out / "scene-update.json")) {
            auto raw = read(out / "scene-update.json", 65536, true);
            if (raw != previousUpdate) {
              previousUpdate = raw;
              auto u = living::update(raw);
              need(u.definition == active.definition && u.region == region, "scene update scope");
              if (!gate.initialized) { gate.world = u.world; gate.region = region; gate.definition = active.definition; }
              if (gate.admit(u, raw)) {
                for (auto &[k, b] : bodies) { (void)k; b.present = false; }
                for (const auto &r : u.residents) {
                  auto b = bodies.find(r.entity);
                  if (b == bodies.end()) continue;
                  b->second.present = true;
                  b->second.resident = r.resident;
                  b->second.target = r.position;
                }
                sourceRevision = u.revision;
                updateHash = sha(raw);
                sync = "committed";
              }
            }
          }
        } catch (const std::exception &e) {
          refusals++;
          lastError = e.what();
          sync = "refused";
        }
      }
      // ---------------------------------------------------------- motion
      if (active.orbit) desiredYaw = std::remainder(desiredYaw + dt * .12, 2 * M_PI);
      const double now = std::chrono::duration<double>(Clock::now() - started).count();
      if (realityActive) {
        // first-person camera (eye in the scene frame, yaw about +Y from -Z, pitch up positive)
        static std::array<double, 3> shownEye = realityEye;
        static double shownYaw = realityYaw, shownPitch = realityPitch;
        if (flight.dur > 0 && flight.t0 < 0) {
          // Ω-XXVII flight: from the shown pose to the requested one; horizontal linear, height logarithmic
          flight.on = true; flight.t0 = now; flight.e0 = shownEye; flight.e1 = realityEye;
          flight.y0 = shownYaw; flight.y1 = shownYaw + std::remainder(realityYaw - shownYaw, 2 * M_PI); flight.p0 = shownPitch; flight.p1 = realityPitch;
        }
        if (flight.on) {
          const double u = std::clamp((now - flight.t0) / flight.dur, 0.0, 1.0), e = u * u * (3 - 2 * u);
          for (int j : {0, 2}) shownEye[j] = flight.e0[j] + (flight.e1[j] - flight.e0[j]) * e;
          const double a0 = std::log(std::max(flight.e0[1], 0.0) + 2.0), a1 = std::log(std::max(flight.e1[1], 0.0) + 2.0);
          shownEye[1] = std::exp(a0 + (a1 - a0) * e) - 2.0;
          if (flight.geographic && planet) {
            shownEye = living::geographicFlight(planet->frame(), flight.e0, flight.e1, e);
          }
          shownYaw = flight.y0 + (flight.y1 - flight.y0) * e;
          shownPitch = flight.p0 + (flight.p1 - flight.p0) * e;
          if (u >= 1.0) { flight.on = false; flight.dur = 0; }
        } else {
          const double k = active.reduced_motion ? 1.0 : 1 - std::exp(-dt * 14.0);
          for (int j = 0; j < 3; j++) shownEye[j] += (realityEye[j] - shownEye[j]) * k;
          shownYaw += std::remainder(realityYaw - shownYaw, 2 * M_PI) * k;
          shownPitch += (realityPitch - shownPitch) * k;
        }
        const float eye[3] = {float(shownEye[0]), float(shownEye[1]), float(shownEye[2])};
        const float fwd[3] = {float(-std::sin(shownYaw) * std::cos(shownPitch)), float(std::sin(shownPitch)), float(-std::cos(shownYaw) * std::cos(shownPitch))};
        const float tgt[3] = {eye[0] + fwd[0], eye[1] + fwd[1], eye[2] + fwd[2]}, up[3] = {0, 1, 0};
        renderer.set_fov_y(float(realityFov * M_PI / 180));
        if (planet) {
          // Ω-XXVII: the camera in the anchor's render frame drives the planetary terrain (double precision ECEF)
          namespace sp = storm::planet;
          const auto &fr = planet->frame();
          storm::planet::TerrainCamera tc;
          tc.eye = fr.from_render({shownEye[0], shownEye[1], shownEye[2]});
          const double reach = std::max(10.0, shownEye[1]);
          tc.target = fr.from_render({shownEye[0] + fwd[0] * reach, shownEye[1] + fwd[1] * reach, shownEye[2] + fwd[2] * reach});
          tc.up = std::fabs(fwd[1]) > .995f ? fr.dir_from_render({std::sin(shownYaw), 0, std::cos(shownYaw) * -1.0}) : fr.dir_from_render({0, 1, 0});
          if (geographicCamera) {
            const auto here = sp::ecef_to_geodetic(tc.eye);
            const auto local = sp::LocalFrame::at({here.lon_deg, here.lat_deg, 0});
            const double geographicReach = std::max(10.0, here.h);
            tc.target = sp::add(tc.eye, sp::mul(local.dir_from_render({fwd[0], fwd[1], fwd[2]}), geographicReach));
            tc.up = std::fabs(fwd[1]) > .995f ? local.dir_from_render({std::sin(shownYaw), 0, -std::cos(shownYaw)}) : local.dir_from_render({0, 1, 0});
          }
          tc.fov_y_rad = realityFov * M_PI / 180;
          tc.width = captureW; tc.height = captureH;
          {
            // Ω-XXVII predictive streaming: extrapolate the camera 0.75 s along its current motion (flights included)
            static sp::Vec3d prevEye = tc.eye, prevTgt = tc.target;
            const double k = 0.75 / std::max(dt, 1e-3);
            if (sp::norm(sp::sub(tc.eye, prevEye)) > 1e-3) {
              tc.has_prediction = true;
              tc.predicted_eye = sp::add(tc.eye, sp::mul(sp::sub(tc.eye, prevEye), k));
              tc.predicted_target = sp::add(tc.target, sp::mul(sp::sub(tc.target, prevTgt), k));
            }
            prevEye = tc.eye; prevTgt = tc.target;
          }
          planetFrame = planet->update(tc);
          renderer.set_clip_distances(planetFrame.near_m, planetFrame.far_m);
          renderer.set_camera_look_at(planetFrame.eye, planetFrame.target, planetFrame.up);
          renderer.set_planet_frame(planetFrame.planet_centre, 6371.0, planetFrame.km_per_unit);
          const double above = planetFrame.altitude_m - fr.anchor.h;
          if (planetFrame.altitude_m > 40000.0) {
            // Sample daylight where the camera ray meets the ellipsoid. The look-at point
            // can lie hundreds of kilometres above the surface during an oblique approach.
            const auto direction = sp::normalize(sp::sub(tc.target, tc.eye));
            const double range = sp::ray_ellipsoid(tc.eye, direction);
            const auto surface = range >= 0 ? sp::add(tc.eye, sp::mul(direction, range))
                                            : sp::geodetic_to_ecef({sp::ecef_to_geodetic(tc.eye).lon_deg, sp::ecef_to_geodetic(tc.eye).lat_deg, 0});
            const auto observer = planetFrame.far_mode
                ? sp::mul(fr.dir_to_render(sp::sub(surface, tc.eye)), .001)
                : fr.to_render(surface);
            renderer.set_lighting_observer(observer.data());
          }
          else renderer.set_lighting_observer(nullptr);
          if (planetLightAlt < 0 || std::fabs(std::log((above + 10) / (planetLightAlt + 10))) > .05) { renderer.apply_atmospheric_lighting(1.f); planetLightAlt = above; }
          // anchor-frame content (district, captures, proxies) only near the ground and never in the far frame
          const bool show = !planetFrame.far_mode && above < reality.planet.showBelow;
          const bool ring = show && above < 450.0;   // the illustrative context ring beyond the mapped tile: street scale only
          if (show != planetContentShown || ring != planetRingShown) {
            if (auto *surfaces = contexts.surfaces())
              for (auto &sf : *surfaces) {
                float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
                for (size_t k = 0; k + 2 < sf.mesh.positions.size(); k += 3)
                  for (int j = 0; j < 3; j++) { lo[j] = std::min(lo[j], sf.mesh.positions[k + j]); hi[j] = std::max(hi[j], sf.mesh.positions[k + j]); }
                const bool isRing = lo[0] < -100 || hi[0] > 500 || lo[2] < -500 || hi[2] > 100;
                renderer.set_visible(sf.id, isRing ? ring : show);
              }
            if (show) applyBase();
            for (auto &rep : reality.reps) if (rep.cloud) renderer.set_splat_visible(rep.cloud, show);
            planetContentShown = show;
            planetRingShown = ring;
          }
        } else {
          renderer.set_clip_distances(.03f, reality.base.present ? float(reality.base.far) : 400.f);
          renderer.set_camera_look_at(eye, tgt, up);
        }
        static std::array<double, 3> lastEye = shownEye;
        const double vel[3] = {(shownEye[0] - lastEye[0]) / std::max(dt, 1e-3), (shownEye[1] - lastEye[1]) / std::max(dt, 1e-3), (shownEye[2] - lastEye[2]) / std::max(dt, 1e-3)};
        lastEye = shownEye;
        const bool fading = reality.update(renderer, dt, active.realityFadeMs / 1000.0, active.reduced_motion, shownEye.data(), vel);
        const bool streetWeather = !planet || (planetContentShown && shownEye[1] < 90.0);
        if (!(reality.waterMesh == storm::RenderObjectId{})) renderer.set_visible(reality.waterMesh, streetWeather);
        reality.update_weather(renderer, dt, streetWeather,
                               active.reduced_motion, shownEye.data());
        if (planet && !planetContentShown) {
          // Ω-XXVII: above the district every anchor-frame mesh (procedural fallbacks, proxies) is hidden too — a
          // courtyard fallback box drawn over the planet read as a pale square from kilometres up
          for (auto &rep : reality.reps) for (auto m : rep.meshes) renderer.set_visible(m, false);
          for (auto &px : reality.proxies) if (!(px.mesh == storm::RenderObjectId{})) renderer.set_visible(px.mesh, false);
        }
        need(renderer.render_frame(dt), renderer.error());
        const bool moving = fading || std::abs(realityYaw - shownYaw) > 1e-3 || std::abs(realityPitch - shownPitch) > 1e-3 ||
                            std::abs(realityEye[0] - shownEye[0]) + std::abs(realityEye[1] - shownEye[1]) + std::abs(realityEye[2] - shownEye[2]) > 1e-3;
        if (haveContext && (i % captureEvery == 0) && useShm) {
          uint32_t fw = 0, fh = 0;
          const auto c0 = Clock::now();
          need(renderer.read_frame_into(transport.back_pixels(), transport.stride_for(captureW), captureW, captureH, fw, fh), renderer.error());
          lastCaptureMs = std::chrono::duration<double, std::milli>(Clock::now() - c0).count();
          readbackMs.push_back(lastCaptureMs); if (readbackMs.size() > 240) readbackMs.pop_front();
          publishTimes.push_back(std::chrono::duration<double>(Clock::now() - started).count()); if (publishTimes.size() > 240) publishTimes.pop_front();
          fvft::SlotMeta &m = transport.back_meta();
          uint32_t readiness = moving ? 0u : uint32_t(fvft::SETTLED);
          if (planet && !planetContentShown && shownPitch < 0 && planet->stats().selected == 0 && planet->stats().missing)
            readiness |= fvft::AWAITING_TERRAIN;
          frameTags[renderer.stats().frame_index % frameTags.size()] = {active.sequence, readiness};
          const FrameTag tagR = frameTags[renderer.stats().captured_frame_index % frameTags.size()];
          m.frame_index = renderer.stats().captured_frame_index; m.render_start_ns = t0ns; m.control_sequence = tagR.sequence; m.source_revision = 0;
          m.reserved = qualityCode(renderer.quality().name);
          m.triangles = renderer.triangle_count(); m.context_switches = switches; m.refusals = refusals;
          m.width = fw; m.height = fh; m.stride = transport.stride_for(fw); m.objects = renderer.object_count();
          m.flags = tagR.flags;
          m.capture_ms = float(lastCaptureMs); m.switch_ms = float(lastSwitchMs); m.cpu_submit_ms = float(renderer.stats().frame_ms); m.gpu_wait_ms = float(renderer.stats().readback_wait_ms);
          m.unit_to_metre = 1.0;
          m.camera_distance_m = 0;
          fvft::copy_text(m.context, sizeof m.context, active.context);
          fvft::copy_text(m.definition_sha256, sizeof m.definition_sha256, "");
          fvft::copy_text(m.frame_id, sizeof m.frame_id, reality.frameId);
          fvft::copy_text(m.units, sizeof m.units, reality.units);
          fvft::copy_text(m.transition, sizeof m.transition, active.transition);
          fvft::copy_text(m.synchronization, sizeof m.synchronization, "static");
          fvft::copy_text(m.backend, sizeof m.backend, "OGRE Metal + Storm splats");
          fvft::copy_text(m.last_error, sizeof m.last_error, lastError);
          transport.publish();
          published++;
          captures++;
        }
        frameMs.push_back(std::chrono::duration<double, std::milli>(Clock::now() - t0).count());
        if (frameMs.size() > 240) frameMs.pop_front();
        if (now - lastRealityStatus > .5) {
          lastRealityStatus = now;
          std::vector<double> v(frameMs.begin(), frameMs.end());
          std::sort(v.begin(), v.end());
          const double p95 = v.empty() ? 0 : v[size_t(.95 * double(v.size() - 1))];
          const double fps = publishTimes.size() > 1 ? double(publishTimes.size() - 1) / std::max(1e-6, publishTimes.back() - publishTimes.front()) : 0;
          try { save(out / "reality-status.json", reality.status(renderer, fps, p95)); } catch (const std::exception &) {}
          if (planet) {
            const auto &ps = planet->stats();
            const auto g = storm::planet::ecef_to_geodetic(planet->frame().from_render({shownEye[0], shownEye[1], shownEye[2]}));
            rapidjson::StringBuffer attributionJson;
            Writer attributionWriter(attributionJson);
            attributionWriter.String(reality.planet.attribution.data(), static_cast<rapidjson::SizeType>(reality.planet.attribution.size()));
            rapidjson::StringBuffer historyJson; Writer hw(historyJson);
            hw.StartObject(); hw.Key("revision"); hw.String(reality.planet.delivery.revision.c_str());
            hw.Key("manifest_sha256"); hw.String(reality.planet.delivery.sha256.c_str());
            hw.Key("status"); hw.String(reality.planet.delivery.revision.empty() ? "current" : "pinned"); hw.EndObject();
            task_vm_info_data_t vm{}; mach_msg_type_number_t vmCount = TASK_VM_INFO_COUNT;
            const bool memoryObserved = task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&vm), &vmCount) == KERN_SUCCESS;
            std::ostringstream pj;
            pj.precision(10);
            pj << "{\"schema\":\"finalverse.planet-status/1\",\"lon\":" << g.lon_deg << ",\"lat\":" << g.lat_deg << ",\"altitude_m\":" << planetFrame.altitude_m
               << ",\"above_anchor_m\":" << planetFrame.altitude_m - planet->frame().anchor.h << ",\"ground_m\":" << planetFrame.ground_m << ",\"far_mode\":" << (planetFrame.far_mode ? "true" : "false")
               << ",\"selected\":" << ps.selected << ",\"resident\":" << ps.resident << ",\"loading\":" << ps.loading << ",\"deepest_level\":" << ps.deepest
               << ",\"first_ready_ms\":" << ps.first_ready_ms << ",\"stale\":" << ps.stale << ",\"refused\":" << ps.refused << ",\"uploads\":" << ps.uploads << ",\"evictions\":" << ps.evictions << ",\"content_shown\":" << (planetContentShown ? "true" : "false")
               << ",\"pending\":" << ps.loading << ",\"peak_pending\":" << ps.peak_pending << ",\"max_pending\":" << planet->config().max_pending
               << ",\"cancelled\":" << ps.cancelled << ",\"predicted_requests\":" << ps.predicted_requests << ",\"missing\":" << ps.missing << ",\"loads\":" << ps.loads
               << ",\"gpu_mesh_bytes\":" << ps.mesh_bytes << ",\"gpu_texture_bytes\":" << ps.texture_bytes
               << ",\"gpu_payload_bytes\":" << ps.mesh_bytes + ps.texture_bytes << ",\"peak_gpu_payload_bytes\":" << ps.peak_gpu_payload_bytes
               << ",\"gpu_payload_budget_bytes\":" << planet->config().gpu_payload_budget << ",\"budget_deferred\":" << ps.budget_deferred
               << ",\"max_resident\":" << planet->config().max_resident << ",\"last_upload_ms\":" << ps.last_upload_ms << ",\"max_upload_ms\":" << ps.max_upload_ms
               << ",\"select_ms\":" << ps.select_ms
               << ",\"cpu_reserved_bytes\":" << ps.cpu_reserved_bytes << ",\"peak_cpu_reserved_bytes\":" << ps.peak_cpu_reserved_bytes
               << ",\"cpu_payload_budget_bytes\":" << planet->config().cpu_payload_budget << ",\"cpu_pending_limit\":" << ps.cpu_pending_limit
               << ",\"tile_metadata\":" << ps.tile_metadata << ",\"peak_tile_metadata\":" << ps.peak_tile_metadata
               << ",\"max_tile_metadata\":" << planet->config().max_tile_metadata << ",\"metadata_pruned\":" << ps.metadata_pruned
               << ",\"flight\":" << (flight.on ? "true" : "false") << ",\"fps\":" << fps << ",\"frame_ms_p95\":" << p95
               << ",\"process_memory_observed\":" << (memoryObserved ? "true" : "false")
               << ",\"adapter_process_resident_bytes\":" << (memoryObserved ? vm.resident_size : 0)
               << ",\"adapter_process_footprint_bytes\":" << (memoryObserved ? vm.phys_footprint : 0)
               << ",\"remote_cpu_reserved_bytes\":" << ps.remote_cpu_reserved_bytes
               << ",\"cpu_streaming_reserved_bytes\":" << ps.cpu_reserved_bytes + ps.remote_cpu_reserved_bytes
               << ",\"remote_requests\":" << ps.remote_requests << ",\"remote_bytes\":" << ps.remote_bytes
               << ",\"remote_cache_hits\":" << ps.remote_cache_hits << ",\"remote_admissions\":" << ps.remote_admissions
               << ",\"remote_cancelled\":" << ps.remote_cancelled << ",\"remote_stale\":" << ps.remote_stale
               << ",\"remote_failures\":" << ps.remote_failures << ",\"remote_retries\":" << ps.remote_retries
               << ",\"remote_cache_bytes\":" << ps.remote_cache_bytes << ",\"remote_active_bytes\":" << ps.remote_active_bytes
               << ",\"remote_evictions\":" << ps.remote_evictions << ",\"remote_disk_bytes\":" << ps.remote_disk_bytes
               << ",\"remote_generation\":" << ps.remote_generation << ",\"remote_pending\":" << ps.remote_pending
               << ",\"anchor_observed\":" << (reality.planet.anchorObserved ? "true" : "false")
               << ",\"history\":" << historyJson.GetString()
               << ",\"attribution\":" << attributionJson.GetString() << "}";
            try { save(out / "planet-status.json", pj.str()); } catch (const std::exception &) {}
          }
        }
        pace();
        continue;
      }
      if (nativeActive) {
        float sunTravel[3] = {0, -1, 0};
        std::array<double, 3> planetWorld{};
        double ny = active.yaw, np = active.pitch, nd = native.distance;
        native.update(genesis, now, sunTravel, planetWorld, ny, np, nd);
        if (active.has_camera) { ny = active.yaw; np = active.pitch; if (active.distance > 0 && native.kind == living::NativeScene::Kind::Scientific) nd = active.distance * 1e10; }
        if (native.kind == living::NativeScene::Kind::Astronomical) renderer.set_sun_direction(sunTravel);
        const double k = active.reduced_motion ? 1.0 : 1 - std::exp(-dt * 3.0);
        yaw += std::remainder(ny - yaw, 2 * M_PI) * k;
        pitch += (np - pitch) * k;
        distance += (nd - distance) * k;
        for (int j = 0; j < 3; j++) nativeFocus[j] += (native.focus[j] - nativeFocus[j]) * (native.descentStart >= 0 ? 1.0 : k);
        const std::array<double, 3> anchor{-nativeFocus[0], -nativeFocus[1], -nativeFocus[2]};
        const std::array<double, 3> cam{distance * std::cos(pitch) * std::sin(yaw), distance * std::sin(-pitch), distance * std::cos(pitch) * std::cos(yaw)};
        if (native.kind == living::NativeScene::Kind::Astronomical) {
          const double centre[3] = {planetWorld[0] + anchor[0], planetWorld[1] + anchor[1], planetWorld[2] + anchor[2]};
          renderer.set_planet_frame(centre, finalverse::astro::kEarthMeanRadiusKm, 1.0);
        }
        renderer.set_clip_distances(float(std::max(distance / 4000., 1e-6)), float(std::max(distance * 60., native.kind == living::NativeScene::Kind::Astronomical ? 1.2e6 : 10.)));
        renderer.set_camera_orbit(float(yaw), float(pitch), float(distance));
        genesis.update(dt, anchor, cam, genesisBudget);
        need(renderer.render_frame(dt), renderer.error());
        const bool interpolatingN = std::abs(nd - distance) > nd * .01 || !native.settled;
        if (haveContext && (i % captureEvery == 0) && useShm) {
          uint32_t fw = 0, fh = 0;
          const auto c0 = Clock::now();
          need(renderer.read_frame_into(transport.back_pixels(), transport.stride_for(captureW), captureW, captureH, fw, fh), renderer.error());
          lastCaptureMs = std::chrono::duration<double, std::milli>(Clock::now() - c0).count();
          readbackMs.push_back(lastCaptureMs); if (readbackMs.size() > 240) readbackMs.pop_front();
          publishTimes.push_back(std::chrono::duration<double>(Clock::now() - started).count()); if (publishTimes.size() > 240) publishTimes.pop_front();
          fvft::SlotMeta &m = transport.back_meta();
          frameTags[renderer.stats().frame_index % frameTags.size()] = {active.sequence, interpolatingN ? 0u : uint32_t(fvft::SETTLED)};
          const FrameTag tagN = frameTags[renderer.stats().captured_frame_index % frameTags.size()];
          m.frame_index = renderer.stats().captured_frame_index; m.render_start_ns = t0ns; m.control_sequence = tagN.sequence; m.source_revision = 0;
          m.reserved = qualityCode(renderer.quality().name);
          m.triangles = renderer.triangle_count(); m.context_switches = switches; m.refusals = refusals;
          m.width = fw; m.height = fh; m.stride = transport.stride_for(fw); m.objects = renderer.object_count();
          m.flags = tagN.flags;
          m.capture_ms = float(lastCaptureMs); m.switch_ms = float(lastSwitchMs); m.cpu_submit_ms = float(renderer.stats().frame_ms); m.gpu_wait_ms = float(renderer.stats().readback_wait_ms);
          const bool astro = native.kind == living::NativeScene::Kind::Astronomical;
          m.unit_to_metre = astro ? 1000.0 : native.science.model == "microstructure" ? 1e-6 : 1e-10;
          m.camera_distance_m = distance * m.unit_to_metre;
          fvft::copy_text(m.context, sizeof m.context, active.context);
          fvft::copy_text(m.definition_sha256, sizeof m.definition_sha256, "");
          const bool graphCtx = native.kind == living::NativeScene::Kind::Abstract;
          fvft::copy_text(m.frame_id, sizeof m.frame_id, astro ? "geocentric-equatorial-of-date" : graphCtx ? "graph-layout" : native.science.model == "microstructure" ? "microstructure-illustrative" : "crystal-bcc-iron");
          fvft::copy_text(m.units, sizeof m.units, astro ? "kilometre" : graphCtx ? "dimensionless" : native.science.model == "microstructure" ? "micrometre" : "angstrom");
          fvft::copy_text(m.transition, sizeof m.transition, active.transition);
          fvft::copy_text(m.synchronization, sizeof m.synchronization, astro ? "ephemeris" : "static");
          fvft::copy_text(m.backend, sizeof m.backend, "OGRE Metal");
          fvft::copy_text(m.last_error, sizeof m.last_error, !lastError.empty() ? lastError : genesis.stats().last_error);
          transport.publish();
          published++;
          captures++;
        }
        frameMs.push_back(std::chrono::duration<double, std::milli>(Clock::now() - t0).count());
        if (frameMs.size() > 240) frameMs.pop_front();
        pace();
        continue;
      }
      const double settle = active.transition == "semantic" ? std::clamp((now - transitionStart) / 1.2, 0., 1.) : 1.;
      const double ca = 1 - std::exp(-dt * (active.transition == "semantic" ? 3.2 + 6 * settle : 7.5)), pa = 1 - std::exp(-dt * 16);
      yaw += std::remainder(desiredYaw - yaw, 2 * M_PI) * ca;
      pitch += (desiredPitch - pitch) * ca;
      distance += (desiredDistance - distance) * ca;
      bool interpolating = std::abs(desiredDistance - distance) > desiredDistance * .01;
      Vec targetFocus = desiredFocus;
      for (auto &[k, b] : bodies) {
        (void)k;
        for (int j = 0; j < 3; j++) {
          b.shown[j] += (b.target[j] - b.shown[j]) * pa;
          if (std::abs(b.target[j] - b.shown[j]) > .001) interpolating = true;
        }
        if (!active.target.empty() && b.present && b.resident == active.target)
          for (int j = 0; j < 3; j++) targetFocus[j] = (b.shown[j] - origin[j]) * unit;
      }
      for (int j = 0; j < 3; j++) focus[j] += (targetFocus[j] - focus[j]) * ca;
      // ---------------------------------------------------------- Ω-XXV cell streaming
      try {
        const fs::path cf = out / "cells.json";
        if (fs::exists(cf)) {
          auto raw = read(cf, 1 << 20, true);
          if (raw != cells.raw) {
            cells.raw = raw;
            auto d = living::parse(raw);
            living::require(living::text(d["schema"]) == "finalverse.storm-cells/1", "cells schema");
            living::keys(d, {"schema", "revision", "cells"}, {"budget_ms", "note"});
            cells.revision = living::integer(d["revision"]);
            if (d.HasMember("budget_ms")) cells.budgetMs = living::number(d["budget_ms"], .5, 16.0);
            std::map<std::string, CellStream::Want> next;
            size_t order = 0;
            living::require(d["cells"].IsArray() && d["cells"].Size() <= 512, "cells array");
            for (auto &c : d["cells"].GetArray()) {
              living::keys(c, {"id", "fwd", "cas"}, {"replaces", "maturity", "priority", "group", "entity"});
              CellStream::Want w;
              w.id = living::text(c["id"], 120);
              w.fwd = living::text(c["fwd"], 1024);
              w.cas = living::text(c["cas"], 1024);
              living::require(fs::path(w.fwd).is_absolute() && fs::path(w.cas).is_absolute(), "absolute cell paths");
              if (c.HasMember("replaces")) {
                living::require(c["replaces"].IsArray() && c["replaces"].Size() <= 64, "replaces");
                for (auto &r : c["replaces"].GetArray()) w.replaces.push_back(living::text(r, 120));
              }
              if (c.HasMember("group")) w.group = living::text(c["group"], 120);
              w.order = order++;
              next[w.id] = w;
            }
            // what the replacements still need on screen until they are resident
            std::set<std::string> placeholders;
            for (auto &[id, w] : next)
              if (!contexts.overlay_resident(id) || cells.hidden.count(id) || (!w.group.empty() && [&] {
                    for (auto &[oid, ow] : next) if (ow.group == w.group && (!contexts.overlay_resident(oid) || cells.hidden.count(oid))) return true;
                    return false; }()))
                for (auto &r : w.replaces) placeholders.insert(r);
            std::lock_guard<std::mutex> lk(cells.m);
            for (auto it = cells.queue.begin(); it != cells.queue.end();)
              if (!next.count(it->id)) { cells.loading.erase(it->id); it = cells.queue.erase(it); cells.cancelled++; } else ++it;
            // evictions are spread over frames (a fly-out can drop dozens of cells at once and
            // destroying thousands of surfaces in one frame stalls it): queued, removed under budget
            for (auto &id : contexts.overlays())
              if (!next.count(id) && !placeholders.count(id)) { cells.evict.insert(id); cells.uploading.erase(id); }
            std::vector<CellStream::Want> fresh;
            for (auto &[id, w] : next)
              if (!contexts.overlay_started(id) && !cells.loading.count(id)) fresh.push_back(w);
            std::sort(fresh.begin(), fresh.end(), [](auto &a, auto &b) { return a.order < b.order; });
            for (auto &w : fresh) { cells.loading.insert(w.id); cells.requested[w.id] = Clock::now(); cells.queue.push_back(w); }
            cells.want = std::move(next);
            cells.cv.notify_all();
          }
        }
      } catch (const std::exception &e) { refusals++; cells.refused++; cells.lastError = std::string("cells refused: ") + e.what(); }
      {
        std::deque<CellStream::Ready> got;
        { std::lock_guard<std::mutex> lk(cells.m); got.swap(cells.ready); }
        for (auto &r : got) {
          cells.loading.erase(r.want.id);
          if (!cells.want.count(r.want.id)) { cells.cancelled++; continue; }
          if (!r.error.empty()) { cells.refused++; cells.lastError = r.want.id + ": " + r.error; continue; }
          std::string err;
          if (contexts.adopt(r.want.id, r.want.fwd, std::move(r.scene), err)) { cells.uploading.insert(r.want.id); cells.loads++; cells.loadMs[r.want.id] = r.load_ms; }
          else { cells.refused++; cells.lastError = r.want.id + ": " + err; }
        }
        const auto s0 = Clock::now();
        for (auto it = cells.evict.begin(); it != cells.evict.end();) {
          if (cells.want.count(*it)) { it = cells.evict.erase(it); continue; }   // wanted again: keep it
          if (std::chrono::duration<double, std::milli>(Clock::now() - s0).count() > cells.budgetMs * .5) break;
          contexts.overlay_remove(*it);
          cells.removed++;
          it = cells.evict.erase(it);
        }
        std::vector<std::pair<size_t, std::string>> up;
        for (auto &id : cells.uploading) up.push_back({cells.want.count(id) ? cells.want[id].order : 1u << 30, id});
        std::sort(up.begin(), up.end());
        for (auto &[o, id] : up) {
          (void)o;
          const double left = cells.budgetMs - std::chrono::duration<double, std::milli>(Clock::now() - s0).count();
          if (left <= 0) { cells.budgetFrames++; break; }
          std::string err;
          if (contexts.overlay_step(id, left, err)) {
            cells.uploading.erase(id);
            if (cells.requested.count(id)) cells.requestToResidentMs[id] = std::chrono::duration<double, std::milli>(Clock::now() - cells.requested[id]).count();
            // Ω-XXV atomic group swap (per-entity replacement = the cell without the entity + the
            // entity's new representation): members stay hidden until every member is resident,
            // then all replaced overlays leave and the members appear in the same frame
            std::vector<std::string> members{id};
            bool complete = true;
            if (auto w = cells.want.find(id); w != cells.want.end() && !w->second.group.empty()) {
              members.clear();
              for (auto &[wid, ww] : cells.want)
                if (ww.group == w->second.group) {
                  members.push_back(wid);
                  if (!contexts.overlay_resident(wid)) complete = false;
                }
              if (!complete) cells.hidden.insert(id);
            }
            if (complete) {
              for (auto &mid : members) {
                cells.hidden.erase(mid);
                if (auto w = cells.want.find(mid); w != cells.want.end())
                  for (auto &r : w->second.replaces)
                    if (contexts.overlay_started(r)) { contexts.overlay_remove(r); cells.uploading.erase(r); cells.hidden.erase(r); cells.swaps++; }
              }
              if (members.size() > 1) { cells.groupSwaps++; if (cells.requested.count(id)) cells.groupSwapMs[cells.want[id].group] = cells.requestToResidentMs[id]; }
            }
            // an overlay that is neither wanted nor a placeholder any more goes now
            for (auto &other : contexts.overlays()) {
              if (cells.want.count(other)) continue;
              bool needed = false;
              for (auto &[wid, ww] : cells.want)
                if ((!contexts.overlay_resident(wid) || cells.hidden.count(wid)) && std::find(ww.replaces.begin(), ww.replaces.end(), other) != ww.replaces.end()) needed = true;
              if (!needed) cells.evict.insert(other);
            }
          } else if (!err.empty()) { cells.uploading.erase(id); cells.refused++; cells.lastError = id + ": " + err; }
        }
        cells.lastStepMs = std::chrono::duration<double, std::milli>(Clock::now() - s0).count();
        cells.maxStepMs = std::max(cells.maxStepMs, cells.lastStepMs);
      }
      // Presentation rebasing: render space = (x, up, -north) relative to the focus.
      if (auto *surfaces = contexts.surfaces()) {
        size_t surfaceIndex = 0;
        for (auto &s : *surfaces) {
          ++surfaceIndex;
          Vec delta{};
          bool hidden = false;
          Vec ex{};
          if (!explode.empty())
            if (auto it = explode.find(s.mesh.asset_sha256 + "#" + std::to_string(surfaceIndex)); it != explode.end()) ex = it->second;
          for (auto &[k, b] : bodies) {
            (void)k;
            if (b.sha == s.mesh.asset_sha256) {
              if (!b.present) hidden = true;
              for (int j = 0; j < 3; j++) delta[j] = (b.shown[j] - b.original[j]) * unit;
            }
          }
          const float off[] = {float(delta[0] - focus[0] + ex[0]), float(delta[2] - focus[2] + ex[1]), float(-(delta[1] - focus[1]) + ex[2])};
          const float sc[] = {hidden ? 1e-6f : 1.f, hidden ? 1e-6f : 1.f, hidden ? 1e-6f : 1.f};
          renderer.set_transform(s.id, off, sc);
        }
      }
      {  // Ω-XXV: streamed cells share the context's frame and its focus rebasing
        const float off[] = {float(-focus[0]), float(-focus[2]), float(focus[1])};
        const float one[] = {1.f, 1.f, 1.f};
        const float tiny[] = {1e-6f, 1e-6f, 1e-6f};
        if (cells.hidden.empty()) contexts.for_each_overlay_surface([&](storm::ContextSurface &s) { renderer.set_transform(s.id, off, one); });
        else contexts.for_each_overlay_surface_id([&](const std::string &oid, storm::ContextSurface &s) { renderer.set_transform(s.id, off, cells.hidden.count(oid) ? tiny : one); });
      }
      {  // Ω-XXIII: local lights live in the same focus-rebased render space as the surfaces
        const float lo[] = {float(-focus[0]), float(-focus[2]), float(focus[1])};
        renderer.set_local_light_offset(lo);
        renderer.set_irradiance_volume_offset(lo);   // Ω-XXV: so does the irradiance volume
      }
      if (!probes.empty()) {  // Ω-XXIV: inverse-distance blend of the 4 nearest baked probes at the focus
        std::vector<std::pair<double, size_t>> best;
        best.reserve(probes.size());
        for (size_t k = 0; k < probes.size(); k++)
          best.push_back({(probes[k].x - focus[0]) * (probes[k].x - focus[0]) + (probes[k].y - focus[1]) * (probes[k].y - focus[1]), k});
        const size_t nb = std::min<size_t>(4, best.size());
        std::partial_sort(best.begin(), best.begin() + long(nb), best.end());
        best.resize(nb);
        float up[3] = {0, 0, 0}, low[3] = {0, 0, 0};
        double wsum = 0;
        for (auto &b : best) {
          if (b.first >= 1e29) continue;
          const double w = 1.0 / std::max(b.first, .25);
          for (int k = 0; k < 3; k++) { up[k] += float(w * probes[b.second].up[k]); low[k] += float(w * probes[b.second].low[k]); }
          wsum += w;
        }
        if (wsum > 0) {
          for (int k = 0; k < 3; k++) { up[k] = float(up[k] / wsum); low[k] = float(low[k] / wsum); }
          renderer.set_ambient_hemisphere(up, low);
        }
      }
      for (size_t b = 0; b < beacons.size(); b++) {
        const Vec p = beaconPositions[b];
        const float off[] = {float((p[0] - origin[0]) * unit - focus[0]), float((p[2] - origin[2]) * unit - focus[2]), float(-((p[1] - origin[1]) * unit - focus[1]))};
        const float pulse = float(1 + .06 * std::sin(now * 3));
        const float sc[] = {pulse, 1, pulse};
        renderer.set_transform(beacons[b], off, sc);
      }
      if (!(stageId == storm::RenderObjectId{})) {
        const float off[] = {float(stageX - focus[0]), float(stageY - focus[2]), float(-(stageZ - focus[1]))};
        const float one[] = {1, 1, 1};
        renderer.set_transform(stageId, off, one);
      }
      if (cinematic && haveContext && contexts.info(active.context) && contexts.info(active.context)->axes != "x,y,z") {
        // the context origin sits at (-focus) in render space; the planet centre is one
        // Earth radius below it (local tangent-plane approximation of the city context)
        const double centre[3] = {-focus[0], -focus[2] - 6371000.0, focus[1]};
        renderer.set_planet_frame(centre, 6371.0, .001);
      }
      renderer.set_camera_orbit(float(yaw), float(pitch), float(distance));
      if (haveContext && feed.haveWorld) {
        const std::array<double, 3> anchor{(feed.anchor[0] - origin[0]) * unit - focus[0], (feed.anchor[2] - origin[2]) * unit - focus[2],
                                           -((feed.anchor[1] - origin[1]) * unit - focus[1])};
        const std::array<double, 3> cam{distance * std::cos(pitch) * std::sin(yaw), distance * std::sin(-pitch), distance * std::cos(pitch) * std::cos(yaw)};
        genesis.update(dt, anchor, cam, genesisBudget);
      }
      need(renderer.render_frame(dt), renderer.error());
      shadows.after_first_frame();
      // ---------------------------------------------------------- capture
      if (haveContext && (i % captureEvery == 0)) {
        const auto *info = contexts.info(active.context);
        if (useShm) {
          // Native path: GPU readback straight into the transport's back slot, then publish.
          const auto c0 = Clock::now();
          uint32_t fw = 0, fh = 0;
          need(renderer.read_frame_into(transport.back_pixels(), transport.stride_for(captureW), captureW, captureH, fw, fh), renderer.error());
          lastCaptureMs = std::chrono::duration<double, std::milli>(Clock::now() - c0).count();
          readbackMs.push_back(lastCaptureMs); if (readbackMs.size() > 240) readbackMs.pop_front();
          publishTimes.push_back(std::chrono::duration<double>(Clock::now() - started).count()); if (publishTimes.size() > 240) publishTimes.pop_front();
          fvft::SlotMeta &m = transport.back_meta();
          const uint32_t flagsNow = (interpolating ? 0u : uint32_t(fvft::SETTLED)) | (active.live ? uint32_t(fvft::LIVE_WORLD) : 0u);
          frameTags[renderer.stats().frame_index % frameTags.size()] = {active.sequence, flagsNow};
          const FrameTag tag = frameTags[renderer.stats().captured_frame_index % frameTags.size()];
          m.frame_index = renderer.stats().captured_frame_index;
          m.render_start_ns = t0ns;
          m.control_sequence = tag.sequence;
          m.reserved = qualityCode(renderer.quality().name);
          m.source_revision = sourceRevision;
          m.triangles = renderer.triangle_count();
          m.context_switches = switches;
          m.refusals = refusals;
          m.width = fw; m.height = fh; m.stride = transport.stride_for(fw); m.objects = renderer.object_count();
          m.flags = tag.flags;
          m.capture_ms = float(lastCaptureMs); m.switch_ms = float(lastSwitchMs); m.cpu_submit_ms = float(renderer.stats().frame_ms); m.gpu_wait_ms = float(renderer.stats().readback_wait_ms);
          m.unit_to_metre = unit; m.camera_distance_m = distance;
          fvft::copy_text(m.context, sizeof m.context, active.context);
          fvft::copy_text(m.definition_sha256, sizeof m.definition_sha256, active.definition);
          fvft::copy_text(m.frame_id, sizeof m.frame_id, info ? info->frame_id : "");
          fvft::copy_text(m.units, sizeof m.units, info ? info->units : "");
          fvft::copy_text(m.transition, sizeof m.transition, active.transition);
          fvft::copy_text(m.synchronization, sizeof m.synchronization, active.live ? sync : "static");
          // Ω-XXIV Storm Compose
          presentationNow = "storm";
          try {
            if (fs::exists(out / "refine.json")) loadRefinement(out / "refine.json");
            else refine.valid = false;
          } catch (const std::exception &e) { refine.valid = false; refusals++; lastError = std::string("refinement refused: ") + e.what(); }
          const bool settledNow = (tag.flags & uint32_t(fvft::SETTLED)) && !active.live && !interpolating;
          // Ω-XXV: idle only for the view a backend is actually refining. Ω-XXIV keyed the idle on
          // the *captured* frame's settled tag, which lags the current control by the readback
          // pipeline (2 frames): after a camera move Storm kept idling for two 66 ms periods
          // (measured: 183 ms from control write to the first new frame). Now the idle needs the
          // current control unchanged for 250 ms and refining.json naming this control sequence.
          yieldGpu = false;
          if (!interpolating && !active.live && std::chrono::duration<double>(Clock::now() - lastControlChange).count() > .25) {
            try {
              if (fs::exists(out / "refining.json")) {
                auto rd = living::parse(read(out / "refining.json", 4096, true));
                yieldGpu = rd.HasMember("control_sequence") && rd["control_sequence"].IsUint64() && rd["control_sequence"].GetUint64() == active.sequence;
              }
            } catch (const std::exception &) { yieldGpu = false; }
          }
          const bool compatible = refine.valid && refine.sequence == tag.sequence && refine.definition == active.definition && refine.w == fw && refine.h == fh;
          if (compatible && settledNow) {
            // ramp in over 180 ms from the first compatible frame; later passes replace in place
            if (refineBlend <= 0) composeStart = Clock::now();
            refineBlend = std::max(1e-3, std::min(1.0, std::chrono::duration<double>(Clock::now() - composeStart).count() / .18));
            const int a = int(std::lround(std::clamp(refineBlend, 0.0, 1.0) * 256));
            uint8_t *px = transport.back_pixels();
            const size_t n = size_t(fw) * fh;
            for (size_t k = 0; k < n; k++) {
              uint8_t *d = px + k * 4;
              const uint8_t *r = refine.rgb.data() + k * 3;
              d[0] = uint8_t((d[0] * (256 - a) + r[0] * a) >> 8);
              d[1] = uint8_t((d[1] * (256 - a) + r[1] * a) >> 8);
              d[2] = uint8_t((d[2] * (256 - a) + r[2] * a) >> 8);
            }
            refine.presented++;
            presentationNow = refine.engine + "-refined";
            if (refine.accumulated)  // Ω-XXV: "Cycles acc 64spp" = 64 samples merged into this image
              fvft::copy_text(m.backend, sizeof m.backend, std::string(refine.engine == "cycles" ? "Cycles acc " : "Eevee acc ") + std::to_string(refine.samples) + "spp");
            else
              fvft::copy_text(m.backend, sizeof m.backend, (refine.engine == "cycles" ? std::string("Cycles pass ") : std::string("Eevee pass ")) + std::to_string(refine.pass) + " " + std::to_string(refine.samples) + "spp over OGRE Metal");
          } else {
            if (refineBlend > 0 && refine.valid) refine.dropped++;
            refineBlend = 0.0;
            fvft::copy_text(m.backend, sizeof m.backend, "OGRE Metal");
          }
          fvft::copy_text(m.last_error, sizeof m.last_error, lastError);
          if (transport.publish()) published++; else { published++; dropped++; }
          captures++;
        }
        if (useFile) {
        const auto c0 = Clock::now();
        auto part = out / "frame.part.ppm";
        uint32_t fw = 0, fh = 0;
        need(renderer.read_frame(rgba, fw, fh), renderer.error());
        std::string image = "P6\n" + std::to_string(fw) + " " + std::to_string(fh) + "\n255\n";
        const size_t header = image.size();
        image.resize(header + size_t(fw) * fh * 3);
        for (size_t p = 0; p < size_t(fw) * fh; p++) std::memcpy(&image[header + p * 3], &rgba[p * 4], 3);
        save(part, image);
        const auto pixels = sha(image);
        fs::rename(part, out / "frame.ppm");
        lastCaptureMs = std::chrono::duration<double, std::milli>(Clock::now() - c0).count();
        rapidjson::StringBuffer buf;
        Writer w(buf);
        w.StartObject();
        str(w, "schema", "finalverse.storm-view-frame/0.2");
        str(w, "context", active.context);
        str(w, "definition_sha256", active.definition);
        str(w, "pixels_sha256", pixels);
        w.Key("control_sequence"); w.Uint64(active.sequence);
        w.Key("frame"); w.Uint64(renderer.stats().frame_index);
        w.Key("triangles"); w.Uint64(renderer.triangle_count());
        w.Key("objects"); w.Uint(renderer.object_count());
        str(w, "frame_id", info ? info->frame_id : "");
        str(w, "units", info ? info->units : "");
        w.Key("unit_to_metre"); w.Double(unit);
        str(w, "transition", active.transition);
        w.Key("transition_settled"); w.Bool(!interpolating);
        w.Key("camera_distance_m"); w.Double(distance);
        w.Key("source_revision"); w.Uint64(sourceRevision);
        str(w, "synchronization", active.live ? sync : "static");
        w.Key("live"); w.Bool(active.live);
        w.Key("highlighted"); w.Uint64(active.highlight.size());
        w.Key("context_switches"); w.Uint64(switches);
        w.Key("last_switch_ms"); w.Double(lastSwitchMs);
        w.Key("capture_ms"); w.Double(lastCaptureMs);
        w.Key("cpu_submit_ms"); w.Double(renderer.stats().frame_ms);
        w.Key("refusals"); w.Uint64(refusals);
        str(w, "last_error", lastError);
        str(w, "backend", "OGRE Metal");
        w.Key("presentation"); w.StartObject();  // Ω-XXIV adaptive rendering state
        str(w, "source", presentationNow);
        w.Key("refinement_valid"); w.Bool(refine.valid);
        w.Key("refinement_sequence"); w.Uint64(refine.sequence);
        w.Key("control_sequence"); w.Uint64(active.sequence);
        str(w, "refinement_engine", refine.engine);
        w.Key("refinement_pass"); w.Int(refine.pass);
        w.Key("refinement_samples"); w.Int(refine.samples);
        str(w, "refinement_request", refine.request);
        w.Key("refinement_accumulated"); w.Bool(refine.accumulated);
        w.Key("refined_frames_presented"); w.Uint64(refine.presented);
        w.Key("refinements_dropped_on_motion"); w.Uint64(refine.dropped);
        w.Key("blend"); w.Double(refineBlend);
        str(w, "baked_lighting", probeState);
        str(w, "lighting_volume", volumeState);
        w.Key("yielding_gpu"); w.Bool(yieldGpu);
        w.Key("yielded_frames"); w.Uint64(yieldedFrames);
        w.Key("idle_wakeups_on_input"); w.Uint64(idleWakeups);
        str(w, "idle_reason", yieldGpu ? "still view while a refinement backend renders it (frames identical)" : "");
        w.EndObject();
        w.Key("presentation_only"); w.Bool(true);
        w.EndObject();
        save(out / "frame.json", {buf.GetString(), buf.GetSize()});
        if (!useShm) captures++;
        }
      }
      frameMs.push_back(std::chrono::duration<double, std::milli>(Clock::now() - t0).count());
      if (!cells.raw.empty()) {
        const double nowC = std::chrono::duration<double>(Clock::now() - started).count();
        if (nowC - lastCellStatus > .25) {
          lastCellStatus = nowC;
          rapidjson::StringBuffer cb;
          rapidjson::Writer<rapidjson::StringBuffer> cw(cb);
          const auto &cst = contexts.stats();
          cw.StartObject();
          cw.Key("schema"); cw.String("finalverse.storm-cells-status/1");
          cw.Key("revision"); cw.Uint64(cells.revision);
          cw.Key("t"); cw.Double(nowC);
          cw.Key("resident"); cw.StartArray();
          for (auto &id : contexts.overlays())
            if (contexts.overlay_resident(id)) cw.String(id.c_str());
          cw.EndArray();
          cw.Key("uploading"); cw.StartArray(); for (auto &id : cells.uploading) cw.String(id.c_str()); cw.EndArray();
          size_t loadingN = 0;
          { std::lock_guard<std::mutex> lk(cells.m); loadingN = cells.loading.size(); }
          cw.Key("loading"); cw.Uint64(loadingN);
          cw.Key("evicting"); cw.Uint64(cells.evict.size());
          cw.Key("overlay_triangles"); cw.Uint64(cst.overlay_triangles);
          cw.Key("overlay_surfaces"); cw.Uint64(cst.overlay_surfaces);
          cw.Key("overlay_lights"); cw.Uint64(cst.overlay_lights);
          cw.Key("overlay_textures"); cw.Uint64(cst.overlay_textures);
          cw.Key("loads"); cw.Uint64(cells.loads);
          cw.Key("removed"); cw.Uint64(cells.removed);
          cw.Key("swaps"); cw.Uint64(cells.swaps);
          cw.Key("group_swaps"); cw.Uint64(cells.groupSwaps);
          cw.Key("hidden_until_group"); cw.Uint64(cells.hidden.size());
          cw.Key("group_swap_ms"); cw.StartObject();
          for (auto &[g, v] : cells.groupSwapMs) { cw.Key(g.c_str()); cw.Double(v); }
          cw.EndObject();
          cw.Key("cancelled"); cw.Uint64(cells.cancelled);
          cw.Key("refused"); cw.Uint64(cells.refused);
          cw.Key("budget_ms"); cw.Double(cells.budgetMs);
          cw.Key("budget_exhausted_frames"); cw.Uint64(cells.budgetFrames);
          cw.Key("last_step_ms"); cw.Double(cells.lastStepMs);
          cw.Key("max_step_ms"); cw.Double(cells.maxStepMs);
          cw.Key("max_texture_upload_ms"); cw.Double(cst.max_overlay_texture_ms);
          cw.Key("texture_uploads"); cw.Uint64(cst.overlay_texture_uploads);
          cw.Key("max_surface_ms"); cw.Double(cst.max_overlay_surface_ms);
          cw.Key("max_surface_triangles"); cw.Uint64(cst.max_overlay_surface_triangles);
          cw.Key("request_to_resident_ms"); cw.StartObject();
          for (auto &[id, v] : cells.requestToResidentMs) { cw.Key(id.c_str()); cw.Double(v); }
          cw.EndObject();
          cw.Key("load_ms"); cw.StartObject();
          for (auto &[id, v] : cells.loadMs) { cw.Key(id.c_str()); cw.Double(v); }
          cw.EndObject();
          cw.Key("last_error"); cw.String(cells.lastError.c_str());
          cw.EndObject();
          try { save(out / "cells-status.json", {cb.GetString(), cb.GetSize()}); } catch (const std::exception &) {}
          if (cells.requestToResidentMs.size() > 600) cells.requestToResidentMs.clear();
          if (cells.loadMs.size() > 600) cells.loadMs.clear();
        }
      }
      if (frameMs.size() > 240) frameMs.pop_front();
      if ((!feed.path.empty() || haveContext) && now - lastStatus > .25) {  // Ω-XXIII: FWD contexts report too
        lastStatus = now;
        std::vector<double> sorted(frameMs.begin(), frameMs.end());
        std::sort(sorted.begin(), sorted.end());
        auto pct = [&](double q) { return sorted.empty() ? 0.0 : sorted[std::min(sorted.size() - 1, size_t(q * double(sorted.size())))]; };
        const auto gs = genesis.stats();
        std::map<std::string, int> byKind;
        for (auto &[id, kind] : genesis.resident()) { (void)id; byKind[kind]++; }
        rapidjson::StringBuffer buf;
        Writer w(buf);
        w.StartObject();
        str(w, "schema", "finalverse.genesis-render-status/1");
        str(w, "world", feed.world);
        str(w, "title", feed.title);
        str(w, "style", genesisStyle);
        w.Key("seq"); w.Uint64(feed.seq);
        w.Key("applied"); w.Uint64(feed.applied);
        w.Key("refused"); w.Uint64(feed.refused + gs.refused);
        str(w, "last_error", !feed.lastError.empty() ? feed.lastError : gs.last_error);
        w.Key("queued"); w.Uint64(gs.queued);
        w.Key("ready"); w.Uint64(gs.ready);
        w.Key("generated"); w.Uint64(gs.generated);
        w.Key("uploaded"); w.Uint64(gs.uploaded);
        w.Key("revealing"); w.Uint64(gs.revealing);
        w.Key("objects"); w.Uint64(gs.objects);
        w.Key("triangles"); w.Uint64(gs.triangles);
        w.Key("generate_ms_last"); w.Double(gs.last_generate_ms);
        w.Key("generate_ms_max"); w.Double(gs.max_generate_ms);
        w.Key("upload_ms_last"); w.Double(gs.last_upload_ms);
        w.Key("upload_ms_max"); w.Double(gs.max_upload_ms);
        w.Key("budget_ms"); w.Double(gs.budget_ms);
        w.Key("budget_overruns"); w.Uint64(gs.budget_overruns);
        w.Key("frame_ms_p50"); w.Double(pct(.5));
        w.Key("frame_ms_p95"); w.Double(pct(.95));
        w.Key("frame_ms_max"); w.Double(sorted.empty() ? 0 : sorted.back());
        // Ω-XXII: quality profile, LOD selection, readback wait and presented rate
        {
          std::vector<double> rb(readbackMs.begin(), readbackMs.end());
          std::sort(rb.begin(), rb.end());
          w.Key("readback_ms_p50"); w.Double(rb.empty() ? 0 : rb[rb.size() / 2]);
          w.Key("frame_ms_p99"); w.Double(pct(.99));
          const double span = publishTimes.size() > 1 ? publishTimes.back() - publishTimes.front() : 0;
          w.Key("presented_fps"); w.Double(span > 0 ? double(publishTimes.size() - 1) / span : 0);
          str(w, "quality", renderer.quality().name);
          w.Key("capture_latency_frames"); w.Uint(captureLatency);
          const auto &ls = renderer.lod_stats();
          w.Key("lod"); w.StartObject();
          w.Key("level0"); w.Uint(ls.levels[0]); w.Key("level1"); w.Uint(ls.levels[1]); w.Key("level2"); w.Uint(ls.levels[2]);
          w.Key("selected_triangles"); w.Uint64(ls.triangles);
          w.EndObject();
        }
        w.Key("resident");
        w.StartObject();
        for (auto &[k, v] : byKind) { w.Key(k.c_str()); w.Int(v); }
        w.EndObject();
        {  // Ω-XXIII scene-context PBR statistics
          const auto &cs = contexts.stats();
          w.Key("context"); w.StartObject();
          w.Key("surfaces"); w.Uint64(cs.resident_surfaces);
          w.Key("triangles"); w.Uint64(cs.resident_triangles);
          w.Key("textured_surfaces"); w.Uint64(cs.textured_surfaces);
          w.Key("textures"); w.Uint64(cs.resident_textures);
          w.Key("texture_bytes"); w.Uint64(cs.resident_texture_bytes);
          w.Key("lights"); w.Uint64(cs.resident_lights);
          w.Key("load_ms"); w.Double(cs.last_load_ms);
          w.Key("activation_ms"); w.Double(cs.last_activation_ms);
          w.Key("texture_upload_ms"); w.Double(cs.last_texture_upload_ms);
          w.Key("renderer_objects"); w.Uint(renderer.object_count());
          w.Key("renderer_triangles"); w.Uint64(renderer.triangle_count());
          w.EndObject();
        }
        w.Key("presentation"); w.StartObject();  // Ω-XXIV adaptive rendering state
        str(w, "source", presentationNow);
        w.Key("refinement_valid"); w.Bool(refine.valid);
        w.Key("refinement_sequence"); w.Uint64(refine.sequence);
        w.Key("control_sequence"); w.Uint64(active.sequence);
        str(w, "refinement_engine", refine.engine);
        w.Key("refinement_pass"); w.Int(refine.pass);
        w.Key("refinement_samples"); w.Int(refine.samples);
        str(w, "refinement_request", refine.request);
        w.Key("refinement_accumulated"); w.Bool(refine.accumulated);
        w.Key("refined_frames_presented"); w.Uint64(refine.presented);
        w.Key("refinements_dropped_on_motion"); w.Uint64(refine.dropped);
        w.Key("blend"); w.Double(refineBlend);
        str(w, "baked_lighting", probeState);
        str(w, "lighting_volume", volumeState);
        w.Key("yielding_gpu"); w.Bool(yieldGpu);
        w.Key("yielded_frames"); w.Uint64(yieldedFrames);
        w.Key("idle_wakeups_on_input"); w.Uint64(idleWakeups);
        w.EndObject();
        w.Key("presentation_only"); w.Bool(true);
        w.EndObject();
        try { save(out / "genesis-status.json", {buf.GetString(), buf.GetSize()}); } catch (const std::exception &) {}
      }
      pace();
    }
    contexts.release();
    transport.close();  // state CLOSED, shared-memory name unlinked
    std::cout << "{\"captures\":" << captures << ",\"switches\":" << switches << ",\"refusals\":" << refusals << ",\"transport\":\"" << transportMode
              << "\",\"published\":" << published << ",\"dropped_unconsumed\":" << dropped << ",\"world_mutated\":false}\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << "FINALVERSE spatial render: " << e.what() << "\n";
    return 1;
  }
}
