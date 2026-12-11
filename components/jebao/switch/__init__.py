import esphome.codegen as cg
from esphome.components import switch
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_INVERTED
from esphome.core import CORE
import esphome.final_validate as fv
from esphome.types import ConfigType

from .. import (
    CONF_ATTRIBUTE,
    CONF_BIT,
    CONF_FIELD,
    CONF_JEBAO_ID,
    CONF_PROGRAM,
    DOMAIN,
    FIELD_SCHEMA,
    HUB_CHILD_SCHEMA,
    ProgramSwitch,
    bit_schema,
    final_validate_platform,
    is_datapoint,
    jebao_ns,
    platform_schema,
)

DEPENDENCIES = ["jebao"]

JebaoSerialSwitch = jebao_ns.class_("JebaoSerialSwitch", switch.Switch)
JebaoGizwitsSwitch = jebao_ns.class_("JebaoGizwitsSwitch", switch.Switch)


def _schema(cls, icon=None, category=None):
    # The main board holds the state: never send a restored or default state at boot
    opts = {"default_restore_mode": "DISABLED"}
    if icon is not None:
        opts["icon"] = icon
    if category is not None:
        opts["entity_category"] = category
    return switch.switch_schema(cls, **opts)


# Pump: one on/off field (1 / 0)
_FIELD_SCHEMA = _schema(JebaoSerialSwitch).extend(FIELD_SCHEMA)

# Gizwits: one bool datapoint
_DATAPOINT_SCHEMA = bit_schema(_schema(JebaoGizwitsSwitch))

_KEYED_SCHEMA = HUB_CHILD_SCHEMA.extend(
    {
        # pump: the program on/off, kept on the ESP
        cv.Optional(CONF_PROGRAM): _schema(ProgramSwitch, "mdi:calendar-clock").extend(
            {cv.Optional(CONF_INVERTED): cv.invalid("This switch cannot be inverted")}
        ),
    }
)

CONFIG_SCHEMA = platform_schema(_FIELD_SCHEMA, _KEYED_SCHEMA, _DATAPOINT_SCHEMA)

_final_validate_platform = final_validate_platform(set(), {CONF_PROGRAM}, writable=True)


def _final_validate(config: ConfigType) -> ConfigType:
    config = _final_validate_platform(config)
    hub = fv.full_config.get()[DOMAIN]
    if CONF_PROGRAM in config and CONF_PROGRAM not in hub:
        raise cv.Invalid(
            f"'{CONF_PROGRAM}' needs '{CONF_PROGRAM}:' under '{DOMAIN}:'",
            path=[CONF_PROGRAM],
        )
    return config


FINAL_VALIDATE_SCHEMA = _final_validate


async def to_code(config: ConfigType) -> None:
    parent = await cg.get_variable(config[CONF_JEBAO_ID])
    if CONF_FIELD in config:
        var = await switch.new_switch(config)
        await cg.register_parented(var, parent)
        cg.add(var.set_field(config[CONF_FIELD]))
        return
    if is_datapoint(config):
        var = await switch.new_switch(config)
        await cg.register_parented(var, parent)
        cg.add(var.set_datapoint(config[CONF_ATTRIBUTE], config[CONF_BIT]))
        return
    if (conf := config.get(CONF_PROGRAM)) is not None:
        prog = await cg.get_variable(CORE.config[DOMAIN][CONF_PROGRAM][CONF_ID])
        var = await switch.new_switch(conf)
        await cg.register_parented(var, prog)
        cg.add(prog.set_enabled_switch(var))
