#pragma once
// Protocolo de los mandos RF de las lámparas Inspire (mando blanco, chip PL51WT020).
// C++ puro, sin ESPHome ni Arduino: se compila igual en el ESP32 que en el PC (tests).
//
// En el aire (1 Mbps, canales 74/50/26, GFSK compatible con el nRF24L01+ sin su CRC):
//   preámbulo | dirección 46 21 79 BD AA | 104 bits de carga
// Carga:
//   10000 | 10 bytes, cada uno LSB primero | CRC-16 | 000
//   bytes: [orden][00][05][ID 4B][contador][grupo][suma]
//   suma = bytes 0..7 & 0xFF (el grupo no entra)
//   CRC-16/CCITT: poly 0x1021, MSB primero, init 0xFFFF, xorout 0xB7E3, sobre los 40 bits de
//   la dirección y los 85 bits anteriores al CRC.
// La lámpara ignora una trama idéntica a la última que recibió (no exige contador creciente) y el
// byte de grupo. Más detalle en devices/inspire/README.md.

#include <cstdint>
#include <cstring>

namespace inspire_rf {

// Dirección tal como sale al aire (el byte más significativo primero).
static constexpr uint8_t DIRECCION[5] = {0x46, 0x21, 0x79, 0xBD, 0xAA};
static constexpr uint8_t CANALES[3] = {74, 50, 26};
static constexpr int TAM_TRAMA = 13;

enum Orden : uint8_t {
  OFF = 0x60,
  TEMPORIZADOR = 0x61,  // apaga a los 30 min (la lámpara parpadea al recibirlo)
  LUNA = 0x62,          // luz nocturna
  CICLO_BRILLO = 0x63,  // 25/50/75/100 %
  CICLO_COLOR = 0x64,   // frío / neutro / cálido
  BRILLO_MENOS = 0x65,
  BRILLO_MAS = 0x66,
  MAS_CALIDA = 0x69,  // WW
  MAS_FRIA = 0x6A,    // CW
  ON = 0x6F,
};

struct Trama {
  uint8_t orden;
  uint8_t id[4];  // 2 bytes fijos del mando + DF 00 (pulsación corta) o DF 80 (mantenida)
  uint8_t contador;
  uint8_t grupo;
};

inline const char *nombre_orden(uint8_t orden) {
  switch (orden) {
    case OFF: return "off";
    case TEMPORIZADOR: return "temporizador";
    case LUNA: return "luna";
    case CICLO_BRILLO: return "ciclo_brillo";
    case CICLO_COLOR: return "ciclo_color";
    case BRILLO_MENOS: return "brillo_menos";
    case BRILLO_MAS: return "brillo_mas";
    case MAS_CALIDA: return "mas_calida";
    case MAS_FRIA: return "mas_fria";
    case ON: return "on";
    default: return "desconocida";
  }
}

namespace detalle {

inline int leer_bit(const uint8_t *t, int i) { return (t[i / 8] >> (7 - i % 8)) & 1; }

inline void poner(uint8_t *t, int i, int b) {
  if (b) t[i / 8] |= 0x80 >> (i % 8);
}

// CRC sobre la dirección y los primeros 85 bits de la carga.
inline uint16_t crc(const uint8_t *t) {
  uint16_t r = 0xFFFF;
  auto meter = [&r](int b) {
    int fb = ((r >> 15) & 1) ^ b;
    r <<= 1;
    if (fb) r ^= 0x1021;
  };
  for (int i = 0; i < 40; i++) meter(leer_bit(DIRECCION, i));
  for (int i = 0; i < 85; i++) meter(leer_bit(t, i));
  return r ^ 0xB7E3;
}

inline void bytes_logicos(const Trama &c, uint8_t q[10]) {
  q[0] = c.orden;
  q[1] = 0x00;
  q[2] = 0x05;
  memcpy(q + 3, c.id, 4);
  q[7] = c.contador;
  q[8] = c.grupo;
  q[9] = 0;
  for (int i = 0; i < 8; i++) q[9] += q[i];
}

}  // namespace detalle

// Los 13 bytes que van al aire tras la dirección.
inline void generar(const Trama &c, uint8_t out[TAM_TRAMA]) {
  uint8_t q[10];
  detalle::bytes_logicos(c, q);
  memset(out, 0, TAM_TRAMA);
  detalle::poner(out, 0, 1);  // 10000
  for (int j = 0; j < 10; j++)
    for (int b = 0; b < 8; b++) detalle::poner(out, 5 + 8 * j + b, (q[j] >> b) & 1);
  uint16_t r = detalle::crc(out);
  for (int i = 0; i < 16; i++) detalle::poner(out, 85 + i, (r >> (15 - i)) & 1);
}

// Valida una trama recibida (13 bytes tras la dirección) y extrae sus campos. false si no es
// una trama Inspire válida: el nRF24 recibe sin CRC propio, así que entra ruido y bits cambiados.
inline bool decodificar(const uint8_t in[TAM_TRAMA], Trama *c) {
  using detalle::leer_bit;
  if (leer_bit(in, 0) != 1 || leer_bit(in, 1) || leer_bit(in, 2) || leer_bit(in, 3) || leer_bit(in, 4)) return false;
  uint16_t r = 0;
  for (int i = 85; i < 101; i++) r = (r << 1) | leer_bit(in, i);
  if (r != detalle::crc(in)) return false;
  uint8_t q[10] = {0};
  for (int j = 0; j < 10; j++)
    for (int b = 0; b < 8; b++) q[j] |= leer_bit(in, 5 + 8 * j + b) << b;
  uint8_t suma = 0;
  for (int i = 0; i < 8; i++) suma += q[i];
  if (q[1] != 0x00 || q[2] != 0x05 || suma != q[9]) return false;
  c->orden = q[0];
  memcpy(c->id, q + 3, 4);
  c->contador = q[7];
  c->grupo = q[8];
  return true;
}

}  // namespace inspire_rf
