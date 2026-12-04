#include "inspire.h"

#include <cctype>
#include <cmath>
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
static const uint32_t EMPAREJAR_MS = 30000;
static const size_t MAX_COLA = 128;

// Temperatura de color en mireds: el más frío y el más cálido (dato aproximado, 6500 K y 2700 K).
static const float MIREDS_FRIO = 153.0f;
static const float MIREDS_CALIDO = 370.0f;
// Las primeras escrituras tras arrancar son la restauración del estado guardado, no órdenes.
static const uint32_t ARRANQUE_MS = 5000;

// Por debajo de medio paso (menos de ~6 %), luz nocturna.
static const float BRILLO_NOCTURNA = 0.02f;
static int paso_brillo(float b) {
  int p = (int) lroundf(b * inspire_rf::PASOS_BRILLO);
  return p < inspire_rf::NOCTURNA ? inspire_rf::NOCTURNA : p > inspire_rf::PASOS_BRILLO ? inspire_rf::PASOS_BRILLO : p;
}
static int paso_color(float mireds) {
  float f = (MIREDS_CALIDO - mireds) / (MIREDS_CALIDO - MIREDS_FRIO);
  int p = 1 + (int) lroundf(f * (inspire_rf::PASOS_COLOR - 1));
  return p < 1 ? 1 : p > inspire_rf::PASOS_COLOR ? inspire_rf::PASOS_COLOR : p;
}
static float brillo_de(int paso) {
  return paso == inspire_rf::NOCTURNA ? BRILLO_NOCTURNA : (float) paso / inspire_rf::PASOS_BRILLO;
}
static float mireds_de(int paso) {
  return MIREDS_CALIDO - (float) (paso - 1) / (inspire_rf::PASOS_COLOR - 1) * (MIREDS_CALIDO - MIREDS_FRIO);
}

// ---------------------------------------------------------------- hub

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
    this->avisar("Error: el nRF24 no responde");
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
  ESP_LOGCONFIG(TAG, "  Lámparas: %u", (unsigned) this->luces_.size());
}

void Inspire::avisar(const std::string &texto) {
  if (this->ultimo_mando_ != nullptr) this->ultimo_mando_->publish_state(texto);
}

void Inspire::loop() {
  if (!this->radio_ok_) return;
  this->escuchar_();
  if (this->emparejando_ != nullptr && (int32_t) (millis() - this->emparejar_hasta_) > 0) {
    ESP_LOGW(TAG, "Emparejar: no se ha oído ningún mando");
    this->avisar("Emparejar: no se ha oído ningún mando en 30 s");
    this->emparejando_ = nullptr;
  }
  for (auto *luz : this->luces_)
    if (luz->sincronizar_pendiente()) luz->publicar();
  if (!this->cola_.empty() && millis() - this->ultima_orden_ >= PAUSA_MS) {
    Pendiente p = this->cola_.front();
    this->cola_.pop_front();
    this->emitir_(p);
    this->ultima_orden_ = millis();
    this->modo_rx();
  }
}

bool Inspire::encolar_(InspireLight *luz, const uint8_t id[2], uint8_t orden) {
  if (this->cola_.size() >= MAX_COLA) {
    ESP_LOGW(TAG, "Cola llena: se descartan órdenes");
    return false;
  }
  this->cola_.push_back({luz, {id[0], id[1]}, orden});
  return true;
}

