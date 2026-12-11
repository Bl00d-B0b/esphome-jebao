import esphome.codegen as cg
from esphome.components import text_sensor
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_MODEL, CONF_OPTIONS, ENTITY_CATEGORY_DIAGNOSTIC
from esphome.types import ConfigType

from .. import (
    CONF_FIELD,
    CONF_JEBAO_ID,
    CONF_SCHEDULE_BYTE,
    FIELD_SCHEMA,
    HUB_CHILD_SCHEMA,
    SCHEDULE_SCHEMA,
    final_validate_platform,
    jebao_ns,
    options_map,
    platform_schema,
)

DEPENDENCIES = ["jebao"]

# pump: bit number: name; the state lists the names of the set bits, OK with none set
CONF_BITS = "bits"
# Gizwits: the MCU clock of the hub's mcu_clock
CONF_CLOCK = "clock"

JebaoModelTextSensor = jebao_ns.class_("JebaoModelTextSensor", text_sensor.TextSensor)
JebaoFieldTextSensor = jebao_ns.class_("JebaoFieldTextSensor", text_sensor.TextSensor)
JebaoBitsTextSensor = jebao_ns.class_("JebaoBitsTextSensor", text_sensor.TextSensor)
JebaoDoserClockTextSensor = jebao_ns.class_(
    "JebaoDoserClockTextSensor", text_sensor.TextSensor
)
JebaoDoserScheduleTextSensor = jebao_ns.class_(
    "JebaoDoserScheduleTextSensor", text_sensor.TextSensor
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
    text_sensor.text_sensor_schema(JebaoFieldTextSensor)
    .extend(FIELD_SCHEMA)
    .extend(
        {
            cv.Optional(CONF_OPTIONS): options_map,
            cv.Optional(CONF_BITS): _bits_map,
        }
    ),
    cv.has_exactly_one_key(CONF_OPTIONS, CONF_BITS),
)

_KEYED_SCHEMA = HUB_CHILD_SCHEMA.extend(
    {
        # the model name the main board reports
        cv.Optional(CONF_MODEL): text_sensor.text_sensor_schema(
            JebaoModelTextSensor,
            icon="mdi:information-outline",
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_CLOCK): text_sensor.text_sensor_schema(
            JebaoDoserClockTextSensor,
            icon="mdi:clock-outline",
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
    }
)

# Gizwits: one schedule as "08:00 1ml, 20:30 300ml"
_SCHEDULE_SCHEMA = text_sensor.text_sensor_schema(
    JebaoDoserScheduleTextSensor, icon="mdi:calendar-text"
).extend(SCHEDULE_SCHEMA)

CONFIG_SCHEMA = platform_schema(_FIELD_SCHEMA, _KEYED_SCHEMA, _SCHEDULE_SCHEMA)

FINAL_VALIDATE_SCHEMA = final_validate_platform(
    {CONF_MODEL, CONF_CLOCK}, {CONF_MODEL}, clock_keys={CONF_CLOCK}
)


async def to_code(config: ConfigType) -> None:
    parent = await cg.get_variable(config[CONF_JEBAO_ID])
    if CONF_SCHEDULE_BYTE in config and CONF_FIELD not in config:
        var = await text_sensor.new_text_sensor(config)
        await cg.register_parented(var, parent)
        cg.add(var.set_schedule(config[CONF_SCHEDULE_BYTE]))
        return
    if CONF_FIELD in config:
        if CONF_BITS in config:
            config[CONF_ID].type = JebaoBitsTextSensor
        names = config.get(CONF_OPTIONS) or config[CONF_BITS]
        var = await text_sensor.new_text_sensor(config)
        await cg.register_parented(var, parent)
        cg.add(var.set_field(config[CONF_FIELD], list(names), list(names.values())))
        return
    for key in (CONF_MODEL, CONF_CLOCK):
        if (conf := config.get(key)) is not None:
            var = await text_sensor.new_text_sensor(conf)
            await cg.register_parented(var, parent)
            cg.add(var.register_listener())
