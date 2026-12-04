#pragma once
// Estado supuesto de una lámpara Inspire y plan de órdenes relativas para llegar a un objetivo.
// C++ puro (tests en el PC). La lámpara no informa de su estado y el mando solo manda pasos
// («un poco más de brillo»), así que el firmware lleva la cuenta: 8 pasos de brillo y 10 de
// temperatura de color. Cuando no sabe dónde está un eje (al arrancar o tras «ciclo»), lo marca
// incierto y el siguiente cambio satura contra el tope antes de contar.
//
// Luz nocturna («luna») = brillo 0: más tenue que el paso 1 y lo más cálido. Con la lámpara
// apagada, «luna» no hace nada; desde ella, «brillo +» va al paso 1.

#include <cstdint>
#include "inspire_protocolo.h"

namespace inspire_rf {

static constexpr int PASOS_BRILLO = 8;   // 1 = mínimo
static constexpr int NOCTURNA = 0;       // brillo de la luz nocturna
static constexpr int PASOS_COLOR = 10;   // 1 = el más cálido
static constexpr int MARGEN = 2;         // pulsaciones de más al saturar
static constexpr int MAX_PLAN = 2 + (PASOS_BRILLO + MARGEN) * 2 + (PASOS_COLOR + MARGEN) * 2;

struct Estado {
  bool encendida = false;
  int brillo = PASOS_BRILLO;
  int color = PASOS_COLOR / 2;
  bool encendida_incierta = true;
  bool brillo_incierto = true;
  bool color_incierto = true;
};

struct Plan {
  uint8_t ordenes[MAX_PLAN];
  int n = 0;
  void poner(uint8_t o, int veces = 1) {
    for (int i = 0; i < veces && n < MAX_PLAN; i++) ordenes[n++] = o;
  }
};

namespace detalle {

inline int limitar(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

// Un eje (brillo o color) de `actual` a `objetivo`, con `subir`/`bajar` como órdenes.
inline void eje(Plan &p, int &actual, bool &incierto, int objetivo, int pasos, uint8_t subir, uint8_t bajar) {
  objetivo = limitar(objetivo, 1, pasos);
  if (!incierto && objetivo == actual) return;
  if (incierto) {
    // Saturar contra el tope más cercano al objetivo y contar desde ahí.
    if (objetivo <= (pasos + 1) / 2) {
      p.poner(bajar, pasos - 1 + MARGEN);
      p.poner(subir, objetivo - 1);
    } else {
      p.poner(subir, pasos - 1 + MARGEN);
      p.poner(bajar, pasos - objetivo);
    }
  } else if (objetivo == 1) {
    p.poner(bajar, actual - 1 + MARGEN);  // al tope con margen: corrige desajustes
  } else if (objetivo == pasos) {
    p.poner(subir, pasos - actual + MARGEN);
  } else if (objetivo > actual) {
    p.poner(subir, objetivo - actual);
  } else {
    p.poner(bajar, actual - objetivo);
  }
  actual = objetivo;
  incierto = false;
}

}  // namespace detalle

// Órdenes para llevar la lámpara de `e` al objetivo. Actualiza `e` como si ya se hubieran emitido.
// Con la lámpara apagada solo se manda «off» (brillo y color no se tocan hasta encenderla).
inline Plan planificar(Estado &e, bool encender, int brillo, int color) {
  Plan p;
  if (!encender) {
    if (e.encendida || e.encendida_incierta) p.poner(OFF);
    e.encendida = false;
    e.encendida_incierta = false;
    return p;
  }
  if (!e.encendida || e.encendida_incierta) p.poner(ON);
  e.encendida = true;
  e.encendida_incierta = false;
  if (brillo == NOCTURNA) {
    // El color no se elige en luz nocturna; al salir no se sabe a cuál vuelve.
    if (e.brillo != NOCTURNA || e.brillo_incierto) p.poner(LUNA);
    e.brillo = NOCTURNA;
    e.brillo_incierto = false;
    e.color = 1;
    e.color_incierto = true;
    return p;
  }
  if (e.brillo == NOCTURNA && !e.brillo_incierto) {
    p.poner(BRILLO_MAS);  // de la luz nocturna al paso 1
    e.brillo = 1;
  }
  detalle::eje(p, e.brillo, e.brillo_incierto, brillo, PASOS_BRILLO, BRILLO_MAS, BRILLO_MENOS);
  detalle::eje(p, e.color, e.color_incierto, color, PASOS_COLOR, MAS_FRIA, MAS_CALIDA);
  return p;
}

// Una orden oída del mando original (o un botón suelto emitido por el firmware): actualiza `e`.
inline void aplicar(Estado &e, uint8_t orden) {
  using detalle::limitar;
  switch (orden) {
    case ON:
      e.encendida = true;
      e.encendida_incierta = false;
      break;
    case OFF:
      e.encendida = false;
      e.encendida_incierta = false;
      if (e.brillo == NOCTURNA) e.brillo_incierto = true;  // no se sabe si vuelve en luz nocturna
      break;
    case BRILLO_MAS:
      e.brillo = limitar(e.brillo + 1, 1, PASOS_BRILLO);  // desde la nocturna, al paso 1
      break;
    case BRILLO_MENOS:
      if (e.brillo == NOCTURNA) e.brillo_incierto = true;  // no observado
      e.brillo = limitar(e.brillo - 1, 1, PASOS_BRILLO);
      break;
    case MAS_FRIA:
    case MAS_CALIDA:
      if (e.brillo == NOCTURNA) {  // no observado: puede que salga de la nocturna
        e.brillo_incierto = true;
        e.color_incierto = true;
      }
      e.color = limitar(e.color + (orden == MAS_FRIA ? 1 : -1), 1, PASOS_COLOR);
      break;
    case CICLO_BRILLO:
      e.brillo_incierto = true;
      break;
    case CICLO_COLOR:
      e.color_incierto = true;
      break;
    case LUNA:
      if (!e.encendida && !e.encendida_incierta) break;  // apagada: no hace nada
      // Encendido incierto (tras arrancar): se supone encendida, que es cuando se usa la luna. El
      // encendido sigue incierto, así que el siguiente cambio desde HA manda «on» por si acaso.
      e.encendida = true;
      e.brillo = NOCTURNA;
      e.brillo_incierto = false;
      e.color = 1;
      e.color_incierto = true;  // al salir no se sabe a qué color vuelve
      break;
    default:  // temporizador: la lámpara se apagará sola en 30 min
      break;
  }
}

}  // namespace inspire_rf
