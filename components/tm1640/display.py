import esphome.codegen as cg
import esphome.config_validation as cv
from esphome import pins
from esphome.components import display
from esphome.const import CONF_CLK_PIN, CONF_FLIP_X, CONF_ID, CONF_INTENSITY, CONF_LAMBDA

CONF_DIN_PIN = "din_pin"

tm1640_ns = cg.esphome_ns.namespace("tm1640")
TM1640 = tm1640_ns.class_("TM1640", cg.PollingComponent, display.DisplayBuffer)

CONFIG_SCHEMA = display.FULL_DISPLAY_SCHEMA.extend(
    {
        cv.GenerateID(): cv.declare_id(TM1640),
        cv.Required(CONF_CLK_PIN): pins.gpio_output_pin_schema,
        cv.Required(CONF_DIN_PIN): pins.gpio_output_pin_schema,
        cv.Optional(CONF_INTENSITY, default=7): cv.int_range(min=0, max=7),
        cv.Optional(CONF_FLIP_X, default=False): cv.boolean,
    }
).extend(cv.polling_component_schema("100ms"))


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await display.register_display(var, config)
    cg.add(var.set_clk_pin(await cg.gpio_pin_expression(config[CONF_CLK_PIN])))
    cg.add(var.set_din_pin(await cg.gpio_pin_expression(config[CONF_DIN_PIN])))
    cg.add(var.set_intensity(config[CONF_INTENSITY]))
    cg.add(var.set_flip_x(config[CONF_FLIP_X]))
    if CONF_LAMBDA in config:
        lambda_ = await cg.process_lambda(
            config[CONF_LAMBDA], [(TM1640.operator("ref"), "it")], return_type=cg.void
        )
        cg.add(var.set_tm1640_writer(lambda_))
