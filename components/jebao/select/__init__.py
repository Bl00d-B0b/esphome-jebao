import esphome.codegen as cg
from esphome.components import select
import esphome.config_validation as cv
from esphome.const import CONF_OPTIONS, ENTITY_CATEGORY_CONFIG
from esphome.types import ConfigType

from .. import (
    CONF_FIELD,
    CONF_JEBAO_ID,
    FIELD_SCHEMA,
    HUB_CHILD_SCHEMA,
    final_validate_platform,
    hub_channels,
    jebao_ns,
    options_map,
    platform_schema,
)

DEPENDENCIES = ["jebao"]

JebaoSelect = jebao_ns.class_("JebaoSelect", select.Select)
JebaoDoserSelect = jebao_ns.class_("JebaoDoserSelect", select.Select)

# MD-4: CALSet, the channel the calibration runs on
CONF_CALIBRATION_CHANNEL = "calibration_channel"

# Pump: one field, a value per option
_FIELD_SCHEMA = (
    select.select_schema(JebaoSelect)
    .extend(FIELD_SCHEMA)
    .extend({cv.Required(CONF_OPTIONS): options_map})
)

_MD4_SCHEMA = HUB_CHILD_SCHEMA.extend(
    {
        cv.Optional(CONF_CALIBRATION_CHANNEL): select.select_schema(
            JebaoDoserSelect,
            icon="mdi:tune-vertical",
            entity_category=ENTITY_CATEGORY_CONFIG,
        ),
    }
)

CONFIG_SCHEMA = platform_schema(_FIELD_SCHEMA, _MD4_SCHEMA)

FINAL_VALIDATE_SCHEMA = final_validate_platform(
    {CONF_CALIBRATION_CHANNEL}, writable=True
)


async def to_code(config: ConfigType) -> None:
    parent = await cg.get_variable(config[CONF_JEBAO_ID])
    if CONF_FIELD in config:
        options = config[CONF_OPTIONS]
        var = await select.new_select(config, options=list(options.values()))
        await cg.register_parented(var, parent)
        cg.add(var.set_field(config[CONF_FIELD], list(options)))
        return
    if (conf := config.get(CONF_CALIBRATION_CHANNEL)) is not None:
        options = [f"Channel {n}" for n in range(1, hub_channels() + 1)]
        var = await select.new_select(conf, options=options)
        await cg.register_parented(var, parent)
        cg.add(var.register_listener())
