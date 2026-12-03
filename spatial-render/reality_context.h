// Copyright 2026 Finalverse contributors. SPDX-License-Identifier: LGPL-2.1-only
// Ω-XXVI Photographic Reality Engine — the renderer side of a REALITY context.
//
// A reality context presents one captured scene (finalverse.reality-scene/1, produced by
// tools/pre/reality_scene.py from the Representation Fabric 2.0 registry) through Storm's native
// Metal splat pass and ordinary Storm meshes, in a single world frame:
//
//   gaussian-splat   captured appearance (PRE-03), never relit, never authoritative geometry
//   point-cloud      measured samples (PRE-04), drawn as points
//   procedural-mesh  editable generated geometry (boxes / planes from the semantic proxies)
//   proxy            semantic + collision proxies: explicit boxes linked to world entities
//
// Representation modes (Viewer selector): auto | photographic | procedural | engineering | evidence.
// Every representation declares the modes it serves; a mode change cross-fades opacities so the
// transition preserves spatial identity (same frame, same entity ids). Nothing is unloaded on a
// switch (bounded: the scene's own declared budget) so switching is instant once resident.
//
// Picking: median-depth surface of the splat field (exact 3D Gaussian ray response) combined with
// ray/box tests against the semantic proxies; a splat hit inside a proxy is associated with that
// proxy's entity (with the proxy's stated confidence and validation state). Presentation only:
// nothing here writes world state.
#pragma once
#include "planet_delivery.h"
#include "storm/render/renderer.h"
#include "storm/splat/gaussian_cloud.h"
#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <memory>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace living {

struct RealityRep {
  std::string id, type, entity, label, file, sha256, reality, validation, publication, licence, source, accuracy;
  std::vector<std::string> modes;
  float model[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  bool points = false;
  float point_size = 2.f;
  std::string colour = "captured", evidenceColour;   // evidence mode may recolour the same cloud (no second copy)
  std::array<float, 3> tint{1.f, 1.f, 1.f};
  uint32_t sh = 3;
  float min_opacity = 0.f;
  uint64_t cloud = 0;
  size_t splats = 0;
  struct Box { float c[3], s[3], yaw, col[3]; };
  std::vector<Box> boxes;          // procedural-mesh
  std::array<float, 3> meshColour{.78f, .8f, .84f};
  float maxOpacity = 1.f;            // e.g. a reference mesh overlaid on a capture in engineering mode
  std::vector<storm::RenderObjectId> meshes;
  float now = 0.f, target = 0.f;
  // Ω-XXVI Genesis 5: camera-aware selection and residency for captured representations
  bool lod = false, stream = false, inRange = true;
  float suppressRadius = 0.f;       // Ω-XXVII: generated base surfaces wholly inside this radius of lod.centre are hidden
                                    // while this capture represents the place (captured replaces generated, never merged)
  float lodCentre[3]{}, nearM = 0, prefetchM = 0, evictM = 0;
  std::string fallbackFor;          // a procedural stand-in shown while the captured one is out of range / not resident
  std::future<std::shared_ptr<storm::splat::GaussianCloud>> pending;
  bool loading = false;
  double lastLoadMs = 0, lastUploadMs = 0;
  uint64_t loads = 0, evictions = 0, staleUploads = 0;
  std::chrono::steady_clock::time_point loadStart{};
};

// Solver samples are local presentation data in the scene frame. The solver owns time
// integration. The renderer interpolates translations and shares them with picking.
struct RealityMotion {
  std::vector<std::array<float, 3>> centres;
  std::vector<float> yaw;
  double hz = 0;
  double cursor = 0;
};

struct RealityProxy {
  RealityMotion motion;
  std::string entity, label, cls, state, evidence;
  std::vector<std::string> modes;   // empty: procedural (solid), engineering / evidence (translucent)
  double confidence = 0;
  float c[3]{}, s[3]{1, 1, 1}, yaw = 0;
  bool collision = false;
  float col[3]{.7f, .72f, .78f};
  storm::RenderObjectId mesh{};
  float now = 0.f, target = 0.f;
};

// Ω-XXVII Living Neighborhood: a reality scene may sit inside a Genesis geographic context (the district's
// procedural architecture, a finalverse world definition in the same ENU frame). Captured representations and
// semantic proxies are presented over it; the proxies' grey boxes are then a diagnostic ("massing") view, never
// the default geographic experience.
struct RealityBase {
  bool present = false;
  std::string lightingDigest, lightingStatus = "none";
  std::string context, fwd, cas, definition, style = "cinematic", label;
  double sunElevation = 38.0, sunAzimuth = 135.0, far = 1600.0;
};

// Ω-XXVII Living Earth: the reality scene's anchor on a planetary terrain (Storm Planetary tile store). The base
// district and the captures are presented in the anchor's ENU render frame, seated on the terrain; above
// show_below_m they give way to the source raster for the place.
struct RealityPlanet {
  bool present = false;
  std::string store, imageryLayer = "imagery";
  PlanetDelivery delivery;
  bool anchorObserved = false;
  std::string attribution = "See scene source manifest; source attribution unverified";
  double lon = 0, lat = 0, showBelow = 2500.0, ssePx = 3.0, sunElevation = 38, sunAzimuth = 150;
  std::array<double, 4> site{-700, -1100, 1105, 700};
};

class RealityScene {
 public:
  RealityBase base;
  RealityPlanet planet;
  std::string weather = "clear";
  float wetness = 0.f;
  unsigned wetSurfaces = 0, waterPatches = 0;
  storm::RenderObjectId waterMesh{};
  storm::RenderObjectId rainMesh{};
  double rainPhase = 0;
  size_t baseSuppressed = 0, baseSurfaces = 0;   // Ω-XXVII status: generated surfaces hidden under captures / total
  std::string path, id, title, frameId, units, registration, mode = "auto", effective = "photographic";
  std::array<double, 3> startEye{0, 1.6, 0};
  double startYaw = 0, startPitch = 0, startFov = 60;
  std::vector<RealityRep> reps;
  std::vector<RealityProxy> proxies;
  double loadMs = 0, lastSwitchMs = 0;
  std::chrono::steady_clock::time_point switchStart{};
  bool switching = false;
  uint64_t picks = 0;
  bool active = false;