void Inspire::encolar(InspireLight *luz, const inspire_rf::Plan &plan) {
  uint8_t id[2];
  if (!luz->id(id)) {
    ESP_LOGW(TAG, "Lámpara sin mando emparejado: no se emite");
    return;
  }
  for (int i = 0; i < plan.n; i++) {
    if (!this->encolar_(luz, id, plan.ordenes[i])) {
      luz->estado.brillo_incierto = luz->estado.color_incierto = true;
      return;
    }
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
  for (int32_t o : ordenes) {
    if (!this->encolar_(nullptr, id, (uint8_t) o)) return;
    // Las ranuras de este mando (si las hay) cuentan la orden como si la oyeran.
    for (auto *luz : this->luces_) {
      uint8_t lid[2];
      if (luz->id(lid) && lid[0] == id[0] && lid[1] == id[1]) luz->oida((uint8_t) o, false);
    }
  }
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
  char txt[96];
  snprintf(txt, sizeof(txt), "Mando %02X %02X: %s%s (contador %02X)", t.id[0], t.id[1], inspire_rf::nombre_orden(t.orden),
           mantenida ? " mantenido" : "", t.contador);
  ESP_LOGI(TAG, "%s · ID %02X %02X %02X %02X grupo %02X", txt, t.id[0], t.id[1], t.id[2], t.id[3], t.grupo);
  char mando[8];
  snprintf(mando, sizeof(mando), "%02X %02X", t.id[0], t.id[1]);
  this->oido_.call(std::string(mando), (int) t.orden, mantenida);

  if (this->emparejando_ != nullptr) {
    char id[8];
    snprintf(id, sizeof(id), "%02X %02X", t.id[0], t.id[1]);
    auto call = this->emparejando_->make_call();
    call.set_value(std::string(id));
    call.perform();
    ESP_LOGI(TAG, "Emparejado con el mando %s", id);
    this->avisar(std::string("Emparejado con el mando ") + id);
    this->emparejando_ = nullptr;
    return;
  }
  this->avisar(txt);
  for (auto *luz : this->luces_) {
    uint8_t id[2];
    if (luz->id(id) && id[0] == t.id[0] && id[1] == t.id[1]) luz->oida(t.orden, mantenida);
  }
}

void Inspire::emparejar(text::Text *mando) {
  this->emparejando_ = mando;
  this->emparejar_hasta_ = millis() + EMPAREJAR_MS;
  ESP_LOGI(TAG, "Emparejar: pulsa un botón del mando (30 s)");
  this->avisar("Emparejar: pulsa un botón del mando (30 s)");
}

void Inspire::orden(text::Text *mando, uint8_t orden) {
  for (auto *luz : this->luces_) {
    if (luz->mando() != mando) continue;
    inspire_rf::Plan p;
    p.poner(orden);
    this->encolar(luz, p);
    luz->oida(orden, false);
  }
}

// ---------------------------------------------------------------- lámpara

light::LightTraits InspireLight::get_traits() {
  auto traits = light::LightTraits();
  traits.set_supported_color_modes({light::ColorMode::COLOR_TEMPERATURE});
  traits.set_min_mireds(MIREDS_FRIO);
  traits.set_max_mireds(MIREDS_CALIDO);
  return traits;
}

bool InspireLight::id(uint8_t out[2]) const {
  return this->mando_ != nullptr && parsear_id(this->mando_->state, out);
}

void InspireLight::write_state(light::LightState *state) {
  // El objetivo, no los valores intermedios de una transición.
  const auto &v = state->remote_values;
  bool on = v.is_on();
  int b = paso_brillo(v.get_brightness());
  int c = paso_color(v.get_color_temperature());
  if (millis() < ARRANQUE_MS) {
    // Restauración al arrancar: se adopta como supuesto, sin emitir, y se marca incierto.
    this->estado.encendida = on;
    this->estado.brillo = b;
    this->estado.color = c;
    this->estado.encendida_incierta = this->estado.brillo_incierto = this->estado.color_incierto = true;
    return;
  }
  inspire_rf::Plan p = inspire_rf::planificar(this->estado, on, b, c);
  if (p.n > 0) this->hub_->encolar(this, p);
  // En luz nocturna el color no se elige: HA vuelve a mostrar el cálido.
  if (on && this->estado.brillo == inspire_rf::NOCTURNA && c != this->estado.color) this->sync_pendiente_ = true;
}

void InspireLight::oida(uint8_t orden, bool mantenida) {
  bool paso = orden == inspire_rf::BRILLO_MAS || orden == inspire_rf::BRILLO_MENOS || orden == inspire_rf::MAS_FRIA ||
              orden == inspire_rf::MAS_CALIDA;
  if (mantenida && paso) {
    // Mantenido da pasos más finos que un toque: no se cuenta, el eje queda incierto.
    if (orden == inspire_rf::BRILLO_MAS || orden == inspire_rf::BRILLO_MENOS)
      this->estado.brillo_incierto = true;
    else
      this->estado.color_incierto = true;
  } else {
    inspire_rf::aplicar(this->estado, orden);
  }
  this->publicar();
}

void InspireLight::publicar() {
  if (this->state_ == nullptr) return;
  light::LightColorValues v = this->state_->remote_values;
  v.set_color_mode(light::ColorMode::COLOR_TEMPERATURE);
  v.set_state(this->estado.encendida);
  v.set_brightness(brillo_de(this->estado.brillo));
  v.set_color_temperature(mireds_de(this->estado.color));
  // Publica sin escribir: no genera órdenes. Falla si hay una escritura o transición en curso.
  this->sync_pendiente_ = !this->state_->set_external_state(v);
}

}  // namespace inspire
}  // namespace esphome
