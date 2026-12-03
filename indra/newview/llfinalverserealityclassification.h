// Copyright 2026 Finalverse contributors. SPDX-License-Identifier: LGPL-2.1-only
#pragma once
#include <algorithm>
#include <cctype>
#include <string>
#include <utility>
#include <vector>

namespace finalverse::reality
{
struct Classification
{
    bool simulated = false, captured = false, substitute = false, mapped = false;
    const char* labelKey() const
    {
        return simulated ? "scene.simulated" : substitute ? "scene.substitute" : captured ? "captured" :
               mapped ? "scene.mapped" : "scene.unverified";
    }
};
inline Classification classify(bool scalarField, bool mappedBase,
                               const std::vector<std::pair<std::string, std::string>>& representations)
{
    Classification result;
    result.simulated = scalarField;
    result.mapped = mappedBase;
    for (const auto& [type, declared] : representations)
    {
        std::string reality = declared;
        std::transform(reality.begin(), reality.end(), reality.begin(), [](unsigned char c) { return std::tolower(c); });
        result.simulated |= reality == "simulated";
        if (type != "gaussian-splat" && type != "point-cloud") continue;
        // A splat is a representation format, not proof of a real-world capture.
        const bool substitute = reality.find("substitute") != std::string::npos;
        const bool captured = reality == "captured" || (substitute && reality.rfind("captured", 0) == 0);
        result.captured |= captured;
        result.substitute |= captured && substitute;
    }
    return result;
}
} // namespace finalverse::reality
