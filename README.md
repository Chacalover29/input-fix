# Early Input Fix (Geode v6, GD 2.2091)

Si hacés un click **antes de tiempo** y ese click te mataría, el mod lo **retrasa** al primer tick
donde sobrevivís, con un tope configurable de **2 / 4 / 8 / 16 ticks**.

## Cómo funciona

1. **Grabar** – Modo "Grabar" en el menú de pausa y pasate el nivel (normal o práctica).
   Al completarlo se guarda tu run como referencia.
2. **Analizar (pre-bot)** – Botón "Analizar" en pausa. El mod reproduce la run en modo práctica y,
   para cada click, prueba hacerlo 1, 2, … 16 ticks antes (desde un checkpoint), anotando en cuáles
   morís. Se guarda en `geode/save/tuusuario.early-input-fix/<nivel>.eif`.
3. **Corregir** – Modo "Corregir". Cuando clickeás antes que un click de la run de referencia,
   dentro del tope elegido, y ese adelanto estaba marcado como mortal, el click se manda en el
   primer tick seguro. Si soltaste antes de que saliera, el release se retrasa conservando la
   duración de tu click.

Botón "Max" en pausa: cicla 2 → 4 → 8 → 16.

## Compilar

Requisitos: Geode SDK v6 + CLI (`geode sdk install`, `geode sdk install-binaries`), CMake, MSVC/Clang.

```
geode build
```

El `.geode` queda en `build/` y se instala solo si tenés el CLI configurado con tu GD.

## Unidades

Los "fotogramas" son **ticks de física** (GD 2.2 corre a 240 por segundo):
2 ticks ≈ 8 ms, 16 ticks ≈ 67 ms (≈ 4 frames a 60 FPS).

## Limitaciones conocidas (v0.1)

- **No está compilado ni probado todavía**: los nombres de hooks/miembros (`processCommands`,
  `m_gameState.m_currentProgress`, `markCheckpoint`, `m_anticheatSpike`, etc.) salen de los bindings
  de 2.2 y pueden haber cambiado en 2.209x. Si algo no compila, revisá
  `bindings/2.2091/GeometryDash.bro` del SDK.
- El análisis usa checkpoints de práctica, que en GD no son 100% exactos; en algunas partes puede
  desincronizarse (el mod cancela el análisis si la run de referencia muere al reproducirse).
- La corrección asume que vas por el mismo camino que la run grabada. Si tu run se desvía mucho,
  los datos de "seguro / mortal" pueden no aplicar.
- "Sobrevivir" = no morir hasta el siguiente click de ese botón o hasta `test-window` ticks.
- Es un hack de asistencia: no lo uses para verificar niveles ni para records/listas.
