// Early Input Fix
// ----------------
// 1) Modo GRABAR: pasas el nivel una vez y se guarda tu run como "macro de referencia".
// 2) ANALIZAR (pre-bot): el mod reproduce ese macro en modo practica y, para cada click,
//    prueba hacerlo 1..16 ticks antes. Anota en cuales moris y en cuales no.
// 3) Modo CORREGIR: si clickeas temprano (dentro del tope 2/4/8/16) y ese adelanto
//    estaba marcado como mortal, el click se retrasa al primer tick donde sobrevivis.

#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include <algorithm>

#include "State.hpp"

using namespace geode::prelude;

static GlobalState g;

// ---------------------------------------------------------------- utilidades

static int currentTick(GJBaseGameLayer* l) {
    return l->m_gameState.m_currentProgress;
}

static bool isPlayLayer(GJBaseGameLayer* l) {
    auto pl = PlayLayer::get();
    return pl && static_cast<GJBaseGameLayer*>(pl) == l;
}

static int maxCorrection() {
    auto s = Mod::get()->getSettingValue<std::string>("max-correction");
    return std::clamp(std::atoi(s.c_str()), 1, MAX_OFFSET);
}

static void notify(std::string const& msg, NotificationIcon icon = NotificationIcon::Info) {
    Notification::create(msg, icon)->show();
}

static std::string makeKey(GJGameLevel* level) {
    int id = level->m_levelID.value();
    if (id > 0) return fmt::format("online_{}", id);
    return fmt::format("local_{}", level->m_M_ID);
}

static void injectRaw(GJBaseGameLayer* l, bool down, int button, bool p1) {
    g.bypass = true;
    l->handleButton(down, button, p1);
    g.bypass = false;
}

static void enqueue(InputEvent e) {
    auto it = std::upper_bound(g.queue.begin(), g.queue.end(), e,
        [](InputEvent const& a, InputEvent const& b) { return a.tick < b.tick; });
    g.queue.insert(it, e);
}

// ---------------------------------------------------------------- correccion en vivo

// Devuelve el tick en el que hay que mandar un press que el jugador hizo en `now`.
// Si no hace falta corregir, devuelve `now`.
static int correctedTick(int now, int button, bool p1) {
    auto const& d = g.data;
    if (!d.analyzed) return now;
    int K = maxCorrection();

    int prevTick = -1;
    int nextIdx = -1;
    for (size_t idx : d.presses) {
        auto const& e = d.macro[idx];
        if (e.button != button || e.p1 != p1) continue;
        if (e.tick <= now) {
            prevTick = e.tick;
        } else {
            nextIdx = static_cast<int>(idx);
            break;
        }
    }
    if (nextIdx < 0) return now;

    int r = d.macro[nextIdx].tick;
    int dist = r - now;
    if (dist > K) return now;
    // Si este click esta mas cerca de un click de referencia que ya paso,
    // el jugador probablemente va justo o tarde para ese: no tocamos nada.
    if (prevTick >= 0 && (now - prevTick) <= dist) return now;

    auto const& row = d.safety[nextIdx];
    if (row[dist] != 0) return now; // seguro o sin datos: se deja como esta

    for (int t = now + 1; t <= r; ++t) {
        int off = r - t;
        if (off == 0 || row[off] == 1) return t;
    }
    return r;
}

static void flushQueue(GJBaseGameLayer* l, int now) {
    while (!g.queue.empty() && g.queue.front().tick <= now) {
        auto e = g.queue.front();
        g.queue.erase(g.queue.begin());
        if (e.down) g.pending[{e.button, e.p1}].active = false;
        injectRaw(l, e.down, e.button, e.p1);
    }
}

// ---------------------------------------------------------------- analisis (pre-bot)

static void finishAnalysis(bool ok, std::string const& msg) {
    g.analysis.active = false;
    g.analysis.testing = false;
    if (ok) {
        g.data.analyzed = true;
        g.data.save(g.levelKey);
    }
    notify(msg, ok ? NotificationIcon::Success : NotificationIcon::Error);
}

