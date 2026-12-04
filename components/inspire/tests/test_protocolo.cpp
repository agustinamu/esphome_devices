// Tests en el PC: g++ -std=c++17 -I.. test_protocolo.cpp && ./a.out < vectores.txt
// Cada vector: generar() debe dar la trama; decodificar() sus campos; un bit cambiado se rechaza.
#include "inspire_protocolo.h"
#include <cstdio>
#include <iostream>
#include <sstream>
#include <string>
using namespace inspire_rf;

int main() {
  std::string linea;
  int n = 0, fallos = 0;
  while (std::getline(std::cin, linea)) {
    if (linea.empty() || linea[0] == '#') continue;
    std::istringstream ss(linea);
    unsigned v[7];
    std::string hex;
    for (auto &x : v) ss >> std::hex >> x;
    ss >> hex;
    Trama c{(uint8_t) v[0], {(uint8_t) v[1], (uint8_t) v[2], (uint8_t) v[3], (uint8_t) v[4]}, (uint8_t) v[5], (uint8_t) v[6]};
    uint8_t esperada[TAM_TRAMA], g[TAM_TRAMA];
    for (int i = 0; i < TAM_TRAMA; i++) esperada[i] = std::stoi(hex.substr(2 * i, 2), nullptr, 16);
    generar(c, g);
    if (memcmp(g, esperada, TAM_TRAMA) != 0) {
      printf("generar distinto: %s\n", linea.c_str());
      fallos++;
    }
    Trama d;
    if (!decodificar(esperada, &d) || d.orden != c.orden || memcmp(d.id, c.id, 4) || d.contador != c.contador ||
        d.grupo != c.grupo) {
      printf("decodificar distinto: %s\n", linea.c_str());
      fallos++;
    }
    for (int i = 0; i < 101; i++) {
      uint8_t m[TAM_TRAMA];
      memcpy(m, esperada, TAM_TRAMA);
      m[i / 8] ^= 0x80 >> (i % 8);
      if (decodificar(m, &d)) {
        printf("acepta el bit %d cambiado: %s\n", i, linea.c_str());
        fallos++;
      }
    }
    n++;
  }
  printf("%s: %d vectores, %d fallos\n", fallos || !n ? "MAL" : "OK", n, fallos);
  return fallos != 0 || n == 0;
}
