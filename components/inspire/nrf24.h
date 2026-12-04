#pragma once
// Driver mínimo del nRF24L01(+) para las tramas Inspire: sin autoack ni CRC del chip, 1 Mbps,
// dirección de 5 bytes, carga fija de 13 bytes, PA al máximo. No usa la librería RF24 (no compila
// en ESPHome 2026.11).

#include "esphome/components/spi/spi.h"
#include "esphome/core/application.h"
#include "esphome/core/hal.h"
#include "inspire_protocolo.h"

namespace esphome {
namespace inspire {

class Nrf24 : public spi::SPIDevice<spi::BIT_ORDER_MSB_FIRST, spi::CLOCK_POLARITY_LOW, spi::CLOCK_PHASE_LEADING,
                                    spi::DATA_RATE_8MHZ> {
 public:
  void set_ce_pin(GPIOPin *pin) { this->ce_ = pin; }

  // Configura el chip. false si no responde (cableado, alimentación o condensador).
  bool iniciar() {
    this->spi_setup();
    this->ce_->setup();
    this->ce_->digital_write(false);
    this->escribir(0x03, 0x03);  // SETUP_AW: 5 bytes
    this->leido_ = this->leer(0x03);
    if (this->leido_ != 0x03) return false;
    this->escribir(0x00, 0x00);  // CONFIG: apagado mientras se configura
    this->escribir(0x01, 0x00);  // EN_AA: sin autoack
    this->escribir(0x02, 0x01);  // EN_RXADDR: tubo 0
    this->escribir(0x04, 0x00);  // SETUP_RETR: sin reintentos
    this->escribir(0x06, 0x07);  // RF_SETUP: 1 Mbps, 0 dBm, LNA
    this->escribir(0x11, inspire_rf::TAM_TRAMA);  // RX_PW_P0
    this->escribir(0x1C, 0x00);  // DYNPD
    this->escribir(0x1D, 0x00);  // FEATURE
    // El nRF24 saca primero el byte más significativo del registro y se escribe empezando por el
    // menos significativo: hay que invertir la dirección.
    uint8_t dir[5];
    for (int i = 0; i < 5; i++) dir[i] = inspire_rf::DIRECCION[4 - i];
    this->escribir(0x0A, dir, 5);  // RX_ADDR_P0
    this->escribir(0x10, dir, 5);  // TX_ADDR
    this->orden(0xE1);             // FLUSH_TX
    this->orden(0xE2);             // FLUSH_RX
    this->escribir(0x07, 0x70);    // STATUS: limpiar
    this->escribir(0x00, 0x02);    // CONFIG: PWR_UP, TX, sin CRC
    delay(5);                      // arranque del oscilador
    this->en_rx_ = false;
    return true;
  }

  // Emite la trama `reps` veces en cada canal. Devuelve cuántas salieron (TX_DS).
  int emitir(const uint8_t trama[inspire_rf::TAM_TRAMA], int reps) {
    this->modo_tx();
    int ok = 0;
    for (uint8_t canal : inspire_rf::CANALES) {
      this->escribir(0x05, canal);  // RF_CH
      for (int i = 0; i < reps; i++) {
        this->enable();
        this->transfer_byte(0xA0);  // W_TX_PAYLOAD
        for (int k = 0; k < inspire_rf::TAM_TRAMA; k++) this->transfer_byte(trama[k]);
        this->disable();
        this->ce_->digital_write(true);
        delayMicroseconds(15);
        this->ce_->digital_write(false);
        uint32_t t0 = micros();
        while (!(this->estado() & 0x20) && micros() - t0 < 2000) {
        }
        if (this->estado() & 0x20) ok++;
        this->escribir(0x07, 0x70);
      }
      App.feed_wdt();
    }
    this->orden(0xE1);  // FLUSH_TX por si alguna no salió
    return ok;
  }

  // Pasa a recepción en el canal del mando (74).
  void modo_rx() {
    if (this->en_rx_) return;
    this->ce_->digital_write(false);
    this->escribir(0x00, 0x03);  // CONFIG: PWR_UP, RX, sin CRC
    this->escribir(0x05, inspire_rf::CANALES[0]);
    this->orden(0xE2);
    this->escribir(0x07, 0x70);
    delayMicroseconds(150);
    this->ce_->digital_write(true);
    this->en_rx_ = true;
  }

  void modo_tx() {
    if (!this->en_rx_) return;
    this->ce_->digital_write(false);
    this->escribir(0x00, 0x02);  // CONFIG: PWR_UP, TX
    delayMicroseconds(150);
    this->en_rx_ = false;
  }

  bool en_rx() const { return this->en_rx_; }
  // Lo leído de SETUP_AW al iniciar: 03 si responde; 00 o FF suele ser cableado o alimentación.
  uint8_t leido() const { return this->leido_; }

  // Saca una trama de la FIFO de recepción. false si está vacía.
  bool recibir(uint8_t trama[inspire_rf::TAM_TRAMA]) {
    if (!this->en_rx_ || (this->leer(0x17) & 0x01)) return false;  // FIFO_STATUS.RX_EMPTY
    this->enable();
    this->transfer_byte(0x61);  // R_RX_PAYLOAD
    for (int k = 0; k < inspire_rf::TAM_TRAMA; k++) trama[k] = this->transfer_byte(0xFF);
    this->disable();
    this->escribir(0x07, 0x40);  // STATUS: limpiar RX_DR
    return true;
  }

 protected:
  void escribir(uint8_t reg, uint8_t v) { this->escribir(reg, &v, 1); }
  void escribir(uint8_t reg, const uint8_t *v, int n) {
    this->enable();
    this->transfer_byte(0x20 | reg);
    for (int i = 0; i < n; i++) this->transfer_byte(v[i]);
    this->disable();
  }
  uint8_t leer(uint8_t reg) {
    this->enable();
    this->transfer_byte(reg);
    uint8_t v = this->transfer_byte(0xFF);
    this->disable();
    return v;
  }
  void orden(uint8_t cmd) {
    this->enable();
    this->transfer_byte(cmd);
    this->disable();
  }
  uint8_t estado() {
    this->enable();
    uint8_t s = this->transfer_byte(0xFF);  // NOP devuelve STATUS
    this->disable();
    return s;
  }

  GPIOPin *ce_{nullptr};
  bool en_rx_{false};
  uint8_t leido_{0};
};

}  // namespace inspire
}  // namespace esphome