static void buildEvents(int offset) {
    auto& a = g.analysis;
    a.events = g.data.macro;
    if (offset > 0) {
        size_t idx = g.data.presses[a.pressPos];
        a.events[idx].tick -= offset;
        int rel = g.data.matchingRelease(idx);
        if (rel >= 0) a.events[rel].tick -= offset; // se corre el click entero (press + release)
        std::stable_sort(a.events.begin(), a.events.end(),
            [](InputEvent const& x, InputEvent const& y) { return x.tick < y.tick; });
    }
}

static void loadCheckpoint(PlayLayer* pl) {
    auto& a = g.analysis;
    a.died = false;
    a.completed = false;
    pl->resetLevel(); // en practica carga el ultimo checkpoint (el nuestro)
    a.cursor = a.cpCursor;

    // Reponer los botones que estaban apretados en el checkpoint.
    std::map<std::pair<int, bool>, bool> held;
    for (size_t i = 0; i < a.cpCursor && i < a.events.size(); ++i) {
        held[{a.events[i].button, a.events[i].p1}] = a.events[i].down;
    }
    for (auto const& [key, down] : held) {
        injectRaw(pl, false, key.first, key.second);
        if (down) injectRaw(pl, true, key.first, key.second);
    }
}

static bool offsetTestable(size_t idx, int offset) {
    int r = g.data.macro[idx].tick;
    int t = r - offset;
    return t > g.analysis.cpTick && t > g.data.prevSameButtonTick(idx) && t >= 0;
}

static void beginPress(PlayLayer* pl);

static void finishPress(PlayLayer* pl) {
    auto& a = g.analysis;
    a.pressPos++;
    a.testing = false;
    a.offset = 0;
    buildEvents(0);
    loadCheckpoint(pl);

    if (a.pressPos >= g.data.presses.size()) {
        finishAnalysis(true, fmt::format("Analisis listo: {} clicks", g.data.presses.size()));
        return;
    }
    if (a.pressPos % 10 == 0) {
        notify(fmt::format("Analizando... {}/{}", a.pressPos, g.data.presses.size()));
    }
    int nextR = g.data.macro[g.data.presses[a.pressPos]].tick;
    // Si el siguiente click esta cerca, reutilizamos el mismo checkpoint.
    if (nextR - a.cpTick <= 300) beginPress(pl);
}

static void nextOffset(PlayLayer* pl) {
    auto& a = g.analysis;
    size_t idx = g.data.presses[a.pressPos];
    auto& row = g.data.safety[idx];

    a.offset++;
    while (a.offset <= MAX_OFFSET && !offsetTestable(idx, a.offset)) {
        row[a.offset] = -1;
        a.offset++;
    }
    if (a.offset > MAX_OFFSET) {
        finishPress(pl);
        return;
    }

    int r = g.data.macro[idx].tick;
    int window = static_cast<int>(Mod::get()->getSettingValue<int64_t>("test-window"));
    int end = r + window;
    int nextPress = g.data.nextSamePressTick(idx);
    if (nextPress > r) end = std::min(end, nextPress);
    a.testEnd = std::max(end, r + 1);

    buildEvents(a.offset);
    loadCheckpoint(pl);
}

static void beginPress(PlayLayer* pl) {
    auto& a = g.analysis;
    a.testing = true;
    a.offset = 0;
    nextOffset(pl);
}

// Se llama antes de cada update de fisica mientras el analisis esta activo.
static void analysisStep(PlayLayer* pl) {
    auto& a = g.analysis;
    int now = currentTick(pl);

    if (!a.testing) {
        if (a.died) {
            finishAnalysis(false, "El macro murio al reproducirse (desync de practica?). Analisis cancelado.");
            return;
        }
        if (a.completed || a.pressPos >= g.data.presses.size()) {
            finishAnalysis(true, fmt::format("Analisis listo: {} clicks", g.data.presses.size()));
            return;
        }
        int r = g.data.macro[g.data.presses[a.pressPos]].tick;
        if (now >= r - MAX_OFFSET - 6) {
            pl->markCheckpoint();
            a.cpTick = now;
            a.cpCursor = a.cursor;
            a.hasCheckpoint = true;
            beginPress(pl);
        }
        return;
    }

    size_t idx = g.data.presses[a.pressPos];
    auto& row = g.data.safety[idx];
    if (a.died) {
        row[a.offset] = 0;
        nextOffset(pl);
    } else if (a.completed || now >= a.testEnd) {
        row[a.offset] = 1;
        nextOffset(pl);
    }
}

