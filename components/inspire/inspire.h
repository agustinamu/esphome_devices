#pragma once

#include <deque>
#include <map>
#include <string>
#include <vector>

#include "esphome/core/automation.h"
#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "inspire_protocolo.h"
#include "nrf24.h"

namespace esphome {
namespace inspire {

// ID de mando («A5 5A», «A55A» o «A5 5A DF 00»): los dos primeros bytes. false si no hay dos.
bool parsear_id(const std::string &texto, uint8_t out[2]);

// Puente de radio para la integración de HA Inspire RF: HA manda órdenes con enviar() (cola y emisión)
// y oye los mandos con on_oido. Las lámparas y su estado los lleva la integración.
class Inspire : public Component, public Nrf24 {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void set_transmitir(bool t) { this->transmitir_ = t; }

  // Encola órdenes para el mando `mando` («A5 5A»).
  void enviar(const std::string &mando, const std::vector<int32_t> &ordenes);
  // Cada pulsación nueva oída: mando («A5 5A»), orden y si es mantenida.
  void add_on_oido(std::function<void(std::string, int, bool)> &&f) { this->oido_.add(std::move(f)); }

 protected:
  struct Pendiente {
    uint8_t id[2];
    uint8_t orden;
  };
  void escuchar_();
  void tratar_(const inspire_rf::Trama &t);
  void emitir_(const Pendiente &p);

  bool transmitir_{true};
  bool radio_ok_{false};
  std::deque<Pendiente> cola_;
  uint32_t ultima_orden_{0};
  uint8_t contador_{0};
  std::map<uint16_t, uint32_t> ultima_emision_;  // por mando: ráfaga larga si la lámpara está en reposo
  CallbackManager<void(std::string, int, bool)> oido_;
  // Deduplicado de lo oído: el mando repite cada pulsación decenas de veces.
  uint8_t ultima_clave_[6]{};
  uint32_t ultima_vez_oida_{0};
};

class OidoTrigger : public Trigger<std::string, int, bool> {
 public:
  explicit OidoTrigger(Inspire *hub) {
    hub->add_on_oido([this](std::string mando, int orden, bool mantenida) { this->trigger(mando, orden, mantenida); });
  }
};

}  // namespace inspire
}  // namespace esphome
