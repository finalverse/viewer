// Copyright 2026 Finalverse contributors. SPDX-License-Identifier: LGPL-2.1-only
#pragma once
#include <algorithm>
#include <string>
#include <vector>

namespace finalverse::shell
{
// Byte boundaries always preserve UTF-8 code points. Common combining sequences and
// joined emoji stay together; full UAX #29 and bidirectional shaping remain font work.
inline std::vector<std::string> textClusters(const std::string& text)
{
    std::vector<std::string> out;
    bool join = false;
    for (size_t i = 0; i < text.size();)
    {
        const size_t start = i;
        unsigned char c = text[i++];
        unsigned cp = c;
        size_t n = c < 0x80 ? 0 : c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;
        if (n) cp &= (1u << (6 - n)) - 1;
        while (n-- && i < text.size() && (static_cast<unsigned char>(text[i]) & 0xC0) == 0x80)
            cp = (cp << 6) | (static_cast<unsigned char>(text[i++]) & 0x3F);
        const bool combining = (cp >= 0x300 && cp <= 0x36F) || (cp >= 0x1AB0 && cp <= 0x1AFF) ||
            (cp >= 0x1DC0 && cp <= 0x1DFF) || (cp >= 0xFE00 && cp <= 0xFE0F) ||
            (cp >= 0x1F3FB && cp <= 0x1F3FF) || cp == 0x200D;
        if (!out.empty() && (join || combining)) out.back() += text.substr(start, i - start);
        else out.push_back(text.substr(start, i - start));
        join = cp == 0x200D;
    }
    return out;
}

template<class Measure>
std::vector<std::string> wrap(const std::string& text, int available, Measure measure)
{
    std::vector<std::string> lines;
    std::string line;
    const auto clusters = textClusters(text);
    for (const auto& c : clusters)
    {
        if (c == "\n") { lines.push_back(line); line.clear(); continue; }
        if (!line.empty() && measure(line + c) > available)
        {
            // Preserve words when a reasonable break exists. Long identifiers and CJK
            // fall back to cluster boundaries, rather than escaping the panel.
            const auto space = line.find_last_of(" \t");
            if (space != std::string::npos && space > line.size() / 3 && measure(line.substr(space + 1) + c) <= available)
            {
                lines.push_back(line.substr(0, space));
                line = line.substr(space + 1);
            }
            else { lines.push_back(line); line.clear(); }
        }
        if (!(line.empty() && (c == " " || c == "\t"))) line += c;
    }
    if (!line.empty() || lines.empty()) lines.push_back(line);
    return lines;
}

// Three right-aligned pills reserve their padding and inter-group gaps before
// sharing the remaining text space; larger fonts therefore cannot invade navigation.
inline int headerTextBudget(int width, int modesRight)
{
    return std::max(0, (width - modesRight - 20 - 20 - 20 - 42 - 46 - 46) / 3);
}

struct AnalysisLayout
{
    int left, top, right, bottom, lineHeight;
    int firstBaseline() const { return top - 76; }
    int linesPerPage() const { return std::max(1, (firstBaseline() - bottom - 64) / lineHeight + 1); }
};
inline AnalysisLayout analysisLayout(int width, int height, int lineHeight)
{
    const int right = width - 24, top = height - 124;
    // Representation dock ends at y=198; keep a full 16-point gap. The panel
    // never displaces the ask bar, dock, breadcrumbs or window navigation.
    const int bottom = std::max(216, top - 380);
    return {std::max(24, right - 480), top, right, bottom, std::max(1, lineHeight)};
}
} // namespace finalverse::shell