static void analysisInject(GJBaseGameLayer* l, int now) {
    auto& a = g.analysis;
    while (a.cursor < a.events.size() && a.events[a.cursor].tick <= now) {
        auto const& e = a.events[a.cursor];
        if (a.testing && e.tick >= a.testEnd) break; // no pasar del final de la prueba
        injectRaw(l, e.down, e.button, e.p1);
        a.cursor++;
    }
}

static void startAnalysis(PlayLayer* pl) {
    auto& d = g.data;
    if (d.macro.empty() || d.presses.empty()) {
        notify("Primero grabá una run completa del nivel (modo Grabar).", NotificationIcon::Error);
        return;
    }
    SafetyRow blank;
    blank.fill(-1);
    blank[0] = 1;
    d.safety.assign(d.macro.size(), blank);
    d.analyzed = false;

    g.resetRuntime();
    g.analysis = {};
    g.analysis.active = true;
    g.analysis.events = d.macro;

    if (!pl->m_isPracticeMode) pl->togglePracticeMode(true);
    pl->resetLevelFromStart();
    g.analysis.cursor = 0;
    notify(fmt::format("Pre-bot iniciado: {} clicks a probar", d.presses.size()));
}

// ---------------------------------------------------------------- hooks

class $modify(EIFBaseLayer, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool p1) {
        if (g.bypass || !isPlayLayer(this)) {
            GJBaseGameLayer::handleButton(down, button, p1);
            return;
        }
        if (g.analysis.active) return; // durante el pre-bot se ignoran tus inputs

        int now = currentTick(this);

        if (g.mode == Mode::Record) {
            g.recording.push_back({now, down, button, p1});
        } else if (g.mode == Mode::Correct) {
            auto& pend = g.pending[{button, p1}];
            if (down) {
                int fire = correctedTick(now, button, p1);
                if (fire > now) {
                    pend = {true, fire, now};
                    enqueue({fire, true, button, p1});
                    return;
                }
            } else if (pend.active) {
                // Soltaste antes de que saliera el click retrasado:
                // se suelta despues manteniendo la duracion de tu click.
                int hold = std::max(1, now - pend.userTick);
                enqueue({pend.fireTick + hold, false, button, p1});
                pend.active = false;
                return;
            }
        }
        GJBaseGameLayer::handleButton(down, button, p1);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        if (isPlayLayer(this)) {
            int now = currentTick(this);
            if (g.analysis.active) analysisInject(this, now);
            else flushQueue(this, now);
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }

    void update(float dt) {
        if (!g.analysis.active || !isPlayLayer(this)) {
            GJBaseGameLayer::update(dt);
            return;
        }
        auto pl = static_cast<PlayLayer*>(static_cast<GJBaseGameLayer*>(this));
        int speed = static_cast<int>(Mod::get()->getSettingValue<int64_t>("analysis-speed"));
        for (int i = 0; i < speed; ++i) {
            analysisStep(pl);
            GJBaseGameLayer::update(dt);
            if (!g.analysis.active) break;
        }
    }
};

class $modify(EIFPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        g.analysis = {};
        g.resetRuntime();
        g.recording.clear();
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        g.levelKey = makeKey(level);
        g.data.load(g.levelKey);
        return true;
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        g.resetRuntime();
        if (g.mode == Mode::Record && !g.analysis.active) {
            // Respawn: se borran los inputs que quedaron "en el futuro".
            int now = currentTick(this);
            auto& m = g.recording;
            m.erase(std::remove_if(m.begin(), m.end(),
                        [&](InputEvent const& e) { return now == 0 || e.tick > now; }),
                m.end());
        }
    }

    void destroyPlayer(PlayerObject* player, GameObject* obj) {
        if (g.analysis.active && obj != m_anticheatSpike) {
            auto& a = g.analysis;
            // Una muerte despues del final de la prueba no cuenta.
            if (!a.testing || currentTick(this) < a.testEnd) a.died = true;
            return; // no matamos al jugador: el mod resetea al checkpoint
        }
        PlayLayer::destroyPlayer(player, obj);
    }

    void levelComplete() {
        if (g.analysis.active) {
            g.analysis.completed = true;
            return;
        }
        if (g.mode == Mode::Record && !g.recording.empty()) {
            g.data.macro = g.recording;
            g.data.safety.clear();
            g.data.analyzed = false;
            g.data.rebuildIndex();
            if (g.data.save(g.levelKey)) {
                notify(fmt::format("Run guardada: {} clicks. Ahora toca Analizar.", g.data.presses.size()),
                    NotificationIcon::Success);
            }
        }
        PlayLayer::levelComplete();
    }

    void onQuit() {
        if (g.analysis.active) finishAnalysis(false, "Analisis cancelado.");
        g.resetRuntime();
        PlayLayer::onQuit();
    }
};

