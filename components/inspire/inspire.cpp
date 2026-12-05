#include "inspire.h"

#include <cctype>
#include <cstdio>
#include <cstring>

#include "esphome/core/application.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

namespace esphome {
namespace inspire {

static const char *const TAG = "inspire";

// Ráfaga por canal. La lámpara, tras un rato sin órdenes, escucha a ratos: con ~200 ms por canal
// (como el mando) la oye a la primera; luego basta una ráfaga corta.
static const int REPETICIONES = 200;
static const int REPETICIONES_TRAS_REPOSO = 700;
static const uint32_t REPOSO_MS = 30000;
static const uint32_t PAUSA_MS = 300;  // entre órdenes seguidas
// Una pulsación nueva del mando: trama distinta, o la misma tras este silencio (los mandos sin
// contador repiten la trama idéntica en cada toque). Pendiente de medir con el mando real.
static const uint32_t SILENCIO_MS = 300;
static const size_t MAX_COLA = 128;

bool parsear_id(const std::string &texto, uint8_t out[2]) {
  int n = 0, nibble = -1;
  for (char c : texto) {
    if (!isxdigit((unsigned char) c)) continue;
    int v = isdigit((unsigned char) c) ? c - '0' : (tolower((unsigned char) c) - 'a' + 10);
    if (nibble < 0) {
      nibble = v;
    } else {
      out[n++] = (uint8_t) (nibble << 4 | v);
      nibble = -1;
      if (n == 2) return true;
    }
  }
  return false;
}

void Inspire::setup() {
  this->contador_ = (uint8_t) random_uint32();  // la lámpara solo rechaza la trama idéntica a la última
  if (!this->iniciar()) {
    ESP_LOGE(TAG, "El nRF24 no responde (SETUP_AW=%02X, debería ser 03): revisa el cableado, la alimentación y el "
                  "condensador", this->leido());
    this->mark_failed();
    return;
  }
  this->radio_ok_ = true;
  this->modo_rx();
  ESP_LOGI(TAG, "nRF24 listo");
}

void Inspire::dump_config() {
  ESP_LOGCONFIG(TAG, "Inspire RF:");
  ESP_LOGCONFIG(TAG, "  Radio: %s", this->radio_ok_ ? "lista" : "NO RESPONDE");
  ESP_LOGCONFIG(TAG, "  Transmitir: %s", YESNO(this->transmitir_));
}

void Inspire::loop() {
  if (!this->radio_ok_) return;
  this->escuchar_();
  if (!this->cola_.empty() && millis() - this->ultima_orden_ >= PAUSA_MS) {
    Pendiente p = this->cola_.front();
    this->cola_.pop_front();
    this->emitir_(p);
    this->ultima_orden_ = millis();
    this->modo_rx();
  }
}

void Inspire::enviar(const std::string &mando, const std::vector<int32_t> &ordenes) {
  uint8_t id[2];
  if (!parsear_id(mando, id)) {
    ESP_LOGW(TAG, "enviar: mando «%s» no válido (dos bytes en hexadecimal, como «A5 5A»)", mando.c_str());
    return;
  }
  for (int32_t o : ordenes) {
    if (o < 0 || o > 0xFF || strcmp(inspire_rf::nombre_orden((uint8_t) o), "desconocida") == 0) {
      ESP_LOGW(TAG, "enviar: orden %d desconocida, no se envía nada", (int) o);
      return;
    }
  }
  if (this->cola_.size() + ordenes.size() > MAX_COLA) {
    ESP_LOGW(TAG, "enviar: cola llena, no se envía nada");
    return;
  }
  for (int32_t o : ordenes) this->cola_.push_back({{id[0], id[1]}, (uint8_t) o});
}

void Inspire::emitir_(const Pendiente &p) {
  const uint8_t *id = p.id;
  inspire_rf::Trama t{};
  t.orden = p.orden;
  t.id[0] = id[0];
  t.id[1] = id[1];
  t.id[2] = 0xDF;  // pulsación corta
  t.id[3] = 0x00;
  t.contador = ++this->contador_;
  t.grupo = 0x01;  // la lámpara lo ignora
  uint8_t trama[inspire_rf::TAM_TRAMA];
  inspire_rf::generar(t, trama);
  uint16_t clave = (uint16_t) (id[0] << 8 | id[1]);
  auto it = this->ultima_emision_.find(clave);
  bool reposo = it == this->ultima_emision_.end() || millis() - it->second > REPOSO_MS;
  int reps = reposo ? REPETICIONES_TRAS_REPOSO : REPETICIONES;
  if (!this->transmitir_) {
    ESP_LOGI(TAG, "(sin transmitir) %02X %02X %s contador %02X x%d", id[0], id[1], inspire_rf::nombre_orden(p.orden),
             t.contador, reps);
  } else {
    uint32_t t0 = millis();
    int ok = this->emitir(trama, reps);
    ESP_LOGD(TAG, "%02X %02X %s contador %02X: %d/%d tramas en %u ms", id[0], id[1], inspire_rf::nombre_orden(p.orden),
             t.contador, ok, 3 * reps, (unsigned) (millis() - t0));
  }
  this->ultima_emision_[clave] = millis();
}

void Inspire::escuchar_() {
  uint8_t buf[inspire_rf::TAM_TRAMA];
  for (int n = 0; n < 3 && this->recibir(buf); n++) {
    inspire_rf::Trama t;
    if (inspire_rf::decodificar(buf, &t)) this->tratar_(t);
  }
}

void Inspire::tratar_(const inspire_rf::Trama &t) {
  uint8_t clave[6] = {t.id[0], t.id[1], t.id[2], t.id[3], t.orden, t.contador};
  uint32_t ahora = millis();
  bool nueva = memcmp(clave, this->ultima_clave_, 6) != 0 || ahora - this->ultima_vez_oida_ > SILENCIO_MS;
  this->ultima_vez_oida_ = ahora;
  if (!nueva) return;
  memcpy(this->ultima_clave_, clave, 6);

  bool mantenida = t.id[3] == 0x80;
  ESP_LOGI(TAG, "Mando %02X %02X: %s%s (contador %02X) · ID %02X %02X %02X %02X grupo %02X", t.id[0], t.id[1],
           inspire_rf::nombre_orden(t.orden), mantenida ? " mantenido" : "", t.contador, t.id[0], t.id[1], t.id[2],
           t.id[3], t.grupo);
  char mando[8];
  snprintf(mando, sizeof(mando), "%02X %02X", t.id[0], t.id[1]);
  this->oido_.call(std::string(mando), (int) t.orden, mantenida);
}

}  // namespace inspire
}  // namespace esphome
