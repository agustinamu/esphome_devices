"""Una lámpara Inspire: luz de temperatura de color con estado supuesto."""

import esphome.codegen as cg
from esphome.components import light, text
import esphome.config_validation as cv
from esphome.const import CONF_DEFAULT_TRANSITION_LENGTH, CONF_GAMMA_CORRECT, CONF_OUTPUT_ID

from . import CONF_INSPIRE_ID, Inspire, inspire_ns

DEPENDENCIES = ["inspire", "text"]

CONF_MANDO = "mando"

InspireLight = inspire_ns.class_("InspireLight", light.LightOutput)

CONFIG_SCHEMA = light.RGB_LIGHT_SCHEMA.extend(
    {
        cv.GenerateID(CONF_OUTPUT_ID): cv.declare_id(InspireLight),
        cv.GenerateID(CONF_INSPIRE_ID): cv.use_id(Inspire),
        # Texto con el ID del mando («A5 5A»): lo rellena el botón de emparejar o se escribe a mano.
        cv.Required(CONF_MANDO): cv.use_id(text.Text),
        # Las órdenes son pasos: una transición solo multiplicaría escrituras.
        cv.Optional(CONF_DEFAULT_TRANSITION_LENGTH, default="0s"): cv.positive_time_period_milliseconds,
        cv.Optional(CONF_GAMMA_CORRECT, default=1.0): cv.positive_float,
    }
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_OUTPUT_ID])
    await light.register_light(var, config)
    hub = await cg.get_variable(config[CONF_INSPIRE_ID])
    cg.add(var.set_hub(hub))
    mando = await cg.get_variable(config[CONF_MANDO])
    cg.add(var.set_mando(mando))
    cg.add(hub.registrar(var))