// ---------------------------------------------------------------- menu de pausa

static char const* modeName(Mode m) {
    switch (m) {
        case Mode::Record: return "Modo: Grabar";
        case Mode::Correct: return "Modo: Corregir";
        default: return "Modo: Off";
    }
}

class $modify(EIFPauseLayer, PauseLayer) {
    struct Fields {
        ButtonSprite* modeSpr = nullptr;
        ButtonSprite* maxSpr = nullptr;
        CCLabelBMFont* status = nullptr;
    };

    void customSetup() {
        PauseLayer::customSetup();

        auto win = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        this->addChild(menu, 10);

        auto add = [&](char const* text, SEL_MenuHandler sel, CCPoint pos) {
            auto spr = ButtonSprite::create(text);
            spr->setScale(0.55f);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, sel);
            btn->setPosition(pos);
            menu->addChild(btn);
            return spr;
        };

        float x = 85.f;
        m_fields->modeSpr = add(modeName(g.mode), menu_selector(EIFPauseLayer::onEIFMode), {x, win.height - 30.f});
        m_fields->maxSpr = add(fmt::format("Max: {}", maxCorrection()).c_str(),
            menu_selector(EIFPauseLayer::onEIFMax), {x, win.height - 58.f});
        add("Analizar", menu_selector(EIFPauseLayer::onEIFAnalyze), {x, win.height - 86.f});

        m_fields->status = CCLabelBMFont::create("", "chatFont.fnt");
        m_fields->status->setScale(0.6f);
        m_fields->status->setPosition({x, win.height - 108.f});
        this->addChild(m_fields->status, 10);
        this->updateStatus();
    }

    void updateStatus() {
        if (!m_fields->status) return;
        auto const& d = g.data;
        std::string s = d.presses.empty()
            ? "Sin run grabada"
            : fmt::format("{} clicks - {}", d.presses.size(), d.analyzed ? "analizado" : "sin analizar");
        m_fields->status->setString(s.c_str());
    }

    void onEIFMode(CCObject*) {
        g.mode = static_cast<Mode>((static_cast<int>(g.mode) + 1) % 3);
        Mod::get()->setSavedValue<int>("mode", static_cast<int>(g.mode));
        m_fields->modeSpr->setString(modeName(g.mode));
        g.resetRuntime();
        if (g.mode == Mode::Correct && !g.data.analyzed) {
            notify("Este nivel todavia no esta analizado: no se va a corregir nada.", NotificationIcon::Warning);
        }
        if (g.mode == Mode::Record) {
            notify("Grabando: pasate el nivel. La run se guarda al completarlo.");
        }
    }

    void onEIFMax(CCObject*) {
        int cur = maxCorrection();
        int next = cur >= 16 ? 2 : cur * 2;
        Mod::get()->setSettingValue<std::string>("max-correction", std::to_string(next));
        m_fields->maxSpr->setString(fmt::format("Max: {}", next).c_str());
    }

    void onEIFAnalyze(CCObject*) {
        if (g.data.presses.empty()) {
            notify("Primero grabá una run completa del nivel (modo Grabar).", NotificationIcon::Error);
            return;
        }
        this->onResume(nullptr);
        geode::queueInMainThread([] {
            if (auto pl = PlayLayer::get()) startAnalysis(pl);
        });
    }
};

$execute {
    g.mode = static_cast<Mode>(std::clamp(Mod::get()->getSavedValue<int>("mode", 0), 0, 2));
}
