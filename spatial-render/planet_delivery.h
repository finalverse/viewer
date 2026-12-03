// Copyright 2026 Finalverse contributors. SPDX-License-Identifier: LGPL-2.1-only
#pragma once
#include <finalverse/temporal.h>
#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <cstdint>
#include <array>
#include <cmath>

namespace living {
struct PlanetDelivery {
  std::string manifest, sha256, cache, principal, revision, resolution;
  uint64_t diskBudget = 5ull << 30;
  uint32_t concurrency = 2;
  bool loopback = false;
};
inline void deliveryNeed(bool b, const char* message) {
  if (!b) throw std::runtime_error(std::string("planet delivery: ") + message);
}
inline std::array<double,3> planetaryEye(const rapidjson::Value& eye) {
  deliveryNeed(eye.IsArray() && eye.Size()==3, "start.eye [x,y,z]");
  std::array<double,3> out{};
  for(rapidjson::SizeType i=0;i<3;++i) {
    deliveryNeed(eye[i].IsNumber() && std::isfinite(eye[i].GetDouble()) && std::abs(eye[i].GetDouble())<=2e7, "start.eye planetary range");
    out[i]=eye[i].GetDouble();
  }
  return out;
}
inline std::string deliveryText(const rapidjson::Value& v, const char* key, size_t max = 2048) {
  deliveryNeed(v.IsObject() && v.HasMember(key) && v[key].IsString(), key);
  const auto& x = v[key];
  std::string s(x.GetString(), x.GetStringLength());
  deliveryNeed(!s.empty() && s.size() <= max && s.find('\0') == std::string::npos, key);
  return s;
}
inline void deliveryHash(const std::string& s) {
  deliveryNeed(s.size() == 64 && s.find_first_not_of("0123456789abcdef") == std::string::npos, "lowercase SHA256 required");
}
inline PlanetDelivery planetDelivery(const rapidjson::Value& p, const std::string& revision,
                                    uint64_t generation, const std::string& trustedPrincipal) {
  PlanetDelivery out;
  if (!p.HasMember("delivery")) {
    deliveryNeed(!p.HasMember("history") && revision.empty(), "history requires delivery cache configuration");
    return out;
  }
  const auto& d = p["delivery"];
  out.cache = deliveryText(d, "cache");
  out.principal = deliveryText(d, "principal", 256);
  deliveryNeed(!trustedPrincipal.empty() && out.principal == trustedPrincipal, "principal must match trusted launcher principal");
  deliveryNeed(std::filesystem::path(out.cache).is_absolute(), "absolute cache path required");
  if (d.HasMember("disk_budget_bytes")) {
    deliveryNeed(d["disk_budget_bytes"].IsUint64(), "disk budget must be unsigned");
    out.diskBudget = d["disk_budget_bytes"].GetUint64();
    deliveryNeed(out.diskBudget >= (4ull << 20) && out.diskBudget <= (50ull << 30), "disk budget outside 4 MiB–50 GiB");
  }
  if (d.HasMember("concurrency")) {
    deliveryNeed(d["concurrency"].IsUint() && d["concurrency"].GetUint() >= 1 && d["concurrency"].GetUint() <= 4, "concurrency outside 1–4");
    out.concurrency = d["concurrency"].GetUint();
  }
  // Loopback is only available to explicitly opted-in fixture launches.
  if (d.HasMember("allow_loopback")) {
    deliveryNeed(d["allow_loopback"].IsBool(), "allow_loopback must be boolean");
    out.loopback = d["allow_loopback"].GetBool();
  }
  if (p.HasMember("history")) {
    const auto& h = p["history"];
    const auto principal = deliveryText(h, "principal", 256);
    deliveryNeed(principal == trustedPrincipal, "historical principal differs from trusted session");
    const auto catalog = deliveryText(h, "catalog"), hash = deliveryText(h, "catalog_sha256", 64);
    deliveryHash(hash);
    deliveryNeed(std::filesystem::path(catalog).is_absolute(), "absolute catalog path required");
    out.revision = revision.empty() ? deliveryText(h, "revision", 256) : revision;
    deliveryNeed(out.revision.size() <= 256 && out.revision.find('\0') == std::string::npos, "revision length");
    rapidjson::StringBuffer s;
    rapidjson::Writer<rapidjson::StringBuffer> w(s);
    w.StartObject();
    for (const char* key : {"world", "revision", "entity", "cell"}) {
      const auto value = std::string(key) == "revision" ? out.revision : deliveryText(h, key, 256);
      w.Key(key); w.String(value.data(), static_cast<rapidjson::SizeType>(value.size()));
    }
    w.EndObject();
    char error[1024]{};
    fv_temporal_catalog* raw = nullptr;
    deliveryNeed(fv_temporal_open(catalog.c_str(), hash.c_str(), principal.c_str(), &raw, error, sizeof(error)) == FV_TEMPORAL_OK, error);
    std::unique_ptr<fv_temporal_catalog, decltype(&fv_temporal_close)> handle(raw, fv_temporal_close);
    std::string result(4u << 20, '\0');
    deliveryNeed(fv_temporal_select(raw, s.GetString(), generation, result.data(), result.size(), error, sizeof(error)) == FV_TEMPORAL_OK, error);
    result.resize(std::char_traits<char>::length(result.c_str()));
    rapidjson::Document resolved;
    resolved.Parse(result.data(), result.size());
    deliveryNeed(!resolved.HasParseError() && resolved.IsObject() && resolved.HasMember("manifest"), "invalid temporal result");
    out.manifest = deliveryText(resolved["manifest"], "path");
    out.sha256 = deliveryText(resolved["manifest"], "sha256", 64);
    out.resolution = std::move(result);
  } else {
    deliveryNeed(revision.empty(), "no historical catalog; refusing revision substitution");
    out.manifest = deliveryText(d, "manifest");
    out.sha256 = deliveryText(d, "sha256", 64);
  }
  deliveryHash(out.sha256);
  deliveryNeed(std::filesystem::path(out.manifest).is_absolute(), "absolute manifest path required");
  return out;
}
} // namespace living
