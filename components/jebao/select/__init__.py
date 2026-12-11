import esphome.codegen as cg
from esphome.components import select
import esphome.config_validation as cv
from esphome.const import CONF_OPTIONS
from esphome.types import ConfigType

from .. import (
    CONF_ATTRIBUTE,
    CONF_BIT,
    CONF_FIELD,
    CONF_JEBAO_ID,
    CONF_WIDTH,
    FIELD_SCHEMA,
    HUB_CHILD_SCHEMA,
    bit_schema,
    final_validate_platform,
    is_datapoint,
    jebao_ns,
    options_map,
    platform_schema,
)

DEPENDENCIES = ["jebao"]

JebaoSerialSelect = jebao_ns.class_("JebaoSerialSelect", select.Select)
JebaoGizwitsSelect = jebao_ns.class_("JebaoGizwitsSelect", select.Select)

# Pump: one field, a value per option
_FIELD_SCHEMA = (
    select.select_schema(JebaoSerialSelect)
    .extend(FIELD_SCHEMA)
    .extend({cv.Required(CONF_OPTIONS): options_map})
)


def _check_width(config: ConfigType) -> ConfigType:
    limit = 1 << config[CONF_WIDTH]
    for value in config[CONF_OPTIONS]:
        if value >= limit:
            raise cv.Invalid(
                f"{config[CONF_WIDTH]} bits hold values below {limit}",
                path=[CONF_OPTIONS, value],
            )
    return config


# Gizwits: one enum datapoint of 'width' bits, a value per option
_DATAPOINT_SCHEMA = cv.All(
    bit_schema(
        select.select_schema(JebaoGizwitsSelect).extend(
            {cv.Required(CONF_OPTIONS): options_map}
        ),
        width=True,
    ),
    _check_width,
)

CONFIG_SCHEMA = platform_schema(_FIELD_SCHEMA, HUB_CHILD_SCHEMA, _DATAPOINT_SCHEMA)

FINAL_VALIDATE_SCHEMA = final_validate_platform(set(), writable=True)


async def to_code(config: ConfigType) -> None:
    parent = await cg.get_variable(config[CONF_JEBAO_ID])
    if CONF_FIELD in config:
        options = config[CONF_OPTIONS]
        var = await select.new_select(config, options=list(options.values()))
        await cg.register_parented(var, parent)
        cg.add(var.set_field(config[CONF_FIELD], list(options)))
        return
    if is_datapoint(config):
        options = config[CONF_OPTIONS]
        var = await select.new_select(config, options=list(options.values()))
        await cg.register_parented(var, parent)
        cg.add(
            var.set_datapoint(
                config[CONF_ATTRIBUTE],
                config[CONF_BIT],
                config[CONF_WIDTH],
                list(options),
            )
        )
