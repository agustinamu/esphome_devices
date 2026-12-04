// Tests en el PC: g++ -std=c++17 -I.. test_estado.cpp && ./a.out
#include "inspire_estado.h"
#include <cstdio>
#include <string>
using namespace inspire_rf;

static int fallos = 0;
static std::string texto(const Plan &p) {
  std::string s;
  for (int i = 0; i < p.n; i++) {
    if (i) s += " ";
    s += nombre_orden(p.ordenes[i]);
  }
  return s;
}
static int cuenta(const Plan &p, uint8_t o) {
  int n = 0;
  for (int i = 0; i < p.n; i++) n += p.ordenes[i] == o;
  return n;
}
#define CHECK(c, ...)                                   \
  do {                                                  \
    if (!(c)) {                                         \
      fallos++;                                         \
      printf("FALLO %s:%d: %s · ", __FILE__, __LINE__, #c); \
      printf(__VA_ARGS__);                              \
      printf("\n");                                     \
    }                                                   \
  } while (0)

static Estado conocido(bool on, int b, int c) {
  Estado e;
  e.encendida = on;
  e.brillo = b;
  e.color = c;
  e.encendida_incierta = e.brillo_incierto = e.color_incierto = false;
  return e;
}

int main() {
  {  // Incierto (arranque): encender a brillo 3 satura hacia abajo y cuenta; color 9 satura arriba.
    Estado e;
    Plan p = planificar(e, true, 3, 9);
    CHECK(p.ordenes[0] == ON, "%s", texto(p).c_str());
    CHECK(cuenta(p, BRILLO_MENOS) == PASOS_BRILLO - 1 + MARGEN && cuenta(p, BRILLO_MAS) == 2, "%s", texto(p).c_str());
    CHECK(cuenta(p, MAS_FRIA) == PASOS_COLOR - 1 + MARGEN && cuenta(p, MAS_CALIDA) == 1, "%s", texto(p).c_str());
    CHECK(!e.brillo_incierto && !e.color_incierto && e.brillo == 3 && e.color == 9, "estado");
    Plan q = planificar(e, true, 3, 9);  // mismo objetivo: nada
    CHECK(q.n == 0, "%s", texto(q).c_str());
  }
  {  // Conocido: subir 3 -> 6 son 3 B+; bajar 6 -> 2 son 4 B-; color 5 -> 4 un WW.
    Estado e = conocido(true, 3, 5);
    Plan p = planificar(e, true, 6, 5);
    CHECK(p.n == 3 && cuenta(p, BRILLO_MAS) == 3, "%s", texto(p).c_str());
    p = planificar(e, true, 2, 4);
    CHECK(cuenta(p, BRILLO_MENOS) == 4 && cuenta(p, MAS_CALIDA) == 1 && p.n == 5, "%s", texto(p).c_str());
  }
  {  // A un extremo: margen de 2 para corregir desajustes.
    Estado e = conocido(true, 3, 5);
    Plan p = planificar(e, true, 1, 10);
    CHECK(cuenta(p, BRILLO_MENOS) == 2 + MARGEN && cuenta(p, MAS_FRIA) == 5 + MARGEN, "%s", texto(p).c_str());
  }
  {  // Apagar: solo off; apagada y apagar otra vez: nada; encender sin cambios: solo on.
    Estado e = conocido(true, 4, 4);
    Plan p = planificar(e, false, 8, 1);
    CHECK(p.n == 1 && p.ordenes[0] == OFF, "%s", texto(p).c_str());
    p = planificar(e, false, 8, 1);
    CHECK(p.n == 0, "%s", texto(p).c_str());
    p = planificar(e, true, 4, 4);
    CHECK(p.n == 1 && p.ordenes[0] == ON, "%s", texto(p).c_str());
  }
  {  // Encendido incierto (arranque): apagar manda off aunque crea que está apagada.
    Estado e;
    e.encendida = false;
    Plan p = planificar(e, false, 1, 1);
    CHECK(p.n == 1 && p.ordenes[0] == OFF, "%s", texto(p).c_str());
  }
  {  // Oído del mando: B+ suma con tope; ciclo y luna dejan el eje incierto.
    Estado e = conocido(true, 7, 5);
    aplicar(e, BRILLO_MAS);
    aplicar(e, BRILLO_MAS);
    CHECK(e.brillo == 8, "brillo %d", e.brillo);
    aplicar(e, OFF);
    CHECK(!e.encendida, "off");
    aplicar(e, CICLO_COLOR);
    CHECK(e.color_incierto && !e.brillo_incierto, "ciclo color");
    aplicar(e, LUNA);  // apagada: la luna no hace nada
    CHECK(!e.encendida && !e.encendida_incierta && !e.brillo_incierto && e.brillo == 8, "luna apagada");
  }
  {  // Luna con la lámpara encendida: brillo nocturno; brillo + va al paso 1.
    Estado e = conocido(true, 5, 7);
    aplicar(e, LUNA);
    CHECK(e.brillo == NOCTURNA && !e.brillo_incierto && e.color == 1 && e.color_incierto, "luna");
    aplicar(e, BRILLO_MAS);
    CHECK(e.brillo == 1 && !e.brillo_incierto, "B+ desde luna: %d", e.brillo);
  }
  {  // Desde la nocturna, HA pide brillo 4: B+ al paso 1, tres B+ más; el color satura.
    Estado e = conocido(true, 5, 7);
    aplicar(e, LUNA);
    Plan p = planificar(e, true, 4, 1);
    CHECK(p.n > 0 && p.ordenes[0] == BRILLO_MAS && cuenta(p, BRILLO_MAS) == 4 && cuenta(p, BRILLO_MENOS) == 0, "%s",
          texto(p).c_str());
    CHECK(cuenta(p, MAS_CALIDA) == PASOS_COLOR - 1 + MARGEN, "%s", texto(p).c_str());
  }
  {  // HA pide brillo 0 (luz nocturna): encender y luna; si ya lo está, nada.
    Estado e = conocido(false, 5, 7);
    Plan p = planificar(e, true, NOCTURNA, 3);
    CHECK(p.n == 2 && p.ordenes[0] == ON && p.ordenes[1] == LUNA, "%s", texto(p).c_str());
    p = planificar(e, true, NOCTURNA, 9);
    CHECK(p.n == 0, "%s", texto(p).c_str());
  }
  {  // Tras arrancar (encendido incierto) + luna: se supone nocturna; pedir brillo 6 manda on, B+ y cuenta.
    Estado e;
    aplicar(e, LUNA);
    CHECK(e.encendida && e.encendida_incierta && e.brillo == NOCTURNA && !e.brillo_incierto, "luna incierta");
    Plan p = planificar(e, true, 6, 5);
    CHECK(p.ordenes[0] == ON && p.ordenes[1] == BRILLO_MAS && cuenta(p, BRILLO_MAS) == 6 && cuenta(p, BRILLO_MENOS) == 0,
          "%s", texto(p).c_str());
  }
  {  // Sincronización: tras oír B- del mando, pedir el mismo valor no genera órdenes.
    Estado e = conocido(true, 5, 5);
    aplicar(e, BRILLO_MENOS);
    Plan p = planificar(e, true, 4, 5);
    CHECK(p.n == 0, "%s", texto(p).c_str());
  }
  {  // El plan más largo cabe.
    Estado e;
    Plan p = planificar(e, true, 8, 10);
    CHECK(p.n <= MAX_PLAN, "%d", p.n);
  }
  printf("%s (%d fallos)\n", fallos ? "MAL" : "OK", fallos);
  return fallos != 0;
}
