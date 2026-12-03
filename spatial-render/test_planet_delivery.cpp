// Copyright 2026 Finalverse contributors. SPDX-License-Identifier: LGPL-2.1-only
#include "planet_delivery.h"
#include <openssl/sha.h>
#include <fstream>
#include <iostream>
#include <functional>
#include <nlohmann/json.hpp>
using json = nlohmann::json;
namespace fs = std::filesystem;
static void check(bool b, const char* message) { if (!b) throw std::runtime_error(message); }
static std::string hash(const std::string& bytes) {
  unsigned char digest[32]; SHA256(reinterpret_cast<const unsigned char*>(bytes.data()), bytes.size(), digest);
  std::string out; for (unsigned char c : digest) { out += "0123456789abcdef"[c>>4]; out += "0123456789abcdef"[c&15]; } return out;
}
static void write(const fs::path& path, const std::string& bytes) { std::ofstream f(path); f << bytes; check(bool(f), "fixture write"); }
static living::PlanetDelivery parse(const json& input, const std::string& revision = {}, const std::string& principal = "alice") {
  auto raw = input.dump(); rapidjson::Document d; d.Parse(raw.c_str());
  return living::planetDelivery(d, revision, 1, principal);
}
int main(int argc, char** argv) {
 try {
  check(argc == 2, "fixture root argument"); const fs::path root = fs::absolute(argv[1]); fs::create_directories(root);
  json d = {{"delivery", {{"manifest", (root/"A.json").string()}, {"sha256", std::string(64,'a')}, {"cache", (root/"cache").string()}, {"principal", "alice"}}}};
  int passed = 0;
  auto denied = [&](const std::function<void()>& f) { bool fail = false; try { f(); } catch (...) { fail = true; } check(fail,"expected refusal"); ++passed; };
  rapidjson::Document eye; eye.Parse("[0,18000000.125,1]");
  check(living::planetaryEye(eye)[1]==18000000.125,"planetary eye keeps orbit range and double precision");++passed;
  eye.Parse("[0,30000000,1]");denied([&]{living::planetaryEye(eye);});
  check(parse(d).diskBudget == (5ull<<30),"bounded default cache"); ++passed;
  denied([&]{parse(d, {}, "mallory");}); denied([&]{parse(d, "unavailable");});
  auto bad=d;bad["delivery"]["sha256"]="invalid";denied([&]{parse(bad);});
  bad=d;bad["delivery"]["cache"]="relative";denied([&]{parse(bad);});
  bad=d;bad["delivery"]["concurrency"]=100;denied([&]{parse(bad);});
  bad=d;bad["delivery"]["disk_budget_bytes"]=0;denied([&]{parse(bad);});
  json entries=json::array(); std::string pins[2];
  for (int i=0;i<2;++i) {
    const std::string rev=i?"B":"A";
    json binding={{"world","00000000-0000-4000-8000-000000000001"},{"revision",rev},{"entity","00000000-0000-4000-8000-000000000002"},{"cell","webmercator/0/0/0"},{"dataset_version",rev},{"frame","EPSG:3857"},{"classification","fictional"},{"principal","alice"}};
    json manifest={{"schema","finalverse.planetary-delivery/1"},{"binding",binding},{"assets",json::array({{{"key","imagery/0/0/0.jpg"},{"sha256",hash(rev)},{"size",1},{"url","https://example.invalid/"+rev}}})}};
    const auto bytes=manifest.dump(); pins[i]=hash(bytes);write(root/(rev+".json"),bytes);
    entries.push_back({{"binding",binding},{"manifest",{{"path",rev+".json"},{"sha256",pins[i]}}},
      {"worldline",{{"authority","mutsea"},{"head_sha256",hash("fixture-head")},{"evidence_sha256",hash("fixture-evidence")}}},
      {"authorization",{{"authority","spatialdb-export"},{"scope","read-representation"},{"evidence_sha256",hash("fixture-access")}}},
      {"times",{{"observation",nullptr},{"dataset_publication",nullptr},{"valid_from",nullptr},{"valid_until",nullptr},{"worldline_commit",nullptr},{"simulation",nullptr}}}});
  }
  const auto cat=json({{"schema","finalverse.temporal-catalog/1"},{"entries",entries}}).dump();write(root/"catalog.json",cat);
  d["history"]={{"catalog",(root/"catalog.json").string()},{"catalog_sha256",hash(cat)},{"world","00000000-0000-4000-8000-000000000001"},{"revision","A"},{"entity","00000000-0000-4000-8000-000000000002"},{"cell","webmercator/0/0/0"},{"principal","alice"}};
  check(parse(d).sha256==pins[0],"default revision A");++passed;
  check(parse(d,"B").sha256==pins[1],"selected B");++passed;
  check(parse(d,"A").sha256==pins[0],"reopen pinned A");++passed;
  denied([&]{parse(d,"missing");});
  bad=d;bad["history"]["principal"]="mallory";denied([&]{parse(bad);});
  write(root/"A.json","corrupt");denied([&]{parse(d,"A");});
  check(parse(d,"B").sha256==pins[1],"B unaffected by corrupt A");++passed;
  std::cout << "PASS " << passed << " Viewer delivery and historical binding checks; synthetic fixtures only\n";
 } catch(const std::exception& e) { std::cerr<<e.what()<<'\n';return 1; }
}
