// Copyright 2026 Finalverse contributors. SPDX-License-Identifier: LGPL-2.1-only
#pragma once
#include "storm/planet/geodesy.h"
#include <algorithm>
#include <cmath>
namespace living {
// Geographic overview flight. Interpolates geographic longitude/latitude with a bounded altitude arc;
// not a great-circle route, ground traversal or terrain-clearance certification.
inline storm::planet::Vec3d geographicFlight(const storm::planet::LocalFrame& frame,
    const storm::planet::Vec3d& from, const storm::planet::Vec3d& to, double progress) {
  namespace sp=storm::planet;
  const auto a=sp::ecef_to_geodetic(frame.from_render(from));
  const auto b=sp::ecef_to_geodetic(frame.from_render(to));
  const double e=std::clamp(progress,0.0,1.0);
  const double delta=std::remainder(b.lon_deg-a.lon_deg,360.0);
  const double span=std::max(std::abs(delta),std::abs(b.lat_deg-a.lat_deg));
  const double arc=std::sin(3.14159265358979323846*e)*std::min(4000000.0,span*30000.0);
  const double h=std::exp(std::log(std::max(1.0,a.h))*(1-e)+std::log(std::max(1.0,b.h))*e)+arc;
  const double lon=std::remainder(a.lon_deg+delta*e,360.0);
  return frame.to_render(sp::geodetic_to_ecef({lon,a.lat_deg+(b.lat_deg-a.lat_deg)*e,h}));
}
}
