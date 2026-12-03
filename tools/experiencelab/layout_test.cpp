// Exercise the same measured layout and text flow used by the native Viewer.
#include "llfinalverseshelllayout.h"
#include "llfinalverserealityclassification.h"
#include <cassert>
#include <iostream>
using namespace finalverse::shell;
int main()
{
    using finalverse::reality::classify;
    assert(std::string(classify(false, true, {}).labelKey()) == "scene.mapped");
    assert(std::string(classify(false, false, {{"gaussian-splat", ""}}).labelKey()) == "scene.unverified");
    assert(std::string(classify(false, false, {{"gaussian-splat", "captured"}}).labelKey()) == "captured");
    assert(std::string(classify(false, true, {{"gaussian-splat", "captured (SUBSTITUTE, not Beijing)"}}).labelKey()) == "scene.substitute");
    assert(std::string(classify(false, false, {{"procedural-mesh", "simulated"}}).labelKey()) == "scene.simulated");
    assert(std::string(classify(true, false, {{"gaussian-splat", "captured"}}).labelKey()) == "scene.simulated");
    assert(std::string(classify(false, false, {{"procedural-mesh", "generated"}}).labelKey()) == "scene.unverified");
    auto mono = [](const std::string& s) { return int(textClusters(s).size() * 8); };
    for (const auto& text : {std::string("A verylongunbrokenidentifierwithnumbers1234567890 and several words."),
                            std::string("南锣鼓巷热分析：温度401.40 K，热流密度15902.7 W/m²。"),
                            std::string("Boundary conditions\nFixed temperature at both ends.\nVolumetric source."),
                            std::string("e\xcc\x81 + 👩‍🔬 + σ = 54.18 MPa")})
        for (int w : {32, 80, 160, 320})
            for (const auto& line : wrap(text, w, mono)) assert(mono(line) <= w);
    assert(textClusters("e\xcc\x81").size() == 1);
    assert(textClusters("👩‍🔬").size() == 1);
    assert(textClusters("南锣鼓巷").size() == 4);
    const std::string longEvidence(4096, 'x');
    auto lines = wrap(longEvidence, 320, mono);
    std::string recovered; for (const auto& line : lines) recovered += line;
    assert(recovered == longEvidence);
    // Width budgets model measured Latin/CJK labels at multiple font scales,
    // including reconnecting status and diagnostic detail. All groups keep a gap.
    for (int viewport : {900, 1024, 1280, 1440, 1920, 2560})
        for (int brandRight : {210, 250, 300})
            for (int segment : {44, 100})
            {
                if (segment == 100 && viewport < 1440) continue;
                const int modesRight = brandRight + 20 + 4 * segment;
                const int budget = headerTextBudget(viewport, modesRight);
                const int pillsLeft = viewport - 20 - (3 * budget + 42 + 46 + 46 + 20);
                assert(pillsLeft >= modesRight + 20);
            }
    int cases = 0;
    for (auto size : {std::pair{900,600}, {1024,768}, {1280,800}, {1440,900}, {1920,1080}, {2560,1440}})
        for (int lh : {16,20,24,28,32})
        {
            const auto l = analysisLayout(size.first, size.second, lh);
            assert(l.left >= 24 && l.right <= size.first - 24);
            assert(l.top <= size.second - 124 && l.bottom >= 216);
            assert(l.firstBaseline() < l.top - 52);
            assert(l.firstBaseline() - (l.linesPerPage() - 1) * lh >= l.bottom + 64);
            assert(l.linesPerPage() >= 1);
            ++cases;
        }
    std::cout << "PASS: " << cases << " measured panel layouts; UTF-8, mixed CJK, scientific symbols, long evidence and line breaks\n";
}
