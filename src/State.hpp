#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

// Maximo retraso que el analisis prueba. En juego elegis 2/4/8/16 con el boton.
constexpr int MAX_OFFSET = 16;

enum class Mode : int { Off = 0, Record = 1, Correct = 2 };

struct InputEvent {
    int tick;     // m_gameState.m_currentProgress cuando llego el input
    bool down;    // true = press, false = release
    int button;   // 1 = salto, 2 = izquierda, 3 = derecha (plataformer)
    bool p1;      // jugador 1 o 2 (dual)
};

// safety[d] para un press del macro:
//   1  -> hacer ese click d ticks ANTES sobrevive
//   0  -> hacer ese click d ticks antes te mata
//  -1  -> no se pudo probar
using SafetyRow = std::array<int8_t, MAX_OFFSET + 1>;

struct LevelData {
    std::vector<InputEvent> macro;   // run de referencia (nivel completado)
    std::vector<SafetyRow> safety;   // una fila por evento del macro
    bool analyzed = false;

    std::vector<size_t> presses;     // indices de los presses, ordenados por tick

    void clear();
    void rebuildIndex();
    bool load(std::string const& key);
    bool save(std::string const& key) const;

    int matchingRelease(size_t pressIdx) const;      // indice del release de ese press, o -1
    int prevSameButtonTick(size_t idx) const;        // tick del evento anterior del mismo boton, o -1
    int nextSamePressTick(size_t idx) const;         // tick del siguiente press del mismo boton, o -1
};

struct AnalysisState {
    bool active = false;
    bool testing = false;
    size_t pressPos = 0;        // que press de data.presses se esta probando
    int cpTick = -1;            // tick del checkpoint actual
    size_t cpCursor = 0;        // cuantos eventos ya se habian inyectado al crear el checkpoint
    bool hasCheckpoint = false;
    int offset = 0;             // d que se esta probando (0 = reproduccion normal)
    int testEnd = 0;
    bool died = false;
    bool completed = false;
    std::vector<InputEvent> events; // macro (posiblemente con un click corrido)
    size_t cursor = 0;
};

struct PendingPress {
    bool active = false;
    int fireTick = 0;   // tick en el que se va a mandar el press corregido
    int userTick = 0;   // tick en el que el jugador realmente clickeo
};

struct GlobalState {
    Mode mode = Mode::Off;
    std::string levelKey;
    LevelData data;
    AnalysisState analysis;

    std::vector<InputEvent> recording;                   // run que se esta grabando
    std::vector<InputEvent> queue;                       // inputs retrasados
    std::map<std::pair<int, bool>, PendingPress> pending;
    bool bypass = false;                                 // true mientras inyectamos nosotros

    void resetRuntime() {
        queue.clear();
        pending.clear();
    }
};
