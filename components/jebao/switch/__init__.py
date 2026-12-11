import esphome.codegen as cg
from esphome.components import switch
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_INVERTED, ENTITY_CATEGORY_CONFIG
from esphome.core import CORE
import esphome.final_validate as fv
from esphome.types import ConfigType

from .. import (
    CONF_FIELD,
    CONF_JEBAO_ID,
    CONF_PROGRAM,
    DOMAIN,
    FIELD_SCHEMA,
    HUB_CHILD_SCHEMA,
    MD4_CHANNELS,
    ProgramSwitch,
    final_validate_platform,
    jebao_ns,
    platform_schema,
)

DEPENDENCIES = ["jebao"]

JebaoSwitch = jebao_ns.class_("JebaoSwitch", switch.Switch)
JebaoDoserSwitch = jebao_ns.class_("JebaoDoserSwitch", switch.Switch)

# MD-4, key: (attribute id = bit offset, icon, entity category)
MD4_TYPES = {
    "power": (0, "mdi:power", None),
    **{
        # channelN: manual mode, pumps while on; stays off while a scheduled dose runs
        f"channel_{n}": (n, "mdi:water-pump", None)
        for n in range(1, MD4_CHANNELS + 1)
    },
    # per-channel dosing schedule (TimerNON)
    **{
        f"schedule_{n}": (8 + n, "mdi:calendar-clock", ENTITY_CATEGORY_CONFIG)
        for n in range(1, MD4_CHANNELS + 1)
    },
    # CALSW: pumps on the calibration channel until switched off (never automate)
    "calibration_run": (17, "mdi:tune-vertical", None),
}


def _schema(cls, icon=None, category=None):
    # The main board holds the state: never send a restored or default state at boot
    opts = {"default_restore_mode": "DISABLED"}
    if icon is not None:
        opts["icon"] = icon
    if category is not None:
        opts["entity_category"] = category
    return switch.switch_schema(cls, **opts)


# Pump: one on/off field (1 / 0)
_FIELD_SCHEMA = _schema(JebaoSwitch).extend(FIELD_SCHEMA)

_KEYED_SCHEMA = HUB_CHILD_SCHEMA.extend(
    {
        **{
            cv.Optional(key): _schema(JebaoDoserSwitch, icon, category)
            for key, (_, icon, category) in MD4_TYPES.items()
        },
        # pump: the program on/off, kept on the ESP
        cv.Optional(CONF_PROGRAM): _schema(ProgramSwitch, "mdi:calendar-clock").extend(
            {cv.Optional(CONF_INVERTED): cv.invalid("This switch cannot be inverted")}
        ),
    }
)

CONFIG_SCHEMA = platform_schema(_FIELD_SCHEMA, _KEYED_SCHEMA)

_final_validate_platform = final_validate_platform(
    set(MD4_TYPES), {CONF_PROGRAM}, writable=True
)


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
    for key, (attr, _, _) in MD4_TYPES.items():
        if (conf := config.get(key)) is None:
            continue
        var = await switch.new_switch(conf)
        await cg.register_parented(var, parent)
        cg.add(var.set_attr(attr))
    if (conf := config.get(CONF_PROGRAM)) is not None:
        prog = await cg.get_variable(CORE.config[DOMAIN][CONF_PROGRAM][CONF_ID])
        var = await switch.new_switch(conf)
        await cg.register_parented(var, prog)
        cg.add(prog.set_enabled_switch(var))