  static void need(bool b, const std::string &m) {
    if (!b) throw std::runtime_error("reality scene: " + m);
  }

  void release(storm::Renderer &r) {
    if (!base.lightingDigest.empty() && r.irradiance_volume_active()) r.clear_irradiance_volume();
    if (r.environment() == storm::Renderer::Environment::LocalProbe)
      r.set_environment(storm::Renderer::Environment::None);
    for (auto &rep : reps) {
      if (rep.cloud) r.remove_splat_cloud(rep.cloud);
      for (auto m : rep.meshes) r.remove_object(m);
    }
    for (auto &p : proxies)
      if (!(p.mesh == storm::RenderObjectId{})) r.remove_object(p.mesh);
    if (!(rainMesh == storm::RenderObjectId{})) r.remove_object(rainMesh);
    rainMesh = {};
    if (!(waterMesh == storm::RenderObjectId{})) r.remove_object(waterMesh);
    waterMesh = {};
    waterPatches = 0;
    rainPhase = 0;
    reps.clear();
    proxies.clear();
    active = false;
  }

  static std::vector<float> nums(const rapidjson::Value &v, size_t n, const char *what) {
    need(v.IsArray() && v.Size() == n, std::string(what) + " array");
    std::vector<float> o;
    for (auto &x : v.GetArray()) {
      need(x.IsNumber() && std::isfinite(x.GetDouble()) && std::fabs(x.GetDouble()) < 1e7, std::string(what) + " numeric");
      o.push_back(float(x.GetDouble()));
    }
    return o;
  }
  static std::string str(const rapidjson::Value &o, const char *k, const std::string &def = {}) {
    if (!o.HasMember(k)) return def;
    need(o[k].IsString() && o[k].GetStringLength() <= 2048, std::string(k) + " string");
    return o[k].GetString();
  }
  static std::vector<std::string> strs(const rapidjson::Value &o, const char *k) {
    std::vector<std::string> v;
    if (!o.HasMember(k)) return v;
    need(o[k].IsArray() && o[k].Size() <= 16, std::string(k) + " list");
    for (auto &s : o[k].GetArray()) { need(s.IsString(), "mode string"); v.push_back(s.GetString()); }
    return v;
  }

