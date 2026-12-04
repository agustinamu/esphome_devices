"""Lámparas Inspire por RF 2,4 GHz con un nRF24L01+ (protocolo en inspire_protocolo.h)."""

from esphome import automation, pins
import esphome.codegen as cg
from esphome.components import spi, text_sensor
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_TRIGGER_ID

CODEOWNERS = ["@agustinamu"]
DEPENDENCIES = ["spi"]
AUTO_LOAD = ["text_sensor"]
MULTI_CONF = False

CONF_INSPIRE_ID = "inspire_id"
CONF_CE_PIN = "ce_pin"
CONF_ULTIMO_MANDO = "ultimo_mando"
CONF_TRANSMITIR = "transmitir"
CONF_ON_OIDO = "on_oido"

inspire_ns = cg.esphome_ns.namespace("inspire")
Inspire = inspire_ns.class_("Inspire", cg.Component, spi.SPIDevice)
OidoTrigger = inspire_ns.class_(
    "OidoTrigger", automation.Trigger.template(cg.std_string, cg.int_, cg.bool_)
)

CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(Inspire),
            cv.Required(CONF_CE_PIN): pins.gpio_output_pin_schema,
            cv.Optional(CONF_ULTIMO_MANDO): text_sensor.text_sensor_schema(
                icon="mdi:remote"
            ),
            # false: no emite nada, solo lo escribe en el log (pruebas).
            cv.Optional(CONF_TRANSMITIR, default=True): cv.boolean,
            # Cada pulsación nueva de un mando: variables mando («A5 5A»), orden (int), mantenida.
            cv.Optional(CONF_ON_OIDO): automation.validate_automation(
                {cv.GenerateID(CONF_TRIGGER_ID): cv.declare_id(OidoTrigger)}
            ),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(spi.spi_device_schema(cs_pin_required=True, default_data_rate=8e6))
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await spi.register_spi_device(var, config)
    ce = await cg.gpio_pin_expression(config[CONF_CE_PIN])
    cg.add(var.set_ce_pin(ce))
    cg.add(var.set_transmitir(config[CONF_TRANSMITIR]))
    if conf := config.get(CONF_ULTIMO_MANDO):
        sens = await text_sensor.new_text_sensor(conf)
        cg.add(var.set_ultimo_mando(sens))
    for conf in config.get(CONF_ON_OIDO, []):
        trigger = cg.new_Pvariable(conf[CONF_TRIGGER_ID], var)
        await automation.build_automation(
            trigger,
            [(cg.std_string, "mando"), (cg.int_, "orden"), (cg.bool_, "mantenida")],
            conf,
        )
