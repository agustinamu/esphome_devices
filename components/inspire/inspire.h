#pragma once

#include <deque>
#include <string>
#include <vector>

#include "esphome/components/light/light_output.h"
#include "esphome/components/light/light_state.h"
#include "esphome/components/text/text.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/core/component.h"
#include "inspire_estado.h"
#include "inspire_protocolo.h"
#include "nrf24.h"

namespace esphome {
namespace inspire {

class InspireLight;

// Radio compartida por todas las lámparas: cola de órdenes, emisión, escucha del mando original
// y emparejado.
class Inspire : public Component, public Nrf24 {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void set_ultimo_mando(text_sensor::TextSensor *s) { this->ultimo_mando_ = s; }
  void set_transmitir(bool t) { this->transmitir_ = t; }
  void registrar(InspireLight *luz) { this->luces_.push_back(luz); }

  // Durante 30 s, la primera trama válida de un mando escribe su ID en `mando`.
  void emparejar(text::Text *mando);
  // Orden suelta (luna, temporizador...) a la lámpara cuyo mando es `mando`.
  void orden(text::Text *mando, uint8_t orden);

  void encolar(InspireLight *luz, const inspire_rf::Plan &plan);
  void avisar(const std::string &texto);

 protected:
  struct Pendiente {
    InspireLight *luz;
    uint8_t orden;
  };
  void escuchar_();
  void tratar_(const inspire_rf::Trama &t);
  void emitir_(const Pendiente &p);

  text_sensor::TextSensor *ultimo_mando_{nullptr};
  bool transmitir_{true};
  bool radio_ok_{false};
  std::vector<InspireLight *> luces_;
  std::deque<Pendiente> cola_;
  uint32_t ultima_orden_{0};
  uint8_t contador_{0};
  // Deduplicado de lo oído: el mando repite cada pulsación decenas de veces.
  uint8_t ultima_clave_[6]{};
  uint32_t ultima_vez_oida_{0};
  // Emparejado
  text::Text *emparejando_{nullptr};
  uint32_t emparejar_hasta_{0};
};

// Una lámpara: luz de temperatura de color con estado supuesto.
class InspireLight : public light::LightOutput {
 public:
  void set_hub(Inspire *hub) { this->hub_ = hub; }
  void set_mando(text::Text *mando) { this->mando_ = mando; }
  text::Text *mando() const { return this->mando_; }

  light::LightTraits get_traits() override;
  void setup_state(light::LightState *state) override { this->state_ = state; }
  void write_state(light::LightState *state) override;

  // ID del mando (2 bytes) leído del texto. false si el texto no es un ID válido.
  bool id(uint8_t out[2]) const;
  // Orden oída del mando de esta lámpara (o emitida suelta): actualiza el estado supuesto y HA.
  void oida(uint8_t orden, bool mantenida);
  void publicar();
  bool sincronizar_pendiente() const { return this->sync_pendiente_; }

  inspire_rf::Estado estado;
  uint32_t ultima_emision{0};

 protected:
  Inspire *hub_{nullptr};
  text::Text *mando_{nullptr};
  light::LightState *state_{nullptr};
  bool sync_pendiente_{false};
};

}  // namespace inspire
}  // namespace esphome