  static void box(const float c[3], const float s[3], float yaw, std::vector<float> &pos, std::vector<float> &nrm, std::vector<uint32_t> &idx) {
    const float h[3] = {s[0] / 2, s[1] / 2, s[2] / 2};
    const float cy = std::cos(yaw), sy = std::sin(yaw);
    auto put = [&](float x, float y, float z, float nx, float ny, float nz) {
      pos.insert(pos.end(), {c[0] + cy * x + sy * z, c[1] + y, c[2] - sy * x + cy * z});
      nrm.insert(nrm.end(), {cy * nx + sy * nz, ny, -sy * nx + cy * nz});
    };
    // each face: 4 corners counter-clockwise seen from outside
    const float F[6][4][3] = {
        {{1, -1, 1}, {1, -1, -1}, {1, 1, -1}, {1, 1, 1}},      {{-1, -1, -1}, {-1, -1, 1}, {-1, 1, 1}, {-1, 1, -1}},
        {{-1, 1, 1}, {1, 1, 1}, {1, 1, -1}, {-1, 1, -1}},      {{-1, -1, -1}, {1, -1, -1}, {1, -1, 1}, {-1, -1, 1}},
        {{-1, -1, 1}, {1, -1, 1}, {1, 1, 1}, {-1, 1, 1}},      {{1, -1, -1}, {-1, -1, -1}, {-1, 1, -1}, {1, 1, -1}}};
    const float N[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    for (int f = 0; f < 6; ++f) {
      const uint32_t b = uint32_t(pos.size() / 3);
      for (auto &k : F[f]) put(k[0] * h[0], k[1] * h[1], k[2] * h[2], N[f][0], N[f][1], N[f][2]);
      idx.insert(idx.end(), {b, b + 1, b + 2, b, b + 2, b + 3});
    }
  }

  void load(storm::Renderer &r, const std::string &file, const std::string &revision = {}, uint64_t generation = 1) {
    const auto t0 = std::chrono::steady_clock::now();
    release(r);
    need(std::filesystem::path(file).is_absolute(), "absolute path");
    std::error_code ec;
    const auto st = std::filesystem::symlink_status(file, ec);
    need(!ec && std::filesystem::is_regular_file(st), "regular file");
    need(std::filesystem::file_size(file) <= (4u << 20), "scene description over 4 MiB");
    std::ifstream f(file);
    std::stringstream ss;
    ss << f.rdbuf();
    rapidjson::Document d;
    d.Parse(ss.str().c_str());
    need(!d.HasParseError() && d.IsObject(), "JSON object");
    need(str(d, "schema") == "finalverse.reality-scene/1", "schema finalverse.reality-scene/1");
    if (d.HasMember("planet") && d["planet"].IsObject() && d["planet"].HasMember("history")) {
      need(!d.HasMember("base"), "historical terrain cannot include an unpinned current base");
      for (const char* key : {"representations", "proxies"})
        need(!d.HasMember(key) || (d[key].IsArray() && d[key].Empty()), "historical terrain cannot include unpinned current representations");
    }
    path = file;
    id = str(d, "scene_id", "scene");
    title = str(d, "title", id);
    if (d.HasMember("frame")) {
      frameId = str(d["frame"], "id", "reality-frame");
      units = str(d["frame"], "units", "reconstruction units");
      registration = str(d["frame"], "registration", "unregistered");
    }
    if (d.HasMember("start")) {
      auto &s = d["start"];
      if (s.HasMember("eye")) startEye = planetaryEye(s["eye"]);
      if (s.HasMember("yaw")) startYaw = s["yaw"].GetDouble();
      if (s.HasMember("pitch")) startPitch = s["pitch"].GetDouble();
      if (s.HasMember("fov_deg")) startFov = s["fov_deg"].GetDouble();
    }
    this->base = RealityBase{};
    if (d.HasMember("base")) {
      const auto &b = d["base"];
      need(b.IsObject(), "base object");
      this->base.present = true;
      this->base.context = str(b, "context");
      this->base.fwd = str(b, "fwd");
      this->base.cas = str(b, "cas");
      this->base.definition = str(b, "definition_sha256");
      this->base.lightingDigest = str(b, "lighting_volume_sha256");
      const auto &digest = this->base.lightingDigest;
      need(digest.empty() || (digest.size() == 64 && digest.find_first_not_of("0123456789abcdef") == std::string::npos),
           "base lighting digest");
      this->base.style = str(b, "style", "cinematic");
      this->base.label = str(b, "label", "Genesis procedural architecture");
      if (b.HasMember("sun_elevation_deg")) this->base.sunElevation = std::clamp(b["sun_elevation_deg"].GetDouble(), -30.0, 90.0);
      if (b.HasMember("sun_azimuth_deg")) this->base.sunAzimuth = std::fmod(b["sun_azimuth_deg"].GetDouble() + 720.0, 360.0);
      if (b.HasMember("far_m")) this->base.far = std::clamp(b["far_m"].GetDouble(), 100.0, 20000.0);
      need(!this->base.context.empty() && std::filesystem::path(this->base.fwd).is_absolute() && std::filesystem::path(this->base.cas).is_absolute() &&
               this->base.definition.size() == 64, "base needs context, absolute fwd and cas, definition_sha256");
    }
    this->planet = RealityPlanet{};
    if (d.HasMember("planet")) {
      const auto &pl = d["planet"];
      need(pl.IsObject() && pl.HasMember("anchor") && pl["anchor"].IsArray() && pl["anchor"].Size() == 2, "planet anchor [lon, lat]");
      this->planet.present = true;
      const char* principal = std::getenv("FINALVERSE_GEOGRAPHIC_PRINCIPAL");
      this->planet.delivery = planetDelivery(pl, revision, generation, principal ? principal : "");
      this->planet.store = str(pl, "store");
      if (!this->planet.delivery.manifest.empty()) this->planet.store = this->planet.delivery.cache + "/active";
      this->planet.imageryLayer = str(pl, "imagery_layer", "imagery");
      if (pl.HasMember("attribution")) {
        const auto &attribution = pl["attribution"];
        need(attribution.IsString() && attribution.GetStringLength() > 0 && attribution.GetStringLength() <= 2048,
             "planet attribution must be a nonempty string of at most 2048 UTF-8 bytes");
        this->planet.attribution.assign(attribution.GetString(), attribution.GetStringLength());
      }
      need(std::filesystem::path(this->planet.store).is_absolute(), "planet store must be absolute");
      need(this->planet.imageryLayer.find('/') == std::string::npos && this->planet.imageryLayer.find("..") == std::string::npos, "imagery layer name");
      this->planet.lon = pl["anchor"][0].GetDouble();
      this->planet.lat = pl["anchor"][1].GetDouble();
      need(std::fabs(this->planet.lon) <= 180 && std::fabs(this->planet.lat) <= 85, "planet anchor range");
      if (pl.HasMember("show_below_m")) this->planet.showBelow = std::clamp(pl["show_below_m"].GetDouble(), 50.0, 1e6);
      if (pl.HasMember("sse_px")) this->planet.ssePx = std::clamp(pl["sse_px"].GetDouble(), 1.0, 16.0);
      if (pl.HasMember("site")) { auto st4 = nums(pl["site"], 4, "planet site"); for (int i = 0; i < 4; ++i) this->planet.site[size_t(i)] = st4[size_t(i)]; }
    }
    weather = str(d, "weather_preview", "clear");
    need(weather == "clear" || weather == "rain" || weather == "dusk", "weather preview");
    wetness = weather == "rain" ? .85f : 0.f;
    wetSurfaces = 0;
    if (weather == "rain") {
      // One bounded emissive-neutral batch of illustrative rain streaks in a camera-local patch.
      std::vector<float> positions;
      std::vector<uint32_t> indices;
      auto fraction = [](unsigned i, unsigned n) { return float(i % n) / float(n); };
      for (unsigned i = 0; i < 192; ++i) {
        float x = 16.f * (fraction(i * 173, 197) - .5f);
        const float y = 7.f * fraction(i * 29, 193) - 2.f;
        const float z = 16.f * (fraction(i * 73, 199) - .5f);
        const auto start = uint32_t(positions.size() / 3);
        const float width = .009f, length = .17f;
        positions.insert(positions.end(), {x, y, z, x + width, y, z,
                                           x + .03f, y - length, z,
                                           x, y, z + width});
        indices.insert(indices.end(), {start, start + 1, start + 2, start, start + 2, start + 3});
      }
      const float colour[3]{.57f, .64f, .74f};
      rainMesh = r.add_surface(positions.data(), positions.size()/3, indices.data(), indices.size(), colour, true, .65f, 0.f);
      need(!(rainMesh == storm::RenderObjectId{}), "rain batch");
      r.set_opacity(rainMesh, .40f);
      r.set_visible(rainMesh, false);
    }
    const auto base = std::filesystem::path(file).parent_path();
    need(d.HasMember("representations") && d["representations"].IsArray() && d["representations"].Size() <= 64, "representations list");
    for (auto &v : d["representations"].GetArray()) {
      RealityRep rep;
      rep.id = str(v, "id");
      rep.type = str(v, "type");
      rep.entity = str(v, "entity");
      rep.label = str(v, "label", rep.id);
      rep.reality = str(v, "reality", "unknown");
      rep.validation = str(v, "validation", "unvalidated");
      rep.publication = str(v, "publication", "draft");
      rep.licence = str(v, "licence", "");
      rep.source = str(v, "source", "");
      rep.accuracy = str(v, "accuracy", "");
      rep.modes = strs(v, "modes");
      if (v.HasMember("max_opacity")) rep.maxOpacity = std::clamp(float(v["max_opacity"].GetDouble()), .05f, 1.f);
      if (v.HasMember("model")) { auto m = nums(v["model"], 16, "model"); std::copy(m.begin(), m.end(), rep.model); }
      if (rep.type == "gaussian-splat" || rep.type == "point-cloud") {
        std::string fp = str(v, "file");
        need(!fp.empty(), "representation file");
        auto p = std::filesystem::path(fp).is_absolute() ? std::filesystem::path(fp) : base / fp;
        rep.file = p.string();
        rep.sha256 = str(v, "sha256", "");
        rep.points = rep.type == "point-cloud";
        if (v.HasMember("point_size")) rep.point_size = float(v["point_size"].GetDouble());
        rep.colour = str(v, "colour", "captured");
        rep.evidenceColour = str(v, "evidence_colour", "");
        if (v.HasMember("tint")) { auto t = nums(v["tint"], 3, "tint"); rep.tint = {t[0], t[1], t[2]}; }
        if (v.HasMember("sh")) rep.sh = uint32_t(std::clamp(v["sh"].GetInt(), 0, 3));
        if (v.HasMember("min_opacity")) rep.min_opacity = float(v["min_opacity"].GetDouble());
        if (v.HasMember("lod")) {
          const auto &l = v["lod"];
          auto c = nums(l["centre"], 3, "lod.centre");
          for (int i = 0; i < 3; ++i) rep.lodCentre[i] = c[size_t(i)];
          rep.nearM = float(l["near"].GetDouble());
          rep.prefetchM = l.HasMember("prefetch") ? float(l["prefetch"].GetDouble()) : rep.nearM * 2;
          rep.evictM = l.HasMember("evict") ? float(l["evict"].GetDouble()) : rep.nearM * 3;
          rep.lod = true;
          rep.stream = l.HasMember("stream") && l["stream"].IsBool() && l["stream"].GetBool();
          if (l.HasMember("suppress_generated_m")) rep.suppressRadius = std::clamp(float(l["suppress_generated_m"].GetDouble()), 0.f, 200.f);
          need(rep.nearM > 0 && rep.prefetchM >= rep.nearM && rep.evictM >= rep.prefetchM, "lod radii near <= prefetch <= evict");
        }
        if (rep.stream) { reps.push_back(std::move(rep)); continue; }   // loaded on demand by update()
        storm::splat::GaussianCloud gc;
        storm::splat::LoadReport lr;
        std::string err;
        need(storm::splat::load_any(rep.file, gc, lr, err), rep.id + ": " + err);
        need(rep.sha256.empty() || rep.sha256 == gc.source_sha256, rep.id + ": source sha256 differs from the registry");
        if (rep.min_opacity > 0) storm::splat::filter(gc, rep.min_opacity);
        storm::SplatCloudOptions o;
        o.mode = rep.points ? storm::SplatCloudOptions::Mode::Points : storm::SplatCloudOptions::Mode::Splats;
        o.colour = rep.colour == "opacity" ? storm::SplatCloudOptions::Colour::Opacity
                   : rep.colour == "depth" ? storm::SplatCloudOptions::Colour::Depth
                   : rep.colour == "uniform" ? storm::SplatCloudOptions::Colour::Uniform
                                             : storm::SplatCloudOptions::Colour::Captured;
        for (int i = 0; i < 3; ++i) o.tint[i] = rep.tint[size_t(i)];
        o.point_size_px = rep.point_size;
        o.max_sh_degree = rep.sh;
        o.opacity = 0.f;
        rep.cloud = r.add_splat_cloud(gc, rep.model, o);
        need(rep.cloud != 0, rep.id + ": " + r.error());
        rep.splats = gc.size();
      } else if (rep.type == "procedural-mesh") {
        rep.fallbackFor = str(v, "fallback_for", "");
        need(v.HasMember("boxes") && v["boxes"].IsArray() && v["boxes"].Size() <= 4096, "boxes");
        for (auto &b : v["boxes"].GetArray()) {
          RealityRep::Box bx{};
          auto c = nums(b["centre"], 3, "centre"), s = nums(b["size"], 3, "size");
          for (int i = 0; i < 3; ++i) { bx.c[i] = c[size_t(i)]; bx.s[i] = std::max(s[size_t(i)], .002f); }
          bx.yaw = b.HasMember("yaw_deg") ? float(b["yaw_deg"].GetDouble() * M_PI / 180) : 0.f;
          auto col = b.HasMember("colour") ? nums(b["colour"], 3, "colour") : std::vector<float>{.75f, .74f, .7f};
          for (int i = 0; i < 3; ++i) bx.col[i] = std::clamp(col[size_t(i)], 0.f, 1.f);
          std::vector<float> pos, nrm;
          std::vector<uint32_t> idx;
          box(bx.c, bx.s, bx.yaw, pos, nrm, idx);
          auto m = r.add_surface_shaded(pos.data(), nrm.data(), pos.size() / 3, idx.data(), idx.size(), bx.col, false, .65f, 0.f, 0.f);
          need(!(m == storm::RenderObjectId{}), "procedural box: " + r.error());
          r.set_visible(m, false);
          rep.meshes.push_back(m);
          rep.boxes.push_back(bx);
        }
      } else if (rep.type == "mesh") {
        // reference / designed / photogrammetric triangle mesh (binary little-endian PLY: float x,y,z; uchar-int faces)
        std::string fp = str(v, "file");
        auto p = std::filesystem::path(fp).is_absolute() ? std::filesystem::path(fp) : base / fp;
        rep.file = p.string();
        if (v.HasMember("colour")) { auto c = nums(v["colour"], 3, "colour"); rep.meshColour = {c[0], c[1], c[2]}; }
        std::vector<float> pos;
        std::vector<uint32_t> idx;
        load_mesh_ply(rep.file, pos, idx);
        // the mesh lives in its own frame: apply the representation transform on the CPU (Storm surfaces are placed in render space)
        for (size_t i = 0; i + 2 < pos.size(); i += 3) {
          const float x = pos[i], y = pos[i + 1], z = pos[i + 2];
          for (int a = 0; a < 3; ++a) pos[i + size_t(a)] = rep.model[a] * x + rep.model[4 + a] * y + rep.model[8 + a] * z + rep.model[12 + a];
        }
        const float col[3] = {rep.meshColour[0], rep.meshColour[1], rep.meshColour[2]};
        auto m = r.add_surface_shaded(pos.data(), nullptr, pos.size() / 3, idx.data(), idx.size(), col, true, .55f, 0.f, 40.f);
        need(!(m == storm::RenderObjectId{}), "mesh: " + r.error());
        r.set_visible(m, false);
        rep.meshes.push_back(m);
      } else {
        throw std::runtime_error("reality scene: unsupported representation type " + rep.type);
      }
      reps.push_back(std::move(rep));
    }
    if (d.HasMember("proxies")) {
      need(d["proxies"].IsArray() && d["proxies"].Size() <= 4096, "proxies list");
      for (auto &v : d["proxies"].GetArray()) {
        RealityProxy p;
        p.entity = str(v, "entity");
        p.label = str(v, "label", p.entity);
        p.cls = str(v, "class", "");
        p.state = str(v, "state", "proposal");
        p.evidence = str(v, "evidence", "");
        p.confidence = v.HasMember("confidence") ? std::clamp(v["confidence"].GetDouble(), 0.0, 1.0) : 0.0;
        auto c = nums(v["centre"], 3, "centre"), s = nums(v["size"], 3, "size");
        for (int i = 0; i < 3; ++i) { p.c[i] = c[size_t(i)]; p.s[i] = std::max(s[size_t(i)], .01f); }
        if (v.HasMember("motion")) {
          const auto &track = v["motion"];
          need(track.IsObject() && str(track, "schema") == "finalverse.proxy-motion/1", "motion schema");
          need(track.HasMember("hz") && track["hz"].IsUint() && track["hz"].GetUint() >= 1 &&
               track["hz"].GetUint() <= 240, "motion sample rate");
          need(track.HasMember("centres") && track["centres"].IsArray() && track["centres"].Size() >= 2 &&
               track["centres"].Size() <= 2049, "motion sample count");
          p.motion.hz = track["hz"].GetUint();
          for (const auto &sample : track["centres"].GetArray()) {
            const auto xyz = nums(sample, 3, "motion centre");
            p.motion.centres.push_back({xyz[0], xyz[1], xyz[2]});
          }
          if (track.HasMember("yaw_radians"))
            p.motion.yaw = nums(track["yaw_radians"], p.motion.centres.size(), "motion yaw");
          for (int i = 0; i < 3; ++i)
            need(std::abs(p.c[i] - p.motion.centres.front()[i]) < .0001f, "motion start mismatch");
        }
        p.yaw = v.HasMember("yaw_deg") ? float(v["yaw_deg"].GetDouble() * M_PI / 180) : 0.f;
        p.collision = v.HasMember("collision") && v["collision"].IsBool() && v["collision"].GetBool();
        p.modes = strs(v, "modes");
        if (v.HasMember("colour")) { auto col = nums(v["colour"], 3, "colour"); for (int i = 0; i < 3; ++i) p.col[i] = col[size_t(i)]; }
        std::vector<float> pos, nrm;
        std::vector<uint32_t> idx;
        const float origin[3]{};
        const bool animated = !p.motion.centres.empty();
        box(animated ? origin : p.c, p.s, animated ? 0.f : p.yaw, pos, nrm, idx);
        p.mesh = r.add_surface_shaded(pos.data(), nrm.data(), pos.size() / 3, idx.data(), idx.size(), p.col, false, .5f, 0.f, 0.f);
        need(!(p.mesh == storm::RenderObjectId{}), "proxy mesh: " + r.error());
        if (animated) {
          const float scale[3]{1, 1, 1};
          p.yaw = p.motion.yaw.empty() ? p.yaw : p.motion.yaw.front();
          need(r.set_pose(p.mesh, p.c, p.yaw, scale), "initial motion pose");
        }
        r.set_visible(p.mesh, false);
        proxies.push_back(std::move(p));
      }
    }
    active = true;
    loadMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    set_mode(r, mode, true);
  }

  static void load_mesh_ply(const std::string &file, std::vector<float> &pos, std::vector<uint32_t> &idx) {
    std::error_code ec;
    const auto st = std::filesystem::symlink_status(file, ec);
    need(!ec && std::filesystem::is_regular_file(st) && std::filesystem::file_size(file) <= (256u << 20), "mesh file (regular, <= 256 MiB)");
    std::ifstream f(file, std::ios::binary);
    std::string line, all;
    size_t nv = 0, nf = 0;
    int props = 0;
    bool inVertex = false;
    while (std::getline(f, line)) {
      if (line.rfind("element vertex", 0) == 0) { nv = std::stoul(line.substr(15)); inVertex = true; }
      else if (line.rfind("element face", 0) == 0) { nf = std::stoul(line.substr(13)); inVertex = false; }
      else if (inVertex && line.rfind("property float", 0) == 0) ++props;
      else if (line.rfind("property", 0) == 0 && inVertex) need(false, "mesh vertices must be float properties");
      else if (line == "end_header") break;
      else if (line.rfind("format", 0) == 0) need(line.find("binary_little_endian") != std::string::npos, "binary little-endian mesh PLY");
    }
    need(nv > 0 && nv <= 2000000 && nf > 0 && nf <= 4000000 && props >= 3, "mesh bounds");
    std::vector<float> vb(nv * size_t(props));
    f.read(reinterpret_cast<char *>(vb.data()), std::streamsize(vb.size() * 4));
    need(f.good(), "truncated mesh vertices");
    pos.resize(nv * 3);
    for (size_t i = 0; i < nv; ++i)
      for (int a = 0; a < 3; ++a) {
        pos[i * 3 + size_t(a)] = vb[i * size_t(props) + size_t(a)];
        need(std::isfinite(pos[i * 3 + size_t(a)]), "finite mesh vertex");
      }
    idx.reserve(nf * 3);
    for (size_t i = 0; i < nf; ++i) {
      unsigned char n = 0;
      f.read(reinterpret_cast<char *>(&n), 1);
      need(f.good() && n == 3, "triangle faces only");
      int32_t t[3];
      f.read(reinterpret_cast<char *>(t), 12);
      need(f.good(), "truncated mesh faces");
      for (int a = 0; a < 3; ++a) { need(t[a] >= 0 && size_t(t[a]) < nv, "face index in range"); idx.push_back(uint32_t(t[a])); }
    }
  }

  static bool serves(const std::vector<std::string> &modes, const std::string &m) {
    return std::find(modes.begin(), modes.end(), m) != modes.end();
  }

  void set_mode(storm::Renderer &r, const std::string &m, bool immediate = false) {
    mode = m;
    // auto: the best available captured appearance near the observer, else procedural
    std::string eff = m;
    if (m == "auto") {
      bool photo = false;
      for (auto &rep : reps) photo = photo || (rep.type == "gaussian-splat" && (serves(rep.modes, "auto") || serves(rep.modes, "photographic")));
      eff = photo ? "photographic" : "procedural";
    }
    effective = eff;
    retarget();
    for (auto &p : proxies) {
      const float explicitLevel = eff == "engineering" ? .35f : eff == "evidence" ? .22f : 1.f;
      const float level = eff == "procedural" ? 1.f : eff == "engineering" ? .35f : eff == "evidence" ? .22f : 0.f;
      p.target = p.modes.empty() ? level : (serves(p.modes, m) || serves(p.modes, eff)) ? explicitLevel : 0.f;
      // Ω-XXVII: over a Genesis base the architecture IS the procedural representation; the proxy boxes stay for
      // picking and collision and are drawn only as diagnostics (engineering / evidence translucent, massing solid)
      if (base.present) p.target = eff == "massing" ? 1.f : eff == "engineering" ? .35f : eff == "evidence" ? .22f : 0.f;
    }
    switchStart = std::chrono::steady_clock::now();
    switching = true;
    if (immediate) {
      for (auto &rep : reps) rep.now = rep.target;
      for (auto &p : proxies) p.now = p.target;
    }
    apply(r);
  }

  // targets from the mode, the observer's distance (lod) and residency (graceful procedural fallback)
  void retarget() {
    for (auto &rep : reps) {
      const bool modeOk = serves(rep.modes, mode) || serves(rep.modes, effective);
      rep.target = modeOk && (!rep.lod || rep.inRange) ? 1.f : 0.f;
    }
    for (auto &rep : reps) {
      if (rep.fallbackFor.empty() || rep.target == 0.f) continue;
      for (auto &prim : reps)
        if (prim.id == rep.fallbackFor && prim.target > 0.f && prim.cloud) rep.target = 0.f;   // the captured one is resident and shown
    }
  }

  void upload(storm::Renderer &r, RealityRep &rep, const storm::splat::GaussianCloud &gc) {
    storm::SplatCloudOptions o;
    o.mode = rep.points ? storm::SplatCloudOptions::Mode::Points : storm::SplatCloudOptions::Mode::Splats;
    o.max_sh_degree = rep.sh;
    o.opacity = 0.f;
    rep.cloud = r.add_splat_cloud(gc, rep.model, o);
    rep.splats = rep.cloud ? gc.size() : 0;
  }

  void apply(storm::Renderer &r) {
    for (auto &rep : reps) {
      if (rep.cloud) {
        storm::SplatCloudOptions o;
        o.mode = rep.points ? storm::SplatCloudOptions::Mode::Points : storm::SplatCloudOptions::Mode::Splats;
        const std::string &col = effective == "evidence" && !rep.evidenceColour.empty() ? rep.evidenceColour : rep.colour;
        o.colour = col == "opacity" ? storm::SplatCloudOptions::Colour::Opacity
                   : col == "depth" ? storm::SplatCloudOptions::Colour::Depth
                   : col == "uniform" ? storm::SplatCloudOptions::Colour::Uniform
                                      : storm::SplatCloudOptions::Colour::Captured;
        for (int i = 0; i < 3; ++i) o.tint[i] = rep.tint[size_t(i)];
        o.point_size_px = rep.point_size;
        o.max_sh_degree = rep.sh;
        o.opacity = std::clamp(rep.now, 0.f, 1.f);
        r.set_splat_options(rep.cloud, o);
        r.set_splat_visible(rep.cloud, rep.now > .002f);
      }
      for (auto m : rep.meshes) {
        r.set_visible(m, rep.now > .002f);
        const float cap = effective == "engineering" || effective == "evidence" ? rep.maxOpacity : 1.f;
        if (rep.now > .002f) r.set_opacity(m, std::clamp(std::min(rep.now, cap), .01f, 1.f));
      }
    }
    for (auto &p : proxies) {
      r.set_visible(p.mesh, p.now > .002f);
      if (p.now > .002f) r.set_opacity(p.mesh, std::clamp(p.now, .01f, 1.f));
    }
  }

  // cross-fade toward the targets; returns true while a transition is in progress
  bool update(storm::Renderer &r, double dt, double fade_s, bool reduced_motion, const double eye[3] = nullptr, const double vel[3] = nullptr) {
    if (!active) return false;
    if (eye) {
      bool changed = false;
      for (auto &rep : reps) {
        if (!rep.lod) continue;
        const double d = std::sqrt(std::pow(eye[0] - rep.lodCentre[0], 2) + std::pow(eye[1] - rep.lodCentre[1], 2) + std::pow(eye[2] - rep.lodCentre[2], 2));
        double dp = d;
        if (vel) {   // predictive prefetch: where the observer will be in 1.5 s
          const double p[3] = {eye[0] + vel[0] * 1.5, eye[1] + vel[1] * 1.5, eye[2] + vel[2] * 1.5};
          dp = std::sqrt(std::pow(p[0] - rep.lodCentre[0], 2) + std::pow(p[1] - rep.lodCentre[1], 2) + std::pow(p[2] - rep.lodCentre[2], 2));
        }
        const bool in = d < rep.nearM;
        if (in != rep.inRange) { rep.inRange = in; changed = true; }
        if (rep.stream && !rep.cloud && !rep.loading && std::min(d, dp) < rep.prefetchM) {
          rep.loading = true;
          rep.loadStart = std::chrono::steady_clock::now();
          const std::string file = rep.file, sha = rep.sha256;
          const float minOp = rep.min_opacity;
          rep.pending = std::async(std::launch::async, [file, sha, minOp]() -> std::shared_ptr<storm::splat::GaussianCloud> {
            auto gc = std::make_shared<storm::splat::GaussianCloud>();
            storm::splat::LoadReport lr;
            std::string err;
            if (!storm::splat::load_any(file, *gc, lr, err)) return nullptr;
            if (!sha.empty() && sha != gc->source_sha256) return nullptr;
            if (minOp > 0) storm::splat::filter(*gc, minOp);
            return gc;
          });
        }
        if (rep.loading && rep.pending.valid() && rep.pending.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
          auto gc = rep.pending.get();
          rep.loading = false;
          rep.lastLoadMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - rep.loadStart).count();
          if (gc) {
            const auto u0 = std::chrono::steady_clock::now();
            upload(r, rep, *gc);
            rep.lastUploadMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - u0).count();
            ++rep.loads;
            if (!rep.inRange) ++rep.staleUploads;   // arrived before the observer entered range (prefetch) or after it left: resident, not shown
            changed = true;
          }
        }
        if (rep.stream && rep.cloud && d > rep.evictM && rep.now <= 0.f) {   // bounded residency
          r.remove_splat_cloud(rep.cloud);
          rep.cloud = 0;
          rep.splats = 0;
          ++rep.evictions;
          changed = true;
        }
      }
      if (changed) { retarget(); apply(r); }
    }
    const float step = reduced_motion || fade_s <= 0 ? 1.f : float(dt / fade_s);
    bool moving = false;
    auto go = [&](float &now, float target) {
      if (now == target) return;
      now = now < target ? std::min(target, now + step) : std::max(target, now - step);
      moving = true;
    };
    for (auto &rep : reps) go(rep.now, rep.target);
    for (auto &p : proxies) go(p.now, p.target);
    if (moving) apply(r);
    for (auto &p : proxies) {
      auto &track = p.motion;
      if (track.centres.empty() || track.cursor >= double(track.centres.size() - 1)) continue;
      track.cursor = std::min(double(track.centres.size() - 1), track.cursor + std::max(0.0, double(dt)) * track.hz);
      const size_t i = size_t(track.cursor), next = std::min(i + 1, track.centres.size() - 1);
      const float scale[3]{1, 1, 1};
      for (int k = 0; k < 3; ++k) {
        p.c[k] = track.centres[i][k] + float(track.cursor - double(i)) * (track.centres[next][k] - track.centres[i][k]);
      }
      if (!track.yaw.empty())
        p.yaw = track.yaw[i] + float(track.cursor - double(i)) * std::remainder(track.yaw[next] - track.yaw[i], float(2 * M_PI));
      need(r.set_pose(p.mesh, p.c, p.yaw, scale), "motion pose");
      moving = true;
    }
    if (switching && !moving) {
      switching = false;
      lastSwitchMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - switchStart).count();
    }
    return moving;
  }

  void update_weather(storm::Renderer &r, double dt, bool visible, bool reducedMotion, const double eye[3]) {
    if (rainMesh == storm::RenderObjectId{}) return;
    if (visible) {
      if (!reducedMotion) rainPhase = std::fmod(rainPhase + dt * 4.0, 2.0);
      const float offset[3]{float(eye[0]), float(eye[1] - rainPhase), float(eye[2])}, unit[3]{1, 1, 1};
      r.set_transform(rainMesh, offset, unit);
    }
    r.set_visible(rainMesh, visible);
  }

  static bool ray_box(const float o[3], const float d[3], const RealityProxy &p, float &t) {
    // into the box frame (yaw about +Y)
    const float cy = std::cos(-p.yaw), sy = std::sin(-p.yaw);
    const float lo[3] = {o[0] - p.c[0], o[1] - p.c[1], o[2] - p.c[2]};
    const float O[3] = {cy * lo[0] + sy * lo[2], lo[1], -sy * lo[0] + cy * lo[2]};
    const float D[3] = {cy * d[0] + sy * d[2], d[1], -sy * d[0] + cy * d[2]};
    float t0 = 0.f, t1 = 1e9f;
    for (int a = 0; a < 3; ++a) {
      const float h = p.s[a] / 2;
      if (std::fabs(D[a]) < 1e-9f) {
        if (O[a] < -h || O[a] > h) return false;
        continue;
      }
      float ta = (-h - O[a]) / D[a], tb = (h - O[a]) / D[a];
      if (ta > tb) std::swap(ta, tb);
      t0 = std::max(t0, ta);
      t1 = std::min(t1, tb);
      if (t0 > t1) return false;
    }
    t = t0;
    return true;
  }
  static bool inside(const float q[3], const RealityProxy &p, float margin) {
    const float cy = std::cos(-p.yaw), sy = std::sin(-p.yaw);
    const float l[3] = {q[0] - p.c[0], q[1] - p.c[1], q[2] - p.c[2]};
    const float L[3] = {cy * l[0] + sy * l[2], l[1], -sy * l[0] + cy * l[2]};
    for (int a = 0; a < 3; ++a)
      if (std::fabs(L[a]) > p.s[a] / 2 + margin) return false;
    return true;
  }

  // JSON result of a pick at ndc (finalverse.reality-pick/1)
  std::string pick(storm::Renderer &r, double nx, double ny, uint64_t seq) {
    ++picks;
    const auto t0 = std::chrono::steady_clock::now();
    float o[3], d[3];
    rapidjson::StringBuffer sb;
    rapidjson::Writer<rapidjson::StringBuffer> w(sb);
    w.StartObject();
    w.Key("schema"); w.String("finalverse.reality-pick/1");
    w.Key("sequence"); w.Uint64(seq);
    w.Key("scene"); w.String(id.c_str());
    w.Key("mode"); w.String(mode.c_str());
    if (!r.camera_ray(float(nx), float(ny), o, d)) { w.Key("hit"); w.Bool(false); w.EndObject(); return sb.GetString(); }
    const auto sh = r.pick_splats(float(nx), float(ny));
    // nearest proxy along the ray among those currently shown, or any proxy for association
    int proxyHit = -1;
    float proxyT = 1e9f;
    for (size_t i = 0; i < proxies.size(); ++i) {
      float t;
      if (proxies[i].now > .05f && proxies[i].cls != "collision-proxy" && ray_box(o, d, proxies[i], t) && t < proxyT) { proxyT = t; proxyHit = int(i); }
    }
    float pos[3];
    std::string source;
    bool hit = false;
    double dist = 0;
    if (sh.hit && (proxyHit < 0 || sh.distance <= proxyT + .05f)) {
      for (int a = 0; a < 3; ++a) pos[a] = sh.position[a];
      dist = sh.distance;
      source = "splat-median-depth";
      hit = true;
      proxyHit = -1;
      float best = 1e9f;
      for (size_t i = 0; i < proxies.size(); ++i)
        if (proxies[i].cls != "collision-proxy" && inside(pos, proxies[i], .05f)) {   // collision cells are not semantic associations
          const float vol = proxies[i].s[0] * proxies[i].s[1] * proxies[i].s[2];
          if (vol < best) { best = vol; proxyHit = int(i); }
        }
    } else if (proxyHit >= 0) {
      for (int a = 0; a < 3; ++a) pos[a] = o[a] + d[a] * proxyT;
      dist = proxyT;
      source = "semantic-proxy";
      hit = true;
    }
    w.Key("hit"); w.Bool(hit);
    if (hit) {
      w.Key("position"); w.StartArray(); for (float v : pos) w.Double(v); w.EndArray();
      w.Key("distance"); w.Double(dist);
      w.Key("surface"); w.String(source.c_str());
      if (sh.hit) { w.Key("splat"); w.Uint(sh.splat); w.Key("transmittance"); w.Double(sh.transmittance); }
      if (proxyHit >= 0) {
        const auto &p = proxies[size_t(proxyHit)];
        w.Key("entity"); w.String(p.entity.c_str());
        w.Key("label"); w.String(p.label.c_str());
        w.Key("class"); w.String(p.cls.c_str());
        w.Key("confidence"); w.Double(p.confidence);
        w.Key("state"); w.String(p.state.c_str());
        w.Key("evidence"); w.String(p.evidence.c_str());
        w.Key("collision"); w.Bool(p.collision);
        w.Key("bounds_size"); w.StartArray(); for (float v : p.s) w.Double(v); w.EndArray();
      } else {
        w.Key("entity"); w.String("");
        w.Key("label"); w.String("Unassociated captured surface");
      }
      // representations covering this place (for the inspector)
      w.Key("representations"); w.StartArray();
      for (auto &rep : reps) {
        w.StartObject();
        w.Key("id"); w.String(rep.id.c_str());
        w.Key("type"); w.String(rep.type.c_str());
        w.Key("label"); w.String(rep.label.c_str());
        w.Key("reality"); w.String(rep.reality.c_str());
        w.Key("validation"); w.String(rep.validation.c_str());
        w.Key("publication"); w.String(rep.publication.c_str());
        w.Key("licence"); w.String(rep.licence.c_str());
        w.Key("source"); w.String(rep.source.c_str());
        w.Key("accuracy"); w.String(rep.accuracy.c_str());
        w.Key("shown"); w.Bool(rep.now > .5f);
        w.EndObject();
      }
      w.EndArray();
    }
    w.Key("ms"); w.Double(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
    w.EndObject();
    return sb.GetString();
  }

  std::string status(const storm::Renderer &r, double fps, double p95) const {
    rapidjson::StringBuffer sb;
    rapidjson::Writer<rapidjson::StringBuffer> w(sb);
    const auto &s = r.splat_stats();
    w.StartObject();
    w.Key("schema"); w.String("finalverse.reality-status/1");
    w.Key("scene"); w.String(id.c_str());
    w.Key("title"); w.String(title.c_str());
    w.Key("lighting_volume"); w.String(base.lightingStatus.c_str());
    w.Key("mode"); w.String(mode.c_str());
    w.Key("frame"); w.String(frameId.c_str());
    w.Key("units"); w.String(units.c_str());
    w.Key("registration"); w.String(registration.c_str());
    w.Key("weather_preview"); w.String(weather.c_str());
    w.Key("wetness"); w.Double(wetness);
    w.Key("wet_surfaces"); w.Uint(wetSurfaces);
    w.Key("water_patches"); w.Uint(waterPatches);
    w.Key("preview_bodies"); w.StartArray();
    for (const auto &p : proxies) {
      if (p.motion.centres.empty()) continue;
      w.StartObject();
      w.Key("entity"); w.String(p.entity.c_str());
      w.Key("sample"); w.Uint(unsigned(p.motion.cursor));
      w.Key("yaw_radians"); w.Double(p.yaw);
      w.Key("samples"); w.Uint(unsigned(p.motion.centres.size()));
      w.Key("centre"); w.StartArray(); for (float c : p.c) w.Double(c); w.EndArray();
      w.EndObject();
    }
    w.EndArray();
    w.Key("load_ms"); w.Double(loadMs);
    w.Key("last_switch_ms"); w.Double(lastSwitchMs);
    w.Key("switching"); w.Bool(switching);
    w.Key("fps"); w.Double(fps);
    w.Key("frame_ms_p95"); w.Double(p95);
    w.Key("splats_resident"); w.Uint64(s.splats);
    w.Key("splats_drawn"); w.Uint64(s.drawn);
    w.Key("splat_gpu_bytes"); w.Uint64(s.gpu_bytes);
    w.Key("sort_ms"); w.Double(s.sort_ms);
    w.Key("stale_sort_frames"); w.Uint64(s.stale_sort_frames);
    w.Key("picks"); w.Uint64(picks);
    w.Key("representations"); w.StartArray();
    for (auto &rep : reps) {
      w.StartObject();
      w.Key("id"); w.String(rep.id.c_str());
      w.Key("type"); w.String(rep.type.c_str());
      w.Key("opacity"); w.Double(rep.now);
      w.Key("splats"); w.Uint64(rep.splats);
      if (rep.lod) {
        w.Key("in_range"); w.Bool(rep.inRange);
        w.Key("resident"); w.Bool(rep.cloud != 0);
        w.Key("loading"); w.Bool(rep.loading);
        w.Key("loads"); w.Uint64(rep.loads);
        w.Key("evictions"); w.Uint64(rep.evictions);
        w.Key("prefetched_before_needed"); w.Uint64(rep.staleUploads);
        w.Key("last_load_ms"); w.Double(rep.lastLoadMs);
        w.Key("last_upload_ms"); w.Double(rep.lastUploadMs);
      }
      w.EndObject();
    }
    w.EndArray();
    w.EndObject();
    return sb.GetString();
  }
};

}  // namespace living
