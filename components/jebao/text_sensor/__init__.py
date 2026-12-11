import esphome.codegen as cg
from esphome.components import text_sensor
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_MODEL, CONF_OPTIONS, ENTITY_CATEGORY_DIAGNOSTIC
from esphome.types import ConfigType

from .. import (
    BYTE_SCHEMA,
    CONF_BYTE,
    CONF_FIELD,
    CONF_JEBAO_ID,
    FIELD_SCHEMA,
    HUB_CHILD_SCHEMA,
    final_validate_platform,
    jebao_ns,
    options_map,
    platform_schema,
)

DEPENDENCIES = ["jebao"]

# bit number: name; the state lists the names of the set bits, OK with none set
CONF_BITS = "bits"

JebaoModelTextSensor = jebao_ns.class_("JebaoModelTextSensor", text_sensor.TextSensor)
JebaoSerialTextSensor = jebao_ns.class_("JebaoSerialTextSensor", text_sensor.TextSensor)
JebaoSerialBitsTextSensor = jebao_ns.class_(
    "JebaoSerialBitsTextSensor", text_sensor.TextSensor
)
JebaoGizwitsBitsTextSensor = jebao_ns.class_(
    "JebaoGizwitsBitsTextSensor", text_sensor.TextSensor
)


def _bits_map(value):
    count = len(value) if isinstance(value, dict) else 0
    value = cv.Schema(
        {cv.int_range(min=0, max=7): cv.All(cv.string_strict, cv.Length(min=1))}
    )(value)
    if not value:
        raise cv.Invalid("At least one bit is needed")
    if len(value) != count:
        raise cv.Invalid("A bit is given twice")
    return value


# Pump: one status field as text, by value (options) or by bit (bits)
_FIELD_SCHEMA = cv.All(
    text_sensor.text_sensor_schema(JebaoSerialTextSensor)
    .extend(FIELD_SCHEMA)
    .extend(
        {
            cv.Optional(CONF_OPTIONS): options_map,
            cv.Optional(CONF_BITS): _bits_map,
        }
    ),
    cv.has_exactly_one_key(CONF_OPTIONS, CONF_BITS),
)

# Gizwits: one status byte as text, by bit
_BYTE_SCHEMA = (
    text_sensor.text_sensor_schema(JebaoGizwitsBitsTextSensor)
    .extend(BYTE_SCHEMA)
    .extend({cv.Required(CONF_BITS): _bits_map})
)

_KEYED_SCHEMA = HUB_CHILD_SCHEMA.extend(
    {
        # the model the main board reports: a pump its name, a Gizwits device its product key
        cv.Optional(CONF_MODEL): text_sensor.text_sensor_schema(
            JebaoModelTextSensor,
            icon="mdi:information-outline",
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ).extend(
            {
                # reported model: name shown
                cv.Optional(CONF_OPTIONS): cv.Schema(
                    {cv.string_strict: cv.All(cv.string_strict, cv.Length(min=1))}
                ),
            }
        ),
    }
)

CONFIG_SCHEMA = platform_schema(_FIELD_SCHEMA, _KEYED_SCHEMA, _BYTE_SCHEMA)

FINAL_VALIDATE_SCHEMA = final_validate_platform({CONF_MODEL}, {CONF_MODEL})


async def to_code(config: ConfigType) -> None:
    parent = await cg.get_variable(config[CONF_JEBAO_ID])
    if CONF_FIELD in config:
        if CONF_BITS in config:
            config[CONF_ID].type = JebaoSerialBitsTextSensor
        names = config.get(CONF_OPTIONS) or config[CONF_BITS]
        var = await text_sensor.new_text_sensor(config)
        await cg.register_parented(var, parent)
        cg.add(var.set_field(config[CONF_FIELD], list(names), list(names.values())))
        return
    if CONF_BYTE in config:
        bits = config[CONF_BITS]
        var = await text_sensor.new_text_sensor(config)
        await cg.register_parented(var, parent)
        cg.add(var.set_datapoint(config[CONF_BYTE], list(bits), list(bits.values())))
        return
    if (conf := config.get(CONF_MODEL)) is not None:
        var = await text_sensor.new_text_sensor(conf)
        await cg.register_parented(var, parent)
        if options := conf.get(CONF_OPTIONS):
            cg.add(var.set_options(list(options), list(options.values())))
        cg.add(var.register_listener())
