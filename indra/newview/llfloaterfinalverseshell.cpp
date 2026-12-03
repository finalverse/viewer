// Copyright 2026 Finalverse contributors. SPDX-License-Identifier: LGPL-2.1-only
// FINALVERSE shell — Ω-XVIII Viewer Renaissance.
//
//   SpatialDB ─FVP domain 4 (libfinalverse_spatial)─► engine thread ─► model snapshot ─► shell UI
//   MutSea ─FVP domain 3 (libmutsea_replica)───────► engine thread (live residents, WorldLine)
//   engine ─context.json / scene-update.json─► Storm spatial renderer ─frame.ppm/json─► viewport
//   AI Spatial Navigator ◄─request.json / status.json─► engine (typed plans; execution stays here)
//
// The shell never mutates world state through navigation. The only writes to the world are
// the Ω-XVII.3 authorized moves (MutSea session protocol, agent token, Modify scope), offered
// in Create mode. Everything the UI shows about identity, frames, units, accuracy and
// provenance comes from the published contracts; demonstration content is labelled.
#include "llviewerprecompiledheaders.h"
#include "llfloaterfinalverseshell.h"

#include "finalverse/convergence.h"
#include "finalverse/spatial.h"
#include "mutsea/replica.h"
#include "../../spatial-render/frame_transport.h"  // Ω-XIX native Storm frame transport

#include "llfloaterreg.h"
#include "llfocusmgr.h"
#include "lldir.h"
#include "llfinalverseshelllayout.h"
#include "llfinalverserealityclassification.h"
#include "llfinalversehistorysession.h"
#include "llfontgl.h"
#include "llimage.h"
#include "llimagejpeg.h"
#include "lllineeditor.h"
#include "llnavigationbar.h"
#include "llpaneltopinfobar.h"
#include "llrender.h"
#include "llrootview.h"
#include "llrender2dutils.h"
#include "llstatusbar.h"
#include "lltoolbarview.h"
#include "llviewermenu.h"
#include "llviewertexture.h"
#include "llviewerwindow.h"
#include "llwindow.h"

#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <openssl/sha.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <map>
#include <mutex>
#include <set>
#include <regex>
#include <sstream>
#include <thread>
#include <vector>

namespace
{
using Clock = std::chrono::steady_clock;
namespace fs = std::filesystem;
namespace bj = boost::json;

// ====================================================================== design system v1
// Restrained, premium, legible: neutral ink surfaces, one accent family, semantic status
// colours, classification colours that are never decorative. Spacing on an 4 px grid.
struct Tokens
{
    LLColor4 bg{ .016f, .02f, .03f, 1.f };
    LLColor4 ink{ .95f, .97f, 1.f, 1.f }, ink2{ .70f, .75f, .83f, 1.f }, ink3{ .48f, .53f, .62f, 1.f };
    LLColor4 surface{ .05f, .06f, .085f, .82f }, surfaceHi{ .09f, .105f, .14f, .9f }, hairline{ 1.f, 1.f, 1.f, .07f };
    LLColor4 accent{ .42f, .64f, 1.f, 1.f }, accentSoft{ .42f, .64f, 1.f, .16f }, violet{ .67f, .52f, 1.f, 1.f };
    LLColor4 live{ .26f, .86f, .58f, 1.f }, warn{ 1.f, .74f, .3f, 1.f }, bad{ 1.f, .42f, .42f, 1.f };
    LLColor4 authentic{ .3f, .82f, .62f, 1.f }, derived{ .45f, .7f, 1.f, 1.f }, demo{ 1.f, .69f, .32f, 1.f };
    LLColor4 focus{ .55f, .78f, 1.f, 1.f };
};
const Tokens T;
LLColor4 alpha(LLColor4 c, float a) { c.mV[3] = a; return c; }
LLColor4 mix(const LLColor4& a, const LLColor4& b, float t)
{
    return { a.mV[0] + (b.mV[0] - a.mV[0]) * t, a.mV[1] + (b.mV[1] - a.mV[1]) * t, a.mV[2] + (b.mV[2] - a.mV[2]) * t, a.mV[3] + (b.mV[3] - a.mV[3]) * t };
}

int gScale = 1;  // text scale: 0 compact, 1 normal, 2 large
LLFontGL* font(int size, bool bold = false)
{
    size = llclamp(size + gScale - 1, 0, 3);
    if (size >= 3) return LLFontGL::getFontSansSerifHuge();
    if (size == 2) return LLFontGL::getFontSansSerifBig();
    if (size == 1) return bold ? LLFontGL::getFontSansSerifBold() : LLFontGL::getFontSansSerif();
    return bold ? LLFontGL::getFontSansSerifSmallBold() : LLFontGL::getFontSansSerifSmall();
}
S32 text(const std::string& s, S32 x, S32 y, const LLColor4& c, int size = 1, bool bold = false, LLFontGL::HAlign h = LLFontGL::LEFT, S32 maxPixels = S32_MAX)
{
    F32 right = 0;
    font(size, bold)->renderUTF8(s, 0, (F32)x, (F32)y, c, h, LLFontGL::BASELINE, bold ? LLFontGL::BOLD : LLFontGL::NORMAL, LLFontGL::NO_SHADOW, S32_MAX, maxPixels, &right, true);
    return (S32)right;
}
S32 width(const std::string& s, int size = 1, bool bold = false) { return font(size, bold)->getWidth(s); }
S32 lineHeight(int size) { return (S32)font(size)->getLineHeight() + 4; }
std::string clip(const std::string& s, S32 maxW, int size, bool bold = false)
{
    if (maxW <= 0 || s.empty()) return {};
    if (width(s, size, bold) <= maxW) return s;
    auto clusters = finalverse::shell::textClusters(s);
    std::string out = s;
    while (!clusters.empty() && width(out + "…", size, bold) > maxW)
    {
        out.resize(out.size() - clusters.back().size());
        clusters.pop_back();
    }
    return width("…", size, bold) <= maxW ? out + "…" : std::string();
}
S32 wrapped(const std::string& s, S32 x, S32 y, S32 maxWidth, const LLColor4& c, int size, S32 maxLines)
{
    const auto lines = finalverse::shell::wrap(s, maxWidth, [=](const std::string& value) { return width(value, size); });
    for (S32 i = 0; i < std::min<S32>(maxLines, lines.size()); ++i)
    {
        const bool omitted = i + 1 == maxLines && (size_t)maxLines < lines.size();
        text(clip(lines[i] + (omitted ? "…" : ""), maxWidth, size), x, y, c, size);
        y -= lineHeight(size);
    }
    return y;
}

void quarter(F32 cx, F32 cy, F32 r, F32 a0, const LLColor4& c)
{
    gGL.color4fv(c.mV);
    gGL.begin(LLRender::TRIANGLES);
    for (int i = 0; i < 8; ++i)
    {
        const F32 t0 = a0 + F_PI_BY_TWO * i / 8, t1 = a0 + F_PI_BY_TWO * (i + 1) / 8;
        gGL.vertex2f(cx, cy);
        gGL.vertex2f(cx + r * cosf(t0), cy + r * sinf(t0));
        gGL.vertex2f(cx + r * cosf(t1), cy + r * sinf(t1));
    }
    gGL.end();
}
void roundRect(S32 l, S32 t, S32 r, S32 b, F32 radius, const LLColor4& c)
{
    if (r <= l || t <= b) return;
    const S32 rr = (S32)llmin(radius, (F32)(r - l) * .5f, (F32)(t - b) * .5f);
    gGL.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    gl_rect_2d(l, t - rr, r, b + rr, c, true);
    gl_rect_2d(l + rr, t, r - rr, t - rr, c, true);
    gl_rect_2d(l + rr, b + rr, r - rr, b, c, true);
    quarter((F32)(r - rr), (F32)(t - rr), (F32)rr, 0.f, c);
    quarter((F32)(l + rr), (F32)(t - rr), (F32)rr, F_PI_BY_TWO, c);
    quarter((F32)(l + rr), (F32)(b + rr), (F32)rr, F_PI, c);
    quarter((F32)(r - rr), (F32)(b + rr), (F32)rr, F_PI + F_PI_BY_TWO, c);
}
void panel(S32 l, S32 t, S32 r, S32 b, F32 radius = 14.f, bool hi = false)
{
    roundRect(l - 1, t + 1, r + 1, b - 1, radius + 1, T.hairline);
    roundRect(l, t, r, b, radius, hi ? T.surfaceHi : T.surface);
}
void focusRing(const LLRect& rc, F32 radius = 10.f)
{
    roundRect(rc.mLeft - 3, rc.mTop + 3, rc.mRight + 3, rc.mBottom - 3, radius + 3, alpha(T.focus, .9f));
    roundRect(rc.mLeft - 1, rc.mTop + 1, rc.mRight + 1, rc.mBottom - 1, radius + 1, T.bg);
}
void dot(F32 x, F32 y, F32 r, const LLColor4& c)
{
    gGL.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    gGL.color4fv(c.mV);
    gl_circle_2d(x, y, r, 24, true);
}
void line(F32 x0, F32 y0, F32 x1, F32 y1, const LLColor4& c, F32 w = 1.6f)
{
    // Thick anti-aliased-looking line as a thin quad.
    const F32 dx = x1 - x0, dy = y1 - y0, len = sqrtf(dx * dx + dy * dy);
    if (len <= 0) return;
    const F32 nx = -dy / len * w * .5f, ny = dx / len * w * .5f;
    gGL.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    gGL.color4fv(c.mV);
    gGL.begin(LLRender::TRIANGLES);
    gGL.vertex2f(x0 + nx, y0 + ny); gGL.vertex2f(x1 + nx, y1 + ny); gGL.vertex2f(x1 - nx, y1 - ny);
    gGL.vertex2f(x0 + nx, y0 + ny); gGL.vertex2f(x1 - nx, y1 - ny); gGL.vertex2f(x0 - nx, y0 - ny);
    gGL.end();
}
void ring(F32 x, F32 y, F32 r, const LLColor4& c, F32 w = 1.6f)
{
    for (int i = 0; i < 28; ++i)
    {
        const F32 a0 = F_TWO_PI * i / 28, a1 = F_TWO_PI * (i + 1) / 28;
        line(x + r * cosf(a0), y + r * sinf(a0), x + r * cosf(a1), y + r * sinf(a1), c, w);
    }
}

// Vector icons (16 px nominal, centred at x,y).
enum class Icon { Back, Forward, Home, Spark, Compass, Plus, Ruler, Code, Layers, Info, Chevron, Search, Cube, Live };
void icon(Icon k, F32 x, F32 y, const LLColor4& c, F32 s = 1.f)
{
    const F32 u = 7.f * s;
    switch (k)
    {
        case Icon::Back: line(x + u * .6f, y, x - u * .7f, y, c); line(x - u * .7f, y, x - u * .1f, y + u * .6f, c); line(x - u * .7f, y, x - u * .1f, y - u * .6f, c); break;
        case Icon::Forward: line(x - u * .6f, y, x + u * .7f, y, c); line(x + u * .7f, y, x + u * .1f, y + u * .6f, c); line(x + u * .7f, y, x + u * .1f, y - u * .6f, c); break;
        case Icon::Home: line(x - u, y, x, y + u, c); line(x, y + u, x + u, y, c); line(x - u * .7f, y - u * .1f, x - u * .7f, y - u, c); line(x + u * .7f, y - u * .1f, x + u * .7f, y - u, c); line(x - u * .7f, y - u, x + u * .7f, y - u, c); break;
        case Icon::Spark: line(x, y - u, x, y + u, c, 2.f); line(x - u, y, x + u, y, c, 2.f); line(x - u * .45f, y - u * .45f, x + u * .45f, y + u * .45f, c, 1.2f); line(x - u * .45f, y + u * .45f, x + u * .45f, y - u * .45f, c, 1.2f); break;
        case Icon::Compass: ring(x, y, u, c); line(x - u * .35f, y - u * .35f, x + u * .5f, y + u * .5f, c, 2.2f); dot(x, y, 1.6f * s, c); break;
        case Icon::Plus: line(x - u, y, x + u, y, c, 2.f); line(x, y - u, x, y + u, c, 2.f); break;
        case Icon::Ruler: line(x - u, y - u * .5f, x + u, y + u * .5f, c, 2.f); for (int i = -2; i <= 2; ++i) line(x + i * u * .38f, y + i * u * .19f, x + i * u * .38f - u * .2f, y + i * u * .19f + u * .4f, c, 1.2f); break;
        case Icon::Code: line(x - u * .3f, y + u * .7f, x - u, y, c); line(x - u, y, x - u * .3f, y - u * .7f, c); line(x + u * .3f, y + u * .7f, x + u, y, c); line(x + u, y, x + u * .3f, y - u * .7f, c); break;
        case Icon::Layers: line(x - u, y + u * .2f, x, y + u * .7f, c); line(x, y + u * .7f, x + u, y + u * .2f, c); line(x - u, y + u * .2f, x, y - u * .3f, c); line(x, y - u * .3f, x + u, y + u * .2f, c); line(x - u, y - u * .3f, x, y - u * .8f, c); line(x, y - u * .8f, x + u, y - u * .3f, c); break;
        case Icon::Info: ring(x, y, u, c); line(x, y - u * .5f, x, y + u * .15f, c, 2.f); dot(x, y + u * .5f, 1.4f * s, c); break;
        case Icon::Chevron: line(x - u * .3f, y + u * .6f, x + u * .3f, y, c); line(x + u * .3f, y, x - u * .3f, y - u * .6f, c); break;
        case Icon::Search: ring(x - u * .2f, y + u * .2f, u * .6f, c); line(x + u * .25f, y - u * .25f, x + u * .8f, y - u * .8f, c, 2.f); break;
        case Icon::Cube: line(x - u * .8f, y + u * .4f, x, y + u * .8f, c); line(x, y + u * .8f, x + u * .8f, y + u * .4f, c); line(x + u * .8f, y + u * .4f, x, y, c); line(x, y, x - u * .8f, y + u * .4f, c);
            line(x - u * .8f, y + u * .4f, x - u * .8f, y - u * .5f, c); line(x + u * .8f, y + u * .4f, x + u * .8f, y - u * .5f, c); line(x, y, x, y - u * .9f, c); line(x - u * .8f, y - u * .5f, x, y - u * .9f, c); line(x, y - u * .9f, x + u * .8f, y - u * .5f, c); break;
        case Icon::Live: dot(x, y, u * .45f, c); ring(x, y, u * .9f, alpha(c, .5f), 1.2f); break;
    }
}
void brandMark(F32 x, F32 y, F32 s, F32 t)
{
    // ◈ — nested diamonds: the brand mark of FINALVERSE.
    auto diamond = [&](F32 r, const LLColor4& c) {
        gGL.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        gGL.color4fv(c.mV);
        gGL.begin(LLRender::TRIANGLES);
        gGL.vertex2f(x, y + r); gGL.vertex2f(x - r, y); gGL.vertex2f(x + r, y);
        gGL.vertex2f(x - r, y); gGL.vertex2f(x, y - r); gGL.vertex2f(x + r, y);
        gGL.end();
    };
    diamond(11 * s, mix(T.accent, T.violet, .5f + .5f * sinf(t * .6f)));
    diamond(7.5f * s, T.bg);
    diamond(4 * s, T.ink);
}

// ====================================================================== small utilities
std::string hexOf(const uint8_t* p, size_t n)
{
    static const char* d = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; ++i) s += d[p[i] >> 4], s += d[p[i] & 15];
    return s;
}
std::string pctl(std::vector<double> xs, int p)
{
    if (xs.empty()) return "-";
    std::sort(xs.begin(), xs.end());
    std::ostringstream o;
    o << std::fixed << std::setprecision(2) << xs[std::min(xs.size() - 1, size_t(std::lround(p / 100.0 * double(xs.size() - 1))))];
    return o.str();
}

std::string sha256(const std::string& bytes)
{
    uint8_t h[32];
    SHA256(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), h);
    return hexOf(h, 32);
}
std::string uuidText(const uint8_t* p) { LLUUID id; std::memcpy(id.mData, p, 16); return id.asString(); }
bool parseUuid(const std::string& s, uint8_t out[16]) { if (!LLUUID::validate(s)) return false; LLUUID id(s); std::memcpy(out, id.mData, 16); return true; }
std::string readSmall(const fs::path& p, size_t bound)
{
    std::ifstream in(p, std::ios::binary | std::ios::ate);
    if (!in.good()) return {};
    auto size = in.tellg();
    if (size <= 0 || (size_t)size > bound) return {};
    std::string s((size_t)size, '\0');
    in.seekg(0);
    in.read(s.data(), size);
    return in.good() ? s : std::string();
}
bool writePrivate(const fs::path& p, const std::string& bytes)
{
    try
    {
        auto tmp = p;
        tmp += ".part";
        { std::ofstream out(tmp, std::ios::binary | std::ios::trunc); out << bytes; if (!out.good()) return false; }
        fs::permissions(tmp, fs::perms::owner_read | fs::perms::owner_write);
        fs::rename(tmp, p);
        return true;
    }
    catch (const std::exception&) { return false; }
}
bool privateDir(const std::string& d)
{
    try
    {
        fs::path p(d);
        return !d.empty() && p.is_absolute() && fs::is_directory(fs::symlink_status(p)) &&
               (fs::status(p).permissions() & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none;
    }
    catch (const std::exception&) { return false; }
}
std::string str(const bj::value* v, const std::string& fallback = {}) { return v && v->is_string() ? std::string(v->as_string()) : fallback; }
std::string str(const bj::object& o, const char* k, const std::string& fallback = {}) { return str(o.if_contains(k), fallback); }
double num(const bj::value& v) { return v.is_double() ? v.as_double() : v.is_int64() ? (double)v.as_int64() : v.is_uint64() ? (double)v.as_uint64() : 0.0; }
// Ω-XXVI interface strings, prepared for localisation (English, Simplified Chinese).
// FINALVERSE_LANG=zh (or zh-Hans) selects Chinese; any key without a translation shows English.
std::string L(const std::string& key)
{
    static const bool zh = [] { const char* l = std::getenv("FINALVERSE_LANG"); return l && std::string(l).rfind("zh", 0) == 0; }();
    static const bj::object table = [] {
        try {
            const auto bytes = readSmall(gDirUtilp->getExpandedFilename(LL_PATH_APP_SETTINGS, "finalverse_strings.json"), 128 * 1024);
            return bj::parse(bytes).as_object();
        } catch (const std::exception& e) {
            LL_WARNS("FinalverseShell") << "Cannot load interface strings: " << e.what() << LL_ENDL;
            return bj::object{};
        }
    }();
    const auto* locale = table.if_contains(zh ? "zh-Hans" : "en");
    if (locale && locale->is_object())
        if (const auto* value = locale->as_object().if_contains(key); value && value->is_string()) return std::string(value->as_string());
    const auto* english = table.if_contains("en");
    if (english && english->is_object())
        if (const auto* value = english->as_object().if_contains(key); value && value->is_string()) return std::string(value->as_string());
    return key;
}
std::string fmt(double v, int digits)
{
    std::ostringstream s;
    s << std::fixed << std::setprecision(digits) << v;
    return s.str();
}
std::string ago(double seconds)
{
    if (seconds < 1.5) return "just now";
    if (seconds < 60) return std::to_string((int)seconds) + " s ago";
    return std::to_string((int)(seconds / 60)) + " min ago";
}
LLColor4 classColour(const std::string& c, bool demo)
{
    if (demo) return T.demo;
    if (c == "verified") return T.authentic;
    if (c == "derived") return T.derived;
    return T.ink3;
}
std::string classLabel(const std::string& c, bool demo)
{
    if (demo) return "DEMONSTRATION";
    if (c == "verified") return "AUTHENTIC";
    if (c == "derived") return "DERIVED FROM AUTHENTIC DATA";
    if (c == "inferred") return "INFERRED";
    return c;
}
std::string kindTitle(const std::string& k)
{
    static const std::map<std::string, std::string> m{ { "planet", "Planet" }, { "city", "City" }, { "facility", "Facility" }, { "building", "Building" },
                                                        { "area", "Production area" }, { "machine", "Machine" }, { "component", "Component" },
                                                        { "material", "Material" }, { "resident", "AI resident" } };
    auto it = m.find(k);
    return it == m.end() ? k : it->second;
}

// ====================================================================== model
struct Child { std::string entity, label, kind, classification; bool demo = false, live = false; };
struct Property { std::string name, unit, method, classification; double value = 0; };
struct RepInfo { std::string id, kind, frame, units, label, scene; bool authorized = false; std::vector<std::string> caps; std::vector<Property> props; };
struct Crumb { std::string entity, label, kind; };
struct FrameLink { std::string id, cls, units, accuracy, transform, provenance; };
struct Context
{
    std::string entity, label, kind, domain, classification, description, transition, reason, frame, repId, repKind, repLabel, scene, sceneTitle;
    bool demo = false, live = false;
    std::vector<Crumb> path;
    std::vector<Child> children;
    std::vector<RepInfo> reps;
    std::vector<std::string> warnings;
    std::vector<FrameLink> frames;  // chain from the context frame to the root
    std::map<std::string, std::vector<std::string>> selectable;  // entity -> asset digests in this scene
    std::vector<std::string> sources;
    double focus[6]{};
    uint64_t edition = 0;
};
struct Resident { std::string id, asset, name; double region[3]{}, displayed[3]{}; bool registered = false; uint64_t revision = 0; };
struct Event { uint64_t seq = 0, revision = 0; std::string action, kind, entity; };
struct Frame
{
    std::vector<uint8_t> rgb;  // pixels, top row first, as delivered by Storm (RGB for the file path, RGBA native)
    int width = 1280, height = 720, comps = 3;
    uint64_t number = 0, triangles = 0, controlSeq = 0, sourceRevision = 0, sequence = 0;
    uint64_t renderStartNs = 0, producedNs = 0, acquiredNs = 0;
    std::string context, units, frameId, transition, transport = "file";
    bool settled = false;
    double captureMs = 0, switchMs = 0;
};
struct AiCard
{
    std::string id, stage, query, title, message, policy, model;
    std::vector<std::string> plan, route, routeLabels, missing;
    double planSeconds = 0;
    size_t executing = 0;
    // Ω-XIX grounded answers: catalog facts with their classification, kept apart from general background.
    std::string answer, general, subject;
    std::vector<std::pair<std::string, std::string>> facts;  // (classification, text)
    // Ω-XXI Navigator 2.0: one typed operation per request, its intent and authority boundary,
    // the typed Viewer actions it carried and follow-up offers (label, request).
    bool v2 = false;
    std::string operation, intent, authority;
    std::vector<std::string> actions;
    std::vector<std::pair<std::string, std::string>> offers;
};
bool hasAnalysisResult(const AiCard& card)
{
    return card.stage == "done" && !card.answer.empty() &&
           (card.operation == "InspectThermalResult" || card.operation == "InspectMappedFootprint" ||
            card.operation == "InspectBuildingMassing" || card.operation == "PreviewPlantedRoof");
}

struct Model
{
    // Ω-XXVI photographic reality context (finalverse.reality-scene/1 through Storm's native splat pass)
    struct Reality
    {
        bool active = false;
        std::string fieldLegend;
        finalverse::reality::Classification classification;
        std::map<std::string, std::string> representationEntities;
        std::string scene, title, mode = "auto", frame, units, registration, chips, note;
        std::vector<std::string> modes{ "auto", "photographic", "procedural", "engineering", "evidence" };
        double eye[3]{}, yaw = 0, pitch = 0, fov = 60;
        struct Pick
        {
            bool valid = false;
            std::string label, cls, state, entity, surface;
            double confidence = 0, distance = 0, pos[3]{};
            std::vector<std::pair<std::string, std::string>> rows;
            std::vector<std::pair<std::string, std::string>> reps;  // label, state
        } pick;
        bool measuring = false;
        int measurePoints = 0;
        double measureA[3]{}, measureB[3]{}, measureDist = -1;
        double fps = 0, p95 = 0, sortMs = 0, switchMs = 0, loadMs = 0;
        uint64_t splatsDrawn = 0, splatsResident = 0, staleSort = 0;
        std::string walkNote, photos;
        // Ω-XXVII Living Earth: the scene's anchor on the planetary terrain
        bool planet = false, planetFar = false, contentShown = true, flying = false;
        double lon = 0, lat = 0, aboveM = 0, planetFps = 0;
        int revision = 0;                // Ω-XXVII: bumped when the scene description was recompiled (semantic decisions)
        double flightS = 0;              // one-shot: the next pose write asks the renderer for a flight of this length
        std::string planetLabel, attribution, historyRevision, historyStatus, historyCatalogPin, streamStatus;
        std::vector<std::string> historyRevisions;
        bool geodetic = false;
        double destination[3]{};
        uint32_t planetDeepest = 0, planetResident = 0;
    } reality;
    // Ω-XXII street level (GeoGenesis districts): walking, picked building evidence, nearby refinement
    struct GeoPick { std::string id; std::vector<std::pair<std::string, std::string>> rows; std::string status; };
    GeoPick geoPick;
    bool walking = false;
    // Ω-XXIII representation level (V3 procedural draft vs mapped massing) and time of day
    std::string reprLevel, reprLabel, reprStatus, timeOfDay = "day";
    bool reprAvailable = false;
    size_t geoBuildings = 0;
    std::string walkNote;
    // spatial service
    bool spatialUp = false;
    // Ω-XXVII connectivity truth: was a spatial service configured at all (FINALVERSE_SPATIAL_ENDPOINT), when did
    // it last answer / first fail, and is the world on screen a local draft or a cached captured scene.
    bool spatialConfigured = false, localDraft = false;
    double spatialDownForS = 0;
    uint64_t spatialReconnects = 0;
    std::string spatialError, server, scopes;
    uint64_t edition = 0, calls = 0;
    double lastCallMs = 0, navigateMs = 0, resolveMs = 0;
    std::deque<double> latencies;
    // navigation
    Context ctx;
    bool navigating = false;
    std::string navTarget, navStage;
    uint64_t controlSeq = 0;
    std::string presentation = "realistic";  // Ω-XIX engineering presentation preset (display only)
    std::vector<std::string> history, historyEntities;
    size_t historyCursor = 0;
    // Ω-XIX command palette: entity search results (scope-filtered by the spatial service).
    struct Found { std::string entity, label, kind, domain; };
    std::string searchQuery;
    std::vector<Found> found;
    std::string selected, selectedLabel;
    // live world
    bool liveConfigured = false;
    ms_replica_status live{};
    std::vector<Resident> residents;
    std::deque<Event> events;
    std::string registrationLabel;
    // renderer
    std::shared_ptr<const Frame> frame;
    // Ω-XIX creation (AI World Director draft + user-approved publication)
    struct CreationObject { std::string id, label, asset, material, sha; double x = 0, y = 0, rot = 0; };
    struct Creation
    {
        std::string stage, message, request, draftId, name, summary, model, zone, pubStage, pubMessage, receipt, selected;
        uint64_t revision = 0;
        bool valid = false, published = false, previewActive = false;
        std::vector<std::string> findings, edits, pubSteps, checks;
        std::vector<CreationObject> objects;
        double seconds = 0, planSeconds = 0;
        size_t histCursor = 0, histSize = 0;
        std::map<std::string, std::vector<std::string>> materials;  // asset -> offered materials
    } creation;
    // Ω-XX universal contexts: native (non-FWD) context, visual style, Genesis, journey history
    std::string style;                       // "" = the renderer's default (cinematic)
    std::string nativeKind, nativeLabel;     // astronomical | scientific | abstract
    std::string nativeModel;                 // scientific model id
    double nativeDistanceKm = 0, simEpoch = 0, simScale = 0;
    Clock::time_point nativeSince = Clock::now();
    struct Genesis
    {
        bool active = false;
        std::string stage, phase, title, world, reality, model, error, requestId, style;
        double progress = 0, elapsed = 0, modelSeconds = 0;
        uint64_t applied = 0, refused = 0, triangles = 0, objects = 0, queued = 0;
        double frameP50 = 0, frameP95 = 0;
        std::map<std::string, int> resident;
        std::map<std::string, std::string> fieldSources;
        std::string summary, refined;
        // Ω-XXI Genesis 2.0: quality levels G0..G4 (id, label, state, seconds), versions, publication
        struct Stage { std::string id, label, state; double seconds = 0; };
        std::vector<Stage> stages;
        std::string quality, versionLabel, pubStage, pubMessage, pubReceipt;
        int versions = 0;
    } genesis;
    std::vector<std::string> journey;        // Ω-XX navigation history across all contexts
    // Ω-XXI: sun set by the AI Art Director (presentation only), publication request counter,
    // Genesis anchors (named camera poses published by Genesis, e.g. the laboratory interior)
    bool sunSet = false;
    double sunElevation = 0, sunAzimuth = 0;
    uint64_t publishRequests = 0;
    std::map<std::string, std::array<double, 5>> genesisAnchors;  // name -> x, y(north), z, yaw, distance
    // AI + actions
    AiCard ai;
    std::string actionNote;
    std::deque<std::pair<std::string, Clock::time_point>> toasts;
};

// ====================================================================== engine
struct Engine
{
    // configuration
    std::string spatialHost = "127.0.0.1", tokenFile, frames, navigatorDir, livingDir, startEntity, casMapFile;
    std::string creationDir, publisherDir, creationRequestId, publishRequestId;  // Ω-XIX creation channels
    Clock::time_point creationStarted = Clock::now();
    bj::object creationPreview;
    uint16_t spatialPort = 7871;
    Clock::time_point spatialDownSince{};
    bool everConnected = false;
    bool reducedMotion = false;
    struct Cas { std::string fwdDir, fwdFile, objects; };
    std::map<std::string, Cas> cas;
    std::map<std::string, std::string> fwdBySha;  // world-definition digest -> path

    fv_spatial_client* client = nullptr;
    fv_spatial_history* history = nullptr;
    // live world (Ω-XVII.3)
    std::string world, region, sessionHost, replicationHost, observer, definition;
    uint16_t sessionPort = 0, replicationPort = 0;
    std::map<std::string, std::string> tokens;
    std::set<std::string> boundBodies;
    fv_wc_registration* registration = nullptr;
    uint64_t registrationRevision = 0;
    ms_replica* replica = nullptr;
    uint64_t lastSceneRevision = 0;
    bool wroteScene = false;

    std::thread thread;
    std::atomic<bool> stop{ false };
    std::mutex m;
    std::deque<std::function<void()>> jobs;
    std::shared_ptr<const Model> snapshot;
    Model model;  // engine-owned; published as snapshot
    std::shared_ptr<const Frame> frame;
    fs::file_time_type frameTime{};
    std::string aiRequestId;
    Clock::time_point aiStarted;
    std::vector<std::thread> actions;

    ~Engine()
    {
        stop = true;
        if (thread.joinable()) thread.join();
        for (auto& t : actions) if (t.joinable()) t.join();
        if (replica) ms_replica_stop(replica);
        if (registration) fv_wc_registration_close(registration);
        if (client) fv_spatial_close(client);
        if (history) fv_spatial_history_destroy(history);
    }

    void post(std::function<void()> f) { std::lock_guard g(m); if (jobs.size() < 64) jobs.push_back(std::move(f)); }
    void toast(const std::string& s) { model.toasts.emplace_back(s, Clock::now()); while (model.toasts.size() > 4) model.toasts.pop_front(); }

    void configure()
    {
        auto env = [](const char* k) { const char* v = std::getenv(k); return v ? std::string(v) : std::string(); };
        if (auto h = env("FINALVERSE_SPATIAL_ENDPOINT"); !h.empty())
        {
            model.spatialConfigured = true;
            auto c = h.rfind(':');
            spatialHost = h.substr(0, c);
            spatialPort = (uint16_t)std::atoi(h.substr(c + 1).c_str());
        }
        tokenFile = env("FINALVERSE_SPATIAL_TOKEN_FILE");
        frames = env("FINALVERSE_STORM_FRAMES");
        navigatorDir = env("FINALVERSE_NAVIGATOR_DIR");
        navigator2 = env("FINALVERSE_NAVIGATOR_VERSION") == "2";
        creationDir = env("FINALVERSE_CREATION_DIR");
        publisherDir = env("FINALVERSE_PUBLISHER_DIR");
        livingDir = env("FINALVERSE_WORLD_INTERACTION_DIR");
        startEntity = env("FINALVERSE_START_ENTITY");
        casMapFile = env("FINALVERSE_CAS_MAP");
        definition = env("FINALVERSE_STORM_DEFINITION_SHA256");
        reducedMotion = env("FINALVERSE_REDUCED_MOTION") == "1";
        genesisDir = env("FINALVERSE_GENESIS_DIR");
        genesisProgress = env("FINALVERSE_GENESIS_PROGRESS");
        graphFile = env("FINALVERSE_CIVILIZATION_GRAPH");
        localSiteFwd = env("FINALVERSE_LOCAL_SITE_FWD");
        localSiteCas = env("FINALVERSE_LOCAL_SITE_CAS");
        if (!localSiteFwd.empty() && startEntity.empty()) startEntity = "local-site";
        model.localDraft = !localSiteFwd.empty();
        try
        {
            auto j = bj::parse(readSmall(casMapFile, 65536)).as_object();
            for (auto& [k, v] : j)
            {
                auto& o = v.as_object();
                Cas c{ str(o, "fwd_dir"), str(o, "fwd_file"), str(o, "objects") };
                cas[std::string(k)] = c;
                if (!c.fwdFile.empty()) fwdBySha[sha256(readSmall(c.fwdFile, 1 << 20))] = c.fwdFile;
                if (!c.fwdDir.empty())
                    for (auto& e : fs::directory_iterator(c.fwdDir))
                        if (e.is_regular_file() && e.path().extension() == ".json") fwdBySha[sha256(readSmall(e.path(), 1 << 20))] = e.path().string();
            }
        }
        catch (const std::exception& e) { LL_WARNS("FinalverseShell") << "CAS map unreadable: " << e.what() << LL_ENDL; }
        history = fv_spatial_history_create(64);
        startLive();
    }

    // ------------------------------------------------------------------ FVP domain 4
    bool connect()
    {
        if (client) return true;
        std::string token = readSmall(tokenFile, 1024);
        while (!token.empty() && (token.back() == '\n' || token.back() == '\r')) token.pop_back();
        char err[512] = {};
        const auto s = fv_spatial_connect(spatialHost.c_str(), spatialPort, token.c_str(), "FINALVERSE Viewer", 4000, &client, err, sizeof err);
        if (s != FV_SPATIAL_OK)
        {
            if (model.spatialUp || model.spatialError.empty())
                LL_INFOS("FinalverseShell") << "spatial service unavailable: " << fv_spatial_status_text(s) << " " << err << LL_ENDL;
            model.spatialUp = false;
            model.spatialError = std::string(fv_spatial_status_text(s)) + ": " + err;
            if (spatialDownSince == Clock::time_point{}) spatialDownSince = Clock::now();
            model.spatialDownForS = std::chrono::duration<double>(Clock::now() - spatialDownSince).count();
            client = nullptr;
            return false;
        }
        try
        {
            auto w = bj::parse(fv_spatial_welcome(client)).as_object();
            model.server = str(w, "server");
            model.edition = w.at("catalog_edition").to_number<uint64_t>();
            std::string sc;
            for (auto& s2 : w.at("scopes").as_array()) sc += (sc.empty() ? "" : " · ") + std::string(s2.as_string());
            model.scopes = sc.empty() ? "public" : sc;
        }
        catch (const std::exception&) {}
        if (spatialDownSince != Clock::time_point{} || everConnected) model.spatialReconnects += everConnected ? 1 : 0;
        everConnected = true;
        spatialDownSince = {};
        model.spatialDownForS = 0;
        model.spatialUp = true;
        model.spatialError.clear();
        LL_INFOS("FinalverseShell") << "spatial service " << spatialHost << ":" << spatialPort << " " << model.server << " edition " << model.edition << LL_ENDL;
        return true;
    }
    // Returns status; body (response or refusal body) in out. A request that meets a closed session
    // (e.g. the spatial service restarted) is retried once on a fresh session (Ω-XIX recovery).
    fv_spatial_status call(const char* op, const bj::object& req, bj::object& out, std::string& why)
    {
        auto s = callOnce(op, req, out, why);
        if (s == FV_SPATIAL_TRANSPORT || s == FV_SPATIAL_PROTOCOL)
        {
            out = {};
            s = callOnce(op, req, out, why);
            if (s == FV_SPATIAL_OK) LL_INFOS("FinalverseShell") << "spatial request " << op << " succeeded after reconnecting" << LL_ENDL;
        }
        return s;
    }
    fv_spatial_status callOnce(const char* op, const bj::object& req, bj::object& out, std::string& why)
    {
        if (!connect()) { why = model.spatialError; return FV_SPATIAL_TRANSPORT; }
        char* resp = nullptr;
        size_t len = 0;
        char err[512] = {};
        const auto t0 = Clock::now();
        auto s = fv_spatial_call(client, op, bj::serialize(req).c_str(), &resp, &len, err, sizeof err);
        const double ms = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
        model.lastCallMs = ms;
        model.calls++;
        model.latencies.push_back(ms);
        while (model.latencies.size() > 120) model.latencies.pop_front();
        why = err;
        if (resp)
        {
            try { out = bj::parse(std::string_view(resp, len)).as_object(); } catch (...) {}
            fv_spatial_free(resp);
        }
        if (s == FV_SPATIAL_TRANSPORT || s == FV_SPATIAL_TIMEOUT || s == FV_SPATIAL_PROTOCOL)
        {
            LL_INFOS("FinalverseShell") << "spatial service unavailable during " << op << ": " << fv_spatial_status_text(s) << " " << why << LL_ENDL;
            fv_spatial_close(client);
            client = nullptr;
            model.spatialUp = false;
            model.spatialError = why;
        }
        return s;
    }

    std::map<std::string, Child> childCache;
    bool resolveChild(const std::string& id, Child& c)
    {
        if (auto it = childCache.find(id); it != childCache.end()) { c = it->second; return true; }
        bj::object out;
        std::string why;
        if (call("SPATIAL.RESOLVE_ENTITY", { { "entity", id } }, out, why) != FV_SPATIAL_OK) return false;
        try
        {
            auto d = bj::parse(str(out, "document")).as_object();
            c = { id, str(d, "label"), str(d, "kind"), str(d, "content_classification"), d.at("demonstration").as_bool(), str(d, "kind") == "resident" };
            childCache[id] = c;
            return true;
        }
        catch (...) { return false; }
    }

    // The single navigation path used by the UI, keyboard, breadcrumbs, history and the AI.
    // Ω-XXII local Genesis site: a designed, east/north/up site definition (FINALVERSE_LOCAL_SITE_FWD
    // + _CAS) the Viewer can open without the spatial catalog, so Genesis worlds grow and are
    // explored when SpatialDB is unavailable. Labelled designed/demonstration; not a geographic scene.
    std::string localSiteFwd, localSiteCas, localSiteScene;
    bool openLocalSite()
    {
        if (localSiteFwd.empty()) return false;
        try
        {
            const std::string raw = readSmall(localSiteFwd, 1 << 20);
            const std::string wd = sha256(raw);
            fwdBySha[wd] = localSiteFwd;
            cas["cas:local-site"] = Cas{ "", localSiteFwd, localSiteCas };
            auto fwd = bj::parse(raw).as_object();
            Context c;
            c.entity = "local-site";
            c.scene = localSiteScene.empty() ? std::string(fwd.at("definition_id").as_string()) : localSiteScene;
            c.label = "Genesis site (local, designed)";
            c.sceneTitle = "Genesis site";
            c.kind = "place"; c.domain = "geographic"; c.classification = "designed"; c.demo = true;
            c.frame = "local site frame · metre"; c.transition = "semantic";
            c.focus[0] = 620; c.focus[1] = -230; c.focus[2] = 2; c.focus[3] = 262; c.focus[4] = 262; c.focus[5] = 25;
            c.path = { Crumb{ "local-site", c.label } };
            c.warnings = { "Spatial catalog unavailable: showing the local designed Genesis site" };
            bj::object man{ { "title", "Genesis site" }, { "resources", bj::array{ bj::object{ { "role", "world_definition" }, { "sha256", wd }, { "cas", "cas:local-site" } } } },
                            { "camera", bj::object{ { "home", bj::object{ { "yaw", .8 }, { "pitch", -.3 } } } } } };
            pan[0] = pan[1] = pan[2] = 0;
            writeContext(c, man, "semantic", {});
            currentManifest = man;
            model.ctx = c;
            startEntity = "local-site";
            journeyPush(c.label);
            return true;
        }
        catch (const std::exception& e) { toast(std::string("Local site unavailable: ") + e.what()); return false; }
    }
    bool navigate(const std::string& target, const std::string& capability = {}, bool pushHistory = true, const std::string& repKind = {})
    {
        if (target == "local-site" || (target.empty() && !localSiteFwd.empty())) return openLocalSite();
        const auto t0 = Clock::now();
        model.navigating = true;
        navStart = Clock::now();
        model.navStage = "Resolving";
        publish();
        bj::object req{ { "target", target } };
        if (!model.ctx.entity.empty() && model.ctx.entity != target) req["from"] = model.ctx.entity;
        if (!capability.empty()) req["capability"] = capability;
        if (!repKind.empty()) req["representation_kind"] = repKind;
        bj::object nav;
        std::string why;
        const auto s = call("SPATIAL.NAVIGATE", req, nav, why);
        model.navigateMs = model.lastCallMs;
        if (s != FV_SPATIAL_OK)
        {
            model.navigating = false;
            toast(s == FV_SPATIAL_NO_REPRESENTATION ? why : std::string(fv_spatial_status_text(s)) + " · " + why);
            LL_INFOS("FinalverseShell") << "navigate refused target=" << target << " status=" << fv_spatial_status_text(s) << " " << why << LL_ENDL;
            return false;
        }
        Context c;
        try
        {
            c.entity = target;
            c.transition = str(nav, "transition");
            c.reason = str(nav, "reason");
            c.frame = str(nav, "frame");
            c.repId = str(nav, "representation");
            c.repKind = str(nav, "representation_kind");
            c.scene = str(nav, "scene");
            c.edition = nav.at("catalog_edition").to_number<uint64_t>();
            for (auto& w : nav.at("warnings").as_array()) c.warnings.push_back(std::string(w.as_string()));
            for (auto& p : nav.at("path").as_array())
            {
                auto& o = p.as_object();
                c.path.push_back({ str(o, "entity"), str(o, "label"), str(o, "kind") });
            }
            auto& f = nav.at("focus").as_array();
            for (size_t i = 0; i < 6 && i < f.size(); ++i) c.focus[i] = num(f[i]);
            // Entity document.
            bj::object ent;
            call("SPATIAL.RESOLVE_ENTITY", { { "entity", target } }, ent, why);
            auto d = bj::parse(str(ent, "document")).as_object();
            c.label = str(d, "label");
            c.kind = str(d, "kind");
            c.domain = str(d, "domain");
            c.classification = str(d, "content_classification");
            c.description = str(d, "description");
            c.demo = d.at("demonstration").as_bool();
            for (auto& s2 : d.at("provenance").as_object().at("sources").as_array())
            {
                auto& o = s2.as_object();
                c.sources.push_back(str(o, "id") + " · " + str(o, "classification") + (o.contains("sha256") ? " · " + str(o, "sha256").substr(0, 12) : ""));
            }
            model.navStage = "Representations";
            publish();
            bj::object reps;
            call("SPATIAL.GET_REPRESENTATIONS", { { "entity", target } }, reps, why);
            for (auto& r : reps.at("representations").as_array())
            {
                auto& o = r.as_object();
                RepInfo ri{ str(o, "representation"), str(o, "kind"), str(o, "frame"), str(o, "units"), {}, str(o, "scene"), o.at("authorized").to_number<uint32_t>() == 1, {}, {} };
                for (auto& cap : o.at("capabilities").as_array()) ri.caps.push_back(std::string(cap.as_string()));
                if (ri.authorized)
                {
                    auto rd = bj::parse(str(o, "document")).as_object();
                    ri.label = str(rd, "label");
                    if (auto* props = rd.if_contains("properties"))
                        for (auto& p : props->as_array())
                        {
                            auto& po = p.as_object();
                            ri.props.push_back({ str(po, "name"), str(po, "unit"), str(po, "method"), str(po, "classification"), num(po.at("value")) });
                        }
                }
                if (ri.id == c.repId) c.repLabel = ri.label;
                c.reps.push_back(ri);
            }
            // Children (contains), resolved through the same authorization.
            for (auto& rel : d.at("relationships").as_array())
            {
                auto& o = rel.as_object();
                if (str(o, "predicate") != "contains") continue;
                Child ch;
                if (resolveChild(str(o, "object"), ch)) c.children.push_back(ch);
            }
            // Reference frame chain.
            std::string fid = c.frame;
            for (int guard = 0; guard < 12 && !fid.empty(); ++guard)
            {
                bj::object fr;
                if (call("SPATIAL.GET_REFERENCE_FRAME", { { "frame", fid } }, fr, why) != FV_SPATIAL_OK) break;
                auto fd = bj::parse(str(fr, "document")).as_object();
                FrameLink link{ fid, str(fd, "class"), str(fd, "units"), str(fd, "accuracy"), {}, {} };
                if (auto* t = fd.if_contains("transform_to_parent"))
                {
                    link.transform = str(t->as_object(), "type") + " · " + str(t->as_object(), "accuracy");
                    link.provenance = str(t->as_object(), "provenance");
                }
                c.frames.push_back(link);
                fid = str(fd, "parent");
            }
            // Scene manifest -> Storm context.
            model.navStage = "Loading scene";
            publish();
            bj::object sc;
            if (call("SPATIAL.GET_SCENE", { { "scene", c.scene } }, sc, why) != FV_SPATIAL_OK) throw std::runtime_error("scene refused: " + why);
            auto man = bj::parse(str(sc, "document")).as_object();
            c.sceneTitle = str(man, "title");
            c.live = man.contains("live");
            if (auto* sel = man.if_contains("selectable"))
                for (auto& e : sel->as_array())
                {
                    auto& o = e.as_object();
                    for (auto& a : o.at("assets").as_array()) c.selectable[str(o, "entity")].push_back(std::string(a.as_string()));
                }
            pan[0] = pan[1] = pan[2] = 0;  // a new context starts framed on its own focus
            model.creation.previewActive = false;
            frameSelection = false;
            writeContext(c, man, c.transition == "none" ? "semantic" : c.transition, {});
            currentManifest = man;
        }
        catch (const std::exception& e)
        {
            model.navigating = false;
            toast(std::string("Navigation failed: ") + e.what());
            LL_WARNS("FinalverseShell") << "navigate failed: " << e.what() << LL_ENDL;
            return false;
        }
        model.ctx = c;
        model.selected.clear();
        model.selectedLabel.clear();
        if (pushHistory && history)
        {
            bj::array crumbs;
            for (auto& p : c.path) crumbs.push_back(bj::object{ { "entity", p.entity }, { "label", p.label } });
            const auto h = bj::serialize(bj::object{ { "entity", c.entity }, { "label", c.label }, { "representation", c.repId }, { "kind", c.repKind }, { "path", crumbs } });
            fv_spatial_history_push(history, h.data(), h.size());
        }
        refreshHistory();
        journeyPush(c.label);
        model.resolveMs = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
        model.navStage = "Rendering";
        LL_INFOS("FinalverseShell") << "navigate target=" << c.label << " transition=" << c.transition << " representation=" << c.repKind << " frame=" << c.frame
                                    << " scene=" << c.sceneTitle << " fvp_navigate_ms=" << fmt(model.navigateMs, 3) << " resolve_total_ms=" << fmt(model.resolveMs, 1)
                                    << " control_seq=" << model.controlSeq << LL_ENDL;
        return true;
    }

    bj::object currentManifest;
    double camYaw = .6, camPitch = -.45, camDistance = 0;
    bool userCamera = false, orbit = false;
    // Ω-XIX camera + presentation: pan offset (declared units, added to the focus centre),
    // frame-the-selection and the engineering presentation preset.
    double pan[3]{};
    bool frameSelection = false;
    std::string presentation = "realistic";

    void writeContext(const Context& c, const bj::object& man, const std::string& transition, const std::vector<std::string>& highlight)
    {
        if (!privateDir(frames)) throw std::runtime_error("Storm renderer directory unavailable");
        std::string wd, label;
        for (auto& r : man.at("resources").as_array())
            if (str(r.as_object(), "role") == "world_definition") { wd = str(r.as_object(), "sha256"); label = str(r.as_object(), "cas"); }
        auto f = fwdBySha.find(wd);
        if (f == fwdBySha.end())  // a publication made after start-up: reindex the CAS map's definition folders
        {
            for (auto& [k, c] : cas)
                if (!c.fwdDir.empty() && fs::is_directory(c.fwdDir))
                    for (auto& e : fs::directory_iterator(c.fwdDir))
                        if (e.is_regular_file() && e.path().extension() == ".json") fwdBySha[sha256(readSmall(e.path(), 1 << 20))] = e.path().string();
            f = fwdBySha.find(wd);
        }
        auto cm = cas.find(label);
        if (f == fwdBySha.end() || cm == cas.end()) throw std::runtime_error("scene world definition " + wd.substr(0, 12) + " is not in the local CAS (" + label + ")");
        auto& home = man.at("camera").as_object().at("home").as_object();
        if (!userCamera) { camYaw = num(home.at("yaw")); camPitch = num(home.at("pitch")); camDistance = 0; }
        if (!revisionsLoaded) loadRevisions();
        std::string useFwd = f->second, useCas = cm->second.objects, useWd = wd, useCtx = c.scene;
        auto rv = revisions.find(wd);
        model.reprAvailable = rv != revisions.end();
        if (rv != revisions.end() && reprLevel != "mapped")
        {
            useFwd = rv->second.fwd; useCas = rv->second.cas; useWd = rv->second.definition; useCtx = rv->second.context;
            model.reprLabel = rv->second.level + " · " + rv->second.label;
            model.reprStatus = rv->second.status;
        }
        else if (rv != revisions.end()) { model.reprLabel = "V1 · mapped massing (published)"; model.reprStatus = "published scene"; }
        else { model.reprLabel.clear(); model.reprStatus.clear(); }
        bj::object ctl{ { "schema", "finalverse.storm-scene-context/0.3" }, { "sequence", ++model.controlSeq }, { "context", useCtx }, { "fwd", useFwd },
                        { "cas", useCas }, { "definition_sha256", useWd },
                        { "focus", bj::object{ { "center", bj::array{ c.focus[0] + pan[0], c.focus[1] + pan[1], c.focus[2] + pan[2] } }, { "extent", bj::array{ c.focus[3], c.focus[4], c.focus[5] } } } },
                        { "transition", reducedMotion ? "none" : transition }, { "live", man.contains("live") }, { "orbit", orbit } };
        if (reducedMotion) ctl["reduced_motion"] = true;
        ctl["quality"] = quality;
        bj::object cam{ { "yaw", camYaw }, { "pitch", camPitch } };
        if (camDistance > 0) cam["distance_m"] = camDistance;
        ctl["camera"] = cam;
        bj::array hl;
        for (auto& h : highlight) hl.push_back(bj::value(h));
        ctl["highlight"] = hl;
        bj::array ov;
        if (auto* o = man.if_contains("overlays"))
            for (auto& x : o->as_array())
                ov.push_back(bj::object{ { "position", x.as_object().at("position") }, { "radius", x.as_object().contains("radius") ? x.as_object().at("radius") : bj::value(10.0) } });
        ctl["overlays"] = ov;
        if (presentation != "realistic") ctl["presentation"] = presentation;
        if (frameSelection && !highlight.empty()) ctl["frame"] = "selection";
        // Ω-XX: visual style (presentation only) and the Genesis world growing on this context
        if (!model.style.empty()) ctl["style"] = model.style;
        if (model.sunSet) ctl["sun"] = bj::object{ { "elevation_deg", model.sunElevation }, { "azimuth_deg", model.sunAzimuth } };
        if (renderEngine != "storm")
        {
            // Ω-XXIV: Storm and the refinement backends share one photometric contract
            // the "Day" preset when no sun was chosen (the model default 0/0 would be a sunset)
            const double el = model.sunSet ? model.sunElevation : 38.0, az = model.sunSet ? model.sunAzimuth : 215.0;
            if (!model.sunSet) ctl["sun"] = bj::object{ { "elevation_deg", el }, { "azimuth_deg", az } };
            ctl["photometry"] = photometryFor(el, az);
        }
        if (!genesisWorld.empty() && c.scene == genesisScene) ctl["genesis"] = bj::object{ { "stream", genesisStream }, { "world", genesisWorld } };
        // Ω-XXII: street-level index, picked-building marker and the district's refinement overlay
        currentWd = wd;
        if (wd != walkLoadedFor) loadWalkIndex(wd);
        if (!pickedId.empty())
            ctl["overlays"].as_array().push_back(bj::object{ { "position", bj::array{ pickedPos[0], pickedPos[1], pickedPos[2] } }, { "radius", std::min(pickedRadius, 400.0) } });
        // The Ω-XXII refinement overlay was authored against the mapped massing; it is not layered
        // over a V3 representation (that would duplicate the refined building).
        if (!geoWorkerDir.empty() && !ctl.contains("genesis") && useWd == wd)
        {
            const fs::path ov = fs::path(geoWorkerDir) / ("overlay-" + wd + ".jsonl");
            // Ω-XXIII fix: the renderer requires a UUID world id. The Ω-XXII id "geo-overlay-<hex>" made
            // the renderer refuse every control once an overlay existed (camera, style and sun froze).
            const std::string u = wd.substr(0, 8) + "-" + wd.substr(8, 4) + "-" + wd.substr(12, 4) + "-" + wd.substr(16, 4) + "-" + wd.substr(20, 12);
            if (fs::exists(ov)) ctl["genesis"] = bj::object{ { "stream", ov.string() }, { "world", u } };
        }
        model.nativeKind.clear();
        if (!writePrivate(fs::path(frames) / "context.json", bj::serialize(ctl))) throw std::runtime_error("context.json write failed");
    }

    void select(const std::string& entity, const std::string& label)
    {
        model.selected = entity;
        model.selectedLabel = label;
        std::vector<std::string> hl;
        if (auto it = model.ctx.selectable.find(entity); it != model.ctx.selectable.end()) hl = it->second;
        try { writeContext(model.ctx, currentManifest, "none", hl); } catch (const std::exception& e) { toast(e.what()); }
    }
    void camera(double dyaw, double dpitch, double zoom)
    {
        if (model.ctx.scene.empty()) return;
        userCamera = true;
        camYaw += dyaw;
        camPitch = llclamp(camPitch + dpitch, -1.45, -.03);
        if (zoom != 1.0)
        {
            if (camDistance <= 0)
            {
                double ext = 0;
                for (int i = 3; i < 6; ++i) ext = std::max(ext, model.ctx.focus[i]);
                double unit = 1;
                for (auto& r : model.ctx.reps) if (r.id == model.ctx.repId && r.units == "millimetre") unit = .001;
                camDistance = std::max(ext * unit * 1.7, .06);
            }
            camDistance = llclamp(camDistance * zoom, .02, 4000.0);
        }
        std::vector<std::string> hl;
        if (auto it = model.ctx.selectable.find(model.selected); it != model.ctx.selectable.end()) hl = it->second;
        try { writeContext(model.ctx, currentManifest, "none", hl); } catch (...) {}
    }
    // ------------------------------------------------------------------ Ω-XXII street level
    // A GeoGenesis district publishes a derived walk/pick index (footprints in the scene's own
    // east/north frame, eave heights, map evidence). Walking keeps the eye 1.65 m above the
    // pavement and slides along building outlines instead of passing through them; a click casts
    // a ray through the same camera the renderer uses and names the mapped building it meets.
    struct GeoBuilding { std::string id; std::vector<std::array<double, 2>> ring; double minx = 0, miny = 0, maxx = 0, maxy = 0, eave = 8, cx = 0, cy = 0; std::vector<std::pair<std::string, std::string>> evidence; };
    std::string walkIndexDir = std::getenv("FINALVERSE_WALK_INDEX_DIR") ? std::getenv("FINALVERSE_WALK_INDEX_DIR") : "";
    std::string geoWorkerDir = std::getenv("FINALVERSE_GEO_WORKER_DIR") ? std::getenv("FINALVERSE_GEO_WORKER_DIR") : "";
    std::string walkLoadedFor, currentWd;
    std::vector<GeoBuilding> geo;
    // Ω-XXIII versioned visual representations of a published scene (local drafts until an
    // authorized publication): {of_definition -> fwd, cas, definition, context, level, label}.
    // Presentation only: the authoritative scene pin, entity and walk/pick evidence stay the
    // published ones; the Viewer labels the draft as procedural.
    struct Revision { std::string of, fwd, cas, definition, context, level, label, status, specs; };
    std::map<std::string, Revision> revisions;
    std::map<std::string, std::vector<std::pair<std::string, std::string>>> reprSpecs;  // entity -> rows (V3)
    void loadSpecs(const std::string& path)
    {
        try
        {
            const auto j = bj::parse(readSmall(path, 16 << 20)).as_object();
            const std::string grammar = str(j, "grammar");
            for (auto& b : j.at("buildings").as_array())
            {
                auto& o = b.as_object();
                auto& ps = o.at("pieces").as_array();
                if (ps.empty()) continue;
                std::vector<std::pair<std::string, std::string>> rows;
                auto& p0 = ps.front().as_object();
                const std::string kind = str(p0, "kind");
                const auto gpos = grammar.find("grammar.");
                rows.emplace_back("Representation", "V3 · " + (gpos == std::string::npos ? grammar : grammar.substr(gpos + 8)) + " · procedural");
                const double st = p0.contains("storeys") ? num(p0.at("storeys")) : 1;
                rows.emplace_back("Building type", kind + (st > 1 ? " · " + fmt(st, 0) + " storeys" : ""));
                if (p0.contains("eave")) rows.emplace_back("Eave · ridge", fmt(num(p0.at("eave")), 2) + " m · " + fmt(num(p0.at("eave")) + num(p0.at("rise")), 2) + " m (procedural)");
                else if (p0.contains("height_m")) rows.emplace_back("Height", fmt(num(p0.at("height_m")), 1) + " m (procedural)");
                rows.emplace_back("Hall pieces", std::to_string(ps.size()) + " from the mapped footprint");
                reprSpecs[str(o, "entity")] = rows;
            }
            LL_INFOS("FinalverseShell") << "representation specs " << reprSpecs.size() << LL_ENDL;
        }
        catch (const std::exception& e) { LL_WARNS("FinalverseShell") << "representation specs refused: " << e.what() << LL_ENDL; }
    }
    std::string reprLevel = "best";
    bool revisionsLoaded = false;
    void loadRevisions()
    {
        revisionsLoaded = true;
        const char* f = std::getenv("FINALVERSE_REPRESENTATIONS");
        if (!f || !*f) return;
        try
        {
            const auto j = bj::parse(readSmall(f, 1 << 20)).as_object();
            if (str(j, "schema") != "finalverse.representation-revisions/1") throw std::runtime_error("schema");
            for (auto& r : j.at("revisions").as_array())
            {
                auto& o = r.as_object();
                Revision v{ str(o, "of_definition"), str(o, "fwd"), str(o, "cas"), str(o, "definition"), str(o, "context"), str(o, "level"), str(o, "label"), str(o, "status"), str(o, "specs") };
                if (!v.specs.empty()) loadSpecs(v.specs);
                if (v.of.size() != 64 || v.definition.size() != 64 || v.context.size() != 36 || !fs::path(v.fwd).is_absolute() || !fs::path(v.cas).is_absolute()) throw std::runtime_error("revision fields");
                if (sha256(readSmall(v.fwd, 1 << 20)) != v.definition) throw std::runtime_error("revision definition digest");
                revisions[v.of] = v;
            }
            LL_INFOS("FinalverseShell") << "representation revisions " << revisions.size() << LL_ENDL;
        }
        catch (const std::exception& e) { revisions.clear(); LL_WARNS("FinalverseShell") << "representation revisions refused: " << e.what() << LL_ENDL; }
    }
    void setRepresentation(const std::string& level)
    {
        reprLevel = level;
        model.reprLevel = level;
        if (!model.ctx.scene.empty()) try { writeContext(model.ctx, currentManifest, "none", selectionAssets()); } catch (const std::exception& e) { LL_WARNS("FinalverseShell") << "writeContext failed: " << e.what() << LL_ENDL; } catch (...) { LL_WARNS("FinalverseShell") << "writeContext failed" << LL_ENDL; }
        publish();
    }
    void setTimeOfDay(const std::string& tod)
    {
        // presentation presets: day (cinematic, 38 deg), golden hour (golden, 7 deg), night (-12 deg)
        model.timeOfDay = tod;
        model.sunSet = true;
        if (tod == "golden") { model.style = "golden"; model.sunElevation = 7; model.sunAzimuth = 250; }
        else if (tod == "night") { model.style = "cinematic"; model.sunElevation = -12; model.sunAzimuth = 280; }
        else { model.timeOfDay = "day"; model.style = "cinematic"; model.sunElevation = 38; model.sunAzimuth = 215; }
        toast(tod == "golden" ? "Golden hour" : tod == "night" ? "Night · lanterns lit" : "Daylight");
        if (!model.ctx.scene.empty()) try { writeContext(model.ctx, currentManifest, "none", selectionAssets()); } catch (const std::exception& e) { LL_WARNS("FinalverseShell") << "writeContext failed: " << e.what() << LL_ENDL; } catch (...) { LL_WARNS("FinalverseShell") << "writeContext failed" << LL_ENDL; }
        publish();
    }
    double eyeHeight = 1.65, bodyRadius = .35;
    bool walking = false;
    std::string pickedId, lastNearby;
    double pickedPos[3]{}, pickedRadius = 0;
    Clock::time_point lastNearbyAt{};
    void loadWalkIndex(const std::string& wd)
    {
        walkLoadedFor = wd;
        geo.clear();
        pickedId.clear();
        model.geoPick = Model::GeoPick{};
        if (walkIndexDir.empty()) return;
        const fs::path f = fs::path(walkIndexDir) / (wd + ".json");
        if (!fs::exists(f)) { if (walking) { walking = model.walking = false; } model.geoBuildings = 0; return; }
        try
        {
            auto j = bj::parse(readSmall(f, 64 << 20)).as_object();
            if (str(j, "schema") != "finalverse.geogenesis-walk-index/1" || str(j, "scene_fwd_sha256") != wd) throw std::runtime_error("index does not match the scene");
            eyeHeight = num(j.at("eye_height_m"));
            bodyRadius = num(j.at("body_radius_m"));
            for (auto& b : j.at("buildings").as_array())
            {
                auto& o = b.as_object();
                GeoBuilding g;
                g.id = o.at("id").is_string() ? std::string(o.at("id").as_string()) : std::string("unnamed");
                g.eave = num(o.at("eave_m"));
                g.minx = g.miny = 1e30; g.maxx = g.maxy = -1e30;
                for (auto& pt : o.at("outline").as_array())
                {
                    auto& a = pt.as_array();
                    const double x = num(a[0]), y = num(a[1]);
                    g.ring.push_back({ x, y });
                    g.minx = std::min(g.minx, x); g.maxx = std::max(g.maxx, x); g.miny = std::min(g.miny, y); g.maxy = std::max(g.maxy, y);
                }
                g.cx = (g.minx + g.maxx) / 2; g.cy = (g.miny + g.maxy) / 2;
                for (auto& [k, v] : o.at("evidence").as_object())
                    if (v.is_string()) g.evidence.emplace_back(std::string(k), std::string(v.as_string()));
                    else if (v.is_null()) g.evidence.emplace_back(std::string(k), "not supplied");
                geo.push_back(std::move(g));
            }
            LL_INFOS("FinalverseShell") << "walk index " << wd.substr(0, 12) << " buildings=" << geo.size() << LL_ENDL;
        }
        catch (const std::exception& e) { geo.clear(); LL_WARNS("FinalverseShell") << "walk index refused: " << e.what() << LL_ENDL; }
        model.geoBuildings = geo.size();
    }
    static bool insideRing(const std::vector<std::array<double, 2>>& r, double x, double y)
    {
        bool in = false;
        for (size_t i = 0, j = r.size() - 1; i < r.size(); j = i++)
            if (((r[i][1] > y) != (r[j][1] > y)) && (x < (r[j][0] - r[i][0]) * (y - r[i][1]) / (r[j][1] - r[i][1] + 1e-12) + r[i][0])) in = !in;
        return in;
    }
    static double edgeDistance(const std::vector<std::array<double, 2>>& r, double x, double y)
    {
        double best = 1e30;
        for (size_t i = 0; i + 1 < r.size(); ++i)
        {
            const double ax = r[i][0], ay = r[i][1], bx = r[i + 1][0], by = r[i + 1][1];
            const double vx = bx - ax, vy = by - ay, l2 = vx * vx + vy * vy;
            const double t = l2 > 0 ? llclamp(((x - ax) * vx + (y - ay) * vy) / l2, 0.0, 1.0) : 0;
            best = std::min(best, std::hypot(x - (ax + t * vx), y - (ay + t * vy)));
        }
        return best;
    }
    const GeoBuilding* collides(double x, double y) const
    {
        for (auto& g : geo)
            if (x > g.minx - bodyRadius && x < g.maxx + bodyRadius && y > g.miny - bodyRadius && y < g.maxy + bodyRadius &&
                (insideRing(g.ring, x, y) || edgeDistance(g.ring, x, y) < bodyRadius))
                return &g;
        return nullptr;
    }
    void walkToggle()
    {
        if (model.ctx.scene.empty() || geo.empty()) { toast("Walking needs a mapped street district (no walk index for this scene)"); return; }
        walking = !walking;
        model.walking = walking;
        userCamera = true;
        if (walking)
        {
            // start on the focus, nudged out of any building, eye height above the pavement
            double x = model.ctx.focus[0] + pan[0], y = model.ctx.focus[1] + pan[1];
            for (int ring = 0; ring < 40 && collides(x, y); ++ring) { x += 1.0; y += (ring % 2 ? 1.0 : -1.0); }
            pan[0] = x - model.ctx.focus[0]; pan[1] = y - model.ctx.focus[1]; pan[2] = eyeHeight - model.ctx.focus[2];
            camPitch = -.04; camDistance = .45;
            model.walkNote = "Walking · W/S move · A/D strafe · Q/E or ←/→ turn · G to stop";
        }
        else { camPitch = -.35; camDistance = 160; pan[2] = 0; model.walkNote.clear(); }
        LL_INFOS("FinalverseShell") << "walk " << (walking ? "on" : "off") << LL_ENDL;
        try { writeContext(model.ctx, currentManifest, "none", {}); } catch (const std::exception& e) { LL_WARNS("FinalverseShell") << "writeContext failed: " << e.what() << LL_ENDL; } catch (...) { LL_WARNS("FinalverseShell") << "writeContext failed" << LL_ENDL; }
    }
    void walkStep(double forward, double strafe)
    {
        if (!walking) return;
        const double fx = -std::sin(camYaw), fy = std::cos(camYaw), rx = std::cos(camYaw), ry = std::sin(camYaw);
        const double x0 = model.ctx.focus[0] + pan[0], y0 = model.ctx.focus[1] + pan[1];
        const double dx = fx * forward + rx * strafe, dy = fy * forward + ry * strafe;
        double x = x0 + dx, y = y0 + dy;
        bool slid = false;
        if (collides(x, y))
        {
            // slide along the wall: try each axis separately
            if (!collides(x0 + dx, y0)) { x = x0 + dx; y = y0; slid = true; }
            else if (!collides(x0, y0 + dy)) { x = x0; y = y0 + dy; slid = true; }
            else { model.walkNote = "Blocked by a mapped building · turn or step back"; LL_INFOS("FinalverseShell") << "walk blocked x=" << fmt(x0, 2) << " y=" << fmt(y0, 2) << LL_ENDL; publish(); return; }
        }
        pan[0] = x - model.ctx.focus[0]; pan[1] = y - model.ctx.focus[1];
        model.walkNote = slid ? "Sliding along a building" : "Walking · W/S move · A/D strafe · Q/E or ←/→ turn · G to stop";
        LL_INFOS("FinalverseShell") << "walk step x=" << fmt(x, 2) << " y=" << fmt(y, 2) << (slid ? " slid" : "") << LL_ENDL;
        try { writeContext(model.ctx, currentManifest, "none", {}); } catch (const std::exception& e) { LL_WARNS("FinalverseShell") << "writeContext failed: " << e.what() << LL_ENDL; } catch (...) { LL_WARNS("FinalverseShell") << "writeContext failed" << LL_ENDL; }
        nearbyRefinement(x, y);
    }
    void walkTurn(double d)
    {
        if (!walking) return;
        camYaw += d;
        try { writeContext(model.ctx, currentManifest, "none", {}); } catch (const std::exception& e) { LL_WARNS("FinalverseShell") << "writeContext failed: " << e.what() << LL_ENDL; } catch (...) { LL_WARNS("FinalverseShell") << "writeContext failed" << LL_ENDL; }
    }
    // Ray through normalised device coordinates of the Storm frame (the same orbit camera and
    // 45 degree vertical field of view the renderer uses).
    void pick(double ndcX, double ndcY, double aspect)
    {
        if (geo.empty() || model.ctx.scene.empty()) return;
        const double d = camDistance > 0 ? camDistance : 160;
        const double fx0 = model.ctx.focus[0] + pan[0], fy0 = model.ctx.focus[1] + pan[1], fz0 = model.ctx.focus[2] + pan[2];
        const double cpx = fx0 + d * std::cos(camPitch) * std::sin(camYaw), cpy = fy0 - d * std::cos(camPitch) * std::cos(camYaw), cpz = fz0 - d * std::sin(camPitch);
        double f[3] = { fx0 - cpx, fy0 - cpy, fz0 - cpz };
        const double fl = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
        for (auto& c : f) c /= fl;
        double r[3] = { f[1], -f[0], 0 };  // f x up(0,0,1)
        const double rl = std::max(1e-9, std::sqrt(r[0] * r[0] + r[1] * r[1]));
        r[0] /= rl; r[1] /= rl;
        const double u[3] = { r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0] };
        const double th = std::tan(F_PI / 8);
        double dir[3];
        for (int k = 0; k < 3; ++k) dir[k] = f[k] + r[k] * ndcX * th * aspect + u[k] * ndcY * th;
        const GeoBuilding* hit = nullptr;
        double hx = 0, hy = 0, hz = 0;
        for (double t = .2; t < 1500 && !hit; t += .25)
        {
            const double x = cpx + dir[0] * t, y = cpy + dir[1] * t, z = cpz + dir[2] * t;
            if (z < 0) break;
            for (auto& g : geo)
                if (x >= g.minx && x <= g.maxx && y >= g.miny && y <= g.maxy && z <= g.eave + .5 && insideRing(g.ring, x, y)) { hit = &g; hx = x; hy = y; hz = z; break; }
        }
        if (!hit) { pickedId.clear(); model.geoPick = Model::GeoPick{}; toast("No mapped building under the pointer"); try { writeContext(model.ctx, currentManifest, "none", {}); } catch (const std::exception& e) { LL_WARNS("FinalverseShell") << "writeContext failed: " << e.what() << LL_ENDL; } catch (...) { LL_WARNS("FinalverseShell") << "writeContext failed" << LL_ENDL; } return; }
        pickedId = hit->id;
        pickedPos[0] = hit->cx; pickedPos[1] = hit->cy; pickedPos[2] = .3;
        pickedRadius = std::max(2.0, .5 * std::hypot(hit->maxx - hit->minx, hit->maxy - hit->miny));
        Model::GeoPick gp;
        gp.id = hit->id;
        static const std::map<std::string, std::string> names = { { "source", "Map source" }, { "source_release", "Release" }, { "height_status", "Height" }, { "render_height_basis", "Rendered height" },
                                                                  { "geometry_status", "Geometry" }, { "geometry_confidence", "Confidence" }, { "appearance", "Appearance" }, { "profile", "Architecture profile" }, { "use", "Use" } };
        for (auto& [k, v] : hit->evidence) if (names.count(k)) gp.rows.emplace_back(names.at(k), v);
        gp.rows.emplace_back("Rendered eave", fmt(hit->eave, 1) + " m");
        // Ω-XXIII: while the V3 representation is shown, name its architectural specification
        if (reprLevel != "mapped" && revisions.count(currentWd))
            if (auto rs = reprSpecs.find(hit->id); rs != reprSpecs.end())
            {
                std::vector<std::pair<std::string, std::string>> keep;
                for (auto& r : gp.rows) if (r.first != "Architecture profile" && r.first != "Rendered eave" && r.first != "Rendered height") keep.push_back(r);
                for (auto& r : rs->second) keep.push_back(r);
                gp.rows = keep;
            }
        model.geoPick = gp;
        LL_INFOS("FinalverseShell") << "pick building id=" << hit->id << " hit=(" << fmt(hx, 1) << "," << fmt(hy, 1) << "," << fmt(hz, 1) << ") eave=" << fmt(hit->eave, 1) << LL_ENDL;
        try { writeContext(model.ctx, currentManifest, "none", {}); } catch (const std::exception& e) { LL_WARNS("FinalverseShell") << "writeContext failed: " << e.what() << LL_ENDL; } catch (...) { LL_WARNS("FinalverseShell") << "writeContext failed" << LL_ENDL; }
    }
    // Automatic nearby refinement: while walking, the nearest mapped building within 20 m is
    // offered to the GeoGenesis worker (Blender, bounded, one at a time); its validated variant
    // arrives through the district's overlay stream without interrupting the walk.
    void nearbyRefinement(double x, double y, const std::string& force = {})
    {
        if (geoWorkerDir.empty() || currentWd.empty()) return;
        const GeoBuilding* best = nullptr;
        double bd = 20;
        for (auto& g : geo)
        {
            if (!force.empty() ? g.id != force : (g.eave < 2.8)) continue;
            const double dd = force.empty() ? edgeDistance(g.ring, x, y) : 0;
            if (dd < bd) { bd = dd; best = &g; }
        }
        if (!best || (best->id == lastNearby && force.empty())) return;
        if (force.empty() && Clock::now() - lastNearbyAt < std::chrono::seconds(8)) return;
        lastNearby = best->id;
        lastNearbyAt = Clock::now();
        const std::string id = LLUUID::generateNewID().asString();
        bj::object req{ { "schema", "finalverse.geogenesis-nearby-request/1" }, { "request_id", id }, { "scene_fwd_sha256", currentWd }, { "building", best->id },
                        { "eye", bj::array{ x, y } }, { "reason", force.empty() ? "walker within " + fmt(bd, 1) + " m" : "user request" } };
        if (privateDir(geoWorkerDir)) writePrivate(fs::path(geoWorkerDir) / ("nearby-" + id + ".json"), bj::serialize(req));
        LL_INFOS("FinalverseShell") << "nearby refinement request building=" << best->id << " distance=" << fmt(bd, 1) << LL_ENDL;
        if (!force.empty()) toast("Blender refinement queued for this building · validated before it appears");
    }
    double declaredUnit() const
    {
        for (auto& r : model.ctx.reps) if (r.id == model.ctx.repId && r.units == "millimetre") return .001;
        return 1.0;
    }
    std::vector<std::string> selectionAssets() const
    {
        if (auto it = model.ctx.selectable.find(model.selected); it != model.ctx.selectable.end()) return it->second;
        return {};
    }
    // Screen-plane pan (presentation only): drag pixels -> declared-unit focus offset, using the
    // renderer's orbit convention (camera at (sin yaw, -sin pitch, cos yaw) * distance).
    void panView(double dx, double dy)
    {
        if (model.ctx.scene.empty()) return;
        userCamera = true;
        double dist = camDistance;
        if (dist <= 0) { double ext = 0; for (int i = 3; i < 6; ++i) ext = std::max(ext, model.ctx.focus[i]); dist = std::max(ext * declaredUnit() * 1.7, .06); }
        const double k = dist * .0016 / declaredUnit();
        const double cy = std::cos(camYaw), sy = std::sin(camYaw), sp = std::sin(-camPitch), cp = std::cos(camPitch);
        // render-space right = (cos yaw, 0, -sin yaw); up ≈ (-sp*sin yaw, cp, -sp*cos yaw)
        const double rx = cy, rz = -sy, ux = -sp * sy, uy = cp, uz = -sp * cy;
        const double wx = -dx * k * rx + dy * k * ux, wy = dy * k * uy, wz = -dx * k * rz + dy * k * uz;
        pan[0] += wx; pan[1] += -wz; pan[2] += wy;  // render (x, up, -north) -> declared (x, north, up)
        frameSelection = false;
        try { writeContext(model.ctx, currentManifest, "none", selectionAssets()); } catch (const std::exception& e) { LL_WARNS("FinalverseShell") << "writeContext failed: " << e.what() << LL_ENDL; } catch (...) { LL_WARNS("FinalverseShell") << "writeContext failed" << LL_ENDL; }
    }
    void frameSelected()
    {
        if (model.ctx.scene.empty()) return;
        if (selectionAssets().empty()) { toast("Select a part to frame it (Tab or the Here list)"); return; }
        frameSelection = true;
        camDistance = 0;
        pan[0] = pan[1] = pan[2] = 0;
        try { writeContext(model.ctx, currentManifest, "geometric", selectionAssets()); } catch (...) {}
    }
    void setPresentation(const std::string& p)
    {
        presentation = p;
        model.presentation = p;
        if (!model.ctx.scene.empty()) try { writeContext(model.ctx, currentManifest, "none", selectionAssets()); } catch (const std::exception& e) { LL_WARNS("FinalverseShell") << "writeContext failed: " << e.what() << LL_ENDL; } catch (...) { LL_WARNS("FinalverseShell") << "writeContext failed" << LL_ENDL; }
    }
    // ------------------------------------------------------------------ Ω-XX universal contexts
    // Native contexts are built by the renderer from identified models (no FWD): astronomical
    // (ephemeris, Blue Marble Earth), scientific (idealised crystal / illustrative
    // microstructure), abstract (civilization graph). Every jump is recorded in the journey.
    std::string genesisDir, genesisProgress, genesisStream, genesisWorld, genesisScene, graphFile;
    void journeyPush(const std::string& label)
    {
        if (model.journey.empty() || model.journey.back() != label) model.journey.push_back(label);
        while (model.journey.size() > 24) model.journey.erase(model.journey.begin());
    }
    void writeNative(const std::string& kind, const bj::object& params, const std::string& transition)
    {
        if (!privateDir(frames)) { toast("Storm renderer directory unavailable"); return; }
        static const std::map<std::string, std::string> ids = { { "astronomical", "4f9d0c8e-0000-5000-8000-0000000000a1" },
                                                                { "scientific", "4f9d0c8e-0000-5000-8000-0000000000b2" },
                                                                { "abstract", "4f9d0c8e-0000-5000-8000-0000000000c3" } };
        bj::object ctl{ { "schema", "finalverse.storm-scene-context/0.3" }, { "sequence", ++model.controlSeq }, { "context", ids.at(kind) }, { "kind", kind },
                        { "transition", reducedMotion ? "none" : transition }, { kind, params } };
        if (reducedMotion) ctl["reduced_motion"] = true;
        ctl["quality"] = quality;
        if (!model.style.empty() && kind != "astronomical") ctl["style"] = model.style;
        if (!writePrivate(fs::path(frames) / "context.json", bj::serialize(ctl))) { toast("context.json write failed"); return; }
        navStart = Clock::now();
        model.navigating = true;
    }
    void goAstronomical(bool descend)
    {
        const double now = (double)std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        if (model.nativeKind != "astronomical" || model.simEpoch == 0) { model.simEpoch = now; model.nativeSince = Clock::now(); }
        model.simScale = descend ? 0 : 120;
        model.nativeDistanceKm = descend ? 2600 : 23000;
        // Ω-XXI: framed from 62° off the sun so the terminator, the limb and the night side show
        bj::object a{ { "time_unix", model.simEpoch }, { "time_scale", model.simScale }, { "distance_km", 23000.0 }, { "yaw", 1.08 }, { "pitch", .16 }, { "sun_relative", true } };
        if (descend) { a.erase("sun_relative"); a["descend"] = true; a["lat"] = 45.5017; a["lon"] = -73.5673; a["yaw"] = .95; a["pitch"] = .06; a["distance_km"] = 15000.0; }
        writeNative("astronomical", a, "semantic");
        model.nativeKind = "astronomical";
        model.nativeLabel = descend ? "Descending to Montréal" : "Earth · Moon";
        journeyPush(descend ? "Descent to Montréal" : "Earth from space");
        LL_INFOS("FinalverseShell") << "native astronomical descend=" << descend << LL_ENDL;
    }
    void goScientific(const std::string& modelId)
    {
        bj::object sc{ { "model", modelId } };
        if (modelId == "bcc-iron") sc["cells"] = 4;
        writeNative("scientific", sc, "semantic");
        model.nativeKind = "scientific";
        model.nativeModel = modelId;
        model.nativeLabel = modelId == "bcc-iron" ? "alpha-iron crystal (idealised BCC)" : "Tempered martensite (illustrative)";
        journeyPush(modelId == "bcc-iron" ? "Crystal structure" : "Microstructure");
        LL_INFOS("FinalverseShell") << "native scientific model=" << modelId << LL_ENDL;
    }
    std::string genesisGraph;
    void goGraph()
    {
        const bool fictional = model.genesis.active && !genesisGraph.empty();
        if (graphFile.empty() && !fictional) { toast("No civilization graph configured"); return; }
        writeNative("abstract", bj::object{ { "graph", fictional ? genesisGraph : graphFile } }, "semantic");
        model.nativeKind = "abstract";
        model.nativeLabel = fictional ? model.genesis.title + " · civilization (fictional)" : "Civilization relationships (demonstration)";
        journeyPush("Civilization graph");
    }
    // Ω-XXII rendering quality profile (presentation only; the renderer reports what it applied)
    std::string quality = std::getenv("FINALVERSE_STORM_QUALITY") ? std::getenv("FINALVERSE_STORM_QUALITY") : "high";
    void setQuality(const std::string& q)
    {
        if (q != "cinematic" && q != "high" && q != "balanced" && q != "performance") { toast("Unknown quality profile " + q); return; }
        quality = q;
        LL_INFOS("FinalverseShell") << "quality " << quality << LL_ENDL;
        if (model.nativeKind == "scientific") goScientific(model.nativeModel);
        else if (model.nativeKind == "abstract") goGraph();
        else if (model.nativeKind == "astronomical") goAstronomical(false);
        else if (!model.ctx.scene.empty()) try { writeContext(model.ctx, currentManifest, "none", selectionAssets()); } catch (const std::exception& e) { LL_WARNS("FinalverseShell") << "writeContext failed: " << e.what() << LL_ENDL; } catch (...) { LL_WARNS("FinalverseShell") << "writeContext failed" << LL_ENDL; }
        toast("Rendering quality: " + quality + " — presentation only, geometry and facts unchanged");
    }
    // ---------------------------------------------------------------- Ω-XXIV Reality Engine
    // Render engine selection: Storm (interactive only), Eevee / Cycles (refined by the Render
    // Director when the camera settles), Auto (adaptive hybrid). Any engine other than Storm
    // switches Storm to the shared physical photometry (Universal Scene Fabric), so Storm frames
    // and Cycles/Eevee refinements use the same light units and exposure.
    std::string renderEngine = std::getenv("FINALVERSE_RENDER_ENGINE") ? std::getenv("FINALVERSE_RENDER_ENGINE") : "storm";
    double atmosphereCalEv = std::getenv("FINALVERSE_STORM_ATMOSPHERE_CAL") ? std::atof(std::getenv("FINALVERSE_STORM_ATMOSPHERE_CAL")) : 0.0;
    std::string lightingIndex = std::getenv("FINALVERSE_LIGHTING_INDEX") ? std::getenv("FINALVERSE_LIGHTING_INDEX") : "";
    // Ω-XXV Cycles-baked irradiance volume (finalverse.reality.lighting-volume/1 header path)
    std::string lightingVolume = std::getenv("FINALVERSE_LIGHTING_VOLUME") ? std::getenv("FINALVERSE_LIGHTING_VOLUME") : "";
    mutable std::string lightingVolumeSha;   // computed once (photometryFor is const)
    std::string directorQuality() const
    {
        return quality == "cinematic" ? "cinematic" : quality == "performance" ? "performance" : quality == "ultra" ? "ultra" : "balanced";
    }
    void writeRenderMode()
    {
        if (!privateDir(frames)) return;
        bj::object m{ { "schema", "finalverse.render-mode/1" }, { "engine", renderEngine }, { "quality", directorQuality() } };
        writePrivate(fs::path(frames) / "render-mode.json", bj::serialize(m));
    }
    bj::object photometryFor(double el, double az) const
    {
        // fabric.py storm_photometry/to_storm (same constants; RenderLab 2.0 calibration)
        const double u = (20.0 / M_PI) / 128000.0;
        const double ev100 = el > 10 ? 12.0 : el > -2 ? 10.5 : -2.0;  // RenderLab 2.0 Cycles meter medians (day / golden / night street)
        const double H = 1.0 / (1.2 * std::exp2(ev100));
        double ev = std::log2(H / u), pre = 1.0;
        if (ev > 10.0) { pre = std::exp2(ev - 10.0); ev = 10.0; }
        const double sr = std::min(200.0, 20.0 * pre * std::exp2(atmosphereCalEv));
        const bool night = el < -2;
        bj::object ph{ { "ev100", ev100 }, { "exposure_ev", ev }, { "pre_exposure", pre }, { "sun_radiance", sr }, { "per_candela", u * pre },
                       { "emissive_scale", u * pre * 25.0 }, { "moon_irradiance", night ? 0.12 * u * pre : 0.0 }, { "night_sky_irradiance", night ? 0.03 * u * pre : 0.0 },
                       { "moon_dir", bj::array{ 38.0, std::fmod(az + 160.0, 360.0) } }, { "look", "neutral" } };
        // Ω-XXV: the irradiance volume replaces the probes (Storm checks the sun against its validity)
        if (!lightingVolume.empty()) try {
            if (lightingVolumeSha.empty()) {
                std::ifstream f(lightingVolume, std::ios::binary);
                std::stringstream ss; ss << f.rdbuf();
                const std::string raw = ss.str();
                unsigned char d[32];
                SHA256(reinterpret_cast<const unsigned char*>(raw.data()), raw.size(), d);
                for (auto b : d) { lightingVolumeSha += "0123456789abcdef"[b >> 4]; lightingVolumeSha += "0123456789abcdef"[b & 15]; }
            }
            ph["lighting_volume"] = bj::object{ { "path", lightingVolume }, { "sha256", lightingVolumeSha }, { "scale", u * pre } };
            return ph;
        } catch (...) {}
        // Cycles-baked irradiance probes for this sun, when a lighting index is configured
        if (!lightingIndex.empty()) try {
            std::ifstream f(lightingIndex);
            std::stringstream ss; ss << f.rdbuf();
            const bj::value idx = bj::parse(ss.str());
            for (auto& a : idx.at("assets").as_array()) {
                const auto& sun = a.at("sun").as_array();
                if (std::abs(sun[0].to_number<double>() - el) < .5 && std::abs(sun[1].to_number<double>() - az) < .5)
                    ph["lighting_asset"] = bj::object{ { "path", a.at("path") }, { "sha256", a.at("sha256") }, { "scale", u * pre * (el > 0 ? std::exp2(atmosphereCalEv) : 1.0) } };
            }
        } catch (...) {}
        return ph;
    }
    void setEngine(const std::string& e)
    {
        if (e != "auto" && e != "storm" && e != "eevee" && e != "cycles") { toast("Unknown render engine " + e); return; }
        renderEngine = e;
        writeRenderMode();
        if (!model.ctx.scene.empty()) try { writeContext(model.ctx, currentManifest, "none", selectionAssets()); } catch (const std::exception& e) { LL_WARNS("FinalverseShell") << "writeContext failed: " << e.what() << LL_ENDL; } catch (...) { LL_WARNS("FinalverseShell") << "writeContext failed" << LL_ENDL; }
        static const std::map<std::string, std::string> say = { { "auto", "Auto — Storm while you move, Cycles refines when you stop" },
                                                                { "storm", "Storm — interactive rendering only" },
                                                                { "eevee", "Eevee — artistic preview when the view settles" },
                                                                { "cycles", "Cycles — path-traced refinement when the view settles" } };
        toast("Render engine: " + say.at(e));
        LL_INFOS("FinalverseShell") << "render engine " << e << LL_ENDL;
    }
    void requestComparison()
    {
        if (!privateDir(frames)) return;
        bj::object m{ { "schema", "finalverse.render-mode/1" }, { "engine", renderEngine }, { "quality", directorQuality() }, { "compare", ++compareSeq } };
        writePrivate(fs::path(frames) / "render-mode.json", bj::serialize(m));
        toast("Same-camera comparison: Storm, Eevee and Cycles of this exact view (hold still)");
    }
    uint64_t compareSeq = 0;
    void setStyle(const std::string& st)
    {
        model.style = st == "default" ? std::string() : st;
        LL_INFOS("FinalverseShell") << "style " << (model.style.empty() ? "default" : model.style) << LL_ENDL;
        if (model.nativeKind == "scientific") goScientific(model.nativeModel);
        else if (model.nativeKind == "abstract") goGraph();
        else if (model.nativeKind.empty() && !model.ctx.scene.empty()) try { writeContext(model.ctx, currentManifest, "none", selectionAssets()); } catch (const std::exception& e) { LL_WARNS("FinalverseShell") << "writeContext failed: " << e.what() << LL_ENDL; } catch (...) { LL_WARNS("FinalverseShell") << "writeContext failed" << LL_ENDL; }
        toast("Style: " + (model.style.empty() ? std::string("cinematic (default)") : model.style) + " — presentation only");
    }
    void returnBack()
    {
        // Ω-XX return path: scientific -> engineering component, abstract/astronomical -> the
        // last geographic/engineering context; geographic -> Earth orbit.
        if (model.nativeKind == "scientific" || model.nativeKind == "abstract") { model.nativeKind.clear(); journeyPush(model.ctx.label); try { writeContext(model.ctx, currentManifest, "semantic", selectionAssets()); } catch (...) {} }
        else if (model.nativeKind.empty()) goAstronomical(false);
    }
    // ------------------------------------------------------------------ Ω-XX Genesis
    std::string genesisRequestId;
    Clock::time_point genesisStarted = Clock::now();
    void genesisCreate(const std::string& prompt)
    {
        if (!privateDir(genesisDir) || !privateDir(frames)) { toast("Genesis is not configured"); return; }
        if (prompt.size() < 3 || prompt.size() > 600) { toast("Describe the world in 3–600 characters"); return; }
        genesisRequestId = LLUUID::generateNewID().asString();
        genesisStream = (fs::path(frames) / ("genesis-" + genesisRequestId.substr(0, 8) + ".jsonl")).string();
        genesisWorld.clear();
        model.genesis = Model::Genesis{};
        model.ai = AiCard{};  // the Genesis panel replaces any open answer card
        model.genesis.active = true;
        model.genesis.stage = "understanding";
        model.genesis.requestId = genesisRequestId;
        genesisStarted = Clock::now();
        // grow it beside the Montréal dataset (hybrid world), camera on the campus site
        if (model.ctx.entity != startEntity) navigate(startEntity);
        genesisScene = model.ctx.scene;
        userCamera = true; camYaw = 3.9; camPitch = -.16; camDistance = 560;
        pan[0] = 620 - model.ctx.focus[0]; pan[1] = -250 - model.ctx.focus[1]; pan[2] = 0;
        bj::object req{ { "schema", "finalverse.genesis-request/1" }, { "request_id", genesisRequestId }, { "prompt", prompt }, { "stream", genesisStream } };
        if (!model.style.empty()) req["style"] = model.style;
        writePrivate(fs::path(genesisDir) / ("request-" + genesisRequestId + ".json"), bj::serialize(req));
        journeyPush("Genesis: " + prompt.substr(0, 40));
        try { writeContext(model.ctx, currentManifest, "none", {}); } catch (const std::exception& e) { toast(e.what()); }
        LL_INFOS("FinalverseShell") << "genesis request id=" << genesisRequestId << " prompt=" << prompt << LL_ENDL;
    }
    // Ω-XXI: the owner's approval of a Genesis draft, produced only by the confirmation dialog.
    void genesisPublishApproved()
    {
        if (genesisWorld.empty() || model.genesis.phase != "complete") { toast("Only a completed Genesis draft can be published"); return; }
        const std::string owner = ownerPrincipal();
        if (owner.empty()) { toast("No owner identity is available for approval"); return; }
        const std::string id = LLUUID::generateNewID().asString();
        bj::object req{ { "schema", "finalverse.genesis-publication-request/1" }, { "request_id", id }, { "world", genesisWorld },
                        { "approval", bj::object{ { "schema", "finalverse.owner-approval/1" }, { "decision", "approved" }, { "principal", owner }, { "world", genesisWorld },
                                                  { "via", "FINALVERSE Viewer confirmation dialog" }, { "version", model.genesis.versions },
                                                  { "statement", "Publish Genesis draft '" + model.genesis.title + "' (pavilion v" + std::to_string(model.genesis.versions) + ") to the live world" },
                                                  { "approved_at", (int64_t)std::time(nullptr) } } } };
        writePrivate(fs::path(genesisDir) / ("publish-" + id + ".json"), bj::serialize(req));
        model.genesis.pubStage = "publishing";
        model.genesis.pubMessage = "Publishing…";
        LL_INFOS("FinalverseShell") << "genesis publication approved by owner=" << owner << " world=" << genesisWorld << " version=" << model.genesis.versions << LL_ENDL;
    }
    void genesisRollback(int version)
    {
        if (!privateDir(genesisDir)) return;
        const std::string id = LLUUID::generateNewID().asString();
        bj::object req{ { "schema", "finalverse.genesis-refine-request/1" }, { "request_id", id }, { "rollback_to", version }, { "world", genesisWorld } };
        writePrivate(fs::path(genesisDir) / ("refine-" + id + ".json"), bj::serialize(req));
        toast("Rolling back to pavilion v" + std::to_string(version));
    }
    // Ω-XXI: a staged refinement job (Genesis -> Blender/Forge -> validation -> atomic swap).
    void genesisRefine(const std::string& prompt, const std::string& job)
    {
        if (!privateDir(genesisDir)) { toast("Genesis is not configured"); return; }
        if (prompt.size() < 3 || prompt.size() > 600) { toast("Describe the refinement in 3–600 characters"); return; }
        const std::string id = LLUUID::generateNewID().asString();
        bj::object req{ { "schema", "finalverse.genesis-refine-request/1" }, { "request_id", id }, { "prompt", prompt }, { "world", genesisWorld } };
        if (!job.empty()) req["job"] = job;
        writePrivate(fs::path(genesisDir) / ("refine-" + id + ".json"), bj::serialize(req));
        if (job.empty()) toast("Refinement scheduled · the current asset stays until the validated version replaces it");
        LL_INFOS("FinalverseShell") << "genesis refine id=" << id << " job=" << job << " prompt=" << prompt << LL_ENDL;
    }
    void pollGenesis()
    {
        if (!model.genesis.active) return;
        auto& g = model.genesis;
        g.elapsed = std::chrono::duration<double>(Clock::now() - genesisStarted).count();
        if (auto raw = readSmall(genesisProgress, 1 << 20); !raw.empty())
            try
            {
                auto j = bj::parse(raw).as_object();
                if (str(j, "request_id") == genesisRequestId)
                {
                    g.stage = str(j, "phase");
                    g.phase = str(j, "phase");
                    if (auto* p = j.if_contains("progress")) g.progress = num(*p);
                    g.title = str(j, "title", g.title);
                    g.reality = str(j, "reality", g.reality);
                    g.error = str(j, "error", g.error);
                    if (auto* m2 = j.if_contains("model"); m2 && m2->is_object()) { g.model = str(m2->as_object(), "model"); if (auto* sec = m2->as_object().if_contains("seconds")) g.modelSeconds = num(*sec); }
                    if (auto* fsrc = j.if_contains("field_sources"); fsrc && fsrc->is_object()) for (auto& [k, x] : fsrc->as_object()) g.fieldSources[std::string(k)] = x.is_string() ? std::string(x.as_string()) : "";
                    if (auto* sm = j.if_contains("summary"); sm && sm->is_object()) g.summary = bj::serialize(*sm);
                    g.refined = str(j, "refined", g.refined);
                    g.quality = str(j, "quality", g.quality);
                    if (const std::string gp = str(j, "graph"); !gp.empty()) genesisGraph = gp;  // Ω-XXI fictional civilization graph
                    if (auto* st = j.if_contains("stages"); st && st->is_array())
                    {
                        g.stages.clear();
                        for (auto& x : st->as_array())
                            if (x.is_object()) g.stages.push_back({ str(x.as_object(), "id"), str(x.as_object(), "label"), str(x.as_object(), "state"), x.as_object().contains("seconds") ? num(x.as_object().at("seconds")) : 0.0 });
                    }
                    if (auto* vs = j.if_contains("versions"); vs && vs->is_array() && !vs->as_array().empty())
                    {
                        g.versions = (int)vs->as_array().size();
                        auto& last = vs->as_array().back().as_object();
                        g.versionLabel = "Pavilion v" + std::to_string((int)num(last.at("version"))) + " · " + str(last, "source");
                    }
                    if (auto* pb = j.if_contains("publication"); pb && pb->is_object())
                    {
                        g.pubStage = str(pb->as_object(), "stage");
                        g.pubMessage = str(pb->as_object(), "message");
                        g.pubReceipt = str(pb->as_object(), "receipt");
                    }
                    if (auto* an = j.if_contains("anchors"); an && an->is_object())
                        for (auto& [k, x] : an->as_object())
                            if (x.is_array() && x.as_array().size() == 5)
                            {
                                std::array<double, 5> v{};
                                for (int i = 0; i < 5; ++i) v[i] = num(x.as_array()[i]);
                                model.genesisAnchors[std::string(k)] = v;
                            }
                    const std::string w = str(j, "world");
                    if (!w.empty() && w != genesisWorld)
                    {
                        genesisWorld = w;
                        g.world = w;
                        if (model.nativeKind.empty() && model.ctx.scene == genesisScene) try { writeContext(model.ctx, currentManifest, "none", {}); } catch (const std::exception& e) { LL_WARNS("FinalverseShell") << "writeContext failed: " << e.what() << LL_ENDL; } catch (...) { LL_WARNS("FinalverseShell") << "writeContext failed" << LL_ENDL; }
                        LL_INFOS("FinalverseShell") << "genesis world=" << w << " title=" << g.title << LL_ENDL;
                    }
                }
            }
            catch (...) {}
        if (auto raw = readSmall(fs::path(frames) / "genesis-status.json", 1 << 20); !raw.empty())
            try
            {
                auto j = bj::parse(raw).as_object();
                if (str(j, "world") == genesisWorld && !genesisWorld.empty())
                {
                    auto u = [&](const char* k) { auto* x = j.if_contains(k); return x ? (uint64_t)num(*x) : 0ull; };
                    g.applied = u("applied"); g.refused = u("refused"); g.triangles = u("triangles"); g.objects = u("objects"); g.queued = u("queued");
                    if (auto* x = j.if_contains("frame_ms_p50")) g.frameP50 = num(*x);
                    if (auto* x = j.if_contains("frame_ms_p95")) g.frameP95 = num(*x);
                    g.style = str(j, "style", g.style);
                    g.resident.clear();
                    if (auto* r = j.if_contains("resident"); r && r->is_object()) for (auto& [k, x] : r->as_object()) g.resident[std::string(k)] = (int)num(x);
                }
            }
            catch (...) {}
    }

    void resetCamera() { userCamera = false; camDistance = 0; pan[0] = pan[1] = pan[2] = 0; frameSelection = false; if (!model.ctx.scene.empty()) try { writeContext(model.ctx, currentManifest, "geometric", {}); } catch (...) {} }

    void refreshHistory()
    {
        char* js = nullptr;
        size_t len = 0;
        if (!history || fv_spatial_history_json(history, &js, &len) != FV_SPATIAL_OK) return;
        try
        {
            auto h = bj::parse(std::string_view(js, len)).as_object();
            model.history.clear();
            model.historyEntities.clear();
            for (auto& e : h.at("entries").as_array()) { model.history.push_back(str(e.as_object(), "label")); model.historyEntities.push_back(str(e.as_object(), "entity")); }
            model.historyCursor = h.at("cursor").to_number<size_t>();
        }
        catch (...) {}
        fv_spatial_free(js);
    }
    void back(bool forward)
    {
        char* js = nullptr;
        size_t len = 0;
        if (!history || (forward ? fv_spatial_history_forward(history, &js, &len) : fv_spatial_history_back(history, &js, &len)) != FV_SPATIAL_OK)
        {
            toast(forward ? "No later context" : "No earlier context");
            return;
        }
        try
        {
            auto e = bj::parse(std::string_view(js, len)).as_object();
            navigate(str(e, "entity"), {}, false, str(e, "kind"));
        }
        catch (...) {}
        fv_spatial_free(js);
        refreshHistory();
    }

    // ------------------------------------------------------------------ AI Spatial Navigator
    // ------------------------------------------------------------------ Ω-XIX creation
    static bool creationIntent(const std::string& text)
    {
        static const std::regex verbs("\\b(create|build|design|set up|add|make|furnish|lay out)\\b", std::regex::icase);
        return std::regex_search(text, verbs);
    }
    void creationRequest(bj::object req)
    {
        if (!privateDir(creationDir)) { toast("The World Director is not configured"); return; }
        creationRequestId = LLUUID::generateNewID().asString();
        req["schema"] = "finalverse.creation-request/0.1";
        req["id"] = creationRequestId;
        creationStarted = Clock::now();
        model.creation.stage = "working";
        writePrivate(fs::path(creationDir) / "request.json", bj::serialize(req));
        LL_INFOS("FinalverseShell") << "creation request kind=" << str(req, "kind") << " id=" << creationRequestId << LL_ENDL;
    }
    void create(const std::string& text)
    {
        model.ai = AiCard{};  // the creation card replaces any previous answer
        model.creation = Model::Creation{};
        model.creation.request = text;
        model.creation.message = "The World Director is proposing a typed creation plan…";
        creationRequest({ { "kind", "create" }, { "text", text }, { "context_entity", model.ctx.entity } });
    }
    void creationEdit(const std::string& op, const std::string& object, bj::value value)
    {
        if (model.creation.draftId.empty() || model.creation.published) return;
        model.creation.message = "Applying " + op + "…";
        creationRequest({ { "kind", "edit" }, { "draft_id", model.creation.draftId }, { "op", op }, { "object", object }, { "value", value } });
    }
    void creationHistory(bool redo)
    {
        if (model.creation.draftId.empty() || model.creation.published) return;
        creationRequest({ { "kind", redo ? "redo" : "undo" }, { "draft_id", model.creation.draftId } });
    }
    void previewDraft(bool first)
    {
        if (creationPreview.empty() || !privateDir(frames)) return;
        const auto& pv = creationPreview;
        auto& focus = pv.at("focus").as_object();
        std::vector<std::string> hl;
        for (auto& o : model.creation.objects) if (o.id == model.creation.selected) hl.push_back(o.sha);
        bj::object ctl{ { "schema", "finalverse.storm-scene-context/0.2" }, { "sequence", ++model.controlSeq }, { "context", str(pv, "context_id") },
                        { "fwd", str(pv, "fwd") }, { "cas", str(pv, "cas") }, { "definition_sha256", str(pv, "definition_sha256") },
                        { "focus", bj::object{ { "center", focus.at("center") }, { "extent", focus.at("extent") } } },
                        { "transition", reducedMotion ? "none" : (first ? "semantic" : "none") }, { "live", false }, { "orbit", false } };
        if (reducedMotion) ctl["reduced_motion"] = true;
        bj::object cam{ { "yaw", first ? .35 : camYaw }, { "pitch", first ? -.55 : camPitch } };
        if (first) { camYaw = .35; camPitch = -.55; camDistance = 0; }
        if (camDistance > 0 && !first) cam["distance_m"] = camDistance;
        ctl["camera"] = cam;
        bj::array h;
        for (auto& x : hl) h.push_back(bj::value(x));
        ctl["highlight"] = h;
        writePrivate(fs::path(frames) / "context.json", bj::serialize(ctl));
        model.creation.previewActive = true;
        navStart = Clock::now();
        model.navigating = true;
    }
    void selectDraftObject(const std::string& id)
    {
        model.creation.selected = id;
        previewDraft(false);
    }
    void pollCreation()
    {
        if (creationRequestId.empty() || model.creation.stage != "working") return;
        if (Clock::now() - creationStarted > std::chrono::seconds(180)) { model.creation.stage = "refused"; model.creation.message = "The World Director did not answer within 180 s; nothing changed."; return; }
        auto raw = readSmall(fs::path(creationDir) / "status.json", 4 << 20);
        if (raw.empty()) return;
        try
        {
            auto j = bj::parse(raw).as_object();
            if (str(j, "schema") != "finalverse.creation-status/0.1" || str(j, "id") != creationRequestId) return;
            const std::string stage = str(j, "stage");
            if (stage == "working") return;
            auto& c = model.creation;
            c.message = str(j, "message");
            c.seconds = std::chrono::duration<double>(Clock::now() - creationStarted).count();
            if (stage == "refused") { c.stage = c.draftId.empty() ? "refused" : "preview_ready"; toast(c.message); LL_INFOS("FinalverseShell") << "creation refused: " << c.message << LL_ENDL; return; }
            auto& d = j.at("draft").as_object();
            const bool first = c.draftId != str(d, "draft_id");
            c.draftId = str(d, "draft_id");
            c.revision = d.at("revision").to_number<uint64_t>();
            c.name = str(d, "name");
            for (auto& ch : c.name) if (ch == '_') ch = ' ';
            c.summary = str(d, "summary");
            c.zone = str(d, "zone_label");
            auto& v = d.at("validation").as_object();
            c.valid = v.at("passed").as_bool();
            c.findings.clear();
            for (auto& f : v.at("findings").as_array()) c.findings.push_back(str(f.as_object(), "message"));
            c.checks.clear();
            for (auto& kv : v.at("checks").as_object()) c.checks.push_back(std::string(kv.key()) + (kv.value().as_bool() ? " ✓" : " ✕"));
            c.objects.clear();
            for (auto& o : d.at("objects").as_array())
            {
                auto& x = o.as_object();
                Model::CreationObject co{ str(x, "id"), str(x, "label"), str(x, "asset"), str(x, "material"), str(x, "sha256") };
                co.x = num(x.at("position").as_array()[0]);
                co.y = num(x.at("position").as_array()[1]);
                co.rot = num(x.at("rotation_deg"));
                c.objects.push_back(co);
            }
            if (c.selected.empty() || std::none_of(c.objects.begin(), c.objects.end(), [&](auto& o) { return o.id == c.selected; }))
                c.selected = c.objects.empty() ? std::string() : c.objects.front().id;
            auto& h = d.at("history").as_object();
            c.histCursor = h.at("cursor").to_number<size_t>();
            c.histSize = h.at("revisions").as_array().size();
            c.edits.clear();
            for (auto& e : d.at("edits").as_array()) c.edits.push_back(str(e.as_object(), "description"));
            if (auto* pv = d.if_contains("provenance")) c.model = str(pv->as_object(), "model");
            if (auto* st = d.if_contains("steps"))
                for (auto& s2 : st->as_array()) if (str(s2.as_object(), "stage") == "plan" && s2.as_object().contains("seconds")) c.planSeconds = num(s2.as_object().at("seconds"));
            c.published = str(d.at("publication").as_object(), "status") == "published";
            creationPreview = d.at("preview").as_object();
            c.stage = "preview_ready";
            LL_INFOS("FinalverseShell") << "creation preview draft=" << c.draftId << " revision=" << c.revision << " objects=" << c.objects.size() << " valid=" << c.valid
                                        << " seconds=" << fmt(c.seconds, 1) << " " << c.message << LL_ENDL;
            previewDraft(first);
        }
        catch (const std::exception& e) { LL_WARNS("FinalverseShell") << "creation status: " << e.what() << LL_ENDL; }
    }
    std::string ownerPrincipal() const
    {
        const char* tokenPath = std::getenv("FINALVERSE_LIVE_TOKENS");
        if (!tokenPath) return {};
        try
        {
            auto j = bj::parse(readSmall(tokenPath, 65536)).as_object();
            for (auto& kv : j.at("tokens").as_object()) { std::string k(kv.key()); if (k.rfind("owner:", 0) == 0) return k.substr(6); }
        }
        catch (...) {}
        return {};
    }
    // Called only from the confirmation dialog's Approve action (the owner's explicit decision).
    void publishApproved()
    {
        auto& c = model.creation;
        if (c.draftId.empty() || !c.valid || c.published) { toast("Only a valid, unpublished draft can be published"); return; }
        if (!privateDir(publisherDir)) { toast("The publisher is not configured"); return; }
        const std::string owner = ownerPrincipal();
        if (owner.empty()) { toast("No owner identity is available for approval"); return; }
        publishRequestId = LLUUID::generateNewID().asString();
        bj::object req{ { "schema", "finalverse.publication-request/0.1" }, { "id", publishRequestId }, { "draft_id", c.draftId }, { "revision", c.revision },
                        { "approval", bj::object{ { "decision", "approved" }, { "principal", owner }, { "via", "FINALVERSE Viewer confirmation dialog" },
                                                  { "statement", "Publish draft '" + c.name + "' revision " + std::to_string(c.revision) + " to the live world" },
                                                  { "approved_at", (int64_t)std::time(nullptr) } } } };
        writePrivate(fs::path(publisherDir) / "request.json", bj::serialize(req));
        c.pubStage = "publishing";
        c.pubMessage = "Publishing…";
        c.pubSteps.clear();
        LL_INFOS("FinalverseShell") << "publication approved by owner=" << owner << " draft=" << c.draftId << " revision=" << c.revision << LL_ENDL;
    }
    void pollPublisher()
    {
        auto& c = model.creation;
        if (publishRequestId.empty() || c.pubStage != "publishing") return;
        auto raw = readSmall(fs::path(publisherDir) / "status.json", 1 << 20);
        if (raw.empty()) return;
        try
        {
            auto j = bj::parse(raw).as_object();
            if (str(j, "id") != publishRequestId) return;
            c.pubSteps.clear();
            if (auto* st = j.if_contains("steps")) for (auto& s2 : st->as_array()) c.pubSteps.push_back(str(s2.as_object(), "step"));
            c.pubMessage = str(j, "message");
            const std::string stage = str(j, "stage");
            if (stage == "published")
            {
                c.pubStage = "published";
                c.published = true;
                auto& r = j.at("receipt").as_object();
                c.receipt = "catalog edition " + std::to_string(r.at("spatialdb").as_object().at("catalog_edition").to_number<int64_t>()) + " · MutSea revision " +
                            std::to_string(r.at("mutsea").as_object().at("head_after").to_number<int64_t>());
                const std::string lab = str(r.at("spatialdb").as_object(), "lab_entity");
                LL_INFOS("FinalverseShell") << "publication done " << c.receipt << " lab=" << lab << " total_s=" << fmt(num(r.at("timings").as_object().at("total_s")), 2) << LL_ENDL;
                model.creation.previewActive = false;
                navigate(lab);  // the published lab, served by SpatialDB from the new edition
            }
            else if (stage == "refused") { c.pubStage = "refused"; toast("Publication refused: " + c.pubMessage); LL_INFOS("FinalverseShell") << "publication refused: " << c.pubMessage << LL_ENDL; }
        }
        catch (const std::exception& e) { LL_WARNS("FinalverseShell") << "publisher status: " << e.what() << LL_ENDL; }
    }

    // Ω-XIX: palette entity search over FVP SPATIAL.DISCOVER (results already scope-filtered).
    void search(const std::string& q)
    {
        model.searchQuery = q;
        model.found.clear();
        if (q.size() < 2 || !client) return;
        bj::object out;
        std::string why;
        if (call("SPATIAL.DISCOVER", { { "query", q }, { "limit", 6 } }, out, why) != FV_SPATIAL_OK) return;
        for (auto& e : out.at("entities").as_array())
        {
            auto& o = e.as_object();
            model.found.push_back({ str(o, "entity"), str(o, "label"), str(o, "kind"), str(o, "domain") });
        }
    }
    // Set from the UI thread directly (the engine may be inside a synchronous route execution).
    std::atomic<bool> aiCancel{false};
    std::string lastAsk;
    bool navigator2 = false;  // Ω-XXI: the ask bar speaks to the Civilization Navigator 2.0
    void ask(const std::string& text)
    {
        if (model.reality.active) { realityAsk(text); return; }   // Ω-XXVI typed reality operations
        if (!navigator2 && !creationDir.empty() && creationIntent(text) && !std::regex_search(text, std::regex("\\b(take me|go to|show me|navigate)\\b", std::regex::icase)))
        {
            create(text);
            return;
        }
        aiCancel = false;
        lastAsk = text;
        model.ai = AiCard{};
        model.ai.query = text;
        if (!privateDir(navigatorDir))
        {
            // No model channel: deterministic discovery only, labelled as such.
            bj::object out;
            std::string why;
            if (call("SPATIAL.DISCOVER", { { "query", text }, { "limit", 1 } }, out, why) == FV_SPATIAL_OK && !out.at("entities").as_array().empty())
            {
                auto& e = out.at("entities").as_array()[0].as_object();
                model.ai.stage = "done";
                model.ai.title = "Search (no model configured)";
                model.ai.message = "Best match: " + str(e, "label");
                navigate(str(e, "entity"));
            }
            else { model.ai.stage = "refused"; model.ai.message = "No AI navigator is configured and search found nothing."; }
            return;
        }
        aiRequestId = LLUUID::generateNewID().asString();
        aiStarted = Clock::now();
        bj::object req{ { "schema", navigator2 ? "finalverse.navigator-request/2" : "finalverse.spatial-navigation-request/0.1" }, { "id", aiRequestId }, { "text", text },
                        { "context_entity", model.ctx.entity }, { "selected_entity", model.selected } };
        if (!model.geoPick.id.empty()) req["picked_building"] = model.geoPick.id;   // Ω-XXV: a mapped building the user clicked
        if (navigator2)
        {
            if (!model.nativeKind.empty()) req["native_label"] = model.nativeLabel;
            if (!model.style.empty()) req["style"] = model.style;
            if (!genesisWorld.empty()) req["genesis_world"] = genesisWorld;
        }
        model.ai.id = aiRequestId;
        model.ai.stage = "planning";
        model.ai.title = text;
        model.ai.message = navigator2 ? "The Civilization Navigator is choosing a typed operation…" : "The local model is proposing a typed navigation plan…";
        writePrivate(fs::path(navigatorDir) / "request.json", bj::serialize(req));
        LL_INFOS("FinalverseShell") << "ai request id=" << aiRequestId << " text=" << text << LL_ENDL;
    }
    void pollAi()
    {
        if (aiRequestId.empty() || model.ai.stage != "planning") return;
        if (aiCancel)
        {
            model.ai.stage = "cancelled";
            model.ai.message = "Cancelled before any step ran; nothing was executed.";
            LL_INFOS("FinalverseShell") << "ai cancelled id=" << aiRequestId << " stage=planning" << LL_ENDL;
            aiRequestId.clear();
            return;
        }
        if (Clock::now() - aiStarted > std::chrono::seconds(120))
        {
            model.ai.stage = "refused";
            model.ai.message = "The AI navigator did not answer within 120 s; nothing was executed.";
            return;
        }
        auto raw = readSmall(fs::path(navigatorDir) / "status.json", 1 << 20);
        if (raw.empty()) return;
        try
        {
            auto j = bj::parse(raw).as_object();
            const bool v2 = str(j, "schema") == "finalverse.navigator-status/2";
            if ((!v2 && str(j, "schema") != "finalverse.spatial-navigation-status/0.1") || str(j, "id") != aiRequestId) return;
            const std::string stage = str(j, "stage");
            if (stage == "planning") return;
            AiCard& c = model.ai;
            if (v2)
            {
                c.v2 = true;
                c.operation = str(j, "operation");
                c.intent = str(j, "intent");
                c.authority = str(j, "authority");
                if (auto* a = j.if_contains("actions"); a && a->is_array())
                    for (auto& x : a->as_array())
                    {
                        if (!x.is_object()) continue;
                        auto& o = x.as_object();
                        if (str(o, "do") == "offer") c.offers.push_back({ str(o, "label"), str(o, "ask") });
                        else c.actions.push_back(bj::serialize(o));
                    }
            }
            c.stage = stage;
            c.message = str(j, "message");
            c.policy = str(j, "policy");
            c.model = str(j, "model");
            c.planSeconds = std::chrono::duration<double>(Clock::now() - aiStarted).count();
            if (auto* p = j.if_contains("plan_lines")) for (auto& x : p->as_array()) c.plan.push_back(std::string(x.as_string()));
            if (auto* r = j.if_contains("route"))
                for (auto& x : r->as_array()) { c.route.push_back(str(x.as_object(), "entity")); c.routeLabels.push_back(str(x.as_object(), "label")); }
            if (auto* mi = j.if_contains("missing")) for (auto& x : mi->as_array()) c.missing.push_back(std::string(x.as_string()));
            if (stage == "operation")
            {
                c.planSeconds = std::chrono::duration<double>(Clock::now() - aiStarted).count();
                c.stage = "executing";
                for (size_t i = 0; i < c.actions.size(); ++i)
                {
                    model.ai.executing = i + 1;
                    publish();
                    try { runAction(bj::parse(c.actions[i]).as_object()); }
                    catch (const std::exception& e) { model.ai.stage = "refused"; model.ai.message = std::string("Action failed: ") + e.what(); return; }
                }
                model.ai.stage = "done";
                LL_INFOS("FinalverseShell") << "ai operation=" << c.operation << " intent=" << c.intent << " authority=" << c.authority << " actions=" << c.actions.size()
                                            << " seconds=" << fmt(c.planSeconds, 1) << LL_ENDL;
                return;
            }
            if (stage == "answered")
            {
                c.answer = str(j, "answer");
                c.general = str(j, "general_knowledge");
                c.subject = str(j, "subject");
                if (auto* f = j.if_contains("facts"))
                    for (auto& x : f->as_array()) c.facts.push_back({ str(x.as_object(), "class"), str(x.as_object(), "text") });
                c.stage = "done";
                for (auto& a : c.actions) try { auto o = bj::parse(a).as_object(); if (str(o, "do") != "model") runAction(o); } catch (...) {}
                LL_INFOS("FinalverseShell") << "ai answered operation=" << c.operation << " subject=" << c.subject << " facts=" << c.facts.size() << " seconds=" << fmt(c.planSeconds, 1) << LL_ENDL;
                return;
            }
            LL_INFOS("FinalverseShell") << "ai status stage=" << stage << " route=" << c.route.size() << " seconds=" << fmt(c.planSeconds, 1) << " " << c.message << LL_ENDL;
            if (stage == "ready" && !c.route.empty())
            {
                // Deterministic execution of the validated route through FVP NAVIGATE.
                const auto route = c.route;
                const std::string capability = str(j, "capability");
                c.stage = "executing";
                for (size_t i = 0; i < route.size(); ++i)
                {
                    if (aiCancel)
                    {
                        model.ai.stage = "cancelled";
                        model.ai.message = "Cancelled after " + std::to_string(i) + " of " + std::to_string(route.size()) + " steps; navigation stopped where it was.";
                        LL_INFOS("FinalverseShell") << "ai cancelled id=" << aiRequestId << " after_steps=" << i << LL_ENDL;
                        return;
                    }
                    model.ai.executing = i + 1;
                    publish();
                    const bool last = i + 1 == route.size();
                    if (route[i] == model.ctx.entity && !last) continue;
                    if (!navigate(route[i], last ? capability : std::string())) { model.ai.stage = "refused"; model.ai.message = "Execution stopped: " + (model.toasts.empty() ? std::string() : model.toasts.back().first); return; }
                    waitSettled(last ? 0.2 : (reducedMotion ? .4 : 1.35));
                }
                model.ai.stage = "done";
            }
        }
        catch (const std::exception& e) { LL_WARNS("FinalverseShell") << "navigator status: " << e.what() << LL_ENDL; }
    }
    // Ω-XXI typed Viewer actions from Navigator 2.0. Each maps to an existing, user-reachable
    // handler (palette, buttons, Genesis panel); none mutates authoritative world state. Owner
    // authority (publication) only opens the approval dialog.
    void runAction(const bj::object& a)
    {
        const std::string d = str(a, "do");
        LL_INFOS("FinalverseShell") << "ai action " << d << " " << bj::serialize(a).substr(0, 160) << LL_ENDL;
        if (d == "native")
        {
            const std::string n = str(a, "native");
            if (n == "astro") goAstronomical(false);
            else if (n == "descend") goAstronomical(true);
            else if (n == "crystal") goScientific("bcc-iron");
            else if (n == "micro") goScientific("microstructure");
            else if (n == "graph") goGraph();
            else throw std::runtime_error("unknown native context " + n);
        }
        else if (d == "home") { model.nativeKind.clear(); navigate(startEntity); }
        else if (d == "return") returnBack();
        else if (d == "campus" || d == "laboratory") enterAnchor(d == "campus" ? "campus" : "laboratory");
        else if (d == "style") setStyle(str(a, "style"));
        else if (d == "sun")
        {
            model.sunSet = true;
            model.sunElevation = llclamp(num(a.at("elevation_deg")), -30.0, 89.0);
            model.sunAzimuth = num(a.at("azimuth_deg"));
            if (model.nativeKind.empty() && !model.ctx.scene.empty()) writeContext(model.ctx, currentManifest, "none", selectionAssets());
            toast("Sun " + fmt(model.sunElevation, 0) + "° — presentation only");
        }
        else if (d == "camera")
        {
            const std::string p = str(a, "preset");
            if (p == "aerial") { userCamera = true; camPitch = -.42; camDistance = std::max(camDistance, 420.0); }
            else if (p == "eye_level") { userCamera = true; camPitch = -.06; camDistance = camDistance > 0 ? std::min(camDistance, 160.0) : 160.0; }
            else if (p == "orbit") orbit = true;
            if (model.nativeKind.empty() && !model.ctx.scene.empty()) writeContext(model.ctx, currentManifest, "geometric", selectionAssets());
        }
        else if (d == "genesis")
        {
            const std::string prompt = str(a, "prompt");
            // place-scoped creation inside a building stays with the Ω-XIX World Director
            if (!creationDir.empty() && model.nativeKind.empty() && model.ctx.domain == "architectural") create(prompt);
            else genesisCreate(prompt);
        }
        else if (d == "refine") genesisRefine(str(a, "prompt"), str(a, "job"));
        else if (d == "publish") { model.publishRequests++; toast("Publication needs the owner's approval"); }
        else throw std::runtime_error("unknown action " + d);
    }
    void enterAnchor(const std::string& name)
    {
        auto it = model.genesisAnchors.find(name);
        if (it == model.genesisAnchors.end())
        {
            if (name == "campus" && !genesisWorld.empty()) it = model.genesisAnchors.emplace("campus", std::array<double, 5>{ 620, -230, 0, .75, 480 }).first;
            else { toast(genesisWorld.empty() ? "Create a campus first: Genesis publishes its laboratory when it is built" : "The laboratory is still being generated"); throw std::runtime_error("no " + name + " anchor yet"); }
        }
        if (model.ctx.entity != startEntity || !model.nativeKind.empty()) { model.nativeKind.clear(); navigate(startEntity); }
        const auto& v = it->second;
        userCamera = true; camYaw = v[3]; camPitch = name == "laboratory" ? -.08 : -.2; camDistance = v[4];
        pan[0] = v[0] - model.ctx.focus[0]; pan[1] = v[1] - model.ctx.focus[1]; pan[2] = v[2];
        writeContext(model.ctx, currentManifest, "geometric", {});
        journeyPush(name == "laboratory" ? "Laboratory (Genesis)" : "Generated campus");
    }
    void waitSettled(double dwell)
    {
        const auto t0 = Clock::now();
        while (!stop && !aiCancel && std::chrono::duration<double>(Clock::now() - t0).count() < 6.0)
        {
            tickFrames();
            tickLive();
            publish();
            auto f = frame;
            if (f && f->controlSeq >= model.controlSeq && f->settled && std::chrono::duration<double>(Clock::now() - t0).count() >= dwell) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }
        model.navigating = false;
    }

    // ------------------------------------------------------------------ live world (Ω-XVII.3 paths)
    static std::pair<std::string, uint16_t> hostPort(const std::string& s)
    {
        auto c = s.rfind(':');
        return c == std::string::npos ? std::make_pair(s, (uint16_t)0) : std::make_pair(s.substr(0, c), (uint16_t)std::atoi(s.substr(c + 1).c_str()));
    }
    void startLive()
    {
        const char* tokenPath = std::getenv("FINALVERSE_LIVE_TOKENS");
        if (!tokenPath) return;
        try
        {
            auto j = bj::parse(readSmall(tokenPath, 65536)).as_object();
            world = str(j, "world");
            region = str(j, "region");
            std::tie(sessionHost, sessionPort) = hostPort(str(j, "session"));
            std::tie(replicationHost, replicationPort) = hostPort(str(j, "replication"));
            for (auto& [k, v] : j.at("tokens").as_object()) tokens[std::string(k)] = std::string(v.as_string());
            observer = tokens.at("observer");
        }
        catch (const std::exception& e) { LL_WARNS("FinalverseShell") << "live tokens: " << e.what() << LL_ENDL; return; }
        if (const char* fwd = std::getenv("FINALVERSE_LIVE_FWD"))
            try
            {
                const bj::value d = bj::parse(readSmall(fwd, 8 << 20));
                std::map<std::string, bool> residentAsset;
                for (auto& a : d.as_object().at("assets").as_array())
                {
                    bool r = false;
                    for (auto& s : a.as_object().at("source_ids").as_array()) r = r || std::string(s.as_string()).starts_with("resident-");
                    residentAsset[str(a.as_object(), "id")] = r;
                }
                for (auto& b : d.as_object().at("simulation_bindings").as_array())
                    if (residentAsset[str(b.as_object(), "asset_id")]) boundBodies.insert(str(b.as_object(), "entity_id"));
            }
            catch (...) {}
        if (const char* reg = std::getenv("FINALVERSE_GEO_REGISTRATION"))
        {
            auto raw = readSmall(reg, 16384);
            try
            {
                auto j = bj::parse(raw).as_object();
                registrationRevision = j.at("revision").to_number<uint64_t>();
                char e[256] = {};
                if (fv_wc_registration_open(raw.data(), raw.size(), world.c_str(), region.c_str(), registrationRevision, &registration, e, sizeof e) == 0)
                    model.registrationLabel = j.at("validation").as_object().at("surveyed").as_bool() ? "Surveyed registration" : "Presentation-only registration · not surveyed";
                else model.registrationLabel = std::string("Registration refused: ") + e;
            }
            catch (...) {}
        }
        ms_replica_config cfg{};
        cfg.struct_size = sizeof cfg;
        cfg.host = replicationHost.c_str();
        cfg.port = replicationPort;
        cfg.token = observer.c_str();
        if (!parseUuid(world, cfg.world) || !parseUuid(region, cfg.region)) return;
        std::string checkpoint;
        if (const char* c = std::getenv("FINALVERSE_LIVE_CHECKPOINT")) checkpoint = c;
        cfg.checkpoint_path = checkpoint.empty() ? nullptr : checkpoint.c_str();
        if (ms_replica_start(&cfg, &replica) == MS_REPLICA_OK) model.liveConfigured = true;
    }
    uint64_t lastLiveVersion = UINT64_MAX;
    std::vector<ms_replica_entity> entities;
    void tickLive()
    {
        if (!replica) return;
        model.live.struct_size = sizeof model.live;
        const auto previousState = model.live.state;
        ms_replica_get_status(replica, &model.live);
        if (model.live.state != previousState)
            LL_INFOS("FinalverseShell") << "live state " << (int)previousState << " -> " << (int)model.live.state << " revision=" << model.live.revision
                                        << " resyncs=" << model.live.resyncs << " reconnects=" << model.live.reconnects << LL_ENDL;
        if (model.live.version != lastLiveVersion)
        {
            lastLiveVersion = model.live.version;
            size_t n = 0;
            entities.resize(512);
            ms_replica_entities(replica, entities.data(), entities.size(), &n, nullptr);
            entities.resize(std::min<size_t>(n, 512));
            model.residents.clear();
            for (const auto& e : entities)
            {
                std::string label = e.label;
                if (!label.starts_with("AI resident")) continue;
                Resident r;
                r.id = uuidText(e.id);
                auto first = label.find("·"), second = label.find("·", first == std::string::npos ? 0 : first + 2);
                r.name = first != std::string::npos ? label.substr(first + 3, second == std::string::npos ? std::string::npos : second - first - 4) : label;
                LLStringUtil::trim(r.name);
                std::copy(e.position, e.position + 3, r.region);
                r.revision = e.revision;
                if (registration && fv_wc_to_asset(registration, registrationRevision, r.region, r.displayed) == 0) r.registered = true;
                model.residents.push_back(r);
            }
            char* json = nullptr;
            size_t len = 0;
            if (ms_replica_entities_json(replica, &json, &len) == MS_REPLICA_OK)
            {
                try
                {
                    const bj::value arr = bj::parse(std::string_view(json, len));
                    std::map<std::string, std::string> assets;
                    for (auto& x : arr.as_array())
                        if (auto* a = x.as_object().if_contains("asset"); a && a->is_object()) assets[str(x.as_object(), "id")] = str(a->as_object(), "id");
                    for (auto& r : model.residents) r.asset = assets[r.id];
                }
                catch (...) {}
                ms_replica_free(json);
            }
            if (ms_replica_recent_events_json(replica, &json, &len) == MS_REPLICA_OK)
            {
                try
                {
                    model.events.clear();
                    const bj::value doc = bj::parse(std::string_view(json, len));
                    for (auto& x : doc.as_array())
                    {
                        auto& o = x.as_object();
                        Event ev;
                        ev.seq = o.at("seq").to_number<uint64_t>();
                        ev.revision = o.at("revision").to_number<uint64_t>();
                        auto& entry = o.at("entry").as_object();
                        ev.action = str(entry, "action");
                        ev.kind = str(entry, "principal_kind");
                        if (auto& eff = entry.at("effects").as_array(); !eff.empty()) ev.entity = str(eff[0].as_object(), "entity");
                        model.events.push_back(ev);
                    }
                }
                catch (...) {}
                ms_replica_free(json);
            }
        }
        if (model.live.state == MS_REPLICA_LIVE) writeScene();
    }
    void writeScene()
    {
        if (!privateDir(frames) || definition.size() != 64 || !registration) return;
        const bool present = fs::exists(fs::path(frames) / "scene-update.json");
        if (wroteScene && model.live.revision == lastSceneRevision && present) return;
        if (!present) wroteScene = false;
        bj::array list;
        for (const auto& r : model.residents)
        {
            if (!r.registered || r.asset.empty() || !boundBodies.count(r.id) || list.size() >= 16) continue;
            list.push_back(bj::object{ { "resident", r.asset }, { "entity", r.id }, { "position", bj::array{ r.displayed[0], r.displayed[1], r.displayed[2] } },
                                       { "source_position_region_m", bj::array{ r.region[0], r.region[1], r.region[2] } }, { "motion", "committed" } });
        }
        bj::object u{ { "schema", "finalverse.scene-update/0.1" }, { "world", world }, { "region", region }, { "epoch", hexOf(model.live.generation, 16) },
                      { "cursor", model.live.revision }, { "revision", model.live.revision },
                      { "previous_revision", wroteScene ? bj::value(lastSceneRevision) : bj::value(nullptr) }, { "full_snapshot", true },
                      { "definition_sha256", definition }, { "residents", list }, { "assets", bj::array{} }, { "event_refs", bj::array{} } };
        if (writePrivate(fs::path(frames) / "scene-update.json", bj::serialize(u))) { wroteScene = true; lastSceneRevision = model.live.revision; }
    }
    // Authorized movement through MutSea's own session protocol (Ω-XVII.3 semantics).
    static int dial(const std::string& host, uint16_t port)
    {
        addrinfo hints{}, *res = nullptr;
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) != 0) return -1;
        int fd = -1;
        for (auto* a = res; a && fd < 0; a = a->ai_next)
        {
            fd = ::socket(a->ai_family, a->ai_socktype, a->ai_protocol);
            if (fd >= 0 && ::connect(fd, a->ai_addr, a->ai_addrlen) != 0) { ::close(fd); fd = -1; }
        }
        freeaddrinfo(res);
        if (fd >= 0) { timeval tv{ 5, 0 }; setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv); int one = 1; setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one); }
        return fd;
    }
    static bool sendMsg(int fd, const bj::value& v)
    {
        auto body = bj::serialize(v);
        uint32_t n = htonl((uint32_t)body.size());
        std::string f(reinterpret_cast<const char*>(&n), 4);
        f += body;
        return ::send(fd, f.data(), f.size(), 0) == (ssize_t)f.size();
    }
    static bool recvMsg(int fd, bj::object& out)
    {
        uint8_t len[4];
        size_t got = 0;
        while (got < 4) { auto n = ::recv(fd, len + got, 4 - got, 0); if (n <= 0) return false; got += (size_t)n; }
        uint32_t n = (uint32_t)len[0] << 24 | (uint32_t)len[1] << 16 | (uint32_t)len[2] << 8 | len[3];
        if (n > (1u << 20)) return false;
        std::string body(n, '\0');
        got = 0;
        while (got < n) { auto r = ::recv(fd, body.data() + got, n - got, 0); if (r <= 0) return false; got += (size_t)r; }
        try { out = bj::parse(body).as_object(); return true; } catch (...) { return false; }
    }
    void move(const std::string& residentId, double dx, double dy)
    {
        const ms_replica_entity* e = nullptr;
        uint8_t raw[16];
        if (!parseUuid(residentId, raw)) return;
        for (const auto& x : entities) if (!std::memcmp(x.id, raw, 16)) e = &x;
        if (!e) return;
        const ms_replica_entity copy = *e;
        const std::string owner = uuidText(copy.owner), label = copy.label;
        std::string token;
        if (auto it = tokens.find("agent:" + owner); it != tokens.end()) token = it->second;
        if (token.empty()) { model.actionNote = "No agent mandate for " + label + "; nothing was submitted."; return; }
        model.actionNote = "Submitting a bounded move to the MutSea authority…";
        if (actions.size() > 8) { for (auto& t : actions) if (t.joinable()) t.join(); actions.clear(); }
        actions.emplace_back([this, copy, token, dx, dy, label] {
            const auto started = Clock::now();
            std::string note;
            int fd = dial(sessionHost, sessionPort);
            if (fd < 0) note = "The authority's command gateway is unreachable. Nothing was committed.";
            else
            {
                bj::object msg;
                bool ok = sendMsg(fd, bj::object{ { "type", "hello" }, { "schema", "mutsea.local-session/v0" }, { "token", token }, { "region", region }, { "interest", bj::object{ { "kind", "region" } } } });
                while (ok && (ok = recvMsg(fd, msg)) && str(msg, "type") != "snapshot")
                    if (str(msg, "type") == "error") { ok = false; note = "Refused: " + str(msg, "reason"); }
                if (ok)
                {
                    bj::object transform{ { "position", bj::array{ copy.position[0] + dx, copy.position[1] + dy, copy.position[2] } },
                                          { "rotation", bj::array{ copy.rotation[0], copy.rotation[1], copy.rotation[2], copy.rotation[3] } },
                                          { "scale", bj::array{ copy.scale[0], copy.scale[1], copy.scale[2] } } };
                    bj::object cmd{ { "schema", "mutsea.local-command/v0" }, { "command_id", LLUUID::generateNewID().asString() }, { "expected_revision", copy.revision },
                                    { "payload", bj::object{ { "type", "set_transform" }, { "entity", uuidText(copy.id) }, { "transform", transform } } } };
                    ok = sendMsg(fd, bj::object{ { "type", "command" }, { "command", cmd } });
                    while (ok && (ok = recvMsg(fd, msg)))
                    {
                        const std::string type = str(msg, "type");
                        if (type == "receipt")
                        {
                            const auto ms = std::chrono::duration<double, std::milli>(Clock::now() - started).count();
                            auto& outcome = msg.at("receipt").as_object().at("outcome").as_object();
                            note = str(outcome, "status") == "applied" ? "Committed by MutSea in " + fmt(ms, 0) + " ms · durable before acknowledgement" : "MutSea rejected the move";
                            break;
                        }
                        if (type == "refused" || type == "error") { note = "Refused: " + str(msg, "reason"); break; }
                    }
                    sendMsg(fd, bj::object{ { "type", "bye" } });
                }
                if (note.empty()) note = "The command channel closed; commit status is unknown until the stream shows it.";
                ::close(fd);
            }
            std::lock_guard g(m);
            pendingNote = note;
        });
    }
    std::string pendingNote;
    Clock::time_point navStart = Clock::now();
    uint64_t framesTorn = 0;
    // Ω-XIX native transport (finalverse.storm-frame-transport/1). The UI thread owns the
    // shared-memory consumer and uploads straight from the acquired slot (no engine hop, no
    // copy); it hands the slot metadata here so navigation timing and the model stay current.
    std::atomic<bool> nativeActive{false};
    std::mutex nativeMetaM;
    fvft::SlotMeta nativeMeta{};
    uint64_t nativeMetaSeen = 0;
    std::string transportMode = "file";

    void nativePresented(const fvft::SlotMeta& mm)
    {
        std::lock_guard g(nativeMetaM);
        nativeMeta = mm;
    }

    void framePresented(const std::shared_ptr<Frame>& f)
    {
        frame = f;
        if (model.navigating && f->controlSeq >= model.controlSeq && f->settled && model.ai.stage != "executing")
        {
            model.navigating = false;
            LL_INFOS("FinalverseShell") << "navigation presented context=" << model.ctx.label << " request_to_settled_frame_ms="
                                        << fmt(std::chrono::duration<double, std::milli>(Clock::now() - navStart).count(), 1)
                                        << " storm_switch_ms=" << fmt(f->switchMs, 1) << " triangles=" << f->triangles
                                        << " transport=" << f->transport << LL_ENDL;
        }
    }

    // Returns true while the native transport is in charge of frames.
    bool tickNativeFrames()
    {
        if (!nativeActive) return false;
        fvft::SlotMeta mm;
        {
            std::lock_guard g(nativeMetaM);
            if (nativeMeta.sequence == nativeMetaSeen) return true;
            mm = nativeMeta;
            nativeMetaSeen = mm.sequence;
        }
        auto f = std::make_shared<Frame>();  // metadata only: the pixels never leave the UI thread
        f->width = int(mm.width); f->height = int(mm.height); f->comps = 4;
        f->number = mm.frame_index; f->triangles = mm.triangles; f->controlSeq = mm.control_sequence; f->sourceRevision = mm.source_revision;
        f->sequence = mm.sequence; f->renderStartNs = mm.render_start_ns; f->producedNs = mm.produced_ns;
        f->context = fvft::text(mm.context, sizeof mm.context);
        f->units = fvft::text(mm.units, sizeof mm.units);
        f->frameId = fvft::text(mm.frame_id, sizeof mm.frame_id);
        f->transition = fvft::text(mm.transition, sizeof mm.transition);
        f->settled = (mm.flags & fvft::SETTLED) != 0;
        f->captureMs = mm.capture_ms; f->switchMs = mm.switch_ms;
        f->transport = "native";
        transportMode = "native";
        framePresented(f);
        return true;
    }

    // ------------------------------------------------------------------ Storm frames
    void tickFrames()
    {
        if (!privateDir(frames)) return;
        try
        {
            fs::path dir(frames);
            // A restarted renderer starts from an empty directory: give it the current context again.
            if (model.creation.previewActive && !fs::exists(dir / "context.json")) { previewDraft(false); return; }
            if (!model.ctx.scene.empty() && !fs::exists(dir / "context.json"))
            {
                std::vector<std::string> hl;
                if (auto it = model.ctx.selectable.find(model.selected); it != model.ctx.selectable.end()) hl = it->second;
                writeContext(model.ctx, currentManifest, "none", hl);
                LL_INFOS("FinalverseShell") << "renderer restarted: context re-sent control_seq=" << model.controlSeq << LL_ENDL;
            }
            if (tickNativeFrames()) return;
            transportMode = "file";
            if (!fs::exists(dir / "frame.json")) return;
            auto t = fs::last_write_time(dir / "frame.json");
            if (t == frameTime && frame) return;
            auto j = bj::parse(readSmall(dir / "frame.json", 16384)).as_object();
            if (str(j, "schema") != "finalverse.storm-view-frame/0.2") return;
            auto bytes = readSmall(dir / "frame.ppm", 1280 * 720 * 3 + 128);
            if (bytes.empty()) return;
            const std::string pixels = sha256(bytes);
            if (pixels != str(j, "pixels_sha256"))
            {
                // The renderer replaced frame.ppm after we read frame.json; its metadata
                // follows immediately, so re-read it once instead of dropping the frame.
                auto j2 = bj::parse(readSmall(dir / "frame.json", 16384)).as_object();
                if (str(j2, "schema") != "finalverse.storm-view-frame/0.2" || str(j2, "pixels_sha256") != pixels) { ++framesTorn; return; }  // keep the last frame
                j = std::move(j2);
                t = fs::last_write_time(dir / "frame.json");
            }
            std::istringstream hdr(bytes.substr(0, 64));
            std::string magic;
            int w = 0, h = 0, mx = 0;
            hdr >> magic >> w >> h >> mx;
            hdr.get();
            const auto off = (size_t)hdr.tellg();
            if (magic != "P6" || w != 1280 || h != 720 || bytes.size() != off + 1280 * 720 * 3) return;
            auto f = std::make_shared<Frame>();
            f->number = j.at("frame").to_number<uint64_t>();
            f->triangles = j.at("triangles").to_number<uint64_t>();
            f->controlSeq = j.at("control_sequence").to_number<uint64_t>();
            f->sourceRevision = j.at("source_revision").to_number<uint64_t>();
            f->context = str(j, "context");
            f->units = str(j, "units");
            f->frameId = str(j, "frame_id");
            f->transition = str(j, "transition");
            f->settled = j.at("transition_settled").as_bool();
            f->captureMs = num(j.at("capture_ms"));
            f->switchMs = num(j.at("last_switch_ms"));
            f->rgb.assign(bytes.begin() + off, bytes.end());  // one copy; no per-pixel conversion
            frameTime = t;
            framePresented(f);
        }
        catch (const std::exception&) {}
    }

    // ================================================================ Ω-XXVI photographic reality
    // The Viewer owns the first-person camera and walking collision (against the scene's declared
    // collision proxies and walk bounds); the Storm renderer owns pixels, picking and representation
    // cross-fades. Presentation only: nothing here writes world state.
    struct RealityBox { double c[3], s[3], yaw; bool collision; std::string label; };
    std::vector<RealityBox> realityBoxes;
    double realityWalkMin[3]{ -1e9, -1e9, -1e9 }, realityWalkMax[3]{ 1e9, 1e9, 1e9 };
    uint64_t realityPickSeq = 0, realityPickSeen = 0;
    std::deque<int> journeyStops;          // Ω-XXVII: pending scale stops of an "orbit to street" journey
    Clock::time_point journeyNext{};
    Clock::time_point realityLastStatus{};
    std::string realityDefault = std::getenv("FINALVERSE_REALITY_SCENE") ? std::getenv("FINALVERSE_REALITY_SCENE") : "";
    fs::path historySessionPath() const
    {
        const char* configured = std::getenv("FINALVERSE_HISTORY_SESSION");
        return configured && fs::path(configured).is_absolute() ? fs::path(configured) : fs::path(frames) / "history-session.json";
    }
    void writeReality(bool withPick = false, double nx = 0, double ny = 0)
    {
        if (!privateDir(frames)) { toast("Storm renderer directory unavailable"); return; }
        auto& r = model.reality;
        bj::object rp{ { "scene", r.scene }, { "mode", r.mode }, { "eye", bj::array{ r.eye[0], r.eye[1], r.eye[2] } }, { "yaw", r.yaw }, { "pitch", r.pitch }, { "fov_deg", r.fov } };
        if (!r.historyRevision.empty()) {
            rp["worldline_revision"] = r.historyRevision;
            bj::object session{{"schema", "finalverse.viewer-history-session/1"}, {"scene", r.scene},
                {"catalog_sha256", r.historyCatalogPin}, {"revision", r.historyRevision}};
            if (!finalverse::history::write(historySessionPath(), bj::serialize(session))) { toast(L("history.save.failed")); return; }
        }
        if (r.geodetic) rp["geodetic"] = bj::array{r.destination[0], r.destination[1], r.destination[2]};
        if (r.flightS > 0) { rp["flight_s"] = r.flightS; r.flightS = 0; }
        if (r.revision > 0) rp["revision"] = r.revision;
        if (withPick) rp["pick"] = bj::object{ { "ndc", bj::array{ nx, ny } }, { "sequence", ++realityPickSeq } };
        bj::object ctl{ { "schema", "finalverse.storm-scene-context/0.3" }, { "sequence", ++model.controlSeq }, { "context", "4f9d0c8e-0000-5000-8000-0000000000d4" },
                        { "kind", "reality" }, { "transition", "none" }, { "reality", rp } };
        if (reducedMotion) ctl["reduced_motion"] = true;
        ctl["quality"] = quality;
        if (!writePrivate(fs::path(frames) / "context.json", bj::serialize(ctl))) toast("context.json write failed");
    }
    void goReality(const std::string& path)
    {
        const std::string scene = path.empty() || path == "default" ? realityDefault : path;
        if (scene.empty()) { toast("No reality scene configured (FINALVERSE_REALITY_SCENE)"); return; }
        try
        {
            auto d = bj::parse(readSmall(scene, 4u << 20)).as_object();
            if (str(d, "schema") != "finalverse.reality-scene/1") { toast("Not a reality scene"); return; }
            auto& r = model.reality;
            r = Model::Reality{};
            r.active = true;
            r.scene = fs::absolute(scene).string();
            r.title = str(d, "title", "Reality scene");
            if (auto* f = d.if_contains("frame"); f && f->is_object())
            {
                r.frame = str(f->as_object(), "id");
                r.units = str(f->as_object(), "units");
                r.registration = str(f->as_object(), "registration", "unregistered");
                const auto registrationClusters = finalverse::shell::textClusters(r.registration);
                if (registrationClusters.size() > 160) {
                    r.registration.clear();
                    for (size_t i = 0; i < 160; ++i) r.registration += registrationClusters[i];
                    r.registration += "…";
                }
            }
            r.note = str(d, "note");
            if (auto* pl = d.if_contains("planet"); pl && pl->is_object())
            {
                r.planet = true;
                r.planetLabel = str(pl->as_object(), "label", r.title);
                if (auto* h = pl->as_object().if_contains("history"); h && h->is_object()) {
                    r.historyRevision = str(h->as_object(), "revision");
                    r.historyCatalogPin = str(h->as_object(), "catalog_sha256");
                    const auto savedHistory = finalverse::history::read(historySessionPath());
                    if (!savedHistory.empty()) {
                        auto previous = bj::parse(savedHistory).as_object();
                        const auto revision = str(previous, "revision");
                        if (str(previous, "schema") != "finalverse.viewer-history-session/1" || revision.empty() ||
                            revision.size() > 256 || revision.find('\0') != std::string::npos)
                            throw std::runtime_error("Invalid pinned history session; recovery requires owner inspection");
                        if (str(previous, "scene") == r.scene) {
                            if (str(previous, "catalog_sha256") != r.historyCatalogPin)
                                throw std::runtime_error("Historical catalog changed; refusing silent revision substitution");
                            r.historyRevision = revision;
                        }
                    }
                    r.historyStatus = "verifying";
                    if (auto* rs = h->as_object().if_contains("revisions"); rs && rs->is_array() && rs->as_array().size() <= 64)
                        for (const auto& rev : rs->as_array())
                            if (rev.is_string() && !rev.as_string().empty() && rev.as_string().size() <= 256)
                                r.historyRevisions.emplace_back(rev.as_string().data(), rev.as_string().size());
                    if (r.historyRevisions.empty() && !r.historyRevision.empty()) r.historyRevisions.push_back(r.historyRevision);
                }
            }
            if (auto* st = d.if_contains("start"); st && st->is_object())
            {
                auto& so = st->as_object();
                if (auto* e = so.if_contains("eye"); e && e->is_array() && e->as_array().size() == 3)
                    for (int i = 0; i < 3; ++i) r.eye[i] = num(e->as_array()[i]);
                if (auto* y = so.if_contains("yaw")) r.yaw = num(*y);
                if (auto* pt = so.if_contains("pitch")) r.pitch = num(*pt);
                if (auto* fv = so.if_contains("fov_deg")) r.fov = num(*fv);
            }
            if (auto* wb = d.if_contains("walk_bounds"); wb && wb->is_object())
                for (int i = 0; i < 3; ++i) { realityWalkMin[i] = num(wb->as_object().at("min").as_array()[i]); realityWalkMax[i] = num(wb->as_object().at("max").as_array()[i]); }
            realityBoxes.clear();
            if (auto* px = d.if_contains("proxies"); px && px->is_array())
                for (auto& v : px->as_array())
                {
                    auto& o = v.as_object();
                    RealityBox b{};
                    for (int i = 0; i < 3; ++i) { b.c[i] = num(o.at("centre").as_array()[i]); b.s[i] = num(o.at("size").as_array()[i]); }
                    b.yaw = o.if_contains("yaw_deg") ? num(o.at("yaw_deg")) * M_PI / 180 : 0;
                    b.collision = o.if_contains("collision") && o.at("collision").is_bool() && o.at("collision").as_bool();
                    b.label = str(o, "label");
                    realityBoxes.push_back(b);
                }
            // Classification follows declared evidence, never the representation format alone.
            std::string lic, photos;
            std::vector<std::pair<std::string, std::string>> declaredRepresentations;
            r.representationEntities.clear();
            if (auto* reps = d.if_contains("representations"); reps && reps->is_array())
                for (auto& v : reps->as_array())
                {
                    if (!v.is_object()) continue;
                    const auto& rep = v.as_object();
                    if (!str(rep, "entity").empty()) r.representationEntities[str(rep, "id")] = str(rep, "entity");
                    declaredRepresentations.emplace_back(str(rep, "type"), str(rep, "reality"));
                    if (lic.empty() && str(rep, "type") == "gaussian-splat") { lic = str(rep, "licence"); photos = str(rep, "photos"); }
                }
            const auto* fieldMetadata = d.if_contains("scalar_field");
            const auto* geographicEvidence = d.if_contains("geographic_evidence");
            const auto* mappedBase = d.if_contains("base");
            const bool mappedFootprint = geographicEvidence && geographicEvidence->is_object() &&
                str(geographicEvidence->as_object(), "geometry_sha256").size() == 64 &&
                std::find(declaredRepresentations.begin(), declaredRepresentations.end(),
                          std::make_pair(std::string("mesh"), std::string("derived"))) != declaredRepresentations.end();
            r.classification = finalverse::reality::classify(fieldMetadata && fieldMetadata->is_object(),
                geographicEvidence && geographicEvidence->is_object() && ((mappedBase && mappedBase->is_object()) || mappedFootprint), declaredRepresentations);
            const std::string registrationLabel = r.registration == "registered" ? L("registered") :
                r.registration == "approximately-registered" ? L("approx") :
                r.registration.empty() || r.registration == "unregistered" ? L("unregistered") : r.registration;
            r.chips = L(r.classification.labelKey()) + (lic.empty() ? "" : "  ·  " + lic) + "  ·  " + registrationLabel +
                      (photos.empty() ? "" : "  ·  " + photos);
            if (auto* field = d.if_contains("scalar_field"); field && field->is_object())
            {
                const auto& f = field->as_object();
                const std::string quantity = str(f, "quantity");
                const std::string unit = str(f, "unit");
                const bool supported = (quantity == "temperature" && unit == "K") ||
                                       (quantity == "stress" && unit == "MPa") ||
                                       (quantity == "displacement" && unit == "mm");
                if (supported &&
                    f.if_contains("min") && f.at("min").is_number() && f.if_contains("max") && f.at("max").is_number())
                {
                    const double lo = num(f.at("min")), hi = num(f.at("max"));
                    if (std::isfinite(lo) && std::isfinite(hi) && hi >= lo)
                    {
                        std::ostringstream os;
                        os << std::fixed << std::setprecision(2) << lo << " " << unit << "  →  " << hi << " " << unit;
                        r.fieldLegend = os.str();
                    }
                }
            }
            // never start inside a collision proxy: search rings around the start for a free spot
            if (realityBlocked(r.eye[0], r.eye[1], r.eye[2]))
                for (int ring = 1; ring <= 40; ++ring)
                {
                    bool placed = false;
                    for (int k = 0; k < 16 && !placed; ++k)
                    {
                        const double a = k * M_PI / 8, x = r.eye[0] + .15 * ring * std::cos(a), z = r.eye[2] + .15 * ring * std::sin(a);
                        if (!realityBlocked(x, r.eye[1], z)) { r.eye[0] = x; r.eye[2] = z; placed = true; }
                    }
                    if (placed) break;
                }
            r.walkNote = L("walk.hint");
            walking = false;
            model.walking = false;
            model.nativeKind = "reality";
            model.nativeLabel = r.title;
            journeyPush(r.title);
            writeReality();
            navStart = Clock::now();
            model.navigating = true;
            LL_INFOS("FinalverseShell") << "reality enter scene=" << r.scene << " title=" << r.title << LL_ENDL;
        }
        catch (const std::exception& e) { toast(std::string("Captured scene refused: ") + e.what()); }
    }
    void leaveReality()
    {
        if (!model.reality.active) return;
        model.reality.active = false;
        model.nativeKind.clear();
        LL_INFOS("FinalverseShell") << "reality leave" << LL_ENDL;
        if (!startEntity.empty()) navigate(startEntity);
    }
    bool realityBlocked(double x, double y, double z) const
    {
        if (x < realityWalkMin[0] || x > realityWalkMax[0] || z < realityWalkMin[2] || z > realityWalkMax[2]) return true;
        for (auto& b : realityBoxes)
        {
            if (!b.collision) continue;
            const double top = b.c[1] + b.s[1] / 2, bottom = b.c[1] - b.s[1] / 2;
            // obstacles are proxies whose top is above knee height relative to the eye's floor (eye - 1.6 x scale)
            if (top - bottom < .02 || bottom > y) continue;
            const double cy = std::cos(-b.yaw), sy = std::sin(-b.yaw), lx = x - b.c[0], lz = z - b.c[2];
            const double X = cy * lx + sy * lz, Z = -sy * lx + cy * lz, rad = .22;
            if (std::abs(X) < b.s[0] / 2 + rad && std::abs(Z) < b.s[2] / 2 + rad) return true;
        }
        return false;
    }
    void realityHistory(const std::string& revision)
    {
        auto& r = model.reality;
        if (!r.active || !r.planet || revision.empty() || revision.size() > 256 || revision.find('\0') != std::string::npos) {
            toast(L("history.unavailable")); return;
        }
        r.historyRevision = revision; r.historyStatus = "verifying";
        r.pick = {}; r.photos.clear(); journeyStops.clear(); model.ai = {};
        ++r.revision; writeReality(); publish();
    }
    void realityGeographic(const std::string& coordinates)
    {
        std::istringstream input(coordinates);
        double lon, lat, height; std::string excess;
        if (!(input >> lon >> lat >> height) || (input >> excess) ||
            !std::isfinite(lon) || !std::isfinite(lat) || !std::isfinite(height) ||
            std::abs(lon) > 180 || std::abs(lat) > 90 || height < 1 || height > 15000000) {
            toast(L("earth.invalid.destination")); return;
        }
        auto& r = model.reality;
        if (!r.active || !r.planet) { toast(L("earth.required")); return; }
        r.geodetic = true; r.destination[0] = lon; r.destination[1] = lat; r.destination[2] = height;
        r.flightS = 4; r.pick = {}; journeyStops.clear();
        writeReality(); publish();
    }
    // Ω-XXVII: scripted / UI flight to a pose (render frame of the scene anchor; height may reach orbit)
    void realityFly(double x, double y, double z, double yaw, double pitch, double seconds)
    {
        auto& r = model.reality;
        if (!r.active) return;
        r.geodetic = false;
        r.eye[0] = x; r.eye[1] = y; r.eye[2] = z; r.yaw = yaw; r.pitch = pitch;
        r.flightS = std::clamp(seconds, 0.0, 120.0);
        LL_INFOS("FinalverseShell") << "reality fly to " << x << "," << y << "," << z << " in " << seconds << " s" << LL_ENDL;
        writeReality();
    }
    // the five scale stops of the Living Earth journey, above the anchor's district centre
    void realityScaleStop(int stop)
    {
        static const double heights[] = { 12000000.0, 120000.0, 12000.0, 1200.0 };
        auto& current = model.reality;
        if (current.geodetic) {
            current.destination[2] = stop >= 0 && stop < 4 ? heights[stop] : 250.0; // overview; no ground-clearance claim
            current.flightS = 4; writeReality(); return;
        }
        if (stop >= 0 && stop < 4)
        {
            const double h = heights[stop];
            realityFly(200, h, -200 + h * .42, 0.0, -1.17, stop == 0 ? 6.0 : 4.0);
        }
        else realityFly(66.34, 1.65, -152.96, -1.178, -.05, 4.0);
    }
    void realityMove(double forward, double strafe, double up)
    {
        auto& r = model.reality;
        if (!r.active) return;
        const double fx = -std::sin(r.yaw), fz = -std::cos(r.yaw), rx = std::cos(r.yaw), rz = -std::sin(r.yaw);
        const double dx = fx * forward + rx * strafe, dz = fz * forward + rz * strafe;
        if (r.geodetic) {
            // Bounded local navigation increments on WGS84; measurements still use the spatial service.
            const double phi = r.destination[1] * M_PI / 180.0, e2 = 0.0066943799901413165;
            const double w = std::sqrt(1.0 - e2 * std::sin(phi) * std::sin(phi));
            const double n = 6378137.0 / w, meridian = 6378137.0 * (1.0-e2) / (w*w*w);
            r.destination[1] = std::clamp(r.destination[1] - dz / (meridian+r.destination[2]) * 180.0/M_PI, -89.9999, 89.9999);
            r.destination[0] = std::remainder(r.destination[0] + dx / ((n+r.destination[2])*std::max(.0001,std::abs(std::cos(phi)))) * 180.0/M_PI, 360.0);
            r.destination[2] = std::clamp(r.destination[2] + up, 1.0, 15000000.0);
            r.flightS = .2; writeReality(); return;
        }
        double x = r.eye[0] + dx, z = r.eye[2] + dz;
        bool slid = false;
        if (realityBlocked(x, r.eye[1], z))
        {
            if (!realityBlocked(r.eye[0] + dx, r.eye[1], r.eye[2])) { x = r.eye[0] + dx; z = r.eye[2]; slid = true; }
            else if (!realityBlocked(r.eye[0], r.eye[1], r.eye[2] + dz)) { x = r.eye[0]; z = r.eye[2] + dz; slid = true; }
            else { r.walkNote = L("blocked"); publish(); return; }
        }
        r.eye[0] = x;
        r.eye[2] = z;
        r.eye[1] = std::clamp(r.eye[1] + up, realityWalkMin[1], realityWalkMax[1]);
        r.walkNote = slid ? L("blocked") : L("walk.hint");
        writeReality();
    }
    void realityLook(double dyaw, double dpitch)
    {
        auto& r = model.reality;
        if (!r.active) return;
        r.yaw = std::remainder(r.yaw - dyaw, 2 * M_PI);
        r.pitch = std::clamp(r.pitch + dpitch, -1.45, 1.45);
        writeReality();
    }
    void realityMode(const std::string& mode)
    {
        auto& r = model.reality;
        if (!r.active || std::find(r.modes.begin(), r.modes.end(), mode) == r.modes.end()) return;
        r.mode = mode;
        LL_INFOS("FinalverseShell") << "reality mode " << mode << LL_ENDL;
        writeReality();
    }
    void realityPick(double nx, double ny)
    {
        if (!model.reality.active) return;
        writeReality(true, nx, ny);
        LL_INFOS("FinalverseShell") << "reality pick ndc=" << fmt(nx, 3) << "," << fmt(ny, 3) << " seq=" << realityPickSeq << LL_ENDL;
    }
    // Ω-XXVI Infinity reality intelligence: one typed operation per ask (tools/pre/reality_service.py)
    std::string realityAiDir = std::getenv("FINALVERSE_REALITY_DIR") ? std::getenv("FINALVERSE_REALITY_DIR") : "";
    std::string realityAiId, realityAiScene, realityAiHistory;
    void realityAsk(const std::string& text)
    {
        model.ai = AiCard{};
        model.ai.query = text;
        if (realityAiDir.empty() || !privateDir(realityAiDir + "/requests")) { model.ai.stage = "refused"; model.ai.answer = "No reality intelligence service is configured (FINALVERSE_REALITY_DIR)."; return; }
        auto& r = model.reality;
        realityAiId = LLUUID::generateNewID().asString();
        aiStarted = Clock::now();
        bj::object req{ { "schema", "finalverse.reality-ask/1" }, { "id", realityAiId }, { "text", text }, { "scene", r.scene }, { "title", r.title }, { "mode", r.mode },
                        { "units_short", r.units.find("metre") != std::string::npos ? "m" : "units" } };
        realityAiScene = r.scene;
        realityAiHistory = r.historyRevision;
        req["history_revision"] = r.historyRevision;
        if (r.planet && r.planetFps > 0)
            req["geographic_position"] = bj::array{ r.lon, r.lat };
        if (r.pick.valid)
        {
            req["picked"] = r.pick.label;
            req["picked_entity"] = r.pick.entity;
            req["picked_position"] = bj::array{ r.pick.pos[0], r.pick.pos[1], r.pick.pos[2] };
        }
        if (r.measurePoints == 2) req["measure_distance"] = r.measureDist;
        model.ai.id = realityAiId;
        model.ai.v2 = true;
        model.ai.stage = "planning";
        model.ai.title = text;
        model.ai.message = "Choosing one typed reality operation…";
        writePrivate(fs::path(realityAiDir) / "requests" / (realityAiId + ".json"), bj::serialize(req));
        LL_INFOS("FinalverseShell") << "reality ask id=" << realityAiId << " text=" << text << LL_ENDL;
    }
    void pollRealityAi()
    {
        if (realityAiId.empty() || model.ai.stage != "planning" || model.ai.id != realityAiId) return;
        const fs::path p = fs::path(realityAiDir) / "answers" / (realityAiId + ".json");
        if (!fs::exists(p)) return;
        try
        {
            auto j = bj::parse(readSmall(p, 1 << 20)).as_object();
            auto& c = model.ai;
            if (model.reality.scene != realityAiScene || model.reality.historyRevision != realityAiHistory)
            {
                c.stage = "cancelled";
                fs::remove(p);
                return;
            }
            c.operation = str(j, "operation");
            c.intent = str(j, "rationale");
            c.authority = str(j, "authority");
            c.model = str(j, "planner");
            c.subject = model.reality.title;
            c.answer = str(j, "answer");
            c.planSeconds = j.if_contains("seconds") ? num(j.at("seconds")) : 0;
            if (auto* f = j.if_contains("facts"); f && f->is_array())
                for (auto& x : f->as_array())
                    if (x.is_array() && x.as_array().size() == 2) c.facts.push_back({ std::string(x.as_array()[0].as_string()), std::string(x.as_array()[1].as_string()) });
            c.stage = "done";
            if (auto* a = j.if_contains("actions"); a && a->is_array())
                for (auto& x : a->as_array())
                {
                    const std::string act = std::string(x.as_string());
                    c.actions.push_back(act);
                    if (act.rfind("rmode:", 0) == 0) realityMode(act.substr(6));
                    else if (act.rfind("rgoto:", 0) == 0 && c.operation == "FlyToMappedPlace" && model.reality.historyRevision.empty())
                        realityGeographic(act.substr(6));
                    else if (act == "measure:on") { model.reality.measuring = true; model.reality.measurePoints = 0; model.reality.measureDist = -1; }
                    else if (act.rfind("photos:", 0) == 0) model.reality.photos = act.substr(7);
                    else if (act.rfind("rscale:", 0) == 0) realityScaleStop(std::atoi(act.c_str() + 7));
                    else if (act == "rreload") { ++model.reality.revision; model.reality.pick = Model::Reality::Pick{}; writeReality(); }
                    else if (act.rfind("rjourney:", 0) == 0)
                    {
                        // Ω-XXVII: a queued journey of scale stops, each flight started when the previous one ends
                        journeyStops.clear();
                        std::istringstream js(act.substr(9));
                        std::string tok;
                        while (std::getline(js, tok, ',')) journeyStops.push_back(std::atoi(tok.c_str()));
                        journeyNext = Clock::now();
                    }
                }
            LL_INFOS("FinalverseShell") << "reality answer op=" << c.operation << " planner=" << c.model << " facts=" << c.facts.size() << " seconds=" << fmt(c.planSeconds, 2) << LL_ENDL;
            fs::remove(p);
        }
        catch (...) {}
    }
    void pollJourney()
    {
        if (journeyStops.empty() || !model.reality.active || Clock::now() < journeyNext) return;
        const int stop = journeyStops.front();
        journeyStops.pop_front();
        realityScaleStop(stop);
        // each stop: its flight (6 s to orbit, 4 s otherwise) plus a short dwell so tiles refine before moving on
        journeyNext = Clock::now() + std::chrono::milliseconds(stop == 0 ? 8000 : 6500);
    }
    void pollReality()
    {
        pollRealityAi();
        auto& r = model.reality;
        if (!r.active || frames.empty()) return;
        if (realityPickSeen != realityPickSeq)
        {
            try
            {
                auto d = bj::parse(readSmall(fs::path(frames) / "reality-pick.json", 1 << 20)).as_object();
                if (d.if_contains("sequence") && (uint64_t)num(d.at("sequence")) == realityPickSeq)
                {
                    realityPickSeen = realityPickSeq;
                    Model::Reality::Pick pk;
                    pk.valid = d.if_contains("hit") && d.at("hit").as_bool();
                    if (pk.valid)
                    {
                        for (int i = 0; i < 3; ++i) pk.pos[i] = num(d.at("position").as_array()[i]);
                        pk.distance = num(d.at("distance"));
                        pk.label = str(d, "label");
                        pk.entity = str(d, "entity");
                        pk.cls = str(d, "class");
                        pk.state = str(d, "state");
                        pk.surface = str(d, "surface");
                        pk.confidence = d.if_contains("confidence") ? num(d.at("confidence")) : 0;
                        if (pk.entity.empty()) pk.label = L("unassociated");
                        pk.rows.push_back({ L("surface"), pk.surface == "splat-median-depth" ? "Gaussian field · median depth" : "semantic proxy" });
                        if (!pk.entity.empty())
                            pk.rows.push_back({ L("confidence"), fmt(pk.confidence * 100, 0) + "% · " + (pk.state == "validated" ? L("validated") : L("proposal")) });
                        if (auto* ev = d.if_contains("evidence"); ev && ev->is_string() && !ev->as_string().empty()) pk.rows.push_back({ "Evidence", std::string(ev->as_string()) });
                        pk.rows.push_back({ L("distance"), fmt(pk.distance, 2) + " " + (r.units.find("metre") != std::string::npos ? "m" : "u") });
                        if (auto* reps = d.if_contains("representations"); reps && reps->is_array())
                            for (auto& v : reps->as_array())
                            {
                                auto& o = v.as_object();
                                const auto owner = r.representationEntities.find(str(o, "id"));
                                if (owner != r.representationEntities.end() && owner->second != pk.entity) continue;
                                if (str(o, "type") == "gaussian-splat" && pk.rows.size() < 9)
                                {
                                    pk.rows.push_back({ L("source"), str(o, "source") });
                                    pk.rows.push_back({ L("licence"), str(o, "licence") });
                                    pk.rows.push_back({ L("geometry"), L("measured") });
                                }
                                pk.reps.push_back({ str(o, "label"), str(o, "reality") + (o.if_contains("shown") && o.at("shown").as_bool() ? " · shown" : "") });
                            }
                        pk.rows.push_back({ L("registration"), r.registration });
                        if (r.measuring)
                        {
                            if (r.measurePoints != 1) { for (int i = 0; i < 3; ++i) r.measureA[i] = pk.pos[i]; r.measurePoints = 1; r.measureDist = -1; }
                            else
                            {
                                for (int i = 0; i < 3; ++i) r.measureB[i] = pk.pos[i];
                                r.measurePoints = 2;
                                r.measureDist = std::sqrt(std::pow(r.measureA[0] - r.measureB[0], 2) + std::pow(r.measureA[1] - r.measureB[1], 2) + std::pow(r.measureA[2] - r.measureB[2], 2));
                                LL_INFOS("FinalverseShell") << "reality measure distance=" << fmt(r.measureDist, 4) << LL_ENDL;
                            }
                        }
                    }
                    r.pick = pk;
                    if (!pk.valid) toast("Nothing captured under the pointer");
                    LL_INFOS("FinalverseShell") << "reality pick result hit=" << pk.valid << " label=" << pk.label << " entity=" << pk.entity << LL_ENDL;
                }
            }
            catch (...) {}
        }
        if (Clock::now() - realityLastStatus > std::chrono::milliseconds(500))
        {
            realityLastStatus = Clock::now();
            try
            {
                auto d = bj::parse(readSmall(fs::path(frames) / "reality-status.json", 1 << 20)).as_object();
                r.fps = num(d.at("fps"));
                r.p95 = num(d.at("frame_ms_p95"));
                r.sortMs = num(d.at("sort_ms"));
                r.switchMs = num(d.at("last_switch_ms"));
                r.loadMs = num(d.at("load_ms"));
                r.splatsDrawn = (uint64_t)num(d.at("splats_drawn"));
                r.splatsResident = (uint64_t)num(d.at("splats_resident"));
                r.staleSort = (uint64_t)num(d.at("stale_sort_frames"));
                model.navigating = false;
            }
            catch (...) {}
            if (r.planet)
                try
                {
                    auto pd = bj::parse(readSmall(fs::path(frames) / "planet-status.json", 1 << 16)).as_object();
                    if (str(pd, "history_status") == "unavailable" && str(pd, "requested_revision") == r.historyRevision)
                        r.historyStatus = "unavailable";
                    if (auto* h = pd.if_contains("history"); h && h->is_object() && str(h->as_object(), "revision") == r.historyRevision)
                        r.historyStatus = str(h->as_object(), "status");
                    if (auto* pending = pd.if_contains("remote_pending"))
                        r.streamStatus = num(*pending) > 0 ? "earth.loading" : "";
                    if (auto* failures = pd.if_contains("remote_failures"); failures && num(*failures) > 0 && r.streamStatus.empty())
                        r.streamStatus = "earth.cached";
                    r.lon = num(pd.at("lon")); r.lat = num(pd.at("lat")); r.aboveM = num(pd.at("above_anchor_m"));
                    r.planetFar = pd.at("far_mode").as_bool(); r.contentShown = pd.at("content_shown").as_bool(); r.flying = pd.at("flight").as_bool();
                    r.planetDeepest = (uint32_t)num(pd.at("deepest_level")); r.planetResident = (uint32_t)num(pd.at("resident"));
                    r.planetFps = num(pd.at("fps"));
                    r.attribution = str(pd, "attribution");
                }
                catch (...) {}
        }
    }

    void publish()
    {
        auto s = std::make_shared<Model>(model);
        s->frame = frame;
        std::lock_guard g(m);
        if (!pendingNote.empty()) { s->actionNote = model.actionNote = pendingNote; pendingNote.clear(); }
        snapshot = s;
    }

    void run()
    {
        connect();
        if (std::getenv("FINALVERSE_REALITY_START") && std::string(std::getenv("FINALVERSE_REALITY_START")) == "1" && !realityDefault.empty()) goReality(realityDefault);
        else if (!startEntity.empty()) navigate(startEntity);
        auto lastConnectTry = Clock::now();
        while (!stop)
        {
            std::function<void()> job;
            {
                std::lock_guard g(m);
                if (!jobs.empty()) { job = std::move(jobs.front()); jobs.pop_front(); }
            }
            if (job) job();
            if (!client && Clock::now() - lastConnectTry > std::chrono::seconds(2))
            {
                lastConnectTry = Clock::now();
                if (connect() && model.ctx.entity.empty() && !startEntity.empty()) navigate(startEntity);
            }
            tickLive();
            tickFrames();
            pollAi();
            pollJourney();
            pollCreation();
            pollPublisher();
            pollGenesis();
            pollReality();
            while (!model.toasts.empty() && Clock::now() - model.toasts.front().second > std::chrono::seconds(6)) model.toasts.pop_front();
            publish();
            // The native transport is polled at ~250 Hz so a published frame waits at most ~4 ms.
            if (!job) std::this_thread::sleep_for(std::chrono::milliseconds(12));
        }
    }
};

struct Hit
{
    LLRect rect;
    std::function<void()> action;
    std::string id;  // keyboard focus identity
};

enum class Mode { Explore = 0, Create = 1, Analyze = 2, Develop = 3 };
const char* modeName(Mode m) { static const char* n[] = { "Explore", "Create", "Analyze", "Develop" }; return n[(int)m]; }
std::string modeLabel(Mode m) { static const char* keys[] = { "workspace.explore", "workspace.create", "workspace.analyze", "workspace.develop" }; return L(keys[(int)m]); }
}  // namespace

// ====================================================================== floater
struct LLFloaterFinalverseShell::Impl
{
    std::unique_ptr<Engine> engine;
    std::shared_ptr<const Model> view;
    LLPointer<LLViewerTexture> image;
    LLPointer<LLImageRaw> staging;
    uint64_t imageFrame = 0;
    // Ω-XXVI source photographs shown in the reality inspector (decoded once per answer)
    std::string photoKey;
    std::vector<std::pair<std::string, LLPointer<LLViewerTexture>>> photoTex;
    std::vector<std::pair<int, int>> photoSize, photoPot;
    void loadPhotos(const std::string& list)
    {
        if (list == photoKey) return;
        photoKey = list;
        photoTex.clear();
        photoSize.clear();
        photoPot.clear();
        std::stringstream ss(list);
        std::string path;
        while (std::getline(ss, path, ',') && photoTex.size() < 3)
        {
            LLPointer<LLImageJPEG> jpg = new LLImageJPEG();
            if (!jpg->load(path)) continue;
            LLPointer<LLImageRaw> raw = new LLImageRaw();
            if (!jpg->decode(raw, 0.0f) || raw->getWidth() <= 0 || raw->getComponents() < 3) continue;
            // GL local textures want power-of-two sizes here (as the Ω-XVIII frame fallback does): copy into one
            const int w = raw->getWidth(), h = raw->getHeight(), c = raw->getComponents();
            int pw = 1, ph = 1;
            while (pw < w) pw <<= 1;
            while (ph < h) ph <<= 1;
            LLPointer<LLImageRaw> pot = new LLImageRaw(pw, ph, 3);
            {
                LLImageDataLock l1(pot);
                LLImageDataSharedLock l2(raw);
                std::memset(pot->getData(), 0, size_t(pw) * ph * 3);
                for (int y = 0; y < h; ++y)
                    for (int x = 0; x < w; ++x)
                        for (int k = 0; k < 3; ++k) pot->getData()[(size_t(y) * pw + x) * 3 + k] = raw->getData()[(size_t(y) * w + x) * c + k];
            }
            photoSize.push_back({ w, h });
            photoPot.push_back({ pw, ph });
            photoTex.push_back({ fs::path(path).filename().string(), LLViewerTextureManager::getLocalTexture(pot.get(), false) });
        }
    }
    // Measurement (script command `perf`): shell draws and Storm frames presented since the last report.
    uint64_t perfDraws = 0, perfPresented = 0;
    std::deque<double> displayMs, transportMs;  // native: produced -> uploaded / produced -> acquired, last 600 frames
    fvft::Consumer native;
    std::string nativeError;
    double nativeCheckAt = -1;
    int nativeW = 0, nativeH = 0;
    uint64_t nativeSeq = 0;
    // Native transport on the UI thread: discover, attach, acquire the newest frame and upload it
    // straight from the shared slot. Returns true when a native image is available to draw.
    bool pumpNative(double t)
    {
        Engine* e = engine.get();
        if (!e || e->frames.empty()) return false;
        const fs::path disc = fs::path(e->frames) / "transport.json";
        if (native.attached() && (native.state() == fvft::CLOSED || !native.producer_alive()))
        {
            LL_INFOS("FinalverseShell") << "native transport: producer gone (state=" << native.state() << ") published=" << native.published()
                                        << " dropped=" << native.dropped() << "; detaching" << LL_ENDL;
            native.detach();
            e->nativeActive = false;
            nativeW = nativeH = 0;
        }
        if (!native.attached())
        {
            if (t < nativeCheckAt) return false;
            nativeCheckAt = t + .5;  // discovery is a file read: at most twice a second
            try
            {
                if (!fs::exists(disc)) return false;
                auto j = bj::parse(readSmall(disc, 4096)).as_object();
                if (str(j, "schema") != fvft::kSchema) return false;
                std::string err;
                if (!native.attach(str(j, "shm"), str(j, "nonce"), err))
                {
                    if (err != nativeError) LL_WARNS("FinalverseShell") << "native transport refused: " << err << " (file fallback stays available)" << LL_ENDL;
                    nativeError = err;
                    return false;
                }
                nativeError.clear();
                LL_INFOS("FinalverseShell") << "native transport attached shm=" << str(j, "shm") << " max=" << j.at("max_width").to_number<int>() << "x"
                                            << j.at("max_height").to_number<int>() << LL_ENDL;
                e->nativeActive = true;
            }
            catch (const std::exception&) { return false; }
        }
        fvft::Acquired a;
        if (native.acquire(a))
        {
            const auto& mm = a.meta;
            auto pow2 = [](int v) { int p = 1; while (p < v) p <<= 1; return p; };
            const int TW = pow2(int(mm.width)), TH = pow2(int(mm.height));
            if (staging.isNull() || staging->getComponents() != 4 || staging->getWidth() != TW || staging->getHeight() != TH || image.isNull())
            {
                staging = new LLImageRaw(TW, TH, 4);
                LLImageDataLock lock(staging);
                if (!staging->isBufferInvalid()) std::memset(staging->getData(), 0, size_t(TW) * TH * 4);
                image = LLViewerTextureManager::getLocalTexture(staging.get(), false);
            }
            if (image.notNull() && image->getGLTexture() && mm.stride == mm.width * 4)
            {
                image->getGLTexture()->setSubImage(a.pixels, int(mm.width), int(mm.height), 0, 0, int(mm.width), int(mm.height), true);
                nativeW = int(mm.width); nativeH = int(mm.height); nativeSeq = mm.sequence;
                perfPresented++; stormFrames++;
                transportMs.push_back(double(a.acquired_ns - mm.produced_ns) / 1e6);
                displayMs.push_back(double(fvft::now_ns() - mm.produced_ns) / 1e6);
                if (transportMs.size() > 600) transportMs.pop_front();
                if (displayMs.size() > 600) displayMs.pop_front();
                e->nativePresented(mm);
            }
        }
        return nativeW > 0 && image.notNull();
    }
    double perfT0 = 0;
    // Ω-XXII experience: first-launch onboarding and the measured presentation rate
    bool onboarding = false;
    int fpsFrames = 0, stormFrames = 0;
    double fpsT0 = 0, fpsShown = 0;
    static std::string onboardingMarker()
    {
        const char* home = std::getenv("HOME");
        return std::string(home ? home : "/tmp") + "/Library/Application Support/Finalverse/onboarding-complete";
    }
    Mode mode = Mode::Explore;
    bool diagnostics = std::getenv("FINALVERSE_DIAGNOSTICS") && std::string(std::getenv("FINALVERSE_DIAGNOSTICS")) == "1";  // Ω-XXV: telemetry only on request
    std::vector<Hit> hits;
    std::vector<std::string> focusOrder;
    int focusIndex = -1;
    bool showHelp = false, dragging = false, dragMoved = false;
    bool immersive = true, hideUi = false;  // Ω-XXIII scene-first presentation
    LLRectf worldUv;
    bool haveWorld = false;
    // Ω-XIX command palette (Ctrl/Cmd+K): keyboard-first, context- and permission-aware.
    bool paletteOpen = false;
    std::string paletteQuery;
    int paletteSel = 0;
    struct PaletteItem { std::string group, label, detail; bool enabled = true; std::function<void()> run; };
    std::vector<PaletteItem> paletteItems;  // rebuilt every frame from the snapshot
    struct SavedView { std::string label, entity, presentation; };
    std::vector<SavedView> savedViews;
    // Ω-XIX publication confirmation dialog (the owner's explicit approval).
    bool confirmPublish = false;
    bool confirmGenesisPublish = false, genesisExpanded = false;
    // Ω-XIX progressive inspector: advanced sections the user opened.
    std::set<std::string> openSections;
    void openPalette() { paletteOpen = true; paletteQuery.clear(); paletteSel = 0; }
    void closePalette() { paletteOpen = false; paletteQuery.clear(); }
    S32 dragX = 0, dragY = 0;
    Clock::time_point opened = Clock::now(), lastNavStart{}, lastCamera = Clock::now();
    std::string lastContext;
    double transitionShownAt = -10;
    std::vector<std::pair<double, std::string>> script;
    size_t scriptNext = 0;
    std::map<std::string, Clock::time_point> moved;
    std::map<std::string, uint64_t> lastRevision;

    double now() const { return std::chrono::duration<double>(Clock::now() - opened).count(); }
    void hit(const LLRect& r, std::function<void()> f, const std::string& id = {})
    {
        hits.push_back({ r, std::move(f), id });
        if (!id.empty()) focusOrder.push_back(id);
    }
    bool focused(const std::string& id) const { return focusIndex >= 0 && focusIndex < (int)focusOrder.size() && focusOrder[focusIndex] == id; }
};

LLFloaterFinalverseShell::LLFloaterFinalverseShell(const LLSD& key) : LLFloater(key), m(std::make_unique<Impl>()) {}
LLFloaterFinalverseShell::~LLFloaterFinalverseShell() = default;

bool LLFloaterFinalverseShell::postBuild()
{
    getChild<LLLineEditor>("ask")->setCommitCallback([this](LLUICtrl* c, const LLSD&) {
        auto* e = static_cast<LLLineEditor*>(c);
        std::string t = e->getText();
        LLStringUtil::trim(t);
        e->setText(LLStringUtil::null);
        if (t.empty() || !m->engine) return;
        std::string lower = t;
        LLStringUtil::toLower(lower);
        if (lower == "back") m->engine->post([this] { m->engine->back(false); });
        else if (lower == "forward") m->engine->post([this] { m->engine->back(true); });
        else if (lower == "home") m->engine->post([this] { m->engine->navigate(m->engine->startEntity); });
        else m->engine->post([this, t] { m->engine->ask(t); });
    });
    getChild<LLLineEditor>("ask")->setLabel(LLStringExplicit(L("ask.placeholder")));
    setBackgroundVisible(false);
    arrange();
    return true;
}

void LLFloaterFinalverseShell::onOpen(const LLSD&)
{
    // The shell replaces the legacy client chrome while it is open.
    if (gLoginMenuBarView) gLoginMenuBarView->setVisible(false);
    if (gMenuBarView) gMenuBarView->setVisible(false);
    if (gStatusBar) gStatusBar->setVisible(false);
    if (gToolBarView) gToolBarView->setToolBarsVisible(false);
    if (const char* s = std::getenv("FINALVERSE_UI_SCALE")) gScale = llclamp(std::atoi(s), 0, 2);
    if (getParent()) setShape(getParent()->getLocalRect());
    m->engine = std::make_unique<Engine>();
    m->engine->configure();
    m->engine->thread = std::thread([e = m->engine.get()] { e->run(); });
    m->opened = Clock::now();
    {
        const char* ob = std::getenv("FINALVERSE_ONBOARDING");  // 1: always show, 0: never
        m->onboarding = ob ? std::string(ob) == "1" : !fs::exists(Impl::onboardingMarker());
    }
    if (const char* sp = std::getenv("FINALVERSE_SHELL_SCRIPT"))
    {
        std::ifstream in(sp);
        std::string l;
        while (std::getline(in, l) && m->script.size() < 512)
        {
            std::istringstream ls(l);
            double at = 0;
            std::string rest;
            if (ls >> at && std::getline(ls, rest)) { LLStringUtil::trim(rest); if (!rest.empty()) m->script.emplace_back(at, rest); }
        }
    }
    setFocus(true);
    gFocusMgr.setKeyboardFocus(this);  // shortcuts work at once; the AI field takes focus on click, / or Ctrl+K
    LL_INFOS("FinalverseShell") << "FINALVERSE shell opened" << LL_ENDL;
}

void LLFloaterFinalverseShell::onClose(bool)
{
    m->engine.reset();
    m->view.reset();
    m->image = nullptr;
    if (gStatusBar) gStatusBar->setVisible(true);
    if (gToolBarView) gToolBarView->setToolBarsVisible(true);
}

void LLFloaterFinalverseShell::reshape(S32 w, S32 h, bool parent)
{
    LLFloater::reshape(w, h, parent);
    if (getChildView("ask", false)) arrange();
}

void LLFloaterFinalverseShell::arrange()
{
    const S32 W = getRect().getWidth();
    const S32 barW = llclamp(W - 520, 420, 760), barL = (W - barW) / 2;
    LLRect r;
    r.setOriginAndSize(barL + 46, 30, barW - 46 - 18, 26);
    getChildView("ask")->setShape(r);
}

bool LLFloaterFinalverseShell::handleMouseDown(S32 x, S32 y, MASK mask)
{
    for (auto it = m->hits.rbegin(); it != m->hits.rend(); ++it)
        if (it->rect.pointInRect(x, y)) { it->action(); return true; }
    if (getChild<LLLineEditor>("ask")->getRect().pointInRect(x, y)) return LLFloater::handleMouseDown(x, y, mask);
    // Empty viewport: orbit the camera (presentation only).
    m->dragging = true;
    m->dragMoved = false;
    m->dragX = x;
    m->dragY = y;
    setFocus(true);
    gFocusMgr.setMouseCapture(this);
    return true;
}
bool LLFloaterFinalverseShell::handleMouseUp(S32 x, S32 y, MASK mask)
{
    if (m->dragging)
    {
        m->dragging = false;
        gFocusMgr.setKeyboardFocus(this);
        gFocusMgr.setMouseCapture(nullptr);
        // Ω-XXII: a click (no drag) on the world picks the mapped building under the pointer
        if (!m->dragMoved && m->engine) pickAt(x, y);
        return true;
    }
    return LLFloater::handleMouseUp(x, y, mask);
}
void LLFloaterFinalverseShell::pickAt(S32 x, S32 y)
{
    const S32 W = getRect().getWidth(), H = getRect().getHeight();
    if (W <= 0 || H <= 0) return;
    const double ia = m->nativeW > 0 && m->nativeH > 0 ? double(m->nativeW) / m->nativeH : 16.0 / 9.0, a = double(W) / H;
    const double sx = a > ia ? 1.0 : a / ia, sy = a > ia ? ia / a : 1.0;
    const double nx = (2.0 * x / W - 1) * sx, ny = (2.0 * y / H - 1) * sy;
    if (m->view && m->view->reality.active) { m->engine->post([e = m->engine.get(), nx, ny] { e->realityPick(nx, ny); }); return; }
    m->engine->post([e = m->engine.get(), nx, ny, ia] { e->pick(nx, ny, ia); });
}
bool LLFloaterFinalverseShell::handleHover(S32 x, S32 y, MASK mask)
{
    if (m->dragging && m->engine)
    {
        const S32 dx = x - m->dragX, dy = y - m->dragY;
        if ((std::abs(dx) + std::abs(dy) > 1) && Clock::now() - m->lastCamera > std::chrono::milliseconds(16))
        {
            m->dragX = x;
            m->dragY = y;
            m->dragMoved = true;
            m->lastCamera = Clock::now();
            if (m->view && m->view->reality.active) m->engine->post([e = m->engine.get(), dx, dy] { e->realityLook(dx * .0045, dy * .0035); });
            else if (mask & (MASK_SHIFT | MASK_ALT)) m->engine->post([e = m->engine.get(), dx, dy] { e->panView(dx, dy); });  // Shift/Option-drag pans
            else m->engine->post([e = m->engine.get(), dx, dy] { e->camera(dx * .006, dy * .004, 1.0); });
        }
        return true;
    }
    return LLFloater::handleHover(x, y, mask);
}
bool LLFloaterFinalverseShell::handleDoubleClick(S32 x, S32 y, MASK mask) { return handleMouseDown(x, y, mask); }
bool LLFloaterFinalverseShell::handleScrollWheel(S32, S32, S32 clicks)
{
    if (m->engine && m->view && m->view->reality.active) { m->engine->post([e = m->engine.get(), clicks] { e->realityMove(-.15 * clicks, 0, 0); }); return true; }
    if (m->engine) m->engine->post([e = m->engine.get(), clicks] { e->camera(0, 0, std::pow(1.15, clicks)); });
    return true;
}

bool LLFloaterFinalverseShell::handleUnicodeCharHere(llwchar ch)
{
    if (m->paletteOpen && ch >= 32 && ch != 127)
    {
        m->paletteQuery += wstring_to_utf8str(LLWString(1, ch));
        m->paletteSel = 0;
        if (m->engine) m->engine->post([e = m->engine.get(), q = m->paletteQuery] { e->search(q); });
        return true;
    }
    return LLFloater::handleUnicodeCharHere(ch);
}

bool LLFloaterFinalverseShell::handleKeyHere(KEY key, MASK mask)
{
    auto* ask = getChild<LLLineEditor>("ask");
    // Ω-XIX command palette: Ctrl/Cmd+K toggles; while open it owns the keyboard.
    if (m->confirmGenesisPublish)
    {
        if (key == KEY_ESCAPE) { m->confirmGenesisPublish = false; return true; }
        if (key == KEY_RETURN && m->engine && m->view && m->view->genesis.phase == "complete") { m->confirmGenesisPublish = false; m->engine->post([e = m->engine.get()] { e->genesisPublishApproved(); }); return true; }
        return true;
    }
    if (m->confirmPublish)
    {
        if (key == KEY_ESCAPE) { m->confirmPublish = false; return true; }
        if (key == KEY_RETURN && m->engine && m->view && m->view->creation.valid) { m->confirmPublish = false; m->engine->post([e = m->engine.get()] { e->publishApproved(); }); return true; }
        return true;
    }
    if (key == 'K' && (mask & MASK_CONTROL)) { if (m->paletteOpen) m->closePalette(); else { m->openPalette(); setFocus(true); gFocusMgr.setKeyboardFocus(this); } return true; }
    if (m->paletteOpen)
    {
        const int n = (int)m->paletteItems.size();
        if (key == KEY_ESCAPE) { m->closePalette(); return true; }
        if (key == KEY_DOWN) { if (n) m->paletteSel = (m->paletteSel + 1) % n; return true; }
        if (key == KEY_UP) { if (n) m->paletteSel = (m->paletteSel + n - 1) % n; return true; }
        if (key == KEY_BACKSPACE)
        {
            if (!m->paletteQuery.empty()) { LLWString w = utf8str_to_wstring(m->paletteQuery); w.pop_back(); m->paletteQuery = wstring_to_utf8str(w); }
            m->paletteSel = 0;
            if (m->engine) m->engine->post([e = m->engine.get(), q = m->paletteQuery] { e->search(q); });
            return true;
        }
        if (key == KEY_RETURN)
        {
            if (m->paletteSel < n && m->paletteItems[m->paletteSel].enabled)
            {
                auto run = m->paletteItems[m->paletteSel].run;
                LL_INFOS("FinalverseShell") << "palette run group=" << m->paletteItems[m->paletteSel].group << " label=" << m->paletteItems[m->paletteSel].label << LL_ENDL;
                m->closePalette();
                run();
            }
            else if (n == 0 && !m->paletteQuery.empty() && m->engine) { auto q = m->paletteQuery; m->closePalette(); m->engine->post([e = m->engine.get(), q] { e->ask(q); }); }
            return true;
        }
        return true;  // swallow other keys while the palette is open
    }
    if (ask->hasFocus())
    {
        // Typing stays in the field; Esc leaves it, and non-text shortcuts still work.
        if (key == KEY_ESCAPE) { gFocusMgr.setKeyboardFocus(this); return true; }
        const bool empty = ask->getText().empty();
        if (!((mask & MASK_CONTROL) && (key == '=' || key == '-' || key == KEY_ADD || key == KEY_SUBTRACT)) &&
            !(empty && (mask & MASK_ALT) && (key == KEY_LEFT || key == KEY_RIGHT)))
            return LLFloater::handleKeyHere(key, mask);
    }
    if (!m->engine) return LLFloater::handleKeyHere(key, mask);
    Engine* e = m->engine.get();
    if (key == '?' || (key == '/' && (mask & MASK_SHIFT))) { m->showHelp = !m->showHelp; return true; }
    if (key == '/') { ask->setFocus(true); return true; }
    if (key == KEY_LEFT && (mask & MASK_ALT)) { e->post([e] { e->back(false); }); return true; }
    if (key == KEY_RIGHT && (mask & MASK_ALT)) { e->post([e] { e->back(true); }); return true; }
    if ((key == '=' || key == KEY_ADD) && (mask & MASK_CONTROL)) { gScale = llmin(gScale + 1, 2); return true; }
    if ((key == '-' || key == KEY_SUBTRACT) && (mask & MASK_CONTROL)) { gScale = llmax(gScale - 1, 0); return true; }
    if (mask != MASK_NONE && mask != MASK_SHIFT) return LLFloater::handleKeyHere(key, mask);
    if (key >= '1' && key <= '4') { m->mode = (Mode)(key - '1'); return true; }
    if (key == KEY_TAB)
    {
        if (!m->focusOrder.empty())
            m->focusIndex = (m->focusIndex + ((mask & MASK_SHIFT) ? -1 : 1) + (int)m->focusOrder.size()) % (int)m->focusOrder.size();
        return true;
    }
    if (key == KEY_RETURN && m->focusIndex >= 0 && m->focusIndex < (int)m->focusOrder.size())
    {
        for (auto& h : m->hits)
            if (h.id == m->focusOrder[m->focusIndex]) { h.action(); break; }
        return true;
    }
    // Ω-XXVI photographic reality: first-person walk, representation selector, inspection, measurement
    if (m->view && m->view->reality.active)
    {
        const double step = (mask & MASK_SHIFT) ? .6 : .2;
        static const char* modes[] = { "auto", "photographic", "procedural", "engineering", "evidence" };
        if (key == 'W' || key == KEY_UP) { e->post([e, step] { e->realityMove(step, 0, 0); }); return true; }
        if (key == 'S' || key == KEY_DOWN) { e->post([e, step] { e->realityMove(-step, 0, 0); }); return true; }
        if (key == 'A') { e->post([e, step] { e->realityMove(0, -step, 0); }); return true; }
        if (key == 'D') { e->post([e, step] { e->realityMove(0, step, 0); }); return true; }
        if (key == 'Q' || key == KEY_LEFT) { e->post([e] { e->realityLook(-.08, 0); }); return true; }
        if (key == 'E' || key == KEY_RIGHT) { e->post([e] { e->realityLook(.08, 0); }); return true; }
        if (key == KEY_PAGE_UP) { e->post([e, step] { e->realityMove(0, 0, step); }); return true; }
        if (key == KEY_PAGE_DOWN) { e->post([e, step] { e->realityMove(0, 0, -step); }); return true; }
        if (key == 'M')
        {
            e->post([e] { auto& r = e->model.reality; int i = 0; while (i < 5 && r.mode != modes[i]) ++i; e->realityMode(modes[(i + 1) % 5]); });
            return true;
        }
        if (key == 'N') { e->post([e] { auto& r = e->model.reality; r.measuring = !r.measuring; r.measurePoints = 0; r.measureDist = -1; }); return true; }
        if (key == KEY_ESCAPE)
        {
            if (m->view->reality.pick.valid || m->view->reality.measuring || !m->view->reality.photos.empty()) { e->post([e] { e->model.reality.pick = {}; e->model.reality.measuring = false; e->model.reality.photos.clear(); }); return true; }
            e->post([e] { e->leaveReality(); });
            return true;
        }
    }
    if (key == KEY_BACKSPACE) { e->post([e] { e->back(false); }); return true; }
    // Ω-XXII street level: G toggles walking; while walking W/S/A/D move, Q/E and ←/→ turn
    if (key == 'G') { e->post([e] { e->walkToggle(); }); return true; }
    if (m->view && m->view->walking)
    {
        const double step = (mask & MASK_SHIFT) ? 2.5 : 1.0;
        if (key == 'W' || key == KEY_UP) { e->post([e, step] { e->walkStep(step, 0); }); return true; }
        if (key == 'S' || key == KEY_DOWN) { e->post([e, step] { e->walkStep(-step, 0); }); return true; }
        if (key == 'A') { e->post([e, step] { e->walkStep(0, -step); }); return true; }
        if (key == 'D') { e->post([e, step] { e->walkStep(0, step); }); return true; }
        if (key == 'Q' || key == KEY_LEFT) { e->post([e] { e->walkTurn(-.12); }); return true; }
        if (key == 'E' || key == KEY_RIGHT) { e->post([e] { e->walkTurn(.12); }); return true; }
    }
    if (key == 'H') { e->post([e] { e->navigate(e->startEntity); }); return true; }
    // Ω-XXIII: P representation level, T time of day, I immersive, U hide the interface
    if (key == 'P') { e->post([e] { e->setRepresentation(e->reprLevel == "mapped" ? "best" : "mapped"); }); return true; }
    if (key == 'T') { e->post([e] { const std::string t = e->model.timeOfDay; e->setTimeOfDay(t == "day" ? "golden" : t == "golden" ? "night" : "day"); }); return true; }
    if (key == 'Y') { e->post([e] { const std::string x = e->renderEngine; e->setEngine(x == "auto" ? "storm" : x == "storm" ? "eevee" : x == "eevee" ? "cycles" : "auto"); }); return true; }
    if (key == 'C' && (mask & MASK_SHIFT)) { e->post([e] { e->requestComparison(); }); return true; }
    if (key == 'I') { m->immersive = !m->immersive; return true; }
    if (key == KEY_F3 || key == 'J') { m->diagnostics = !m->diagnostics; return true; }   // Ω-XXV diagnostics panel
    if (key == 'U') { m->hideUi = !m->hideUi; return true; }
    if (key == 'R') { e->post([e] { e->resetCamera(); }); return true; }
    if (key == 'F') { e->post([e] { e->frameSelected(); }); return true; }
    if (key == 'V')
    {
        static const char* order[] = { "realistic", "technical", "inspection", "xray", "exploded" };
        e->post([e] { int i = 0; while (i < 5 && e->presentation != order[i]) ++i; e->setPresentation(order[(i + 1) % 5]); });
        return true;
    }
    if (mask == MASK_SHIFT && (key == KEY_LEFT || key == KEY_RIGHT || key == KEY_UP || key == KEY_DOWN))
    {
        const double dx = key == KEY_LEFT ? -40 : key == KEY_RIGHT ? 40 : 0, dy = key == KEY_UP ? 40 : key == KEY_DOWN ? -40 : 0;
        e->post([e, dx, dy] { e->panView(dx, dy); });
        return true;
    }
    if (key == 'O') { e->post([e] { e->orbit = !e->orbit; e->camera(0, 0, 1.0); }); return true; }
    if (key == KEY_ESCAPE && m->view && (m->view->ai.stage == "planning" || m->view->ai.stage == "executing")) { e->aiCancel = true; return true; }
    // Ω-XIX draft editing in Create mode (keyboard-first; same operations as the panel buttons).
    if (m->mode == Mode::Create && m->view && !m->view->creation.draftId.empty() && !m->view->creation.published)
    {
        const std::string o = m->view->creation.selected;
        const double step = (mask & MASK_SHIFT) ? .1 : .5;
        if ((key == 'Z') && (mask & MASK_CONTROL)) { e->post([e, redo = (mask & MASK_SHIFT) != 0] { e->creationHistory(redo); }); return true; }
        if (!o.empty() && mask != MASK_CONTROL)
        {
            if (key == KEY_LEFT) { e->post([e, o, step] { e->creationEdit("move", o, bj::array{ -step, 0.0 }); }); return true; }
            if (key == KEY_RIGHT) { e->post([e, o, step] { e->creationEdit("move", o, bj::array{ step, 0.0 }); }); return true; }
            if (key == KEY_UP) { e->post([e, o, step] { e->creationEdit("move", o, bj::array{ 0.0, step }); }); return true; }
            if (key == KEY_DOWN) { e->post([e, o, step] { e->creationEdit("move", o, bj::array{ 0.0, -step }); }); return true; }
            if (key == '[' || key == ']') { e->post([e, o, d = key == '[' ? 15.0 : -15.0] { e->creationEdit("rotate", o, d); }); return true; }
            if (key == 'M') { e->post([e, o] { e->creationEdit("material", o, nullptr); }); return true; }
            if (key == KEY_DELETE) { e->post([e, o] { e->creationEdit("remove", o, nullptr); }); return true; }
        }
    }
    if (key == KEY_ESCAPE) { m->focusIndex = -1; m->showHelp = false; e->post([e] { e->select({}, {}); }); return true; }
    if (key == KEY_LEFT) { e->post([e] { e->camera(-.12, 0, 1.0); }); return true; }
    if (key == KEY_RIGHT) { e->post([e] { e->camera(.12, 0, 1.0); }); return true; }
    if (key == KEY_UP) { e->post([e] { e->camera(0, .06, 1.0); }); return true; }
    if (key == KEY_DOWN) { e->post([e] { e->camera(0, -.06, 1.0); }); return true; }
    if (key == '?' || (key == '/' && (mask & MASK_SHIFT))) { m->showHelp = !m->showHelp; return true; }
    return LLFloater::handleKeyHere(key, mask);
}

void LLFloaterFinalverseShell::draw()
{
    // Startup may re-show legacy chrome after the shell opened; keep it hidden.
    if (gLoginMenuBarView && gLoginMenuBarView->getVisible()) gLoginMenuBarView->setVisible(false);
    if (gMenuBarView && gMenuBarView->getVisible()) gMenuBarView->setVisible(false);
    if (gStatusBar && gStatusBar->getVisible()) gStatusBar->setVisible(false);
    // Collapse the legacy menu/status strip so the world takes the whole window.
    if (LLView* strip = gViewerWindow ? gViewerWindow->getRootView()->findChildView("status_bar_container", true) : nullptr; strip && strip->getVisible())
        strip->setVisible(false);
    if (getParent() && getRect() != getParent()->getLocalRect()) setShape(getParent()->getLocalRect());
    static std::string dismissedAnalysis;
    const S32 W = getRect().getWidth(), H = getRect().getHeight();
    const double t = m->now();
    m->perfDraws++;
    m->hits.clear();
    m->focusOrder.clear();
    if (m->engine)
    {
        std::lock_guard g(m->engine->m);
        m->view = m->engine->snapshot;
    }
    const Model* v = m->view.get();
    Engine* eng = m->engine.get();
    const bool compact = W < 1180, wide = W > 1700;
    if (auto* askBox = findChild<LLLineEditor>("ask")) if (askBox->getVisible() == m->hideUi) askBox->setVisible(!m->hideUi);

    // ---- viewport: Storm frame, full bleed, cropped not stretched
    gGL.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    gl_rect_2d(0, H, W, 0, T.bg, true);
    const Frame* fr = v && v->frame ? v->frame.get() : nullptr;
    const bool nativeImage = m->pumpNative(t);
    if (nativeImage || (fr && fr->comps == 3 && fr->rgb.size() == size_t(fr->width) * fr->height * 3 && fr->width > 0))
    {
        auto pow2 = [](int v) { int p = 1; while (p < v) p <<= 1; return p; };
        const int fw = nativeImage ? m->nativeW : fr->width, fh = nativeImage ? m->nativeH : fr->height;
        if (!nativeImage && (fr->number != m->imageFrame || m->image.isNull()))
        {
            // File fallback (Ω-XVIII): one persistent RGB staging image; only the 1280x720 region is copied and uploaded.
            if (m->staging.isNull() || m->staging->getComponents() != 3)
            {
                m->staging = new LLImageRaw(2048, 1024, 3);
                LLImageDataLock lock(m->staging);
                if (!m->staging->isBufferInvalid()) std::memset(m->staging->getData(), 0, 2048 * 1024 * 3);
                m->image = nullptr;
            }
            LLPointer<LLImageRaw> raw = m->staging;
            {
                LLImageDataLock lock(raw);
                if (!raw->isBufferInvalid())
                    for (int y = 0; y < 720; y++) std::memcpy(raw->getData() + y * 2048 * 3, fr->rgb.data() + (719 - y) * 1280 * 3, 1280 * 3);
            }
            if (!raw->isBufferInvalid())
            {
                if (m->image.isNull()) m->image = LLViewerTextureManager::getLocalTexture(raw.get(), false);
                else m->image->setSubImage(raw.get(), 0, 0, 1280, 720);
                m->imageFrame = fr->number;
                m->perfPresented++; m->stormFrames++;
            }
        }
        const float aspect = (float)W / std::max(1, H), imageAspect = (float)fw / fh;
        const float texW = nativeImage ? (float)pow2(fw) : 2048.f, texH = nativeImage ? (float)pow2(fh) : 1024.f;
        float l = 0.f, r = fw / texW, b = 0.f, tp = fh / texH;
        if (aspect > imageAspect) { const float span = (tp - b) * imageAspect / aspect; b = (tp - span) * .5f; tp = b + span; }
        else { const float span = (r - l) * aspect / imageAspect; l = (r - span) * .5f; r = l + span; }
        if (nativeImage) std::swap(b, tp);  // native rows are top-first: flip with texture coordinates
        gGL.color4f(1, 1, 1, 1);
        gl_draw_scaled_image(0, 0, W, H, m->image, LLColor4::white, LLRectf(l, tp, r, b));
        m->worldUv = LLRectf(l, tp, r, b);  // Ω-XXIII: re-issued on top in cinematic mode
        m->haveWorld = true;
    }
    else
    {
        for (S32 x = 0; x < W; x += 56) gl_line_2d(x, 0, x, H, LLColor4(1, 1, 1, .022f));
        for (S32 y = 0; y < H; y += 56) gl_line_2d(0, y, W, y, LLColor4(1, 1, 1, .022f));
    }
    // Legibility gradients (top and bottom), never over the centre of the world.
    for (int i = 0; i < (m->immersive ? 12 : 20); ++i)
    {
        const float a = (1.f - i / 20.f);
        gl_rect_2d(0, H - i * 6, W, H - i * 6 - 6, LLColor4(0, 0, 0, a * .38f), true);
        gl_rect_2d(0, i * 6 + 6, W, i * 6, LLColor4(0, 0, 0, a * .42f), true);
    }
    if (!v)
    {
        text("FINALVERSE", W / 2, H / 2, T.ink, 3, true, LLFontGL::HCENTER);
        LLFloater::draw();
        return;
    }
    const Context& c = v->ctx;
    // Semantic transition dim (fades out when the new context settles).
    if (!c.entity.empty() && c.entity != m->lastContext)
    {
        m->lastContext = c.entity;
        m->transitionShownAt = t;
    }
    const bool settled = fr && fr->controlSeq >= v->controlSeq && fr->settled;
    const double sinceSwitch = t - m->transitionShownAt;
    if (c.transition == "semantic" && sinceSwitch < 1.6)
    {
        const float a = (float)llclamp(settled ? (1.0 - (sinceSwitch - .35) / .9) * .55 : .55, 0.0, .55);
        if (a > 0) gl_rect_2d(0, H, W, 0, LLColor4(T.bg.mV[0], T.bg.mV[1], T.bg.mV[2], a), true);
    }

    // ================================================================ top bar
    const S32 top = H - 18;
    brandMark(34, (F32)top - 20, 1.f, (float)t);
    S32 brandRight = 56;
    {
        // Letter-spaced wordmark.
        S32 x = 56;
        const std::string word = "FINALVERSE";
        for (char ch : word) { x = text(std::string(1, ch), x, top - 26, T.ink, 1, true) + 3; }
        brandRight = x;
    }
    // Every top-bar group shares one measured horizontal budget.
    const bool iconOnly = W < 1440 || gScale > 1;
    const S32 modeWidth = iconOnly ? 44 : 100;
    const S32 modesRight = brandRight + 20 + 4 * modeWidth;
    const S32 pillTextBudget = finalverse::shell::headerTextBudget(W, modesRight);
    // Mode switch (segmented control).
    {
        const S32 segW = modeWidth, n = 4, totalW = segW * n, x0 = brandRight + 20, y0 = top - 6, y1 = top - 40;
        panel(x0 - 4, y0 + 2, x0 + totalW + 4, y1 - 2, 18.f, true);
        static const Icon icons[] = { Icon::Compass, Icon::Plus, Icon::Ruler, Icon::Code };
        for (int i = 0; i < n; ++i)
        {
            const S32 l = x0 + i * segW, r = l + segW;
            const bool sel = (int)m->mode == i;
            const std::string id = std::string("mode-") + modeName((Mode)i);
            if (sel) roundRect(l + 2, y0 - 2, r - 2, y1 + 2, 15.f, T.accentSoft);
            if (m->focused(id)) focusRing(LLRect(l + 2, y0 - 2, r - 2, y1 + 2), 14);
            icon(icons[i], (F32)l + 20, (F32)(y0 + y1) / 2, sel ? T.accent : T.ink3, .9f);
            if (!iconOnly) text(modeLabel((Mode)i), l + 34, (y0 + y1) / 2 - 5, sel ? T.ink : T.ink2, 0, sel);
            m->hit(LLRect(l, y0, r, y1), [this, i] { m->mode = (Mode)i; }, id);
        }
    }
    // Status pill: live world + spatial service.
    {
        const auto state = v->live.state;
        // Ω-XXVII: never an unexplained "offline". Without a configured spatial service the world on screen is
        // local (a cached captured scene or a local draft) and says so in a neutral colour; a configured service
        // that stopped answering is "reconnecting" (warn), and "unreachable" (bad) only after 15 s of failures.
        std::string label = L("status.offline");
        LLColor4 col = T.ink2;
        if (!v->spatialUp)
        {
            if (!v->spatialConfigured) { label = v->localDraft ? L("status.draft") : v->reality.active ? L("status.cached") : L("status.offline"); col = T.ink2; }
            else if (v->spatialDownForS < 15.0) { label = L("status.reconnecting"); col = T.warn; }
            else { label = L("status.unreachable"); col = T.bad; }
        }
        if (v->spatialUp)
        {
            if (!v->liveConfigured) { label = L("status.connected"); col = T.live; }
            else if (state == MS_REPLICA_LIVE) { label = L("status.live"); col = T.live; }
            else if (state == MS_REPLICA_SYNCING || state == MS_REPLICA_CONNECTING) { label = L("status.syncing"); col = T.warn; }
            else if (state == MS_REPLICA_BACKOFF) { label = L("status.reconnecting"); col = T.warn; }
            else { label = L("status.worldoff"); col = T.warn; }
        }
        // Ω-XXII progressive disclosure: revision counters and editions are for Analyze/Develop
        std::string detail = m->mode == Mode::Explore ? (v->liveConfigured ? std::string("living world") : std::string()) : v->liveConfigured ? "rev " + std::to_string(v->live.revision) : v->server;
        if (!v->spatialUp && m->mode == Mode::Explore) detail = !v->spatialConfigured ? (v->reality.active ? "local scene · no service configured" : "no service configured") : "retrying every 2 s";
        if (m->mode == Mode::Develop && v->spatialUp) detail += " · ed " + std::to_string(v->edition);
        if (!m->diagnostics) detail.clear();
        label = clip(label, pillTextBudget, 0, true);
        detail = clip(detail, std::max(0, pillTextBudget - width(label, 0, true) - 8), 0);
        const S32 pw = width(label, 0, true) + (detail.empty() ? 0 : width(detail, 0) + 8) + 42, px = W - 20 - pw;
        // Ω-XXII quality profile pill: visible, controllable, and honest about what the renderer applied
        {
            // Storm's presented frame rate (new renderer frames shown), not the UI redraw rate
            if (t - m->fpsT0 >= 1.0) { m->fpsShown = m->stormFrames / (t - m->fpsT0); m->stormFrames = 0; m->fpsT0 = t; }
            static const char* names[] = { "cinematic", "high", "balanced", "performance" };
            static const char* labels[] = { "quality.cinematic", "quality.high", "quality.balanced", "quality.performance" };
            int qi = 1;
            for (int i = 0; i < 4; ++i) if (eng->quality == names[i]) qi = i;
            uint32_t applied = 0;
            { std::lock_guard g(eng->nativeMetaM); applied = eng->nativeMeta.reserved; }
            const bool confirmed = applied == uint32_t(qi + 1);
            const std::string ql = clip(L(labels[qi]) + (confirmed || W < 1400 ? "" : " · " + L("quality.applying")), pillTextBudget, 0, true);
            // Ω-XXV: the frame rate is diagnostics, not the interface. While a still view is being
            // refined Storm deliberately presents identical frames at 15 Hz; showing "15 fps" there
            // read as a performance problem (it is not one), so the number appears only on request.
            const std::string qd = clip((m->diagnostics && m->fpsShown > 0) ? "Storm " + fmt(m->fpsShown, 0) + " fps" : std::string(), std::max(0, pillTextBudget - width(ql, 0, true) - 10), 0);
            const S32 qw = width(ql, 0, true) + (qd.empty() ? 0 : width(qd, 0) + 10) + 46, qx = px - 10 - qw;
            const LLRect qr(qx, top - 6, px - 10, top - 40);
            panel(qr.mLeft, qr.mTop, qr.mRight, qr.mBottom, 17.f, true);
            if (m->focused("quality")) focusRing(qr, 16);
            // a small diamond: filled when the renderer confirmed the profile
            const F32 dx = (F32)qx + 18, dy = (F32)top - 23;
            gGL.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            gGL.color4fv((confirmed ? T.accent : T.ink3).mV);
            gGL.begin(LLRender::TRIANGLES);
            gGL.vertex2f(dx, dy + 6); gGL.vertex2f(dx - 6, dy); gGL.vertex2f(dx + 6, dy);
            gGL.vertex2f(dx, dy - 6); gGL.vertex2f(dx + 6, dy); gGL.vertex2f(dx - 6, dy);
            gGL.end();
            S32 qa = text(ql, qx + 32, top - 28, T.ink, 0, true);
            if (!qd.empty()) text(qd, qa + 10, top - 28, T.ink3, 0);
            m->hit(qr, [eng, qi] { eng->post([eng, qi] { static const char* n[] = { "cinematic", "high", "balanced", "performance" }; eng->setQuality(n[(qi + 1) % 4]); }); }, "quality");
            // Ω-XXIV render engine pill: the selected engine, what is actually on screen (from the
            // frame transport's provenance) and the Render Director's progressive state
            {
                static double lastRead = -1;
                static std::string dirState, dirEngine, dirDetail, dirProv;
                if (t - lastRead > .25)
                {
                    lastRead = t;
                    dirState.clear(); dirDetail.clear();
                    try {
                        std::ifstream f(fs::path(eng->frames) / "director-status.json");
                        if (f) {
                            std::stringstream ss; ss << f.rdbuf();
                            const bj::object d = bj::parse(ss.str()).as_object();
                            auto sv = [&](const char* k) { auto* x = d.if_contains(k); return x && x->is_string() ? std::string(x->as_string()) : std::string(); };
                            dirState = sv("state"); dirEngine = sv("engine");
                            if (auto* pi = d.if_contains("pass_index"); pi && pi->is_int64())
                                dirDetail = "pass " + std::to_string(pi->as_int64() + 1) + (d.contains("passes") ? "/" + std::to_string(d.at("passes").to_number<int64_t>()) : "");
                            if (auto* sm = d.if_contains("samples"); sm && sm->is_int64() && dirState == "refining") dirDetail += " · " + std::to_string(sm->as_int64()) + " spp";
                            if (auto* pv = d.if_contains("provenance"); pv && pv->is_object())
                                dirProv = std::string(pv->as_object().at("engine").as_string()) + " " + std::string(pv->as_object().at("request").as_string()) + " · frame " +
                                          std::string(pv->as_object().at("frame_sha256").as_string()).substr(0, 12) + " · scene " + std::string(pv->as_object().at("scene_revision").as_string()).substr(0, 12);
                            if (dirState == "fallback-storm") dirDetail = "refinement failed — Storm";
                        }
                    } catch (...) {}
                }
                std::string presented;
                { std::lock_guard g(eng->nativeMetaM); presented = fvft::text(eng->nativeMeta.backend, sizeof eng->nativeMeta.backend); }
                static const std::map<std::string, std::string> names = { { "auto", "Auto" }, { "storm", "Storm" }, { "eevee", "Eevee" }, { "cycles", "Cycles" } };
                const bool refinedOnScreen = presented.rfind("Cycles", 0) == 0 || presented.rfind("Eevee", 0) == 0;
                const std::string el = clip(eng->renderEngine == "auto" ? L("auto") : names.count(eng->renderEngine) ? names.at(eng->renderEngine) : eng->renderEngine, pillTextBudget, 0, true);
                std::string onScreen = presented.substr(0, presented.find(" over"));
                if (onScreen.rfind("Cycles acc ", 0) == 0) onScreen = "Cycles · " + onScreen.substr(11) + " accumulated";   // Ω-XXV progressive accumulation
                std::string ed = eng->renderEngine == "storm" ? std::string() : refinedOnScreen ? onScreen : dirState == "refining" ? "refining " + dirDetail : dirState == "navigating" ? "Storm · moving" : dirState == "waiting-for-gpu-lease" ? "Storm · waiting for GPU" : dirDetail.empty() ? std::string("Storm") : dirDetail;
                ed = clip(ed, std::max(0, pillTextBudget - width(el, 0, true) - 10), 0);
                const S32 ew = width(el, 0, true) + (ed.empty() ? 0 : width(ed, 0) + 10) + 46, ex = qx - 10 - ew;
                const LLRect er(ex, top - 6, qx - 10, top - 40);
                panel(er.mLeft, er.mTop, er.mRight, er.mBottom, 17.f, true);
                if (m->focused("engine")) focusRing(er, 16);
                dot((F32)ex + 18, (F32)top - 23, 4.5f, refinedOnScreen ? T.accent : eng->renderEngine == "storm" ? T.ink3 : T.live);
                S32 ea = text(el, ex + 32, top - 28, T.ink, 0, true);
                if (!ed.empty()) text(ed, ea + 10, top - 28, refinedOnScreen ? T.accent : T.ink3, 0);
                const std::string prov = dirProv;
                m->hit(er, [eng, prov, refinedOnScreen] {
                    eng->post([eng, prov, refinedOnScreen] {
                        if (refinedOnScreen && !prov.empty()) eng->toast("On screen: " + prov);
                        const std::string x = eng->renderEngine;
                        eng->setEngine(x == "auto" ? "storm" : x == "storm" ? "eevee" : x == "eevee" ? "cycles" : "auto");
                    });
                }, "engine");
            }
        }
        panel(px, top - 6, W - 20, top - 40, 17.f, true);
        const float pulse = (state == MS_REPLICA_LIVE && !eng->reducedMotion) ? (float)(.55 + .45 * std::sin(t * 3.2)) : 1.f;
        dot((F32)px + 18, (F32)top - 23, 8 * pulse + 2, alpha(col, .22f));
        dot((F32)px + 18, (F32)top - 23, 4.5f, col);
        S32 after = text(label, px + 32, top - 28, col, 0, true);
        text(detail, after + 8, top - 28, T.ink2, 0);
    }

    // ================================================================ breadcrumbs + history
    const S32 crumbY = top - 64;
    {
        S32 x = 22;
        const bool canBack = v->historyCursor > 0, canFwd = v->historyCursor + 1 < v->history.size();
        auto chip = [&](Icon ic, bool enabled, const std::string& id, std::function<void()> f) {
            LLRect rc(x, crumbY + 14, x + 30, crumbY - 14);
            roundRect(rc.mLeft, rc.mTop, rc.mRight, rc.mBottom, 15, enabled ? T.surfaceHi : alpha(T.surface, .5f));
            if (m->focused(id)) focusRing(rc, 14);
            icon(ic, (F32)x + 15, (F32)crumbY, enabled ? T.ink : T.ink3, .8f);
            if (enabled) m->hit(rc, f, id);
            x += 36;
        };
        chip(Icon::Back, canBack, "back", [eng] { eng->post([eng] { eng->back(false); }); });
        chip(Icon::Forward, canFwd, "forward", [eng] { eng->post([eng] { eng->back(true); }); });
        chip(Icon::Home, true, "home", [eng] { eng->post([eng] { eng->navigate(eng->startEntity); }); });
        x += 6;
        // Crumbs: collapse the middle when space is short.
        std::vector<Crumb> crumbs = c.path;
        const S32 maxX = W - (compact ? 40 : 330);
        for (size_t i = 0; i < crumbs.size(); ++i)
        {
            const bool last = i + 1 == crumbs.size();
            std::string lbl = clip(crumbs[i].label, last ? 360 : 200, 0, last);
            const S32 w = width(lbl, 0, last) + 20;
            if (x + w > maxX && !last) { text("…", x, crumbY - 5, T.ink3, 0); x += 18; continue; }
            LLRect rc(x, crumbY + 13, x + w, crumbY - 13);
            const std::string id = "crumb-" + crumbs[i].entity;
            if (last) roundRect(rc.mLeft, rc.mTop, rc.mRight, rc.mBottom, 13, alpha(T.accentSoft, .9f));
            if (m->focused(id)) focusRing(rc, 12);
            text(lbl, x + 10, crumbY - 5, last ? T.ink : T.ink2, 0, last);
            if (!last) m->hit(rc, [eng, e = crumbs[i].entity] { eng->post([eng, e] { eng->navigate(e); }); }, id);
            x += w;
            if (!last) { icon(Icon::Chevron, (F32)x + 6, (F32)crumbY, T.ink3, .7f); x += 14; }
        }
        if (v->navigating)
        {
            gGL.pushMatrix();
            gGL.translatef((F32)x + 18, (F32)crumbY, 0);
            gl_washer_segment_2d(8, 5.5f, (F32)(t * 5), (F32)(t * 5 + 4.4), 18, T.accent, alpha(T.accent, 0));
            gGL.popMatrix();
            text(v->navStage, x + 32, crumbY - 5, T.ink3, 0);
        }
    }

    // ================================================================ context chip (honest data label)
    if (!c.entity.empty() && !compact)
    {
        std::string units;
        for (auto& r : c.reps) if (r.id == c.repId) units = r.units;
        const std::string cl = classLabel(c.classification, c.demo);
        const std::string line1 = m->mode == Mode::Explore ? std::string(c.demo ? "demonstration content" : "derived from its sources") : c.frame + " · " + units + (c.frames.empty() ? "" : " · " + c.frames.front().accuracy);
        const S32 cw = std::max(width(line1, 0), width(cl, 0, true) + 22) + 28, cx = W - 20 - cw, cy = crumbY - 22;
        panel(cx, cy, W - 20, cy - 46, 12.f);
        dot((F32)cx + 16, (F32)cy - 15, 4, classColour(c.classification, c.demo));
        text(cl, cx + 26, cy - 20, classColour(c.classification, c.demo), 0, true);
        text(line1, cx + 14, cy - 38, T.ink2, 0);
    }

    // ================================================================ Ω-XXIII representation + time pill
    if (!c.entity.empty() && v->reprAvailable && eng)
    {
        const bool draft = v->reprLevel != "mapped";
        const std::string rl = v->reprLabel.empty() ? "V1 · mapped massing" : v->reprLabel;
        const std::string tl = v->timeOfDay == "golden" ? "Golden hour" : v->timeOfDay == "night" ? "Night" : "Day";
        const S32 rw = width(rl, 0, true) + 40, tw = width(tl, 0, true) + 36, ph = 30;
        const S32 x1 = W - 20, x0 = x1 - rw - tw - 6, y0 = crumbY - 76, y1 = y0 - ph;
        panel(x0, y0, x1, y1, 15.f, true);
        const LLRect rr(x0 + 3, y0 - 3, x0 + rw, y1 + 3), tr(x0 + rw + 3, y0 - 3, x1 - 3, y1 + 3);
        roundRect(rr.mLeft, rr.mTop, rr.mRight, rr.mBottom, 12.f, draft ? alpha(T.demo, .18f) : T.accentSoft);
        dot((F32)rr.mLeft + 14, (F32)(y0 - ph / 2), 4.f, draft ? T.demo : T.derived);
        text(rl, rr.mLeft + 26, y0 - 20, T.ink, 0, true);
        text(tl, tr.mLeft + 18, y0 - 20, T.ink2, 0, true);
        m->hit(rr, [eng] { eng->post([eng] { eng->setRepresentation(eng->reprLevel == "mapped" ? "best" : "mapped"); }); }, "repr-level");
        m->hit(tr, [eng] { eng->post([eng] { const std::string t = eng->model.timeOfDay; eng->setTimeOfDay(t == "day" ? "golden" : t == "golden" ? "night" : "day"); }); }, "time-of-day");
        if (draft && !v->reprStatus.empty() && !m->immersive)
            text(v->reprStatus, x1 - 6, y1 - 16, T.ink3, 0, false, LLFontGL::RIGHT);
    }

    // ================================================================ left: here / residents
    const S32 railL = 20, railR = compact ? 270 : 330, railTop = crumbY - 30, railBottom = 120;
    const bool showRail = (m->mode != Mode::Develop || wide) && !v->walking && !(m->immersive && m->mode == Mode::Explore);  // Ω-XXII/XXIII: world-first
    const bool nativeCtx = !v->nativeKind.empty();
    if (showRail && !c.entity.empty() && !nativeCtx)
    {
        panel(railL, railTop, railR, railBottom);
        S32 y = railTop - 30;
        // Context title.
        text(kindTitle(c.kind).empty() ? "" : kindTitle(c.kind), railL + 18, y, T.ink3, 0, true);
        y -= lineHeight(2) + 4;
        text(clip(c.label, railR - railL - 36, 2, true), railL + 18, y, T.ink, 2, true);
        y -= 18;
        if (!c.description.empty() && m->mode != Mode::Create) y = wrapped(c.description, railL + 18, y - 4, railR - railL - 36, T.ink2, 0, compact ? 3 : 4) - 6;
        // Transition reason (semantic vs geometric) — the core honesty of semantic zoom.
        if (!c.transition.empty() && c.transition != "none")
        {
            const LLColor4 tc = c.transition == "semantic" ? T.violet : T.accent;
            roundRect(railL + 16, y + 2, railL + 16 + width(c.transition == "semantic" ? "SEMANTIC TRANSITION" : "GEOMETRIC ZOOM", 0, true) + 16, y - 18, 9, alpha(tc, .16f));
            text(c.transition == "semantic" ? "SEMANTIC TRANSITION" : "GEOMETRIC ZOOM", railL + 24, y - 12, tc, 0, true);
            y -= 28;
        }
        // Here list.
        std::vector<Child> items = c.children;
        if (c.live)
            for (auto& r : v->residents)
            {
                bool found = false;
                for (auto& ch : items) if (ch.label == r.name) found = true;
                if (!found) items.push_back({ {}, r.name, "resident", "derived", false, true });
            }
        if (m->mode == Mode::Create && v->liveConfigured)
        {
            text("AUTHORIZED ACTIONS", railL + 18, y - 4, T.ink3, 0, true);
            y -= 22;
            y = wrapped("Moves go through MutSea's session protocol with the resident owner's agent token (Modify scope only). MutSea policy decides.", railL + 18, y, railR - railL - 36, T.ink2, 0, 3) - 6;
        }
        text(c.live ? "HERE · LIVE" : "HERE", railL + 18, y - 4, T.ink3, 0, true);
        if (items.empty()) text("Nothing is contained here in the catalog.", railL + 18, y - 26, T.ink3, 0);
        text(std::to_string(items.size()), railR - 18, y - 4, T.ink3, 0, true, LLFontGL::RIGHT);
        y -= 16;
        for (auto& it : items)
        {
            if (y - 48 < railBottom + 8) break;
            const bool sel = !it.entity.empty() && it.entity == v->selected;
            const std::string id = "here-" + it.label;
            LLRect rc(railL + 10, y, railR - 10, y - 46);
            if (sel) roundRect(rc.mLeft, rc.mTop, rc.mRight, rc.mBottom, 11, T.accentSoft);
            if (m->focused(id)) focusRing(rc, 11);
            const LLColor4 kc = it.live ? T.live : classColour(it.classification, it.demo);
            dot((F32)railL + 32, (F32)y - 23, 13, alpha(kc, .18f));
            if (it.live) icon(Icon::Live, (F32)railL + 32, (F32)y - 23, kc, .8f);
            else icon(it.kind == "building" ? Icon::Layers : it.kind == "machine" || it.kind == "component" ? Icon::Cube : Icon::Compass, (F32)railL + 32, (F32)y - 23, kc, .75f);
            text(clip(it.label, railR - railL - 110, 1, true), railL + 54, y - 20, T.ink, 1, true);
            std::string sub = kindTitle(it.kind) + (it.demo ? " · demonstration" : it.live ? " · live in MutSea" : "");
            if (it.live)
                for (auto& r : v->residents)
                    if (r.name == it.label)
                    {
                        auto& lr = m->lastRevision[r.id];
                        auto& lm = m->moved[r.id];
                        if (lr && r.revision != lr) lm = Clock::now();
                        if (!lr) lm = Clock::now() - std::chrono::hours(1);
                        lr = r.revision;
                        const double since = std::chrono::duration<double>(Clock::now() - lm).count();
                        sub = since < 3 ? "moved " + ago(since) : "rev " + std::to_string(r.revision);
                    }
            text(sub, railL + 54, y - 37, it.live ? T.live : T.ink3, 0);
            if (m->mode == Mode::Create && it.live)
            {
                // ±5 m authorized moves (Ω-XVII.3), offered only in Create.
                static const char* lbl[] = { "←", "↑", "↓", "→" };
                static const double d[4][2] = { { -5, 0 }, { 0, 5 }, { 0, -5 }, { 5, 0 } };
                for (int k = 0; k < 4; ++k)
                {
                    const S32 bx = railR - 18 - (4 - k) * 26;
                    LLRect br(bx, y - 12, bx + 22, y - 34);
                    roundRect(br.mLeft, br.mTop, br.mRight, br.mBottom, 7, T.surfaceHi);
                    text(lbl[k], bx + 11, y - 28, T.ink, 0, true, LLFontGL::HCENTER);
                    for (auto& r : v->residents)
                        if (r.name == it.label) m->hit(br, [eng, id2 = r.id, dx = d[k][0], dy = d[k][1]] { eng->post([eng, id2, dx, dy] { eng->move(id2, dx, dy); }); });
                }
            }
            else if (!it.entity.empty())
                m->hit(rc, [this, eng, it] {
                    if (m->view && m->view->selected == it.entity) eng->post([eng, e = it.entity] { eng->navigate(e); });  // second activation enters
                    else eng->post([eng, it] { eng->select(it.entity, it.label); });
                }, id);
            y -= 50;
        }
    }

    // ================================================================ right: inspector (Analyze) / action card (Explore)
    const S32 insR = W - 20, insL = W - (compact ? 300 : 380), insTop = crumbY - 78, insBottom = 120;
    if (m->mode == Mode::Analyze && !c.entity.empty() && !nativeCtx)
    {
        // Ω-XIX progressive inspector: an overview first (what it is, how it is shown, its
        // primary dimensions, material if the catalog states one, key actions); technical
        // detail sits in sections the user opens (geometry, frames, representations,
        // provenance, validation).
        panel(insL, insTop, insR, insBottom);
        const S32 innerW = insR - insL - 36;
        S32 y = insTop - 28;
        icon(Icon::Ruler, (F32)insL + 24, (F32)y + 4, T.accent, .8f);
        text("INSPECTOR", insL + 40, y, T.ink3, 0, true);
        text(kindTitle(c.kind), insR - 18, y, T.ink3, 0, false, LLFontGL::RIGHT);
        y -= 28;
        text(clip(c.label, innerW, 2, true), insL + 18, y, T.ink, 2, true);
        y -= 22;
        if (!c.description.empty()) y = wrapped(c.description, insL + 18, y, innerW, T.ink2, 0, 3) - 4;
        // Visual representation.
        std::string units;
        for (auto& r : c.reps) if (r.id == c.repId) units = r.units;
        text("Shown as", insL + 18, y, T.ink3, 0);
        text(clip((c.repLabel.empty() ? c.repKind : c.repLabel) + (units.empty() ? "" : " · " + units), innerW - 80, 0), insL + 88, y, T.ink, 0);
        y -= 20;
        // Primary dimensions (kernel-derived or design inputs, coloured by classification).
        std::vector<Property> props;
        for (auto& r : c.reps) if (r.kind == "cad_brep" && r.authorized) props = r.props;
        if (props.empty()) for (auto& r : c.reps) if (r.id == c.repId) props = r.props;
        auto findProp = [&](const char* n) -> const Property* { for (auto& p : props) if (p.name == n) return &p; return nullptr; };
        std::vector<const Property*> primary;
        for (const char* n : { "bore_d", "outside_D", "width_B" }) if (auto* p = findProp(n)) primary.push_back(p);
        if (primary.empty()) for (const char* n : { "envelope_x", "envelope_y", "envelope_z" }) if (auto* p = findProp(n)) primary.push_back(p);
        auto valueText = [](const Property& p) { return (std::fabs(p.value - std::round(p.value)) < 1e-9 ? fmt(p.value, 0) : fmt(p.value, p.value < 100 ? 3 : 1)) + " " + p.unit; };
        auto propColour = [](const Property& p) { return p.classification == "verified" ? T.authentic : p.classification == "inferred" ? T.warn : T.derived; };
        if (!primary.empty())
        {
            static const std::map<std::string, std::string> nice{ { "bore_d", "Bore d" }, { "outside_D", "Outside D" }, { "width_B", "Width B" },
                                                                  { "envelope_x", "Length" }, { "envelope_y", "Width" }, { "envelope_z", "Height" } };
            const S32 colW = innerW / (S32)primary.size();
            S32 x = insL + 18;
            for (auto* p : primary)
            {
                roundRect(x, y + 6, x + colW - 8, y - 38, 10, T.surfaceHi);
                text(nice.count(p->name) ? nice.at(p->name) : p->name, x + 10, y - 10, T.ink3, 0);
                text(valueText(*p), x + 10, y - 30, T.ink, 1, true);
                dot((F32)(x + colW - 18), (F32)y - 6, 3, propColour(*p));
                x += colW;
            }
            y -= 54;
        }
        // Material: only what the catalog states; never invented.
        const Property* density = findProp("density");
        text("Material", insL + 18, y, T.ink3, 0);
        text(density ? "density " + valueText(*density) + (density->classification == "inferred" ? " (assumed)" : "") : "not specified in the catalog",
             insL + 88, y, density ? T.ink : T.ink3, 0);
        y -= 26;
        // Key actions.
        {
            std::vector<std::pair<std::string, std::function<void()>>> acts;
            const bool eng = c.domain == "engineering";
            if (eng) acts.push_back({ "Frame", [e = eng ? m->engine.get() : nullptr] { if (e) e->post([e] { e->frameSelected(); }); } });
            if (eng) acts.push_back({ "X-Ray", [e = m->engine.get()] { e->post([e] { e->setPresentation(e->presentation == "xray" ? "realistic" : "xray"); }); } });
            if (eng) acts.push_back({ "Exploded", [e = m->engine.get()] { e->post([e] { e->setPresentation(e->presentation == "exploded" ? "realistic" : "exploded"); }); } });
            acts.push_back({ "Ask AI", [e = m->engine.get(), q = "What is " + c.label + ", and how does it work?"] { e->post([e, q] { e->ask(q); }); } });
            S32 bx = insL + 18;
            for (auto& a : acts)
            {
                const S32 bw = width(a.first, 0, true) + 22;
                if (bx + bw > insR - 14) break;
                LLRect br(bx, y + 8, bx + bw, y - 18);
                const std::string id = "ins-" + a.first;
                roundRect(br.mLeft, br.mTop, br.mRight, br.mBottom, 12, &a == &acts.front() ? T.accentSoft : T.surfaceHi);
                if (m->focused(id)) focusRing(br, 12);
                text(a.first, bx + bw / 2, y - 9, T.ink, 0, true, LLFontGL::HCENTER);
                m->hit(br, a.second, id);
                bx += bw + 6;
            }
            y -= 34;
        }
        // Advanced sections (collapsed until opened).
        auto section = [&](const std::string& key, const std::string& title, const std::string& summary, const std::function<S32(S32)>& body) {
            if (y < insBottom + 24) return;
            const bool open = m->openSections.count(key) > 0;
            LLRect hr(insL + 10, y + 12, insR - 10, y - 8);
            const std::string id = "sec-" + key;
            if (m->focused(id)) focusRing(hr, 8);
            gl_rect_2d(insL + 18, y + 14, insR - 18, y + 13, T.hairline, true);
            icon(Icon::Chevron, (F32)insL + 24, (F32)y + 2, T.ink3, open ? .7f : .6f);
            text(title, insL + 38, y - 2, T.ink2, 0, true);
            text(clip(summary, insR - insL - 200, 0), insR - 18, y - 2, T.ink3, 0, false, LLFontGL::RIGHT);
            m->hit(hr, [this, key] { if (!m->openSections.erase(key)) m->openSections.insert(key); }, id);
            y -= 22;
            if (open) y = body(y) - 4;
        };
        section("geometry", "Geometry & measurements", std::to_string(props.size()) + " values", [&](S32 yy) {
            for (auto& p : props)
            {
                if (yy < insBottom + 30) break;
                text(p.name, insL + 30, yy, T.ink2, 0);
                text(valueText(p), insR - 30, yy, p.classification == "inferred" ? T.warn : T.ink, 0, true, LLFontGL::RIGHT);
                dot((F32)insR - 20, (F32)yy + 4, 3, propColour(p));
                yy -= 17;
            }
            text("● design input (standard)  ● kernel-derived  ● assumed", insL + 30, yy - 2, T.ink3, 0);
            return yy - 18;
        });
        section("frames", "Coordinate frames", c.frames.empty() ? "none" : c.frames.front().id, [&](S32 yy) {
            for (size_t i = 0; i < c.frames.size(); ++i)
            {
                if (yy < insBottom + 30) break;
                const auto& f = c.frames[i];
                text(std::string(i ? "↑ " : "") + clip(f.id, insR - insL - 150, 0, i == 0), insL + 30, yy, i == 0 ? T.ink : T.ink2, 0, i == 0);
                text(f.cls + " · " + f.units, insR - 18, yy, T.ink3, 0, false, LLFontGL::RIGHT);
                yy -= 15;
                if (!f.transform.empty()) { text("   " + clip(f.transform, insR - insL - 60, 0), insL + 30, yy, f.transform.find("presentation") != std::string::npos || f.transform.find("demonstration") != std::string::npos ? T.warn : T.ink3, 0); yy -= 15; }
            }
            return yy;
        });
        section("reps", "Representations", std::to_string(c.reps.size()) + " of this entity", [&](S32 yy) {
            for (auto& r : c.reps)
            {
                if (yy < insBottom + 30) break;
                const bool cur = r.id == c.repId;
                const LLColor4 col = !r.authorized ? T.ink3 : cur ? T.accent : T.ink2;
                dot((F32)insL + 34, (F32)yy + 4, 3.5f, col);
                text(r.kind, insL + 44, yy, col, 0, cur);
                text(r.authorized ? r.units : "requires engineering scope", insR - 18, yy, r.authorized ? T.ink3 : T.warn, 0, false, LLFontGL::RIGHT);
                if (r.authorized && !r.scene.empty() && !cur)
                    m->hit(LLRect(insL + 20, yy + 12, insR - 10, yy - 6), [eng, e = c.entity, k = r.kind] { eng->post([eng, e, k] { eng->navigate(e, {}, true, k); }); }, "rep-" + r.id);
                yy -= 18;
            }
            return yy;
        });
        section("provenance", "Provenance", c.sources.empty() ? "none recorded" : std::to_string(c.sources.size()) + " sources", [&](S32 yy) {
            for (auto& src : c.sources) { if (yy < insBottom + 16) break; text(clip(src, insR - insL - 50, 0), insL + 30, yy, T.ink2, 0); yy -= 15; }
            return yy;
        });
        section("validation", "Validation", classLabel(c.classification, c.demo), [&](S32 yy) {
            text(classLabel(c.classification, c.demo), insL + 30, yy, classColour(c.classification, c.demo), 0, true);
            yy -= 16;
            for (auto& w : c.warnings) { if (yy < insBottom + 16) break; yy = wrapped(w, insL + 30, yy, insR - insL - 50, T.demo, 0, 2); }
            if (c.warnings.empty()) { text("No validation warnings for this context.", insL + 30, yy, T.ink3, 0); yy -= 15; }
            return yy;
        });
    }
    else if (m->mode == Mode::Create && !v->creation.draftId.empty())
    {
        // Ω-XIX Create panel: the draft, its validation, objects, edits, history and publication.
        const auto& cr = v->creation;
        const S32 cl = insL - (compact ? 0 : 20), ct = insTop, cb = insBottom;
        panel(cl, ct, insR, cb, 16.f, true);
        S32 y = ct - 28;
        icon(Icon::Plus, (F32)cl + 24, (F32)y + 4, T.violet, .8f);
        text(cr.published ? "PUBLISHED" : "DRAFT", cl + 40, y, cr.published ? T.live : T.violet, 0, true);
        text("revision " + std::to_string(cr.revision) + " · demonstration", insR - 18, y, T.ink3, 0, false, LLFontGL::RIGHT);
        y -= 28;
        text(clip(cr.name, insR - cl - 36, 2, true), cl + 18, y, T.ink, 2, true);
        y -= 20;
        y = wrapped(cr.summary, cl + 18, y, insR - cl - 36, T.ink2, 0, 2) - 2;
        text(clip(cr.zone, insR - cl - 36, 0), cl + 18, y, T.ink3, 0);
        y -= 22;
        // Validation.
        {
            const std::string vl = cr.valid ? "VALID" : std::to_string(cr.findings.size()) + " PROBLEM" + (cr.findings.size() == 1 ? "" : "S");
            const LLColor4 vc = cr.valid ? T.live : T.bad;
            roundRect(cl + 18, y + 8, cl + 30 + width(vl, 0, true), y - 12, 9, alpha(vc, .18f));
            text(vl, cl + 24, y - 6, vc, 0, true);
            std::string checks;
            for (auto& c2 : cr.checks) checks += (checks.empty() ? "" : "  ") + c2;
            text(clip(checks, insR - cl - 80 - width(vl, 0, true), 0), cl + 40 + width(vl, 0, true), y - 6, T.ink3, 0);
            y -= 22;
            for (size_t i = 0; i < cr.findings.size() && i < 2; ++i) y = wrapped(cr.findings[i], cl + 18, y, insR - cl - 36, T.bad, 0, 2);
        }
        // Objects.
        text("OBJECTS · " + std::to_string(cr.objects.size()), cl + 18, y - 4, T.ink3, 0, true);
        y -= 22;
        for (auto& o : cr.objects)
        {
            if (y < cb + 150) break;
            const bool sel = o.id == cr.selected;
            LLRect rc(cl + 10, y + 12, insR - 10, y - 8);
            const std::string id = "obj-" + o.id;
            if (sel) roundRect(rc.mLeft, rc.mTop, rc.mRight, rc.mBottom, 8, T.accentSoft);
            if (m->focused(id)) focusRing(rc, 8);
            text(clip(o.label, insR - cl - 170, 0, sel), cl + 22, y - 2, sel ? T.ink : T.ink2, 0, sel);
            text(o.material + " · " + fmt(o.x, 1) + ", " + fmt(o.y, 1) + (o.rot != 0 ? " · " + fmt(o.rot, 0) + "°" : ""), insR - 18, y - 2, T.ink3, 0, false, LLFontGL::RIGHT);
            if (!cr.published) m->hit(rc, [eng, oid = o.id] { eng->post([eng, oid] { eng->selectDraftObject(oid); }); }, id);
            y -= 20;
        }
        // Edit controls for the selected object.
        if (!cr.published && !cr.selected.empty())
        {
            y -= 4;
            std::vector<std::pair<std::string, std::function<void()>>> btn = {
                { "←", [eng, o = cr.selected] { eng->post([eng, o] { eng->creationEdit("move", o, bj::array{ -.5, 0.0 }); }); } },
                { "→", [eng, o = cr.selected] { eng->post([eng, o] { eng->creationEdit("move", o, bj::array{ .5, 0.0 }); }); } },
                { "↑", [eng, o = cr.selected] { eng->post([eng, o] { eng->creationEdit("move", o, bj::array{ 0.0, .5 }); }); } },
                { "↓", [eng, o = cr.selected] { eng->post([eng, o] { eng->creationEdit("move", o, bj::array{ 0.0, -.5 }); }); } },
                { "⟲ 15°", [eng, o = cr.selected] { eng->post([eng, o] { eng->creationEdit("rotate", o, 15.0); }); } },
                { "Material", [eng, o = cr.selected] { eng->post([eng, o] { eng->creationEdit("material", o, nullptr); }); } },
                { "Remove", [eng, o = cr.selected] { eng->post([eng, o] { eng->creationEdit("remove", o, nullptr); }); } } };
            S32 bx = cl + 18;
            for (auto& b : btn)
            {
                const S32 bw = width(b.first, 0, true) + 18;
                if (bx + bw > insR - 12) { bx = cl + 18; y -= 30; }
                LLRect br(bx, y + 8, bx + bw, y - 16);
                const std::string id = "edit-" + b.first;
                roundRect(br.mLeft, br.mTop, br.mRight, br.mBottom, 10, T.surfaceHi);
                if (m->focused(id)) focusRing(br, 10);
                text(b.first, bx + bw / 2, y - 7, T.ink, 0, true, LLFontGL::HCENTER);
                m->hit(br, b.second, id);
                bx += bw + 5;
            }
            y -= 32;
        }
        // History + publish.
        {
            std::vector<std::tuple<std::string, bool, std::function<void()>>> btn;
            if (!cr.published)
            {
                btn.push_back({ "Undo", cr.histCursor > 0, [eng] { eng->post([eng] { eng->creationHistory(false); }); } });
                btn.push_back({ "Redo", cr.histCursor + 1 < cr.histSize, [eng] { eng->post([eng] { eng->creationHistory(true); }); } });
                btn.push_back({ "Publish…", cr.valid && cr.pubStage != "publishing", [this] { m->confirmPublish = true; } });
            }
            S32 bx = cl + 18;
            for (auto& [label, enabled, f] : btn)
            {
                const S32 bw = width(label, 0, true) + 24;
                LLRect br(bx, y + 8, bx + bw, y - 18);
                const std::string id = "cr-" + label;
                const bool primary = label == "Publish…";
                roundRect(br.mLeft, br.mTop, br.mRight, br.mBottom, 12, !enabled ? alpha(T.surfaceHi, .4f) : primary ? T.accent : T.surfaceHi);
                if (m->focused(id)) focusRing(br, 12);
                text(label, bx + bw / 2, y - 8, !enabled ? T.ink3 : primary ? T.bg : T.ink, 0, true, LLFontGL::HCENTER);
                if (enabled) m->hit(br, f, id);
                bx += bw + 6;
            }
            y -= 34;
        }
        // Publication progress / receipt.
        if (!cr.pubStage.empty())
        {
            const LLColor4 pc = cr.pubStage == "published" ? T.live : cr.pubStage == "refused" ? T.bad : T.accent;
            static const char* names[] = { "verify", "package", "spatialdb", "mutsea" };
            static const char* labels[] = { "Verify approved revision", "Package (Forge, immutable)", "SpatialDB catalog edition", "MutSea owner commit · WorldLine" };
            for (int i = 0; i < 4 && y > cb + 30; ++i)
            {
                const bool reached = std::find(cr.pubSteps.begin(), cr.pubSteps.end(), names[i]) != cr.pubSteps.end();
                const bool current = reached && cr.pubStage == "publishing" && cr.pubSteps.back() == names[i];
                const bool ok = reached && !current && cr.pubStage != "refused";
                text(ok || cr.pubStage == "published" ? "✓" : current ? "…" : "○", cl + 22, y, ok || cr.pubStage == "published" ? T.live : current ? T.accent : T.ink3, 0, true);
                text(labels[i], cl + 40, y, reached ? T.ink2 : T.ink3, 0);
                y -= 18;
            }
            y = wrapped(cr.pubStage == "published" ? "Published · " + cr.receipt : cr.pubMessage, cl + 18, y - 2, insR - cl - 36, pc, 0, 2);
        }
        if (!cr.edits.empty() && y > cb + 34) text(clip("Last edit: " + cr.edits.back(), insR - cl - 36, 0), cl + 18, cb + 14, T.ink3, 0);
        else text("Arrows move · [ ] rotate · M material · Ctrl+Z undo", cl + 18, cb + 14, T.ink3, 0);
    }
    else if ((m->mode == Mode::Explore || m->mode == Mode::Create) && !v->selected.empty() && !compact && !nativeCtx)
    {
        // Contextual action card for the selection.
        std::string kind, label = v->selectedLabel;
        bool demo = false;
        for (auto& ch : c.children) if (ch.entity == v->selected) { kind = ch.kind; demo = ch.demo; }
        const S32 cl = insL + 40, ct = insTop - 10, cb = ct - 150;
        panel(cl, ct, insR, cb, 16.f, true);
        text(kindTitle(kind), cl + 18, ct - 26, T.ink3, 0, true);
        text(clip(label, insR - cl - 36, 2, true), cl + 18, ct - 54, T.ink, 2, true);
        if (demo) text("Demonstration fixture", cl + 18, ct - 74, T.demo, 0);
        std::vector<std::pair<std::string, std::function<void()>>> acts;
        const std::string sel = v->selected;
        acts.push_back({ kind == "building" ? "Enter" : kind == "area" ? "Zoom in" : "Open", [eng, sel] { eng->post([eng, sel] { eng->navigate(sel); }); } });
        acts.push_back({ "Inspect", [this, eng, sel] { m->mode = Mode::Analyze; eng->post([eng, sel] { eng->navigate(sel); }); } });
        acts.push_back({ "Ask AI", [this] { getChild<LLLineEditor>("ask")->setFocus(true); } });
        S32 bx = cl + 18;
        for (auto& a : acts)
        {
            const S32 bw = width(a.first, 0, true) + 28;
            LLRect br(bx, cb + 46, bx + bw, cb + 18);
            const std::string id = "act-" + a.first;
            roundRect(br.mLeft, br.mTop, br.mRight, br.mBottom, 14, &a == &acts.front() ? T.accent : T.surfaceHi);
            if (m->focused(id)) focusRing(br, 13);
            text(a.first, bx + bw / 2, cb + 27, &a == &acts.front() ? T.bg : T.ink, 0, true, LLFontGL::HCENTER);
            m->hit(br, a.second, id);
            bx += bw + 8;
        }
    }

    // ================================================================ Develop drawer
    if (m->mode == Mode::Develop)
    {
        const S32 dl = showRail ? railR + 16 : 20, dr = W - 20, dt = H / 2 + 40, db = 120;
        panel(dl, dt, dr, db);
        S32 y = dt - 28;
        icon(Icon::Code, (F32)dl + 24, (F32)y + 4, T.accent, .8f);
        text("DEVELOP · protocols, replication, rendering", dl + 40, y, T.ink3, 0, true);
        y -= 26;
        const S32 col = (dr - dl - 36) / 3;
        auto kv = [&](S32 x, S32& yy, const std::string& k, const std::string& val, const LLColor4& vc = T.ink) {
            text(k, x, yy, T.ink3, 0);
            text(clip(val, col - 120, 0), x + col - 16, yy, vc, 0, false, LLFontGL::RIGHT);
            yy -= 16;
        };
        S32 y1 = y, y2 = y, y3 = y;
        const S32 x1 = dl + 18, x2 = x1 + col, x3 = x2 + col;
        text("FVP DOMAIN 4 · SpatialDB", x1, y1, T.ink, 0, true); y1 -= 20;
        // Ω-XXVII connectivity truth (what is configured, what answers, what the world on screen is)
        kv(x1, y1, "connection", v->spatialUp ? "live service" : !v->spatialConfigured ? "none configured (intentional offline)" : "configured, not answering · " + fmt(v->spatialDownForS, 0) + " s",
           v->spatialUp ? T.live : !v->spatialConfigured ? T.ink2 : T.warn);
        kv(x1, y1, "world on screen", v->localDraft ? "local draft" : v->reality.active ? "cached local scene" : v->spatialUp ? "published catalog" : "native / cached");
        kv(x1, y1, "reconnects", std::to_string(v->spatialReconnects));
        kv(x1, y1, "server", v->server);
        kv(x1, y1, "catalog edition", std::to_string(v->edition));
        kv(x1, y1, "scopes", v->scopes);
        kv(x1, y1, "calls", std::to_string(v->calls));
        kv(x1, y1, "last call", fmt(v->lastCallMs, 2) + " ms");
        kv(x1, y1, "navigate", fmt(v->navigateMs, 2) + " ms");
        kv(x1, y1, "context resolve", fmt(v->resolveMs, 1) + " ms");
        if (!v->latencies.empty())
        {
            std::vector<double> l(v->latencies.begin(), v->latencies.end());
            std::sort(l.begin(), l.end());
            kv(x1, y1, "p50 / p95", fmt(l[l.size() / 2], 2) + " / " + fmt(l[(size_t)(l.size() * .95) == l.size() ? l.size() - 1 : (size_t)(l.size() * .95)], 2) + " ms");
        }
        if (!v->spatialError.empty()) kv(x1, y1, "error", v->spatialError, T.bad);
        text("MUTSEA · FVP DOMAIN 3", x2, y2, T.ink, 0, true); y2 -= 20;
        if (v->liveConfigured)
        {
            kv(x2, y2, "state", v->live.state == MS_REPLICA_LIVE ? "LIVE" : "not live", v->live.state == MS_REPLICA_LIVE ? T.live : T.warn);
            kv(x2, y2, "revision", std::to_string(v->live.revision));
            kv(x2, y2, "WorldLine", std::to_string(v->live.worldline_length));
            kv(x2, y2, "commit → viewer", fmt(v->live.last_latency_ms, 2) + " ms");
            kv(x2, y2, "resyncs / reconnects", std::to_string(v->live.resyncs) + " / " + std::to_string(v->live.reconnects));
            kv(x2, y2, "registration", v->registrationLabel, T.warn);
            y2 -= 6;
            for (auto it = v->events.rbegin(); it != v->events.rend() && y2 > db + 14; ++it)
            {
                text("#" + std::to_string(it->seq) + " " + it->action + " · " + it->kind, x2, y2, T.ink2, 0);
                y2 -= 15;
            }
        }
        else text("No live world configured", x2, y2, T.ink3, 0);
        text("STORM · scene context", x3, y3, T.ink, 0, true); y3 -= 20;
        if (fr)
        {
            kv(x3, y3, "frame id", fr->frameId);
            kv(x3, y3, "units", fr->units);
            kv(x3, y3, "triangles", std::to_string(fr->triangles));
            kv(x3, y3, "capture", fmt(fr->captureMs, 1) + " ms");
            kv(x3, y3, "transport", fr->transport + " · " + std::to_string(fr->width) + "×" + std::to_string(fr->height));
            kv(x3, y3, "context switch", fmt(fr->switchMs, 1) + " ms");
            kv(x3, y3, "frame", std::to_string(fr->number));
            kv(x3, y3, "control seq", std::to_string(fr->controlSeq) + " / " + std::to_string(v->controlSeq));
            kv(x3, y3, "source revision", std::to_string(fr->sourceRevision));
        }
        y3 -= 6;
        text("NAVIGATION HISTORY", x3, y3, T.ink, 0, true);
        y3 -= 18;
        const size_t room = (size_t)std::max<S32>(1, (y3 - db - 14) / 15);
        const size_t first = v->historyCursor + 1 > room ? v->historyCursor + 1 - room : 0;
        for (size_t i = first; i < v->history.size() && y3 > db + 14; ++i)
        {
            text((i == v->historyCursor ? "▸ " : "  ") + clip(v->history[i], col - 30, 0), x3, y3, i == v->historyCursor ? T.accent : T.ink2, 0, i == v->historyCursor);
            y3 -= 15;
        }
    }

    // ================================================================ AI bar + chips + card
    {
        const S32 barW = llclamp(W - 520, 420, 760), barL = (W - barW) / 2, barR = barL + barW, barT = 70, barB = 22;
        panel(barL, barT, barR, barB, 24.f, true);
        icon(Icon::Spark, (F32)barL + 26, (F32)(barT + barB) / 2, mix(T.accent, T.violet, .5f + .5f * (float)std::sin(t * 1.3)), .85f);
        if (getChild<LLLineEditor>("ask")->hasFocus()) roundRect(barL - 2, barT + 2, barR + 2, barB - 2, 26, alpha(T.focus, .25f));
        // Contextual suggestion chips.
        std::vector<std::pair<std::string, std::string>> chips;
        if (c.kind == "city") chips = { { "Show the robotics facility", "ask" }, { "Find the industrial robot and show me its bearing", "ask" } };
        else if (c.kind == "facility") chips = { { "Enter Assembly Hall B", "ask" }, { "Back to Montréal", "home" } };
        else if (c.kind == "building" || c.kind == "area") chips = { { "Show me the robot in this hall", "ask" }, { "Show its bearing assembly", "ask" } };
        else if (c.kind == "machine") chips = { { "Show the joint-2 bearing", "ask" }, { "Open the gearbox CAD", "ask" } };
        else if (c.kind == "component") chips = { { "What is it made of?", "ask" }, { "Return to Montréal", "home" } };
        S32 cx = barL + 8;
        const S32 chipY = barT + 30;
        // Ω-XIX presentation presets for engineering contexts (display only; V cycles, F frames).
        if (c.domain == "engineering" && m->mode != Mode::Develop)
        {
            static const std::pair<const char*, const char*> presets[] = { { "realistic", "Realistic" }, { "technical", "Technical" }, { "inspection", "Inspect" },
                                                                         { "xray", "X-Ray" }, { "exploded", "Exploded" } };
            S32 total = 0;
            for (auto& p : presets) total += width(p.second, 0) + 26;
            const S32 py = chipY + 36, pl = barR - total - 8;
            panel(pl - 6, py + 16, barR, py - 16, 16.f, true);
            S32 px = pl;
            for (auto& p : presets)
            {
                const S32 pw = width(p.second, 0) + 22;
                LLRect rc(px, py + 12, px + pw, py - 12);
                const bool sel = v->presentation == p.first;
                const std::string id = std::string("preset-") + p.first;
                if (sel) roundRect(rc.mLeft, rc.mTop, rc.mRight, rc.mBottom, 12.f, T.accentSoft);
                if (m->focused(id)) focusRing(rc, 12);
                text(p.second, px + 11, py - 4, sel ? T.ink : T.ink2, 0, sel);
                m->hit(rc, [eng, k = std::string(p.first)] { eng->post([eng, k] { eng->setPresentation(k); }); }, id);
                px += pw + 4;
            }
            text("Display only · F frame selection · Shift-drag pan", pl, py + 22, T.ink3, 0);
        }
        if (m->mode != Mode::Develop)
            for (auto& ch : chips)
            {
                const S32 cw = width(ch.first, 0) + 24;
                if (cx + cw > barR) break;
                LLRect rc(cx, chipY + 12, cx + cw, chipY - 12);
                const std::string id = "chip-" + ch.first;
                panel(rc.mLeft, rc.mTop, rc.mRight, rc.mBottom, 12.f);
                if (m->focused(id)) focusRing(rc, 12);
                text(ch.first, cx + 12, chipY - 4, T.ink2, 0);
                if (ch.second == "home") m->hit(rc, [eng] { eng->post([eng] { eng->navigate(eng->startEntity); }); }, id);
                else m->hit(rc, [eng, q = ch.first] { eng->post([eng, q] { eng->ask(q); }); }, id);
                cx += cw + 8;
            }
        // Ω-XIX creation task card: what the World Director did, stage by stage (no model reasoning).
        const auto& cr = v->creation;
        static double creationShownAt = -100;
        static std::string creationKey;
        if (cr.stage == "preview_ready" && creationKey != cr.draftId + std::to_string(cr.revision)) { creationKey = cr.draftId + std::to_string(cr.revision); creationShownAt = t; }
        const bool creationCard = cr.stage == "working" || cr.stage == "refused" || (cr.stage == "preview_ready" && cr.revision == 1 && t - creationShownAt < 12.0);
        if (creationCard && (v->ai.stage.empty() || v->ai.stage == "done" || v->ai.stage == "cancelled"))
        {
            const bool working = cr.stage == "working", refused = cr.stage == "refused";
            struct St { std::string label; int state; };
            std::vector<St> steps;
            const int done = working ? 0 : refused ? 0 : 2;
            steps.push_back({ "Understand the request (" + (cr.model.empty() ? std::string("local model") : cr.model) + ")", working ? 1 : refused ? 3 : 2 });
            steps.push_back({ "Resolve the place through the spatial service (FVP)", done });
            steps.push_back({ "Typed creation plan · " + (cr.objects.empty() ? std::string("library assets only") : std::to_string(cr.objects.size()) + " objects"), done });
            steps.push_back({ "Asset discovery · demonstration library + Forge CAD", done });
            steps.push_back({ "Scene assembly · deterministic layout, draft world definition", done });
            steps.push_back({ "Validation · zone, clearance, egress, Core FWD, Forge", working || refused ? 0 : (cr.valid ? 2 : 3) });
            steps.push_back({ "Preview in the Viewer (draft, not published)", done });
            const bool panelShown = m->mode == Mode::Create && !cr.draftId.empty();
            const S32 cl2 = panelShown ? std::max(20, insL - 40 - (barR - barL)) : barL, cr2 = panelShown ? insL - 40 : barR, cb2 = chipY + 22;
            const S32 ct2 = cb2 + 96 + (S32)steps.size() * 19 + 34;
            panel(cl2, ct2, cr2, cb2, 16.f, true);
            const LLColor4 sc = refused ? T.bad : working ? T.violet : cr.valid ? T.live : T.warn;
            const std::string st = working ? "CREATING" : refused ? "NOT POSSIBLE" : cr.valid ? "DRAFT READY" : "DRAFT NEEDS FIXES";
            roundRect(cl2 + 16, ct2 - 12, cl2 + 28 + width(st, 0, true), ct2 - 32, 9, alpha(sc, .18f));
            text(st, cl2 + 22, ct2 - 26, sc, 0, true);
            text(clip(cr.request, cr2 - cl2 - 220, 0, true), cl2 + 40 + width(st, 0, true), ct2 - 26, T.ink, 0, true);
            int ndone = 0;
            for (auto& x : steps) ndone += x.state == 2;
            roundRect(cl2 + 18, ct2 - 44, cr2 - 18, ct2 - 48, 2, T.hairline);
            if (ndone) roundRect(cl2 + 18, ct2 - 44, cl2 + 18 + (S32)((cr2 - cl2 - 36) * ndone / (float)steps.size()), ct2 - 48, 2, sc);
            S32 y = ct2 - 70;
            for (auto& x : steps)
            {
                const LLColor4 col = x.state == 2 ? T.live : x.state == 1 ? T.violet : x.state == 3 ? T.bad : T.ink3;
                if (x.state == 1 && !eng->reducedMotion)
                {
                    gGL.pushMatrix();
                    gGL.translatef((F32)cl2 + 26, (F32)y + 5, 0);
                    gl_washer_segment_2d(6, 4.f, (F32)(t * 5), (F32)(t * 5 + 4.4), 14, col, alpha(col, 0));
                    gGL.popMatrix();
                }
                else text(x.state == 2 ? "✓" : x.state == 3 ? "✕" : "○", cl2 + 21, y, col, 0, true);
                text(clip(x.label, cr2 - cl2 - 70, 0), cl2 + 40, y, x.state == 0 ? T.ink3 : T.ink2, 0, x.state == 1);
                y -= 19;
            }
            wrapped(cr.message, cl2 + 18, y - 4, cr2 - cl2 - 36, refused ? T.bad : T.ink2, 0, 2);
            text("Creates a draft only · publishing needs your approval", cl2 + 18, cb2 + 10, T.ink3, 0);
            if (!working) text(fmt(cr.seconds, 1) + " s" + (cr.planSeconds > 0 ? " · plan " + fmt(cr.planSeconds, 1) + " s" : ""), cr2 - 18, cb2 + 10, T.ink3, 0, false, LLFontGL::RIGHT);
        }
        // Ω-XIX AI task panel: intent, typed plan, step-by-step execution with progress, result,
        // errors and approvals; cancel and retry. Shows concise action traces, never model reasoning.
        const AiCard& ai = v->ai;
        static std::string finishedId;
        static double finishedAt = 0;
        const bool terminal = ai.stage == "done" || ai.stage == "refused" || ai.stage == "cancelled";
        if (terminal && finishedId != ai.id + ai.stage) { finishedId = ai.id + ai.stage; finishedAt = t; }
        const bool analysisResult = hasAnalysisResult(ai);
        const bool thermalResult = ai.operation == "InspectThermalResult";
        // Evidence remains available until dismissed; reading a paginated report has no time limit.
        const bool expired = analysisResult ? dismissedAnalysis == ai.id : terminal && t - finishedAt > (ai.answer.empty() ? 20.0 : 60.0);
        // Ω-XXVII: a navigation answer steps aside after a moment — the world it flies through is the result.
        // It folds into a one-line chip above the ask bar (click to expand again).
        static std::string expandedNav;
        const bool navOp = ai.v2 && (ai.operation == "NavigateGeographic" || ai.operation == "FlyToMappedPlace");
        const bool compactNav = navOp && terminal && t - finishedAt > 3.5 && expandedNav != ai.id;
        if (compactNav && !expired && !ai.answer.empty())
        {
            const std::string line = "✓  " + ai.query + "   ·   " + ai.operation + " · presentation only";
            const S32 pw = width(line, 0) + 40, pl = (W - pw) / 2, pb = chipY + 26, pt = pb + 34;
            panel(pl, pt, pl + pw, pb, 17.f, true);
            text(line, pl + 20, pb + 12, T.ink2, 0);
            if (m->focused("ai-chip")) focusRing(LLRect(pl, pt, pl + pw, pb), 16);
            m->hit(LLRect(pl, pt, pl + pw, pb), [id = ai.id] { expandedNav = id; }, "ai-chip");
        }
        else if (!expired && analysisResult)
        {
            const auto layout = finalverse::shell::analysisLayout(W, H, lineHeight(1));
            const S32 left = layout.left, right = layout.right, top = layout.top, bottom = layout.bottom;
            const S32 inner = right - left - 40, lh = layout.lineHeight;
            static std::string detailId;
            static size_t page = 0;
            if (detailId != ai.id) { detailId = ai.id; page = 0; }
            struct AnalysisLine { std::string value; LLColor4 colour; bool bold; };
            std::vector<AnalysisLine> content;
            auto append = [&](const std::string& value, const LLColor4& colour, bool bold = false) {
                for (const auto& line : finalverse::shell::wrap(value, inner, [=](const std::string& x) { return width(x, 1, bold); }))
                    content.push_back({line, colour, bold});
            };
            append(ai.answer, T.ink, true);
            for (const auto& fact : ai.facts)
            {
                if (fact.first == "catalog") continue;
                content.push_back({"", T.ink2, false});
                const bool assumed = fact.first.find("assum") != std::string::npos;
                append((assumed ? L("thermal.assumptions") : L("thermal.evidence")) + " · " + fact.first,
                       assumed ? T.warn : T.derived, true);
                append(fact.second, T.ink2);
            }
            if (!ai.general.empty()) { append(L("thermal.note"), T.warn, true); append(ai.general, T.ink2); }
            const size_t perPage = layout.linesPerPage(), pages = std::max<size_t>(1, (content.size() + perPage - 1) / perPage);
            page = std::min(page, pages - 1);
            panel(left, top, right, bottom, 14.f, true);
            text(clip(L(thermalResult ? "thermal.result" : "building.result"), inner - 92, 1, true), left + 20, top - 30, T.ink, 1, true);
            text(clip(L(thermalResult ? "thermal.summary" : "building.summary"), inner, 0, true), left + 20, top - 52, T.derived, 0, true);
            LLRect close(right - 100, top - 6, right - 8, top - 42);
            text(L("thermal.close"), close.getCenterX(), top - 30, T.ink2, 0, true, LLFontGL::HCENTER);
            if (m->focused("thermal-close")) focusRing(close);
            m->hit(close, [id = ai.id] { dismissedAnalysis = id; }, "thermal-close");
            S32 y = layout.firstBaseline();
            for (size_t i = page * perPage; i < std::min(content.size(), (page + 1) * perPage); ++i, y -= lh)
                text(clip(content[i].value, inner, 1, content[i].bold), left + 20, y, content[i].colour, 1, content[i].bold);
            const S32 controlY = bottom + 28;
            auto control = [&](const std::string& label, S32 x, S32 w, const std::string& id, std::function<void()> action) {
                LLRect rc(x, controlY + 14, x + w, controlY - 14);
                if (m->focused(id)) focusRing(rc);
                text(label, rc.getCenterX(), controlY - 5, T.accent, 0, true, LLFontGL::HCENTER);
                m->hit(rc, action, id);
            };
            control(L("thermal.copy"), left + 10, 110, "thermal-copy", [ai] {
                std::string report = ai.subject + "\n" + ai.answer + "\n";
                for (const auto& fact : ai.facts) report += fact.first + ": " + fact.second + "\n";
                report += ai.general;
                gViewerWindow->getWindow()->copyTextToClipboard(utf8str_to_wstring(report));
            });
            if (page > 0) control(L("thermal.previous"), right - 252, 82, "thermal-prev", [] { --page; });
            text(std::to_string(page + 1) + " / " + std::to_string(pages), right - 132, controlY - 5, T.ink2, 0, false, LLFontGL::HCENTER);
            if (page + 1 < pages) control(L("thermal.next"), right - 84, 72, "thermal-next", [] { ++page; });
        }
        else if (!ai.stage.empty() && !expired && !ai.answer.empty())
        {
            // Grounded answer: the model's wording, then the catalog facts it may use, each with its class.
            const S32 cl2 = barL, cr2 = barR, cb2 = chipY + 22 + (c.domain == "engineering" && m->mode != Mode::Develop ? 56 : 0);
            std::vector<std::pair<std::string, std::string>> shownFacts;
            const size_t maxFacts = ai.v2 ? 7 : 5;
            for (auto& f : ai.facts) if (f.first != "catalog" && shownFacts.size() < maxFacts && std::none_of(shownFacts.begin(), shownFacts.end(), [&](auto& x) { return x.second == f.second; })) shownFacts.push_back(f);
            const bool hasGeneral = !ai.general.empty();
            const S32 ct2 = cb2 + 120 + 17 * 4 + (hasGeneral || !ai.v2 ? 17 * 3 : 0) + (S32)shownFacts.size() * 17 + 30 + (ai.offers.empty() ? 0 : 34);
            panel(cl2, ct2, cr2, cb2, 16.f, true);
            // Ω-XXI: the badge names what kind of result this is (explained, computed, related...)
            const std::string badge = !ai.v2 ? "ANSWER" : ai.intent == "simulate" || ai.intent == "analyze" || ai.intent == "compare" ? "COMPUTED"
                                    : ai.operation == "ShowProvenance" ? "PROVENANCE" : ai.operation == "ShowRelationships" ? "RELATIONSHIPS"
                                    : ai.operation == "InspectMaterial" ? "MATERIAL" : "EXPLAINED";
            const LLColor4 bc = badge == "COMPUTED" ? T.derived : T.live;
            roundRect(cl2 + 16, ct2 - 12, cl2 + 28 + width(badge, 0, true), ct2 - 32, 9, alpha(bc, .18f));
            text(badge, cl2 + 22, ct2 - 26, bc, 0, true);
            text(clip(ai.query, cr2 - cl2 - 260, 0, true), cl2 + 40 + width(badge, 0, true), ct2 - 26, T.ink, 0, true);
            {
                LLRect br(cr2 - 100, ct2 - 10, cr2 - 16, ct2 - 34);
                roundRect(br.mLeft, br.mTop, br.mRight, br.mBottom, 12, T.surfaceHi);
                text("Dismiss", cr2 - 58, ct2 - 27, T.ink, 0, true, LLFontGL::HCENTER);
                m->hit(br, [] { finishedAt = -100; }, "ai-Dismiss");
            }
            S32 y = ct2 - 54;
            text((ai.v2 ? (badge == "COMPUTED" ? "TYPED MODEL · " : "GROUNDED · ") : "FROM THE CATALOG · ") + ai.subject, cl2 + 18, y, T.ink3, 0, true);
            y = wrapped(ai.answer, cl2 + 18, y - 18, cr2 - cl2 - 36, T.ink, 0, 4) - 6;
            if (hasGeneral || !ai.v2)
            {
                text("GENERAL BACKGROUND · not from the catalog", cl2 + 18, y, T.ink3, 0, true);
                y = wrapped(ai.general, cl2 + 18, y - 18, cr2 - cl2 - 36, T.ink2, 0, 3) - 6;
            }
            text(ai.v2 ? "EVIDENCE · each value with its class" : "FACTS USED", cl2 + 18, y, T.ink3, 0, true);
            y -= 18;
            for (auto& f : shownFacts)
            {
                const std::string& k = f.first;
                const LLColor4 col = k.find("unknown") != std::string::npos || k.find("warning") != std::string::npos ? T.bad
                                   : k.find("assum") != std::string::npos ? T.warn
                                   : k.find("kernel") != std::string::npos || k.find("computed") != std::string::npos ? T.derived
                                   : k.find("design") != std::string::npos || k.find("standard") != std::string::npos || k.find("verified") != std::string::npos ? T.authentic
                                   : k.find("demonstration") != std::string::npos || k.find("illustrative") != std::string::npos ? T.demo : T.ink3;
                dot((F32)cl2 + 22, (F32)y + 4, 3, col);
                text(clip(f.first + " · " + f.second, cr2 - cl2 - 50, 0), cl2 + 32, y, T.ink2, 0);
                y -= 17;
            }
            // follow-up offers: each re-enters the same typed pipeline through the ask bar
            if (!ai.offers.empty())
            {
                S32 ox = cl2 + 18;
                const S32 oy = cb2 + 30;
                for (size_t i = 0; i < ai.offers.size() && i < 3; ++i)
                {
                    const auto& of = ai.offers[i];
                    const S32 ow = width(of.first, 0, true) + 28;
                    LLRect orc(ox, oy + 22, ox + ow, oy);
                    const std::string oid = "ai-offer-" + std::to_string(i);
                    roundRect(orc.mLeft, orc.mTop, orc.mRight, orc.mBottom, 11, m->focused(oid) ? T.surfaceHi : alpha(T.accent, .16f));
                    text(of.first, ox + ow / 2, oy + 6, T.accent, 0, true, LLFontGL::HCENTER);
                    m->hit(orc, [eng, q = of.second] { eng->post([eng, q] { eng->ask(q); }); }, oid);
                    ox += ow + 8;
                }
            }
            text(ai.v2 ? ("Typed operation " + ai.operation + " · " + ai.authority + " · no world changes") : std::string("Grounded answer · catalog facts via FVP · no world changes"), cl2 + 18, cb2 + 10, T.ink3, 0);
            if (!ai.model.empty() || ai.planSeconds > 0) text(fmt(ai.planSeconds, 1) + " s", cr2 - 18, cb2 + 10, T.ink3, 0, false, LLFontGL::RIGHT);
        }
        else if (!ai.stage.empty() && !expired)
        {
            struct Step { std::string label; int state; };  // 0 pending, 1 running, 2 done, 3 failed
            std::vector<Step> steps;
            const bool planned = ai.stage == "ready" || ai.stage == "executing" || ai.stage == "done" || !ai.route.empty() || (ai.stage == "refused" && !ai.plan.empty());
            const bool failed = ai.stage == "refused", cancelled = ai.stage == "cancelled";
            steps.push_back({ "Understand the request (" + (ai.model.empty() ? std::string("local model") : ai.model) + ")", planned || (ai.v2 && !ai.operation.empty()) ? 2 : (cancelled ? 3 : 1) });
            if (ai.v2 && !ai.operation.empty() && ai.route.empty())
            {
                steps.push_back({ "Typed operation " + ai.operation + " · intent " + ai.intent + " · authority " + ai.authority, failed ? 3 : 2 });
                for (size_t i = 0; i < ai.actions.size(); ++i)
                {
                    std::string label = ai.actions[i];
                    try
                    {
                        auto o = bj::parse(ai.actions[i]).as_object();
                        const std::string d = str(o, "do");
                        label = d == "native" ? "Open " + str(o, "label", str(o, "native")) : d == "style" ? "Style → " + str(o, "style") + " (presentation only)"
                              : d == "sun" ? "Sun → " + fmt(num(o.at("elevation_deg")), 0) + "° elevation" : d == "genesis" ? "Genesis 2.0 draft: " + str(o, "prompt")
                              : d == "refine" ? "Schedule refinement: " + str(o, "prompt") : d == "publish" ? "Open the owner's approval dialog"
                              : d == "camera" ? "Camera → " + str(o, "preset") : "Go to " + str(o, "label", d);
                    }
                    catch (...) {}
                    int st = ai.stage == "done" ? 2 : ai.stage == "executing" ? (i + 1 < ai.executing ? 2 : i + 1 == ai.executing ? 1 : 0) : failed ? 3 : 0;
                    steps.push_back({ label, st });
                }
            }
            else
            steps.push_back({ "Validate the typed plan against the spatial service", planned ? (failed && ai.route.empty() ? 3 : 2) : 0 });
            for (size_t i = 0; i < ai.routeLabels.size(); ++i)
            {
                int st = 0;
                if (ai.stage == "done") st = 2;
                else if (ai.stage == "executing") st = i + 1 < ai.executing ? 2 : i + 1 == ai.executing ? 1 : 0;
                else if (failed || cancelled) st = i + 1 < ai.executing ? 2 : i + 1 == ai.executing ? 3 : 0;
                steps.push_back({ "Navigate → " + ai.routeLabels[i] + "  (SPATIAL.NAVIGATE)", st });
            }
            int doneSteps = 0;
            for (auto& st : steps) doneSteps += st.state == 2;
            const S32 shown = (S32)std::min<size_t>(steps.size(), 7);
            const S32 cl2 = barL, cr2 = barR, cb2 = chipY + 22 + (c.domain == "engineering" && m->mode != Mode::Develop ? 56 : 0);
            const S32 msgLines = ai.message.empty() ? 0 : 2;
            const S32 ct2 = cb2 + 96 + shown * 19 + msgLines * 17 + (S32)std::min<size_t>(ai.missing.size(), 2) * 17;
            panel(cl2, ct2, cr2, cb2, 16.f, true);
            const LLColor4 sc = failed ? T.bad : cancelled ? T.warn : ai.stage == "done" ? T.live : T.accent;
            const std::string st = ai.stage == "planning" ? "PLANNING" : ai.stage == "executing" ? "RUNNING" : ai.stage == "done" ? "DONE" : ai.stage == "ready" ? "READY" : cancelled ? "CANCELLED" : "NOT POSSIBLE";
            roundRect(cl2 + 16, ct2 - 12, cl2 + 28 + width(st, 0, true), ct2 - 32, 9, alpha(sc, .18f));
            text(st, cl2 + 22, ct2 - 26, sc, 0, true);
            text(clip(ai.query, cr2 - cl2 - 260, 0, true), cl2 + 40 + width(st, 0, true), ct2 - 26, T.ink, 0, true);
            // Cancel / retry / dismiss.
            {
                std::vector<std::pair<std::string, std::function<void()>>> btn;
                if (ai.stage == "planning" || ai.stage == "executing") btn.push_back({ "Cancel", [eng] { eng->aiCancel = true; } });
                if (failed || cancelled || ai.stage == "done") btn.push_back({ "Retry", [eng] { eng->post([eng] { eng->ask(eng->lastAsk); }); } });
                if (terminal) btn.push_back({ "Dismiss", [] { finishedAt = -100; } });
                S32 bx = cr2 - 16;
                for (auto it = btn.rbegin(); it != btn.rend(); ++it)
                {
                    const S32 bw = width(it->first, 0, true) + 20;
                    LLRect br(bx - bw, ct2 - 10, bx, ct2 - 34);
                    const std::string id = "ai-" + it->first;
                    roundRect(br.mLeft, br.mTop, br.mRight, br.mBottom, 12, it->first == "Cancel" ? alpha(T.bad, .18f) : T.surfaceHi);
                    if (m->focused(id)) focusRing(br, 12);
                    text(it->first, bx - bw / 2, ct2 - 27, T.ink, 0, true, LLFontGL::HCENTER);
                    m->hit(br, it->second, id);
                    bx -= bw + 6;
                }
            }
            // Progress.
            const float frac = steps.empty() ? 0.f : (float)doneSteps / steps.size();
            roundRect(cl2 + 18, ct2 - 44, cr2 - 18, ct2 - 48, 2, T.hairline);
            if (frac > 0) roundRect(cl2 + 18, ct2 - 44, cl2 + 18 + (S32)((cr2 - cl2 - 36) * frac), ct2 - 48, 2, sc);
            S32 y = ct2 - 70;
            for (S32 i = 0; i < shown; ++i)
            {
                const auto& s2 = steps[i];
                const LLColor4 col = s2.state == 2 ? T.live : s2.state == 1 ? T.accent : s2.state == 3 ? T.bad : T.ink3;
                if (s2.state == 1 && !eng->reducedMotion)
                {
                    gGL.pushMatrix();
                    gGL.translatef((F32)cl2 + 26, (F32)y + 5, 0);
                    gl_washer_segment_2d(6, 4.f, (F32)(t * 5), (F32)(t * 5 + 4.4), 14, col, alpha(col, 0));
                    gGL.popMatrix();
                }
                else text(s2.state == 2 ? "✓" : s2.state == 3 ? "✕" : "○", cl2 + 21, y, col, 0, true);
                text(clip(s2.label, cr2 - cl2 - 70, 0), cl2 + 40, y, s2.state == 0 ? T.ink3 : T.ink2, 0, s2.state == 1);
                y -= 19;
            }
            y -= 4;
            if (!ai.message.empty()) y = wrapped(ai.message, cl2 + 18, y, cr2 - cl2 - 36, failed ? T.bad : T.ink2, 0, 2);
            for (size_t i = 0; i < ai.missing.size() && i < 2; ++i) { text(clip("Missing: " + ai.missing[i], cr2 - cl2 - 36, 0), cl2 + 18, y, T.warn, 0); y -= 17; }
            const std::string foot = !ai.v2 || ai.authority == "read" ? "Navigation only · no world changes · no approval needed"
                                   : ai.authority == "presentation" ? "Presentation only · geometry and facts unchanged"
                                   : ai.authority == "owner" ? "Owner authority · only your approval publishes"
                                   : ai.authority.find("draft") != std::string::npos ? "Draft only · nothing is published without your approval" : "No world changes";
            text(foot, cl2 + 18, cb2 + 10, T.ink3, 0);
            if (!ai.model.empty()) text(clip(ai.model + " · " + fmt(ai.planSeconds, 1) + " s", cr2 - cl2 - width(foot, 0) - 60, 0), cr2 - 18, cb2 + 10, T.ink3, 0, false, LLFontGL::RIGHT);
        }
    }

    // ================================================================ bottom status line (nonintrusive)
    {
        std::string left = c.sceneTitle.empty() ? "" : c.sceneTitle;
        if (fr) left += "  ·  Storm " + fr->units + (fr->units == "millimetre" ? " (engineering)" : "");
        text(clip(left, W / 2 - 420, 0), 22, 32, T.ink3, 0);
        std::string right = modeLabel(m->mode) + "  ·  ? " + L("shortcuts");
        if (!v->actionNote.empty() && m->mode == Mode::Create) right = v->actionNote;
        text(clip(right, W / 2 - 420, 0), W - 22, 32, T.ink3, 0, false, LLFontGL::RIGHT);
        if (!c.warnings.empty() && !compact) text(clip(c.warnings.front(), W / 2 - 420, 0), 22, 50, T.demo, 0);
    }

    // ================================================================ transition card
    if (!c.entity.empty() && c.transition == "semantic" && sinceSwitch < 2.2 && !settled)
    {
        std::string units;
        for (auto& r : c.reps) if (r.id == c.repId) units = r.units;
        const std::string l1 = "Entering " + c.label, l2 = c.repKind + " · frame " + c.frame + " · " + units + " · separate dataset";
        const S32 w = std::max(width(l1, 2, true), width(l2, 0)) + 60, l = (W - w) / 2, tt = H / 2 + 44;
        panel(l, tt, l + w, tt - 88, 18.f, true);
        text("SEMANTIC TRANSITION", W / 2, tt - 26, T.violet, 0, true, LLFontGL::HCENTER);
        text(l1, W / 2, tt - 54, T.ink, 2, true, LLFontGL::HCENTER);
        text(l2, W / 2, tt - 74, T.ink2, 0, false, LLFontGL::HCENTER);
    }
    else if (v->spatialError.size() && !v->spatialUp && v->spatialConfigured)
    {
        const std::string l1 = "Spatial service unreachable", l2 = v->spatialError + " · retrying every 2 s";
        if (v->reality.active) {}  // Ω-XXVI: a captured scene is local; the catalog notice would cover the representation dock
        else if (nativeImage || fr)
        {
            // Ω-XXII world-first: a world is on screen (native contexts render without the
            // spatial service), so the notice stays out of its centre, above the ask bar.
            const std::string n = "Catalog offline · native worlds still available · retrying";
            const S32 w = width(n, 0) + 40, l = (W - w) / 2;
            panel(l, 128, l + w, 100, 14.f, true);
            dot((F32)l + 16, 114.f, 3.5f, T.warn);
            text(n, l + 26, 109, T.ink2, 0);
        }
        else
        {
        const S32 w = std::max(width(l1, 2, true), width(l2, 0)) + 60, l = (W - w) / 2, tt = H / 2 + 34;
        panel(l, tt, l + w, tt - 70, 18.f, true);
        text(l1, W / 2, tt - 30, T.bad, 2, true, LLFontGL::HCENTER);
        text(clip(l2, w - 40, 0), W / 2, tt - 52, T.ink2, 0, false, LLFontGL::HCENTER);
        }
    }
    else if (!fr && !c.entity.empty())
    {
        text("Storm renderer starting…", W / 2, H / 2, T.ink2, 1, false, LLFontGL::HCENTER);
    }

    // ================================================================ Ω-XXII street level HUD + picked building
    if (v->walking && !v->walkNote.empty())
    {
        const S32 w = width(v->walkNote, 0) + 44, l = (W - w) / 2;
        panel(l, 176, l + w, 146, 15.f, true);
        dot((F32)l + 18, 161.f, 4.f, T.live);
        text(v->walkNote, l + 30, 156, T.ink, 0);
    }
    if (!v->geoPick.id.empty())
    {
        const S32 cw = 360, cx = W - 20 - cw, cy = H - 190, rows = (S32)v->geoPick.rows.size(), chh = 106 + rows * 20 + 44;
        panel(cx, cy, cx + cw, cy - chh, 14.f, true);
        text("MAPPED BUILDING", cx + 16, cy - 24, T.derived, 0, true);
        text(clip(v->geoPick.id, cw - 32, 0), cx + 16, cy - 44, T.ink2, 0);
        wrapped("Map geometry is evidence; values marked procedural are generated, not observed.", cx + 16, cy - 64, cw - 32, T.ink3, 0, 2);
        S32 y = cy - 104;
        for (auto& [k, val] : v->geoPick.rows)
        {
            text(k, cx + 16, y, T.ink3, 0);
            text(clip(val, cw - 170, 0), cx + 150, y, (val.find("procedural") != std::string::npos || val == "unknown" || val == "not supplied") ? T.demo : T.ink, 0);
            y -= 20;
        }
        auto button = [&](const std::string& label, S32 bx, const std::string& id, std::function<void()> f) {
            const S32 bw = width(label, 0, true) + 24;
            const LLRect rc(bx, y - 4, bx + bw, y - 30);
            roundRect(rc.mLeft, rc.mTop, rc.mRight, rc.mBottom, 13, T.accentSoft);
            if (m->focused(id)) focusRing(rc, 12);
            text(label, bx + 12, y - 21, T.ink, 0, true);
            m->hit(rc, f, id);
            return bx + bw + 8;
        };
        S32 bx = button(L("show.source"), cx + 16, "pick-source", [eng, id = v->geoPick.id] { eng->post([eng, id] { eng->ask("Show the source for building " + id); }); });
        button(L("refine.blender"), bx, "pick-refine", [eng, id = v->geoPick.id] { eng->post([eng, id] { eng->nearbyRefinement(0, 0, id); }); });
    }

    // ================================================================ Ω-XXVI photographic reality HUD
    if (v->reality.active && !m->hideUi)
    {
        const auto& R = v->reality;
        static const char* modes[] = { "auto", "photographic", "procedural", "engineering", "evidence" };
        const LLColor4 modeCol[] = { T.accent, T.authentic, T.violet, T.derived, T.demo };
        const bool readingAnalysis = hasAnalysisResult(v->ai) && dismissedAnalysis != v->ai.id;
        const bool earthView = R.planet && !R.contentShown;   // Ω-XXVII: above the district, the planet is the representation
        // scene card (top-left, under the wordmark)
        {
            std::string head = R.planet ? L("earth.title") : R.classification.captured && !R.classification.simulated ? L("reality.title") : L(R.classification.labelKey()), title = R.title, chips = R.chips;
            LLColor4 headCol = R.classification.substitute ? T.warn : R.classification.simulated || R.classification.mapped ? T.derived :
                R.classification.captured ? T.authentic : T.ink3;
            if (!R.fieldLegend.empty())
            {
                head = L("analysis.field");
                headCol = T.derived;
                chips = R.fieldLegend;
            }
            if (earthView)
            {
                auto km = [](double m) { std::ostringstream o; o.setf(std::ios::fixed); if (m >= 10000) { o.precision(0); o << m / 1000 << " km"; } else if (m >= 1000) { o.precision(1); o << m / 1000 << " km"; } else { o.precision(0); o << m << " m"; } return o.str(); };
                std::ostringstream ll; ll.setf(std::ios::fixed); ll.precision(3);
                ll << std::fabs(R.lat) << (R.lat >= 0 ? "°N" : "°S") << "  ·  " << std::fabs(R.lon) << (R.lon >= 0 ? "°E" : "°W");
                head = L("earth.title"); headCol = T.accent;
                title = R.planetLabel;
                chips = ll.str() + "  ·  " + km(std::max(R.aboveM, 0.0)) + " " + L("earth.above") + (R.flying ? "  ·  " + L("earth.flying") : "");
            }
            const S32 l = 24, t = H - 132;
            const S32 available = readingAnalysis ? std::max(200, W - 560) : W - 220;
            const S32 w = std::min(available, std::max({ width(title, 1, true), width(chips, 0), width(head, 0, true) }) + 40);
            panel(l, t, l + w, t - 78, 14.f, true);
            dot((F32)l + 20, (F32)t - 18, 3.5f, headCol);
            text(clip(head, w - 44, 0, true), l + 30, t - 23, headCol, 0, true);
            text(clip(title, w - 32, 1, true), l + 16, t - 47, T.ink, 1, true);
            text(clip(chips, w - 32, 0), l + 16, t - 67, T.ink3, 0);
            if (!R.fieldLegend.empty() && !earthView)
            {
                for (int i = 0; i < 64; ++i)
                {
                    float u = i / 63.f;
                    gl_rect_2d(l + 16 + i * (w - 32) / 64, t - 72,
                               l + 16 + (i + 1) * (w - 32) / 64, t - 76,
                               LLColor4(u, .18f + .45f * (1.f - std::abs(2.f * u - 1.f)), 1.f - u, 1.f));
                }
            }
        }
        if (R.planet && (!R.historyRevision.empty() || !R.streamStatus.empty())) {
            const S32 l = 24, t = H - 220, w = std::min(400, W - 244);
            panel(l, t, l+w, t-48, 12.f, true);
            std::string label = R.historyRevision.empty() ? L(R.streamStatus) :
                L("history.title") + " · " + R.historyRevision + " · " + L("history." + R.historyStatus);
            text(clip(label, w-32, 0), l+16, t-20, R.historyStatus == "unavailable" ? T.warn : T.ink2, 0);
            if (R.historyRevisions.size() > 1) {
                text(L("history.next"), l+16, t-39, T.accent, 0, true);
                const auto it = std::find(R.historyRevisions.begin(), R.historyRevisions.end(), R.historyRevision);
                const size_t next = it == R.historyRevisions.end() ? 0 : (size_t(it-R.historyRevisions.begin())+1)%R.historyRevisions.size();
                LLRect rc(l+8,t-24,l+w-8,t-46);
                if (m->focused("history-next")) focusRing(rc, 8);
                m->hit(rc, [eng, revision = R.historyRevisions[next]] { eng->post([eng, revision] { eng->realityHistory(revision); }); }, "history-next");
            }
        }
        // Ω-XXVII scale ladder (right edge): the journey's semantic stops; click to fly there
        if (R.planet)
        {
            static const char* stops[] = { "earth.planet", "earth.region", "earth.metro", "earth.neighborhood", "earth.street" };
            static const double stopH[] = { 12000000.0, 120000.0, 12000.0, 1200.0, 1.65 };
            const double la = std::log10(std::max(R.aboveM, 1.0));
            int cur = 4;
            for (int i = 0; i < 5; ++i) if (la >= std::log10(stopH[i]) - .5) { cur = i; break; }
            const S32 rx = W - 40, top = H / 2 + 120, step = 60;
            for (int i = 0; !readingAnalysis && i < 5; ++i)
            {
                const S32 y = top - i * step;
                if (i < 4) gl_rect_2d(rx - 1, y - 6, rx + 1, y - step + 6, alpha(T.ink3, .35f), true);
                const bool sel = i == cur;
                dot((F32)rx, (F32)y, sel ? 6.f : 4.f, sel ? T.accent : alpha(T.ink2, .7f));
                text(L(stops[i]), rx - 14, y - 5, sel ? T.ink : T.ink3, 0, sel, LLFontGL::RIGHT);
                const std::string id = std::string("scale-") + std::to_string(i);
                if (m->focused(id)) focusRing(LLRect(rx - 150, y + 12, rx + 12, y - 12), 10);
                m->hit(LLRect(rx - 150, y + 14, rx + 14, y - 14), [eng, i] { eng->post([eng, i] { eng->realityScaleStop(i); }); }, id);
            }
            if (!R.attribution.empty())
            {
                if (earthView) wrapped(R.attribution, 24, 128, W - 48, T.ink2, 0, 2);
                else wrapped(R.attribution, 28, H - 286, std::min(360, W / 3), T.ink2, 0, 6);
            }
        }
        // representation dock (bottom centre): the world stays the canvas
        if (!earthView)
        {
            S32 measuredSegment = compact ? 104 : 126;
            for (const auto* mode : modes) measuredSegment = std::max(measuredSegment, width(L(mode), 0, true) + 42);
            const S32 segW = std::min(measuredSegment, (W - 48) / 5), n = 5, totalW = segW * n, x0 = (W - totalW) / 2, y0 = 192, y1 = 156;
            panel(x0 - 6, y0 + 6, x0 + totalW + 6, y1 - 6, 21.f, true);
            for (int i = 0; i < n; ++i)
            {
                const S32 l = x0 + i * segW, r = l + segW;
                const bool sel = R.mode == modes[i];
                const std::string id = std::string("reality-") + modes[i];
                if (sel) roundRect(l + 2, y0 - 2, r - 2, y1 + 2, 16.f, alpha(modeCol[i], .2f));
                if (m->focused(id)) focusRing(LLRect(l + 2, y0 - 2, r - 2, y1 + 2), 15);
                dot((F32)l + 18, (F32)(y0 + y1) / 2, sel ? 4.5f : 3.f, sel ? modeCol[i] : alpha(modeCol[i], .55f));
                text(clip(L(modes[i]), segW - 36, 0, sel), l + 30, (y0 + y1) / 2 - 5, sel ? T.ink : T.ink2, 0, sel);
                m->hit(LLRect(l, y0, r, y1), [eng, mode = std::string(modes[i])] { eng->post([eng, mode] { eng->realityMode(mode); }); }, id);
            }
            std::string cap = R.classification.simulated && (R.mode == "engineering" || R.mode == "auto") ? L("mode.simulated") :
                R.classification.mapped && (R.mode == "auto" || R.mode == "engineering") ? L("scene.mapped") : L("mode." + R.mode);
            if (R.classification.captured && !R.classification.simulated && (R.mode == "photographic" || R.mode == "auto"))
                cap += "  ·  " + L(R.classification.substitute ? "scene.substitute" : "notrelit");
            text(clip(cap, W - 48, 0), W / 2, y1 - 28, T.ink2, 0, false, LLFontGL::HCENTER);
        }
        // walking hint
        if (!earthView && !R.walkNote.empty())
        {
            text(R.walkNote, W / 2, 106, R.walkNote == L("blocked") ? T.warn : T.ink3, 0, false, LLFontGL::HCENTER);
        }
        // inspector (right): what the user clicked, where it came from, how much to trust it
        if (R.pick.valid && !readingAnalysis && !earthView)
        {
            const auto& P = R.pick;
            const S32 cw = 380, cx = W - 20 - cw, cy = H - 92, rows = (S32)P.rows.size(), reps = (S32)P.reps.size();
            const S32 chh = 92 + rows * 21 + (reps ? 30 + reps * 19 : 0) + 16;
            panel(cx, cy, cx + cw, cy - chh, 14.f, true);
            text(L(P.cls == "mapped-building-preview" ? "building.result" : "inspector"), cx + 16, cy - 24, P.entity.empty() ? T.ink3 : T.authentic, 0, true);
            text(clip(P.label, cw - 32, 1, true), cx + 16, cy - 48, T.ink, 1, true);
            if (!P.cls.empty()) text(clip(P.cls, cw - 32, 0), cx + 16, cy - 68, T.ink3, 0);
            S32 y = cy - 94;
            for (auto& [k, val] : P.rows)
            {
                text(k, cx + 16, y, T.ink3, 0);
                const bool soft = val.find("proposal") != std::string::npos || val.find("提案") != std::string::npos || val.find("approx") != std::string::npos || val.find("inferred") != std::string::npos;
                text(clip(val, cw - 150, 0), cx + 134, y, soft ? T.demo : T.ink, 0);
                y -= 21;
            }
            if (reps)
            {
                y -= 6;
                text(L("alternatives"), cx + 16, y, T.ink3, 0, true);
                y -= 21;
                for (auto& [lab, st] : P.reps)
                {
                    dot((F32)cx + 21, (F32)y + 5, 3.f, st.find("shown") != std::string::npos ? T.live : T.ink3);
                    text(clip(lab, 210, 0), cx + 32, y, T.ink2, 0);
                    text(clip(st, cw - 260, 0), cx + 250, y, T.ink3, 0);
                    y -= 19;
                }
            }
        }
        // source photographs (ShowSourceImages): the evidence behind the captured surface
        if (!R.photos.empty())
        {
            m->loadPhotos(R.photos);
            if (!m->photoTex.empty())
            {
                const S32 tw = compact ? 180 : 220, n = (S32)m->photoTex.size(), gap = 10, total = n * tw + (n - 1) * gap;
                const S32 th = (S32)(tw * (double)m->photoSize[0].second / std::max(1, m->photoSize[0].first));
                const S32 l = (W - total) / 2, t2 = H - 70, b = t2 - 30 - th;
                panel(l - 14, t2, l + total + 14, b - 12, 14.f, true);
                text("SOURCE PHOTOGRAPHS · the evidence behind this surface", l, t2 - 20, T.authentic, 0, true);
                for (S32 i = 0; i < n; ++i)
                {
                    const S32 x = l + i * (tw + gap);
                    gGL.color4f(1, 1, 1, 1);
                    const float u1 = (float)m->photoSize[i].first / m->photoPot[i].first, v1 = (float)m->photoSize[i].second / m->photoPot[i].second;
                    gl_draw_scaled_image(x, b, tw, th, m->photoTex[i].second, LLColor4::white, LLRectf(0.f, v1, u1, 0.f));
                    text(m->photoTex[i].first, x + 6, b + 6, T.ink, 0);
                }
            }
        }
        // measurement
        if (R.measuring)
        {
            const S32 cw = 300, cx = 24, cy = 300;
            panel(cx, cy, cx + cw, cy - 92, 14.f, true);
            text(L("measure"), cx + 16, cy - 24, T.accent, 0, true);
            if (R.measurePoints < 2) text(R.measurePoints == 0 ? L("measure.first") : L("measure.second"), cx + 16, cy - 50, T.ink, 1);
            else text(fmt(R.measureDist, 3) + " " + (R.units.find("metre") != std::string::npos ? "m" : "units"), cx + 16, cy - 52, T.ink, 2, true);
            text(L("measure.note"), cx + 16, cy - 78, T.demo, 0);
        }
        if (m->diagnostics)
        {
            const S32 cw = 300, cx = 24, cy = H - 226;
            panel(cx, cy, cx + cw, cy - 176, 14.f, true);
            text("STORM SPLAT PASS", cx + 16, cy - 24, T.derived, 0, true);
            const std::pair<std::string, std::string> rows[] = {
                { "Presented", fmt(R.fps, 1) + " fps" }, { "Frame p95", fmt(R.p95, 1) + " ms" },
                { "Splats drawn", std::to_string(R.splatsDrawn) + " / " + std::to_string(R.splatsResident) }, { "Sort (CPU radix)", fmt(R.sortMs, 2) + " ms" },
                { "Last switch", fmt(R.switchMs, 0) + " ms" }, { "Stale-order frames", std::to_string(R.staleSort) }, { "Scene load", fmt(R.loadMs, 0) + " ms" } };
            S32 y = cy - 48;
            for (auto& [k, val] : rows) { text(k, cx + 16, y, T.ink3, 0); text(val, cx + 160, y, T.ink, 0); y -= 18; }
        }
    }

    // ================================================================ toasts
    {
        S32 y = 150;
        for (auto it = v->toasts.rbegin(); it != v->toasts.rend(); ++it)
        {
            const S32 w = std::min(width(it->first, 0) + 40, W - 80), l = (W - w) / 2;
            panel(l, y + 30, l + w, y, 15.f, true);
            text(clip(it->first, w - 30, 0), W / 2, y + 10, T.ink, 0, false, LLFontGL::HCENTER);
            y += 38;
        }
    }

    // ================================================================ Ω-XXII first-launch onboarding
    if (m->onboarding)
    {
        gl_rect_2d(0, H, W, 0, LLColor4(T.bg.mV[0], T.bg.mV[1], T.bg.mV[2], .62f), true);
        const S32 cw = llmin(W - 80, 1040), ch = 420, cx = (W - cw) / 2, cy = H / 2 + ch / 2;
        panel(cx, cy, cx + cw, cy - ch, 22.f, true);
        brandMark((F32)cx + 46, (F32)cy - 50, 1.3f, (float)t);
        text("Welcome to FINALVERSE", cx + 78, cy - 58, T.ink, 3, true);
        text("Intelligent worlds you can explore, create, analyse and simulate. Where would you like to begin?", cx + 40, cy - 96, T.ink2, 1);
        struct Tile { const char* title; const char* line; Icon ic; LLColor4 tint; std::function<void()> go; };
        auto finish = [this] {
            m->onboarding = false;
            std::error_code ec;
            fs::create_directories(fs::path(Impl::onboardingMarker()).parent_path(), ec);
            std::ofstream(Impl::onboardingMarker()) << "Ω-XXII onboarding completed\n";
        };
        const Tile tiles[] = {
            { "Explore Earth", "A scientifically placed planet, live from orbit to street", Icon::Compass, T.derived, [eng] { eng->post([eng] { eng->goAstronomical(false); }); } },
            { "Discover a world", "Lumina: a persistent fictional civilization with its own rules", Icon::Spark, T.violet, [eng] { eng->post([eng] { eng->genesisCreate("Create Lumina, a lantern-lit fictional city on a lake with an Archive, a Council and a Market; no tower may rise above the Archive."); }); } },
            { "Create a world", "Describe a place; Genesis builds it while you explore", Icon::Plus, T.accent, [this] { m->mode = Mode::Create; } },
            { "Open a scientific model", "Iron's crystal lattice and its X-ray diffraction", Icon::Cube, T.authentic, [eng] { eng->post([eng] { eng->goScientific("bcc-iron"); }); } },
            { "Open an engineering model", "A robot's bearing: CAD, ISO 281 life, evidence", Icon::Ruler, T.demo, [eng] { eng->post([eng] { eng->ask("Find the industrial robot and show me its bearing"); }); } },
        };
        const S32 n = 5, gap = 14, tw = (cw - 80 - gap * (n - 1)) / n, th = 200, ty = cy - 136;
        for (int i = 0; i < n; ++i)
        {
            const S32 l = cx + 40 + i * (tw + gap), r = l + tw;
            const LLRect rc(l, ty, r, ty - th);
            const std::string id = "onboard-" + std::to_string(i);
            roundRect(rc.mLeft, rc.mTop, rc.mRight, rc.mBottom, 16, alpha(tiles[i].tint, .10f));
            roundRect(rc.mLeft + 1, rc.mTop - 1, rc.mRight - 1, rc.mBottom + 1, 15, alpha(T.surface, .55f));
            if (m->focused(id)) focusRing(rc, 16);
            dot((F32)l + 34, (F32)ty - 38, 18, alpha(tiles[i].tint, .18f));
            icon(tiles[i].ic, (F32)l + 34, (F32)ty - 38, tiles[i].tint, 1.1f);
            text(tiles[i].title, l + 18, ty - 84, T.ink, 1, true);
            wrapped(tiles[i].line, l + 18, ty - 110, tw - 30, T.ink2, 0, 4);
            text("Start", l + 18, ty - th + 20, tiles[i].tint, 0, true);
            m->hit(rc, [go = tiles[i].go, finish] { finish(); go(); }, id);
        }
        const std::string skip = "Skip — just show me the world";
        const S32 sw = width(skip, 0) + 24;
        const LLRect sr(cx + cw - 40 - sw, cy - ch + 44, cx + cw - 40, cy - ch + 16);
        if (m->focused("onboard-skip")) focusRing(sr, 12);
        text(skip, sr.mLeft + 12, sr.mBottom + 9, T.ink3, 0);
        m->hit(sr, finish, "onboard-skip");
        text("Everything you see is labelled: observed, derived, designed, simulated or fictional.", cx + 40, cy - ch + 26, T.ink3, 0);
    }

    // ================================================================ shortcuts help
    if (m->showHelp)
    {
        static const char* rows[][2] = { { "1 – 4", "Explore · Create · Analyze · Develop" }, { "Ctrl+K", "Command palette (places, actions, AI)" }, { "/", "Ask FINALVERSE" }, { "F · V · Shift-drag", "Frame selection · presentation · pan" }, { "Tab / Shift+Tab", "Move focus" },
                                          { "Enter", "Activate focused item (twice on a place: enter it)" }, { "Alt+← / Alt+→  ·  Backspace", "Back / forward" },
                                          { "H", "Home" }, { "Arrows · drag · wheel", "Orbit and zoom (presentation only)" }, { "R  ·  O", "Reset camera · orbit" },
                                          { "G · W A S D · Q E", "Walk the street (collision, ground following)" }, { "P  ·  T", "Representation level · time of day" },
                                          { "I  ·  U", "Immersive layout · hide interface (cinematic)" },
                                          { "Y  ·  Shift+C", "Render engine (Auto · Storm · Eevee · Cycles) · same-camera comparison" },
                                          { "J  ·  F3", "Diagnostics (frame rate, refinement, streamed cells, lighting)" },
                                          { "Ctrl + / Ctrl −", "Text size" }, { "Esc", "Clear selection" } };
        const S32 w = 640, h = 60 + 17 * 22, l = (W - w) / 2, tt = (H + h) / 2;
        panel(l, tt, l + w, tt - h, 18.f, true);
        text("Keyboard", l + 24, tt - 32, T.ink, 1, true);
        S32 y = tt - 60;
        for (auto& r : rows) { text(r[0], l + 24, y, T.accent, 0, true); text(r[1], l + 230, y, T.ink2, 0); y -= 22; }
    }

    // ================================================================ Ω-XXV diagnostics (on request)
    if (m->diagnostics && eng && !m->hideUi)
    {
        static double lastDiag = -1;
        static std::vector<std::pair<std::string, std::string>> rows;
        if (t - lastDiag > .5)
        {
            lastDiag = t;
            rows.clear();
            auto readJson = [&](const char* name) -> bj::object {
                try { std::ifstream f(fs::path(eng->frames) / name); if (!f) return {}; std::stringstream ss; ss << f.rdbuf(); return bj::parse(ss.str()).as_object(); } catch (...) { return {}; }
            };
            auto num = [](const bj::object& o, const char* k) { auto* x = o.if_contains(k); return x && x->is_number() ? x->to_number<double>() : -1.0; };
            auto txt = [](const bj::object& o, const char* k) { auto* x = o.if_contains(k); return x && x->is_string() ? std::string(x->as_string()) : std::string(); };
            rows.push_back({ "Storm presented", fmt(m->fpsShown, 1) + " fps" });
            bj::object st = readJson("status.json");
            if (st.empty()) st = readJson("genesis-status.json");
            if (auto* pr = st.if_contains("presentation"); pr && pr->is_object())
            {
                const auto& po = pr->as_object();
                if (auto* y = po.if_contains("yielding_gpu"); y && y->is_bool() && y->as_bool()) rows.push_back({ "Presentation", "still view refined at 15 Hz (identical frames)" });
                if (!txt(po, "lighting_volume").empty()) rows.push_back({ "Lighting", txt(po, "lighting_volume") });
                else if (!txt(po, "baked_lighting").empty()) rows.push_back({ "Lighting", txt(po, "baked_lighting") });
            }
            for (const char* k : { "frame_ms_p50", "frame_ms_p95", "frame_ms_p99" }) if (num(st, k) >= 0) rows.push_back({ std::string("Storm ") + k, fmt(num(st, k), 1) + " ms" });
            const bj::object dir = readJson("director-status.json");
            if (!dir.empty()) rows.push_back({ "Render Director", txt(dir, "director_state") + (num(dir, "samples") > 0 ? " · " + fmt(num(dir, "samples"), 0) + " spp" : std::string()) });
            const bj::object cs = readJson("cells-status.json");
            if (!cs.empty())
            {
                size_t resident = 0;
                if (auto* r = cs.if_contains("resident"); r && r->is_array()) resident = r->as_array().size();
                rows.push_back({ "Streamed cells", std::to_string(resident) + " resident · " + fmt(num(cs, "overlay_triangles") / 1e6, 2) + " M triangles" });
                rows.push_back({ "Cell streaming", fmt(num(cs, "loading"), 0) + " loading · " + fmt(num(cs, "swaps"), 0) + " swaps · " + fmt(num(cs, "removed"), 0) + " evicted" });
            }
            const bj::object ss = readJson("streaming-state.json");
            if (auto* sx = ss.if_contains("stats"); sx && sx->is_object())
                rows.push_back({ "Genesis 4", fmt(num(sx->as_object(), "generated"), 0) + " generated · " + fmt(num(sx->as_object(), "predicted_requests"), 0) + " predictive" });
        }
        const S32 w = 470, h = 34 + 22 * (S32)rows.size(), l = 20, tt = 120 + h;
        panel(l, tt, l + w, tt - h, 14.f, true);
        text("Diagnostics", l + 16, tt - 24, T.ink, 0, true);
        S32 y = tt - 48;
        for (auto& r : rows) { text(r.first, l + 16, y, T.ink3, 0); text(r.second, l + 180, y, T.ink2, 0); y -= 22; }
    }

    // ================================================================ Ω-XIX draft banner + publish confirmation
    if (v->creation.previewActive && eng)
    {
        const std::string b = "DRAFT PREVIEW · " + v->creation.name + " · not published · demonstration";
        const S32 bw = width(b, 0, true) + 40, bl = (W - bw) / 2, bt = crumbY - 24;
        roundRect(bl, bt, bl + bw, bt - 26, 13, alpha(T.violet, .22f));
        text(b, W / 2, bt - 18, T.violet, 0, true, LLFontGL::HCENTER);
    }
    // Ω-XXI: a PreparePublication operation only opens the owner's approval dialog
    {
        static uint64_t seenPublish = 0;
        if (v->publishRequests != seenPublish)
        {
            seenPublish = v->publishRequests;
            if (!v->creation.draftId.empty() && !v->creation.published) m->confirmPublish = true;
            else if (v->genesis.active && v->genesis.phase == "complete") m->confirmGenesisPublish = true;
        }
    }
    if (m->confirmGenesisPublish && eng)
    {
        const auto& g = v->genesis;
        gl_rect_2d(0, H, W, 0, alpha(T.bg, .55f), true);
        const S32 w = 660, h = 350, l = (W - w) / 2, tt = (H + h) / 2;
        panel(l, tt, l + w, tt - h, 18.f, true);
        text("Publish this Genesis world?", l + 26, tt - 40, T.ink, 2, true);
        S32 y = tt - 70;
        const bool ok = g.phase == "complete";
        y = wrapped("'" + g.title + "' — " + (g.versions ? "pavilion v" + std::to_string(g.versions) + " validated by the Core FWD validator and Forge. " : std::string()) + "Approving it will:", l + 26, y, w - 52, T.ink2, 0, 2);
        static const char* what[] = { "Package the validated pavilion and the site plan immutably (digests + Forge receipt)",
                                      "Publish a new SpatialDB catalog edition with the campus entity (reality: designed)",
                                      "Create one MutSea world entity with your owner authority, pinned to that edition",
                                      "Record the change in MutSea's hash-chained WorldLine (verified after restart)" };
        for (auto* x : what) { text("•", l + 30, y, T.accent, 0, true); text(x, l + 46, y, T.ink2, 0); y -= 20; }
        y -= 6;
        y = wrapped("Designed content placed beside the Montréal dataset; not surveyed and not a real site. The AI generated it; only your approval publishes it.", l + 26, y, w - 52, T.ink3, 0, 2);
        const S32 by = tt - h + 34;
        LLRect cancel(l + w - 330, by + 14, l + w - 220, by - 14), okr(l + w - 210, by + 14, l + w - 26, by - 14);
        roundRect(cancel.mLeft, cancel.mTop, cancel.mRight, cancel.mBottom, 13, T.surfaceHi);
        text("Cancel", (cancel.mLeft + cancel.mRight) / 2, by - 5, T.ink, 0, true, LLFontGL::HCENTER);
        roundRect(okr.mLeft, okr.mTop, okr.mRight, okr.mBottom, 13, ok ? T.accent : alpha(T.surfaceHi, .5f));
        text("Approve & publish", (okr.mLeft + okr.mRight) / 2, by - 5, ok ? T.bg : T.ink3, 0, true, LLFontGL::HCENTER);
        m->hits.clear();
        m->hit(cancel, [this] { m->confirmGenesisPublish = false; }, "modal-cancel");
        if (ok) m->hit(okr, [this, eng] { m->confirmGenesisPublish = false; eng->post([eng] { eng->genesisPublishApproved(); }); }, "modal-approve");
        text("Enter approves · Esc cancels", l + 26, by - 5, T.ink3, 0);
    }
    if (m->confirmPublish && eng)
    {
        const auto& cr = v->creation;
        gl_rect_2d(0, H, W, 0, alpha(T.bg, .55f), true);
        const S32 w = 620, h = 330, l = (W - w) / 2, tt = (H + h) / 2;
        panel(l, tt, l + w, tt - h, 18.f, true);
        text("Publish to the live world?", l + 26, tt - 40, T.ink, 2, true);
        S32 y = tt - 70;
        if (!cr.valid)
            y = wrapped("Revision " + std::to_string(cr.revision) + " has validation problems (" + (cr.findings.empty() ? std::string("see the panel") : cr.findings.front()) + "). Fix or undo first; it cannot be published.", l + 26, y, w - 52, T.bad, 0, 3);
        else
            y = wrapped("'" + cr.name + "' (revision " + std::to_string(cr.revision) + ", " + std::to_string(cr.objects.size()) + " objects) passed validation. Approving it will:", l + 26, y, w - 52, T.ink2, 0, 2);
        static const char* what[] = { "Package the validated world definition immutably (Forge receipt checked)",
                                      "Publish a new SpatialDB catalog edition: the hall shows the lab; a new demonstration entity",
                                      "Create one MutSea world entity with your owner authority, pinned to that publication",
                                      "Record the change in MutSea's hash-chained WorldLine" };
        for (auto* x : what) { text("•", l + 30, y, T.accent, 0, true); text(x, l + 46, y, T.ink2, 0); y -= 20; }
        y -= 6;
        text("The AI proposed this draft; only your approval publishes it. Demonstration placement, not surveyed.", l + 26, y, T.ink3, 0);
        const S32 by = tt - h + 34;
        LLRect cancel(l + w - 330, by + 14, l + w - 220, by - 14), ok(l + w - 210, by + 14, l + w - 26, by - 14);
        roundRect(cancel.mLeft, cancel.mTop, cancel.mRight, cancel.mBottom, 13, T.surfaceHi);
        text("Cancel", (cancel.mLeft + cancel.mRight) / 2, by - 5, T.ink, 0, true, LLFontGL::HCENTER);
        roundRect(ok.mLeft, ok.mTop, ok.mRight, ok.mBottom, 13, cr.valid ? T.accent : alpha(T.surfaceHi, .5f));
        text("Approve & publish", (ok.mLeft + ok.mRight) / 2, by - 5, cr.valid ? T.bg : T.ink3, 0, true, LLFontGL::HCENTER);
        m->hits.clear();  // modal: only the dialog is clickable
        m->hit(cancel, [this] { m->confirmPublish = false; }, "modal-cancel");
        if (cr.valid) m->hit(ok, [this, eng] { m->confirmPublish = false; eng->post([eng] { eng->publishApproved(); }); }, "modal-approve");
        text("Enter approves · Esc cancels", l + 26, by - 5, T.ink3, 0);
    }

    // ================================================================ Ω-XIX command palette
    if (m->paletteOpen && eng)
    {
        auto lower = [](std::string x) { for (auto& ch : x) ch = (char)std::tolower((unsigned char)ch); return x; };
        const std::string q = lower(m->paletteQuery);
        auto match = [&](const std::string& label) { return q.empty() || lower(label).find(q) != std::string::npos; };
        std::vector<Impl::PaletteItem> items;
        // Places and entities: live search (scope-filtered by the spatial service) or what is here.
        if (q.size() >= 2 && v->searchQuery == m->paletteQuery)
            for (auto& f : v->found)
                items.push_back({ "Go to", f.label, kindTitle(f.kind) + " · " + f.domain, true, [eng, e = f.entity] { eng->post([eng, e] { eng->navigate(e); }); } });
        for (auto& ch : c.children)
            if (match(ch.label)) items.push_back({ "Here", (ch.kind == "building" ? "Enter " : "Open ") + ch.label, kindTitle(ch.kind) + (ch.demo ? " · demonstration" : ""), true,
                                                   [eng, e = ch.entity] { eng->post([eng, e] { eng->navigate(e); }); } });
        // Recent locations (navigation history, newest first).
        for (size_t i = v->history.size(); i-- > 0;)
            if (i < v->historyEntities.size() && !v->historyEntities[i].empty() && v->historyEntities[i] != c.entity && match(v->history[i]))
            {
                bool dup = false;
                for (auto& it : items) dup = dup || it.label == v->history[i];
                if (!dup && items.size() < 40) items.push_back({ "Recent", v->history[i], "history", true, [eng, e = v->historyEntities[i]] { eng->post([eng, e] { eng->navigate(e); }); } });
            }
        // Saved views.
        for (auto& sv : m->savedViews)
            if (match(sv.label)) items.push_back({ "Saved views", sv.label, sv.presentation, true, [eng, sv] { eng->post([eng, sv] { eng->navigate(sv.entity); eng->setPresentation(sv.presentation); }); } });
        // Representations of this entity (permission-aware: withheld ones are shown, disabled, with the reason).
        for (auto& r : c.reps)
            if (r.id != c.repId && match("open " + r.kind))
                items.push_back({ "Representations", "Open " + r.kind, r.authorized ? r.units : "requires engineering scope", r.authorized && !r.scene.empty(),
                                  [eng, e = c.entity, k = r.kind] { eng->post([eng, e, k] { eng->navigate(e, {}, true, k); }); } });
        // Actions and tools (context-aware).
        auto act = [&](const std::string& label, const std::string& detail, std::function<void()> f, bool enabled = true) {
            if (match(label)) items.push_back({ "Actions", label, detail, enabled, std::move(f) });
        };
        for (int i = 0; i < 4; ++i) act(std::string("Switch to ") + modeName((Mode)i), std::to_string(i + 1), [this, i] { m->mode = (Mode)i; });
        if (c.domain == "engineering")
        {
            static const std::pair<const char*, const char*> presets[] = { { "realistic", "Realistic" }, { "technical", "Technical" }, { "inspection", "Inspection" }, { "xray", "X-Ray" }, { "exploded", "Exploded" } };
            for (auto& p : presets) act(std::string("Presentation: ") + p.second, "display only", [eng, k = std::string(p.first)] { eng->post([eng, k] { eng->setPresentation(k); }); });
            act("Frame selection", "F", [eng] { eng->post([eng] { eng->frameSelected(); }); }, !v->selected.empty());
        }
        act("Reset camera", "R", [eng] { eng->post([eng] { eng->resetCamera(); }); });
        act("Toggle orbit", "O", [eng] { eng->post([eng] { eng->orbit = !eng->orbit; eng->camera(0, 0, 1.0); }); });
        act("Save this view", c.label, [this, v] { m->savedViews.push_back({ v->ctx.label + (v->presentation != "realistic" ? " · " + v->presentation : ""), v->ctx.entity, v->presentation }); });
        act("Go home (Montréal)", "H", [eng] { eng->post([eng] { eng->navigate(eng->startEntity); }); });
        act("Larger text", "Ctrl +", [] { gScale = llmin(gScale + 1, 2); });
        act("Keyboard shortcuts", "?", [this] { m->showHelp = true; });
        // Ω-XX universal contexts, styles and Genesis.
        auto uni = [&](const std::string& label, const std::string& detail, std::function<void()> f) {
            if (match(label)) items.push_back({ "Universe", label, detail, true, std::move(f) });
        };
        uni("Earth from space", "astronomical · ephemeris", [eng] { eng->post([eng] { eng->goAstronomical(false); }); });
        uni("Descend to Montréal", "astronomical → geographic", [eng] { eng->post([eng] { eng->goAstronomical(true); }); });
        uni("Material structure: crystal", "scientific · idealised BCC α-iron", [eng] { eng->post([eng] { eng->goScientific("bcc-iron"); }); });
        uni("Material structure: microstructure", "scientific · illustrative", [eng] { eng->post([eng] { eng->goScientific("microstructure"); }); });
        uni("Civilization relationships", "abstract · demonstration graph", [eng] { eng->post([eng] { eng->goGraph(); }); });
        uni("Return", "back through the journey", [eng] { eng->post([eng] { eng->returnBack(); }); });
        static const char* styles[] = { "cinematic", "engineering", "scientific", "architectural", "stylized", "fantasy", "scifi", "historical", "abstract", "educational" };
        for (auto* st : styles)
            if (match(std::string("Style: ") + st)) items.push_back({ "Styles", std::string("Style: ") + st, v->style == st ? "current · presentation only" : "presentation only", true,
                                                                       [eng, k = std::string(st)] { eng->post([eng, k] { eng->setStyle(k); }); } });
        if (!m->paletteQuery.empty())
            items.push_back({ "Genesis", "Create a world: " + m->paletteQuery, "generated while you explore · designed content", true,
                              [eng, qq = m->paletteQuery] { eng->post([eng, qq] { eng->genesisCreate(qq); }); } });
        // AI instruction (always offered for free text).
        if (!m->paletteQuery.empty())
            items.push_back({ "AI", "Ask FINALVERSE: " + m->paletteQuery, "typed plan · validated before anything runs", true, [eng, qq = m->paletteQuery] { eng->post([eng, qq] { eng->ask(qq); }); } });
        m->paletteItems = items;
        if (m->paletteSel >= (int)items.size()) m->paletteSel = std::max(0, (int)items.size() - 1);
        // Draw.
        const S32 pw = llclamp(W - 200, 520, 720), pl = (W - pw) / 2, ptop = H - 150;
        const S32 rows = (S32)std::min<size_t>(items.size(), 11);
        std::set<std::string> groups;
        for (S32 i = 0; i < rows; ++i) groups.insert(items[i].group);
        const S32 ph = 70 + rows * 30 + (S32)groups.size() * 22 + 30;
        gl_rect_2d(0, H, W, 0, alpha(T.bg, .45f), true);
        panel(pl, ptop, pl + pw, ptop - ph, 18.f, true);
        icon(Icon::Search, (F32)pl + 28, (F32)ptop - 33, T.accent, .9f);
        if (m->paletteQuery.empty()) text("Go to a place, run an action, or ask FINALVERSE…", pl + 50, ptop - 40, T.ink3, 1);
        else
        {
            const S32 tx = text(m->paletteQuery, pl + 50, ptop - 40, T.ink, 1);
            if (std::fmod(t, 1.0) < .55) gl_rect_2d(tx + 2, ptop - 22, tx + 4, ptop - 44, T.accent, true);
        }
        text("Ctrl K", pl + pw - 22, ptop - 38, T.ink3, 0, false, LLFontGL::RIGHT);
        gl_rect_2d(pl + 16, ptop - 58, pl + pw - 16, ptop - 59, T.hairline, true);
        S32 y = ptop - 66;
        std::string lastGroup;
        for (S32 i = 0; i < rows; ++i)
        {
            const auto& it = items[i];
            if (it.group != lastGroup) { y -= 6; text(it.group, pl + 22, y - 12, T.ink3, 0, true); y -= 22; lastGroup = it.group; }
            LLRect rc(pl + 10, y, pl + pw - 10, y - 28);
            if (i == m->paletteSel) roundRect(rc.mLeft, rc.mTop, rc.mRight, rc.mBottom, 10, it.enabled ? T.accentSoft : alpha(T.ink3, .12f));
            text(clip(it.label, pw - 260, 1, i == m->paletteSel), pl + 24, y - 20, it.enabled ? T.ink : T.ink3, 1, i == m->paletteSel);
            text(clip(it.detail, 210, 0), pl + pw - 24, y - 19, it.enabled ? T.ink3 : T.warn, 0, false, LLFontGL::RIGHT);
            if (it.enabled) m->hit(rc, [this, run = it.run] { m->closePalette(); run(); }, "pal-" + std::to_string(i));
            y -= 30;
        }
        if (items.empty()) text("No matches. Press Enter to ask FINALVERSE.", pl + 24, y - 20, T.ink3, 1);
        text("↑↓ select · Enter run · Esc close · results are filtered by your access", pl + 22, ptop - ph + 14, T.ink3, 0);
    }

    // ================================================================ Ω-XX overlays
    // Context-aware HUD (astronomical / scientific / abstract), the Genesis panel and the
    // journey line. The world stays dominant: compact glass cards at the edges.
    if (v)
    {
        const S32 cardL = 24, cardW = compact ? 300 : 360, cardTop = H - 132;
        auto chip = [&](const std::string& s2, S32 x, S32 y, const LLColor4& col) { const S32 w = width(s2, 0, true) + 16; roundRect(x, y, x + w, y - 20, 10, alpha(col, .18f)); text(s2, x + 8, y - 15, col, 0, true); return x + w + 6; };
        if (nativeCtx && v->nativeKind != "reality")
        {
            std::vector<std::pair<std::string, std::string>> rows;
            std::string title = v->nativeLabel, badge, kindLabel;
            LLColor4 badgeCol = T.accent;
            if (v->nativeKind == "astronomical")
            {
                kindLabel = "ASTRONOMICAL";
                const double sim = v->simEpoch + std::chrono::duration<double>(Clock::now() - v->nativeSince).count() * v->simScale;
                const time_t tt = (time_t)sim;
                char buf[64] = {};
                std::strftime(buf, sizeof buf, "%Y-%m-%d %H:%M UTC", std::gmtime(&tt));
                rows = { { "Body", "Earth · Moon · Sun (direction)" }, { "Sim time", std::string(buf) + (v->simScale > 0 ? "  ×" + fmt(v->simScale, 0) : "") },
                         { "Frame", fr && !fr->frameId.empty() ? fr->frameId : "geocentric-equatorial-of-date" }, { "Units", "kilometre" },
                         { "Ephemeris", "AA low-precision · checked vs JPL Horizons" }, { "Earth", "NASA Blue Marble (observed, ~20–40 km/px)" }, { "Clouds", "illustrative layer · not observed weather" }, { "Moon", "orbit computed · surface illustrative" } };
                badge = "OBSERVED + COMPUTED";
            }
            else if (v->nativeKind == "scientific")
            {
                kindLabel = "SCIENTIFIC";
                const bool crystal = v->nativeModel == "bcc-iron";
                rows = crystal ? std::vector<std::pair<std::string, std::string>>{ { "Material", "AISI 52100 bearing steel" }, { "Structure", "α-iron, body-centred cubic (Im-3m)" },
                                                                                  { "a", "2.8665 Å (reference value)" }, { "Nearest neighbour", "√3/2 · a = 2.4825 Å (highlighted)" },
                                                                                  { "Units", "ångström" }, { "Note", "hardened matrix is tetragonal martensite" } }
                               : std::vector<std::pair<std::string, std::string>>{ { "Material", "AISI 52100 bearing steel" }, { "Shows", "prior-austenite grains, lath bands, carbides" },
                                                                                  { "Units", "micrometre" }, { "This bearing", "grain size, hardness: unknown" } };
                badge = crystal ? "IDEALISED MODEL" : "ILLUSTRATIVE";
                badgeCol = T.warn;
            }
            else
            {
                kindLabel = "CIVILIZATION";
                const bool fictional = v->nativeLabel.find("(fictional)") != std::string::npos;
                rows = fictional ? std::vector<std::pair<std::string, std::string>>{ { "Nodes", "all fictional · institutions, buildings, rules" }, { "Edges", "authored by the request or Genesis" },
                                                                                     { "Emergent", "none yet · no simulation has run" }, { "Layout", "positions carry no meaning" } }
                                 : std::vector<std::pair<std::string, std::string>>{ { "Nodes", "observed · fictional (demonstration) · designed" }, { "Edges", "factual · demonstration · designed · hypothetical" },
                                                                                     { "Operator of the facility", "Port Robotics Cooperative (fictional)" }, { "Layout", "positions carry no meaning" } };
                badge = fictional ? "FICTIONAL" : "DEMONSTRATION";
                badgeCol = T.warn;
            }
            const S32 h = 92 + (S32)rows.size() * 22;
            panel(cardL, cardTop, cardL + cardW, cardTop - h, 16.f);
            text(kindLabel, cardL + 18, cardTop - 24, T.accent, 0, true);
            chip(badge, cardL + cardW - width(badge, 0, true) - 32, cardTop - 10, badgeCol);
            text(clip(title, cardW - 36, 2, true), cardL + 18, cardTop - 52, T.ink, 2, true);
            S32 y = cardTop - 80;
            for (auto& r : rows)
            {
                text(r.first, cardL + 18, y, T.ink3, 0);
                text(clip(r.second, cardW - 150, 0), cardL + 132, y, T.ink, 0);
                y -= 22;
            }
            // context actions
            std::vector<std::pair<std::string, std::function<void()>>> acts;
            if (v->nativeKind == "astronomical") { acts.push_back({ "Descend to Montréal", [eng] { eng->post([eng] { eng->goAstronomical(true); }); } });
                                                    acts.push_back({ "Enter Montréal", [eng] { eng->post([eng] { eng->navigate(eng->startEntity); }); } }); }
            else if (v->nativeKind == "scientific") { acts.push_back({ v->nativeModel == "bcc-iron" ? "Microstructure" : "Crystal", [eng, cr = v->nativeModel == "bcc-iron"] { eng->post([eng, cr] { eng->goScientific(cr ? "microstructure" : "bcc-iron"); }); } });
                                                       acts.push_back({ "Back to component", [eng] { eng->post([eng] { eng->returnBack(); }); } }); }
            else acts.push_back({ "Back", [eng] { eng->post([eng] { eng->returnBack(); }); } });
            S32 bx = cardL + 18;
            for (auto& a2 : acts)
            {
                const S32 bw = width(a2.first, 0, true) + 24;
                roundRect(bx, cardTop - h + 34, bx + bw, cardTop - h + 10, 12, T.accentSoft);
                text(a2.first, bx + bw / 2, cardTop - h + 17, T.ink, 0, true, LLFontGL::HCENTER);
                m->hit(LLRect(bx, cardTop - h + 34, bx + bw, cardTop - h + 10), a2.second, "xx-" + a2.first);
                bx += bw + 8;
            }
        }
        // Genesis 2.0 panel (top right): quality levels G0..G4 as a live timeline, the asset
        // version history and the next actions. Collapses to a chip once complete (click expands).
        if (v->genesis.active)
        {
            const auto& g = v->genesis;
            static double completeAt = -1;
            if (g.phase == "complete" && completeAt < 0) completeAt = t;
            if (g.phase != "complete") completeAt = -1;
            const bool collapsed = !m->genesisExpanded && m->mode != Mode::Create && ((completeAt >= 0 && t - completeAt > 10) || !v->nativeKind.empty() || (!v->ai.stage.empty() && v->ai.stage != "cancelled"));
            const S32 gR = W - 24;
            if (collapsed)
            {
                const std::string label = "GENESIS  ·  " + clip(g.title, 260, 0) + "  ·  " + (g.quality.empty() ? g.phase : g.quality + (g.phase == "complete" ? " ✓" : "")) +
                                          (g.versions ? "  ·  v" + std::to_string(g.versions) : "") + (g.pubStage == "published" ? "  ·  PUBLISHED" : "");
                const S32 cw = width(label, 0, true) + 32, cTop = H - 156;
                LLRect rc(gR - cw, cTop, gR, cTop - 30);
                roundRect(rc.mLeft, rc.mTop, rc.mRight, rc.mBottom, 15, alpha(T.surface, .92f));
                text(label, gR - cw + 16, cTop - 20, g.pubStage == "published" ? T.live : T.accent, 0, true);
                m->hit(rc, [this] { m->genesisExpanded = true; }, "genesis-chip");
            }
            else
            {
                const S32 gL = gR - (compact ? 330 : 400), gTop = H - 156;
                const S32 gH = 132 + 22 * 5 + 22 * 3 + 40;
                panel(gL, gTop, gR, gTop - gH, 16.f, true);
                text("GENESIS 2.0", gL + 18, gTop - 24, T.accent, 0, true);
                chip(g.reality == "hybrid" ? "HYBRID · DESIGNED" : g.reality == "fictional" ? "FICTIONAL" : "DESIGNED", gR - 150, gTop - 10, T.warn);
                text(clip(g.title.empty() ? "Understanding your request…" : g.title, gR - gL - 36, 2, true), gL + 18, gTop - 52, T.ink, 2, true);
                text(fmt(g.progress * 100, 0) + " %  ·  " + fmt(g.elapsed, 0) + " s", gR - 18, gTop - 78, T.ink3, 0, false, LLFontGL::RIGHT);
                text(g.phase.empty() ? "starting" : g.phase, gL + 18, gTop - 78, T.ink2, 0, true);
                S32 y = gTop - 106;
                static const char* ids[] = { "G0", "G1", "G2", "G3", "G4" };
                static const char* labels[] = { "Intent preview", "Structural world", "Functional world", "Artistic refinement", "High-quality refinement" };
                for (int i = 0; i < 5; ++i)
                {
                    std::string state = g.phase == "complete" ? "n/a" : "pending";
                    double secs = 0;
                    for (auto& st : g.stages) if (st.id == ids[i]) { state = st.state; secs = st.seconds; }
                    const LLColor4 col = state == "done" ? T.live : state == "running" ? T.accent : state == "failed" ? T.bad : state == "skipped" ? T.warn : T.ink3;
                    if (state == "running" && !eng->reducedMotion)
                    {
                        gGL.pushMatrix(); gGL.translatef((F32)gL + 24, (F32)y + 5, 0);
                        gl_washer_segment_2d(6, 4.f, (F32)(t * 5), (F32)(t * 5 + 4.4), 14, col, alpha(col, 0));
                        gGL.popMatrix();
                    }
                    else text(state == "done" ? "✓" : state == "failed" ? "✕" : state == "n/a" ? "–" : "○", gL + 19, y, col, 0, true);
                    text(std::string(ids[i]) + "  " + labels[i] + (state == "n/a" ? "  · not applicable" : ""), gL + 38, y, state == "pending" || state == "n/a" ? T.ink3 : T.ink, 0, state == "running");
                    if (state == "done" || state == "running") text(fmt(secs, 1) + " s", gR - 18, y, T.ink3, 0, false, LLFontGL::RIGHT);
                    y -= 22;
                }
                y -= 4;
                std::string l1;
                try
                {
                    auto sm = bj::parse(g.summary).as_object();
                    auto n = [&](const char* k) { return sm.contains(k) ? std::to_string((int)num(sm.at(k))) : std::string("0"); };
                    l1 = n("buildings") + " buildings · " + n("zones") + " zones · " + n("gardens") + " gardens · " + n("trees") + " trees";
                }
                catch (...) {}
                text(clip(l1, gR - gL - 36, 0), gL + 18, y, T.ink2, 0); y -= 20;
                text("frame p50 " + fmt(g.frameP50, 1) + " ms · p95 " + fmt(g.frameP95, 1) + " ms · " + fmt(g.triangles / 1000.0, 0) + "k tris · " + std::to_string(g.refused) + " refused", gL + 18, y, T.ink3, 0); y -= 20;
                const std::string vline = !g.pubMessage.empty() ? g.pubMessage : !g.refined.empty() ? g.refined : g.versionLabel;
                if (!vline.empty()) { text(clip(vline, gR - gL - 36, 0), gL + 18, y, g.pubStage == "refused" ? T.bad : T.live, 0); }
                // actions
                std::vector<std::pair<std::string, std::function<void()>>> acts;
                if (g.phase == "complete")
                {
                    if (g.reality != "fictional") acts.push_back({ "Refine pavilion", [eng] { eng->post([eng] { eng->ask("Make this pavilion more elegant, with curved glass walls, a timber roof structure, warm interior lighting, and a landscaped entrance."); }); } });
                    if (g.versions >= 2) acts.push_back({ "Roll back", [eng, n = g.versions - 1] { eng->post([eng, n] { eng->genesisRollback(n); }); } });
                    if (g.pubStage != "published" && g.pubStage != "publishing") acts.push_back({ "Publish…", [this] { m->confirmGenesisPublish = true; } });
                }
                acts.push_back({ "Hide", [this] { m->genesisExpanded = false; } });
                S32 bx = gL + 18;
                for (auto& a2 : acts)
                {
                    const S32 bw = width(a2.first, 0, true) + 22;
                    const std::string id = "genesis-" + a2.first;
                    roundRect(bx, gTop - gH + 34, bx + bw, gTop - gH + 10, 12, a2.first == "Publish…" ? alpha(T.accent, .9f) : T.accentSoft);
                    if (m->focused(id)) focusRing(LLRect(bx, gTop - gH + 34, bx + bw, gTop - gH + 10), 12);
                    text(a2.first, bx + bw / 2, gTop - gH + 17, a2.first == "Publish…" ? T.bg : T.ink, 0, true, LLFontGL::HCENTER);
                    m->hit(LLRect(bx, gTop - gH + 34, bx + bw, gTop - gH + 10), a2.second, id);
                    bx += bw + 8;
                }
            }
        }
        // Journey line (bottom left, above the ask bar)
        if (!v->journey.empty())
        {
            std::string line;
            const size_t from = v->journey.size() > 6 ? v->journey.size() - 6 : 0;
            for (size_t i = from; i < v->journey.size(); ++i) line += (line.empty() ? "" : "  ›  ") + v->journey[i];
            // under the breadcrumbs, clear of the suggestion chips and the ask bar
            text(clip("Journey  ›  " + line, W / 2, 0), 24, H - 108, alpha(T.ink3, .95f), 0);
        }
        if (!v->style.empty()) chip("STYLE · " + v->style, W / 2 + 140, H - 96, T.accent);
    }

    // Ω-XXIII cinematic screenshot mode (U): the world image is drawn again over every panel, so
    // the interface keeps running (focus, scripted evidence) while only the world is visible.
    if (m->hideUi && m->haveWorld && m->image.notNull())
    {
        gGL.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        gGL.color4f(1, 1, 1, 1);
        gl_draw_scaled_image(0, 0, W, H, m->image, LLColor4::white, m->worldUv);
        text("U · show interface", W - 24, 22, LLColor4(1, 1, 1, .28f), 0, false, LLFontGL::RIGHT);
    }
    // ---- scripted UI (same code paths as the controls; for reproducible evidence). Runs after
    // the frame built its hit and focus lists, exactly like real input between frames.
    while (m->scriptNext < m->script.size() && t >= m->script[m->scriptNext].first && eng)
    {
        std::string cmd = m->script[m->scriptNext++].second, arg;
        auto sp = cmd.find(' ');
        if (sp != std::string::npos) { arg = cmd.substr(sp + 1); cmd = cmd.substr(0, sp); }
        LL_INFOS("FinalverseShell") << "script t=" << fmt(t, 1) << " " << cmd << " " << arg << LL_ENDL;
        if (cmd == "mode") m->mode = (Mode)llclamp(std::atoi(arg.c_str()) - 1, 0, 3);
        else if (cmd == "go") eng->post([eng, arg] {
            bj::object out; std::string why;
            if (LLUUID::validate(arg)) { eng->navigate(arg); return; }
            if (eng->call("SPATIAL.DISCOVER", { { "query", arg }, { "limit", 1 } }, out, why) == FV_SPATIAL_OK && !out.at("entities").as_array().empty())
                eng->navigate(str(out.at("entities").as_array()[0].as_object(), "entity"));
        });
        else if (cmd == "goc") { auto c2 = arg.find(' '); eng->post([eng, a = arg.substr(c2 + 1), cap = arg.substr(0, c2)] {
            bj::object out; std::string why;
            if (eng->call("SPATIAL.DISCOVER", { { "query", a }, { "limit", 1 } }, out, why) == FV_SPATIAL_OK && !out.at("entities").as_array().empty())
                eng->navigate(str(out.at("entities").as_array()[0].as_object(), "entity"), cap);
        }); }
        else if (cmd == "select" && v) { for (auto& c : v->ctx.children) if (c.label.find(arg) != std::string::npos) { eng->post([eng, c] { eng->select(c.entity, c.label); }); break; } }
        else if (cmd == "ask") { getChild<LLLineEditor>("ask")->setText(arg); getChild<LLLineEditor>("ask")->onCommit(); }
        else if (cmd == "back") eng->post([eng] { eng->back(false); });
        else if (cmd == "forward") eng->post([eng] { eng->back(true); });
        else if (cmd == "home") eng->post([eng] { eng->navigate(eng->startEntity); });
        else if (cmd == "orbit") eng->post([eng] { eng->orbit = !eng->orbit; eng->camera(0, 0, 1.0); });
        else if (cmd == "zoom") eng->post([eng, z = std::atof(arg.c_str())] { eng->camera(0, 0, z); });
        else if (cmd == "preset") eng->post([eng, arg] { eng->setPresentation(arg); });
        else if (cmd == "palette") { if (arg == "open") m->openPalette(); else m->closePalette(); }
        else if (cmd == "palettetype") { for (llwchar ch : utf8str_to_wstring(arg)) handleUnicodeCharHere(ch); }
        else if (cmd == "palettekey") { handleKeyHere(arg == "DOWN" ? KEY_DOWN : arg == "UP" ? KEY_UP : arg == "ESC" ? KEY_ESCAPE : KEY_RETURN, MASK_NONE); }
        else if (cmd == "section") { if (!m->openSections.erase(arg)) m->openSections.insert(arg); }
        else if (cmd == "cancelai") eng->aiCancel = true;
        else if (cmd == "diagnostics") m->diagnostics = arg != "off";
        else if (cmd == "pick") { double px = 0, py = 0; std::sscanf(arg.c_str(), "%lf %lf", &px, &py); eng->post([eng, px, py] { eng->pick(px, py, 16.0 / 9.0); }); }
        else if (cmd == "create") eng->post([eng, arg] { eng->create(arg); });
        else if (cmd == "draftselect") eng->post([eng, arg] { eng->selectDraftObject(arg); });
        else if (cmd == "draftedit")
        {
            std::istringstream is(arg);
            std::string op, obj;
            is >> op >> obj;
            if (op == "move") { double dx = 0, dy = 0; is >> dx >> dy; eng->post([eng, obj, dx, dy] { eng->creationEdit("move", obj, bj::array{ dx, dy }); }); }
            else if (op == "rotate") { double d = 0; is >> d; eng->post([eng, obj, d] { eng->creationEdit("rotate", obj, d); }); }
            else if (op == "material") { std::string mm; is >> mm; eng->post([eng, obj, mm] { eng->creationEdit("material", obj, mm.empty() ? bj::value(nullptr) : bj::value(mm)); }); }
            else eng->post([eng, op, obj] { eng->creationEdit(op, obj, nullptr); });
        }
        else if (cmd == "undo") eng->post([eng] { eng->creationHistory(false); });
        else if (cmd == "redo") eng->post([eng] { eng->creationHistory(true); });
        else if (cmd == "publishdialog") m->confirmPublish = true;
        else if (cmd == "genesispublishdialog") m->confirmGenesisPublish = true;
        else if (cmd == "genesisapprove") { if (m->confirmGenesisPublish) { m->confirmGenesisPublish = false; eng->post([eng] { eng->genesisPublishApproved(); }); } }
        else if (cmd == "genesisexpand") m->genesisExpanded = arg != "off";
        else if (cmd == "rollback") eng->post([eng, n = std::atoi(arg.c_str())] { eng->genesisRollback(n); });
        else if (cmd == "approve") { if (m->confirmPublish) { m->confirmPublish = false; eng->post([eng] { eng->publishApproved(); }); } }
        else if (cmd == "window")
        {
            S32 ww = 0, hh = 0;
            std::istringstream(arg) >> ww >> hh;
            if (ww > 400 && hh > 300 && gViewerWindow && gViewerWindow->getWindow()) gViewerWindow->getWindow()->setSize(LLCoordScreen(ww, hh));
            LL_INFOS("FinalverseShell") << "UITEST window " << ww << "x" << hh << LL_ENDL;
        }
        else if (cmd == "frame") eng->post([eng] { eng->frameSelected(); });
        else if (cmd == "pan") eng->post([eng, arg] { double dx = 0, dy = 0; std::istringstream(arg) >> dx >> dy; eng->panView(dx, dy); });
        else if (cmd == "pitch") eng->post([eng, z = std::atof(arg.c_str())] { eng->camera(0, z, 1.0); });
        else if (cmd == "yaw") eng->post([eng, z = std::atof(arg.c_str())] { eng->camera(z, 0, 1.0); });
        else if (cmd == "scale") gScale = llclamp(std::atoi(arg.c_str()), 0, 2);
        else if (cmd == "help") m->showHelp = arg == "on";
        else if (cmd == "focus") m->focusIndex = std::atoi(arg.c_str());
        else if (cmd == "move" && v) { auto p = arg.find(' '); std::string name = arg.substr(0, p); double dx = 0, dy = 0; std::istringstream(arg.substr(p + 1)) >> dx >> dy;
            for (auto& r : v->residents) if (r.name == name) eng->post([eng, id = r.id, dx, dy] { eng->move(id, dx, dy); }); }
        // UI input test hooks: these go through the floater's own event handlers (hit-testing,
        // focus traversal, keyboard routing, the line editor), not through the engine.
        else if (cmd == "key")
        {
            static const std::map<std::string, std::pair<KEY, MASK>> keys{
                { "TAB", { KEY_TAB, MASK_NONE } }, { "SHIFTTAB", { KEY_TAB, MASK_SHIFT } }, { "RETURN", { KEY_RETURN, MASK_NONE } },
                { "ESC", { KEY_ESCAPE, MASK_NONE } }, { "BACKSPACE", { KEY_BACKSPACE, MASK_NONE } }, { "ALTLEFT", { KEY_LEFT, MASK_ALT } },
                { "ALTRIGHT", { KEY_RIGHT, MASK_ALT } }, { "SLASH", { '/', MASK_NONE } }, { "HELP", { '/', MASK_SHIFT } }, { "H", { 'H', MASK_NONE } },
                { "1", { '1', MASK_NONE } }, { "2", { '2', MASK_NONE } }, { "3", { '3', MASK_NONE } }, { "4", { '4', MASK_NONE } },
                { "CTRLPLUS", { '=', MASK_CONTROL } }, { "CTRLMINUS", { '-', MASK_CONTROL } }, { "LEFT", { KEY_LEFT, MASK_NONE } } };
            if (auto it = keys.find(arg); it != keys.end())
            {
                auto* ask = getChild<LLLineEditor>("ask");
                // Same route as LLViewerWindow: the keyboard-focus view first, then up its parents.
                LLView* target = dynamic_cast<LLView*>(gFocusMgr.getKeyboardFocus());
                if (!target || (target != this && !target->hasAncestor(this))) target = this;
                const bool handled = target->handleKey(it->second.first, it->second.second, false);
                LL_INFOS("FinalverseShell") << "UITEST key " << arg << " handled=" << handled << " focus=" << (m->focusIndex >= 0 && m->focusIndex < (int)m->focusOrder.size() ? m->focusOrder[m->focusIndex] : "-")
                                            << " ask_focused=" << ask->hasFocus() << " mode=" << modeName(m->mode) << LL_ENDL;
            }
        }
        else if (cmd == "click")
        {
            // click X% Y% of the window (origin bottom-left, as LLView coordinates)
            double fx = 0, fy = 0;
            std::istringstream(arg) >> fx >> fy;
            const S32 x = (S32)(fx * W / 100.0), y = (S32)(fy * H / 100.0);
            const bool down = handleMouseDown(x, y, MASK_NONE);
            handleMouseUp(x, y, MASK_NONE);
            LL_INFOS("FinalverseShell") << "UITEST click " << x << "," << y << " handled=" << down << " mode=" << modeName(m->mode) << LL_ENDL;
        }
        else if (cmd == "typeask")
        {
            auto* ask = getChild<LLLineEditor>("ask");
            for (llwchar ch : utf8str_to_wstring(arg)) ask->handleUnicodeCharHere(ch);
            LL_INFOS("FinalverseShell") << "UITEST typed " << arg.size() << " bytes ask_text=" << ask->getText() << LL_ENDL;
        }
        else if (cmd == "probe")
        {
            std::string order;
            for (auto& id : m->focusOrder) order += id + "|";
            LL_INFOS("FinalverseShell") << "UITEST probe focus_order=" << order << " focus=" << m->focusIndex << " context=" << (v ? v->ctx.label : "") << " selected=" << (v ? v->selectedLabel : "") << LL_ENDL;
        }
        else if (cmd == "layoutcheck")
        {
            // Inspect the actual hit rectangles after native fonts and window scale
            // have been applied. Scene picking targets are intentionally excluded.
            bj::array controls, violations;
            auto tracked = [](const std::string& id) {
                return id.rfind("mode-", 0) == 0 || id.rfind("thermal-", 0) == 0 ||
                    id.rfind("reality-", 0) == 0 || id == "quality" || id == "engine";
            };
            for (size_t i = 0; i < m->hits.size(); ++i)
            {
                const auto& a = m->hits[i];
                if (!tracked(a.id)) continue;
                controls.push_back(bj::object{{"id", a.id}, {"bounds", bj::array{a.rect.mLeft, a.rect.mBottom, a.rect.mRight, a.rect.mTop}}});
                if (a.rect.mLeft < 0 || a.rect.mBottom < 0 || a.rect.mRight > W || a.rect.mTop > H)
                    violations.emplace_back("outside: " + a.id);
                for (size_t j = i + 1; j < m->hits.size(); ++j)
                {
                    const auto& b = m->hits[j];
                    if (tracked(b.id) && std::max(a.rect.mLeft, b.rect.mLeft) < std::min(a.rect.mRight, b.rect.mRight) &&
                        std::max(a.rect.mBottom, b.rect.mBottom) < std::min(a.rect.mTop, b.rect.mTop))
                        violations.emplace_back("overlap: " + a.id + " / " + b.id);
                }
            }
            const bj::object report{{"schema", "finalverse.experiencelab-layout/1"}, {"width", W}, {"height", H},
                {"text_scale", gScale}, {"line_height", lineHeight(1)}, {"controls", controls}, {"violations", violations}};
            writePrivate(fs::path(eng->frames) / "experience-layout.json", bj::serialize(report));
            LL_INFOS("FinalverseShell") << "LAYOUT " << bj::serialize(report) << LL_ENDL;
        }
        else if (cmd == "perf")
        {
            const double span = std::max(1e-3, t - m->perfT0);
            if (arg != "reset")
                LL_INFOS("FinalverseShell") << "PERF " << arg << " seconds=" << fmt(span, 2) << " viewer_fps=" << fmt(m->perfDraws / span, 1)
                                            << " storm_presented_fps=" << fmt(m->perfPresented / span, 1) << " context=" << (v ? v->ctx.label : "")
                                            << " switch_ms=" << (fr ? fmt(fr->switchMs, 1) : std::string("-")) << " capture_ms=" << (fr ? fmt(fr->captureMs, 2) : std::string("-"))
                                            << " transport=" << (fr ? fr->transport : std::string("-")) << " frame=" << (fr ? std::to_string(fr->width) + "x" + std::to_string(fr->height) : std::string("-"))
                                            << " transport_ms_p50=" << pctl(std::vector<double>(m->transportMs.begin(), m->transportMs.end()), 50)
                                            << " transport_ms_p95=" << pctl(std::vector<double>(m->transportMs.begin(), m->transportMs.end()), 95)
                                            << " display_ms_p50=" << pctl(std::vector<double>(m->displayMs.begin(), m->displayMs.end()), 50)
                                            << " display_ms_p95=" << pctl(std::vector<double>(m->displayMs.begin(), m->displayMs.end()), 95)
                                            << " native_published=" << m->native.published() << " native_dropped=" << m->native.dropped() << LL_ENDL;
            m->displayMs.clear();
            m->transportMs.clear();
            m->perfDraws = m->perfPresented = 0;
            m->perfT0 = t;
        }
        else if (cmd == "native")
        {
            if (arg == "astro") eng->post([eng] { eng->goAstronomical(false); });
            else if (arg == "descend") eng->post([eng] { eng->goAstronomical(true); });
            else if (arg == "crystal") eng->post([eng] { eng->goScientific("bcc-iron"); });
            else if (arg == "micro") eng->post([eng] { eng->goScientific("microstructure"); });
            else if (arg == "graph") eng->post([eng] { eng->goGraph(); });
        }
        else if (cmd == "style") eng->post([eng, arg] { eng->setStyle(arg); });
        else if (cmd == "repr") eng->post([eng, arg] { eng->setRepresentation(arg == "mapped" ? "mapped" : "best"); });
        else if (cmd == "time") eng->post([eng, arg] { eng->setTimeOfDay(arg); });
        else if (cmd == "immersive") m->immersive = arg != "off";
        else if (cmd == "ui") m->hideUi = arg == "off";
        else if (cmd == "quality") eng->post([eng, arg] { eng->setQuality(arg); });
        else if (cmd == "engine") eng->post([eng, arg] { eng->setEngine(arg); });
        else if (cmd == "compare") eng->post([eng] { eng->requestComparison(); });
        else if (cmd == "walk") eng->post([eng, arg] { if ((arg == "on") != eng->walking) eng->walkToggle(); });
        // Ω-XXVI photographic reality
        else if (cmd == "reality") eng->post([eng, arg] { eng->goReality(arg); });
        else if (cmd == "rhistory") eng->post([eng, arg] { eng->realityHistory(arg); });
        else if (cmd == "rgoto") eng->post([eng, arg] { eng->realityGeographic(arg); });
        else if (cmd == "rmode") eng->post([eng, arg] { eng->realityMode(arg); });
        else if (cmd == "rmove") eng->post([eng, arg] { double f = 0, s2 = 0, u = 0; std::istringstream(arg) >> f >> s2 >> u; eng->realityMove(f, s2, u); });
        else if (cmd == "rlook") eng->post([eng, arg] { double y2 = 0, p2 = 0; std::istringstream(arg) >> y2 >> p2; eng->realityLook(y2, p2); });
        else if (cmd == "rfly") eng->post([eng, arg] { double x = 0, y = 0, z = 0, yw = 0, pt = 0, sec = 4; std::istringstream(arg) >> x >> y >> z >> yw >> pt >> sec; eng->realityFly(x, y, z, yw, pt, sec); });
        else if (cmd == "rscale") eng->post([eng, arg] { eng->realityScaleStop(std::atoi(arg.c_str())); });
        else if (cmd == "rpose") eng->post([eng, arg] { auto& r = eng->model.reality; std::istringstream(arg) >> r.eye[0] >> r.eye[1] >> r.eye[2] >> r.yaw >> r.pitch; eng->writeReality(); });
        else if (cmd == "rpick") eng->post([eng, arg] { double px = 0, py = 0; std::istringstream(arg) >> px >> py; eng->realityPick(px, py); });
        else if (cmd == "rmeasure") eng->post([eng, arg] { auto& r = eng->model.reality; r.measuring = arg != "off"; r.measurePoints = 0; r.measureDist = -1; });
        else if (cmd == "rclear") eng->post([eng] { eng->model.reality.pick = {}; eng->model.reality.photos.clear(); });
        else if (cmd == "rleave") eng->post([eng] { eng->leaveReality(); });
        else if (cmd == "walkstep") eng->post([eng, arg] { double f = 1, s2 = 0; std::istringstream(arg) >> f >> s2; eng->walkStep(f, s2); });
        else if (cmd == "walkturn") eng->post([eng, arg] { eng->walkTurn(std::atof(arg.c_str())); });
        else if (cmd == "clickat") { double fx = .5, fy = .5; std::istringstream(arg) >> fx >> fy; pickAt(S32(fx * getRect().getWidth()), S32(fy * getRect().getHeight())); }
        else if (cmd == "walkface") eng->post([eng] { if (!eng->pickedId.empty() && eng->walking) { const double dx = eng->pickedPos[0] - (eng->model.ctx.focus[0] + eng->pan[0]), dy = eng->pickedPos[1] - (eng->model.ctx.focus[1] + eng->pan[1]); eng->camYaw = std::atan2(-dx, dy); eng->walkTurn(0); } });
        else if (cmd == "pickrefine") eng->post([eng] { if (!eng->pickedId.empty()) eng->nearbyRefinement(0, 0, eng->pickedId); });
        else if (cmd == "onboarding") { if (arg == "show") m->onboarding = true; else m->onboarding = false; }
        else if (cmd == "genesis") eng->post([eng, arg] { eng->genesisCreate(arg); });
        // Ω-XXII: Blender landmark refinement and Art Director style direction (typed jobs)
        else if (cmd == "landmark") eng->post([eng, arg] { eng->genesisRefine(arg, "landmark"); });
        else if (cmd == "artstyle") eng->post([eng, arg] { std::string st; double el = 7, az = 250; std::istringstream(arg) >> st >> el >> az;
                                                          eng->genesisRefine("Art direction: " + st, "style:" + st + ":" + fmt(el, 1) + ":" + fmt(az, 1)); });
        else if (cmd == "return") eng->post([eng] { eng->returnBack(); });
        else if (cmd == "campus") eng->post([eng, arg] { double y = .75, p = -.2, d = 480, fx = 620, fy = -230; std::istringstream(arg) >> y >> p >> d >> fx >> fy;
                                                        eng->userCamera = true; eng->camYaw = y; eng->camPitch = p; eng->camDistance = d;
                                                        eng->pan[0] = fx - eng->model.ctx.focus[0]; eng->pan[1] = fy - eng->model.ctx.focus[1];
                                                        try { eng->writeContext(eng->model.ctx, eng->currentManifest, "geometric", {}); } catch (...) {} });
        else if (cmd == "mark") LL_INFOS("FinalverseShell") << "MARK " << arg << " context=" << (v ? v->ctx.label : "") << " rev=" << (v ? v->live.revision : 0) << LL_ENDL;
    }

    LLFloater::draw();  // the AI line editor
}

void llfinalverseShellMaybeOpen()
{
    static bool opened = false;
    const char* s = std::getenv("FINALVERSE_SHELL");
    if (!opened && s && std::string(s) == "1")
    {
        opened = true;
        LLFloaterReg::showInstance("finalverse_shell");
    }
}
