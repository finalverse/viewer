// Read-only headless check of the same delivery/history configuration consumed by the native renderer.
#include "planet_delivery.h"
#include <fstream>
#include <iostream>
#include <cmath>
int main(int argc,char**argv){
 try {
  if(argc<3||argc>4)throw std::runtime_error("Usage: fv-planet-preflight ABSOLUTE_SCENE TRUSTED_PRINCIPAL [REVISION]");
  std::filesystem::path path(argv[1]);
  living::deliveryNeed(path.is_absolute()&&std::filesystem::is_regular_file(std::filesystem::symlink_status(path)),"regular absolute scene required");
  const auto size=std::filesystem::file_size(path);living::deliveryNeed(size>0&&size<=(4u<<20),"scene bound");
  std::ifstream in(path);std::string bytes(size,'\0');in.read(bytes.data(),static_cast<std::streamsize>(size));living::deliveryNeed(bool(in),"scene read");
  rapidjson::Document d;d.Parse(bytes.data(),bytes.size());
  living::deliveryNeed(!d.HasParseError()&&d.IsObject()&&d.HasMember("planet")&&d["planet"].IsObject(),"planetary scene");
  living::deliveryNeed(living::deliveryText(d,"schema")=="finalverse.reality-scene/1","scene schema");
  if(d.HasMember("start") && d["start"].IsObject() && d["start"].HasMember("eye")) living::planetaryEye(d["start"]["eye"]);
  const auto& p=d["planet"];
  living::deliveryNeed(p.HasMember("anchor")&&p["anchor"].IsArray()&&p["anchor"].Size()==2&&p["anchor"][0].IsNumber()&&p["anchor"][1].IsNumber(),"anchor [lon,lat]");
  living::deliveryNeed(std::isfinite(p["anchor"][0].GetDouble())&&std::isfinite(p["anchor"][1].GetDouble())&&std::abs(p["anchor"][0].GetDouble())<=180&&std::abs(p["anchor"][1].GetDouble())<=85,"anchor range");
  if(p.HasMember("history")) {
   living::deliveryNeed(!d.HasMember("base"),"unbound historical base");
   for(const char* key:{"representations","proxies"})living::deliveryNeed(!d.HasMember(key)||(d[key].IsArray()&&d[key].Empty()),"unbound historical geometry");
  }
  auto selected=living::planetDelivery(p,argc==4?argv[3]:"",1,argv[2]);
  rapidjson::StringBuffer b;rapidjson::Writer<rapidjson::StringBuffer>w(b);w.StartObject();
  w.Key("schema");w.String("finalverse.viewer-planet-preflight/1");w.Key("configuration_valid");w.Bool(true);
  w.Key("manifest_sha256");w.String(selected.sha256.c_str());w.Key("revision");w.String(selected.revision.c_str());
  w.Key("native_verified");w.Bool(false);w.Key("note");w.String("Configuration and temporal resolution only; remote bytes, native rendering and visual acceptance require runtime evidence.");w.EndObject();
  std::cout<<b.GetString()<<'\n';
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
