// Geographic navigation invariants, independent of GPU/display availability.
#include "planet_navigation.h"
#include <iostream>
#include <stdexcept>
int main(){
 namespace sp=storm::planet;
 const auto frame=sp::LocalFrame::at({116.3969,39.93577,0});
 const sp::Geodetic routes[][2]={{{116.4,39.9,12000},{-73.57,45.5,1200}},{{179.5,0,5000},{-179.5,0,5000}},{{0,89.999,100},{180,89.999,100}},{{2.35,48.85,500},{7,46,20000}}};
 unsigned samples=0;
 for(const auto& route:routes){
  auto from=frame.to_render(sp::geodetic_to_ecef(route[0])),to=frame.to_render(sp::geodetic_to_ecef(route[1]));
  for(int i=0;i<=100;++i){auto pos=living::geographicFlight(frame,from,to,i/100.0);auto geo=sp::ecef_to_geodetic(frame.from_render(pos));
   if(!std::isfinite(geo.h)||geo.h<99.99||std::abs(geo.lat_deg)>90||std::abs(geo.lon_deg)>180)throw std::runtime_error("invalid flight");++samples;
  }
  if(sp::norm(sp::sub(living::geographicFlight(frame,from,to,0),from))>1e-5||sp::norm(sp::sub(living::geographicFlight(frame,from,to,1),to))>1e-5)throw std::runtime_error("flight endpoint drift");
 }
 auto a=frame.to_render(sp::geodetic_to_ecef({179.5,0,5000})),b=frame.to_render(sp::geodetic_to_ecef({-179.5,0,5000}));
 auto mid=sp::ecef_to_geodetic(frame.from_render(living::geographicFlight(frame,a,b,.5)));
 if(std::abs(std::abs(mid.lon_deg)-180)>1e-7)throw std::runtime_error("antimeridian long way");
 std::cout<<"PASS "<<samples<<" geographic flight samples, cross-city, antimeridian, polar and endpoint checks; no terrain clearance claim\n";
}
