#include "State.hpp"

#include <Geode/Geode.hpp>
#include <algorithm>
#include <fstream>

using namespace geode::prelude;

static std::filesystem::path pathFor(std::string const& key) {
    return Mod::get()->getSaveDir() / (key + ".eif");
}

void LevelData::clear() {
    macro.clear();
    safety.clear();
    presses.clear();
    analyzed = false;
}

void LevelData::rebuildIndex() {
    std::stable_sort(macro.begin(), macro.end(),
        [](InputEvent const& a, InputEvent const& b) { return a.tick < b.tick; });
    presses.clear();
    for (size_t i = 0; i < macro.size(); ++i) {
        if (macro[i].down) presses.push_back(i);
    }
}

int LevelData::matchingRelease(size_t idx) const {
    auto const& p = macro[idx];
    for (size_t j = idx + 1; j < macro.size(); ++j) {
        auto const& e = macro[j];
        if (e.button == p.button && e.p1 == p.p1) return e.down ? -1 : static_cast<int>(j);
    }
    return -1;
}

int LevelData::prevSameButtonTick(size_t idx) const {
    auto const& p = macro[idx];
    for (size_t j = idx; j-- > 0;) {
        auto const& e = macro[j];
        if (e.button == p.button && e.p1 == p.p1) return e.tick;
    }
    return -1;
}

int LevelData::nextSamePressTick(size_t idx) const {
    auto const& p = macro[idx];
    for (size_t j = idx + 1; j < macro.size(); ++j) {
        auto const& e = macro[j];
        if (e.down && e.button == p.button && e.p1 == p.p1) return e.tick;
    }
    return -1;
}

bool LevelData::save(std::string const& key) const {
    std::ofstream f(pathFor(key));
    if (!f) return false;
    f << "EIF1\n" << macro.size() << "\n";
    for (auto const& e : macro) {
        f << e.tick << ' ' << (e.down ? 1 : 0) << ' ' << e.button << ' ' << (e.p1 ? 1 : 0) << '\n';
    }
    f << (analyzed ? 1 : 0) << ' ' << safety.size() << '\n';
    for (auto const& row : safety) {
        for (auto v : row) f << static_cast<int>(v) << ' ';
        f << '\n';
    }
    return static_cast<bool>(f);
}

bool LevelData::load(std::string const& key) {
    clear();
    std::ifstream f(pathFor(key));
    if (!f) return false;

    std::string magic;
    f >> magic;
    if (magic != "EIF1") return false;

    size_t n = 0;
    f >> n;
    macro.resize(n);
    for (auto& e : macro) {
        int down = 0, p1 = 1;
        f >> e.tick >> down >> e.button >> p1;
        e.down = down != 0;
        e.p1 = p1 != 0;
    }

    int an = 0;
    size_t m = 0;
    f >> an >> m;
    safety.resize(m);
    for (auto& row : safety) {
        for (auto& v : row) {
            int x = -1;
            f >> x;
            v = static_cast<int8_t>(x);
        }
    }

    if (!f) {
        clear();
        return false;
    }
    analyzed = an != 0 && safety.size() == macro.size();
    rebuildIndex();
    return true;
}
