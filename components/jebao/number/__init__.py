import esphome.codegen as cg
from esphome.components import number
import esphome.config_validation as cv
from esphome.const import CONF_MAX_VALUE, CONF_MIN_VALUE, CONF_STEP
from esphome.types import ConfigType

from .. import (
    BYTE_SCHEMA,
    CONF_ATTRIBUTE,
    CONF_BYTE,
    CONF_FIELD,
    CONF_JEBAO_ID,
    FIELD_SCHEMA,
    HUB_CHILD_SCHEMA,
    final_validate_platform,
    jebao_ns,
    platform_schema,
)

DEPENDENCIES = ["jebao"]

JebaoSerialNumber = jebao_ns.class_("JebaoSerialNumber", number.Number)
JebaoGizwitsNumber = jebao_ns.class_("JebaoGizwitsNumber", number.Number)


def _check_range(config: ConfigType) -> ConfigType:
    if config[CONF_MIN_VALUE] >= config[CONF_MAX_VALUE]:
        raise cv.Invalid("min_value must be below max_value", path=[CONF_MIN_VALUE])
    return config


_RANGE_SCHEMA = {
    cv.Required(CONF_MIN_VALUE): cv.uint8_t,
    cv.Required(CONF_MAX_VALUE): cv.uint8_t,
    cv.Optional(CONF_STEP, default=1): cv.int_range(min=1, max=255),
}

# Pump: one byte field
_FIELD_SCHEMA = cv.All(
    number.number_schema(JebaoSerialNumber).extend(FIELD_SCHEMA).extend(_RANGE_SCHEMA),
    _check_range,
)

# Gizwits: one uint8 datapoint
_DATAPOINT_SCHEMA = cv.All(
    number.number_schema(JebaoGizwitsNumber)
    .extend(BYTE_SCHEMA)
    .extend({cv.Required(CONF_ATTRIBUTE): cv.uint8_t})
    .extend(_RANGE_SCHEMA),
    _check_range,
)

CONFIG_SCHEMA = platform_schema(_FIELD_SCHEMA, HUB_CHILD_SCHEMA, _DATAPOINT_SCHEMA)

FINAL_VALIDATE_SCHEMA = final_validate_platform(set(), writable=True)


async def to_code(config: ConfigType) -> None:
    parent = await cg.get_variable(config[CONF_JEBAO_ID])
    if CONF_FIELD not in config and CONF_BYTE not in config:
        return
    var = await number.new_number(
        config,
        min_value=config[CONF_MIN_VALUE],
        max_value=config[CONF_MAX_VALUE],
        step=config[CONF_STEP],
    )
    await cg.register_parented(var, parent)
    if CONF_FIELD in config:
        cg.add(var.set_field(config[CONF_FIELD]))
    else:
        cg.add(var.set_datapoint(config[CONF_ATTRIBUTE], config[CONF_BYTE]))
