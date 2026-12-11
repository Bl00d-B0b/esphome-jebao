import esphome.codegen as cg
from esphome.components import switch
import esphome.config_validation as cv
from esphome.const import CONF_ID, ENTITY_CATEGORY_CONFIG
from esphome.core import CORE
import esphome.final_validate as fv
from esphome.types import ConfigType

from .. import (
    CONF_JEBAO_ID,
    CONF_PROGRAM,
    DOMAIN,
    FIELD_FEED,
    FIELD_POWER,
    HUB_CHILD_SCHEMA,
    MD4_CHANNELS,
    MDP_FIELD_FEED,
    MDP_FIELD_POWER,
    MODEL_MD4,
    MODEL_MDP,
    ProgramSwitch,
    final_validate_model_keys,
    hub_model,
    jebao_ns,
)

DEPENDENCIES = ["jebao"]

JebaoSwitch = jebao_ns.class_("JebaoSwitch", switch.Switch)
JebaoDoserSwitch = jebao_ns.class_("JebaoDoserSwitch", switch.Switch)

# MOW, key: (status field, icon)
TYPES = {
    "power": (FIELD_POWER, "mdi:power"),
    # feed pause for the feed time; the main board times it and turns it off
    "feed": (FIELD_FEED, "mdi:fish"),
}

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


# MDP, key: status field
MDP_TYPES = {"power": MDP_FIELD_POWER, "feed": MDP_FIELD_FEED}


def _schema(cls, icon, category):
    opts = {"icon": icon, "default_restore_mode": "DISABLED"}
    if category is not None:
        opts["entity_category"] = category
    return switch.switch_schema(cls, **opts)


# The main board holds the state: never send a restored or default state at boot
CONFIG_SCHEMA = HUB_CHILD_SCHEMA.extend(
    {
        **{
            cv.Optional(key): _schema(JebaoDoserSwitch, icon, category)
            for key, (_, icon, category) in MD4_TYPES.items()
        },
        **{
            cv.Optional(key): _schema(JebaoSwitch, icon, None)
            for key, (_, icon) in TYPES.items()
        },
        cv.Optional(CONF_PROGRAM): _schema(ProgramSwitch, "mdi:calendar-clock", None),
    }
)

_final_validate_keys = final_validate_model_keys(
    set(TYPES) | {CONF_PROGRAM}, set(MD4_TYPES), set(MDP_TYPES) | {CONF_PROGRAM}
)


def _final_validate(config: ConfigType) -> ConfigType:
    config = _final_validate_keys(config)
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
    if hub_model() == MODEL_MD4:
        for key, (attr, _, _) in MD4_TYPES.items():
            if (conf := config.get(key)) is None:
                continue
            # "power" is declared with the MOW class
            conf[CONF_ID].type = JebaoDoserSwitch
            var = await switch.new_switch(conf)
            await cg.register_parented(var, parent)
            cg.add(var.set_attr(attr))
        return
    if hub_model() == MODEL_MDP:
        for key, field in MDP_TYPES.items():
            if (conf := config.get(key)) is None:
                continue
            var = await switch.new_switch(conf)
            await cg.register_parented(var, parent)
            cg.add(var.set_field(field))
    else:
        for key, (field, _) in TYPES.items():
            if (conf := config.get(key)) is None:
                continue
            var = await switch.new_switch(conf)
            await cg.register_parented(var, parent)
            cg.add(var.set_field(field))
    if (conf := config.get(CONF_PROGRAM)) is not None:
        prog = await cg.get_variable(CORE.config[DOMAIN][CONF_PROGRAM][CONF_ID])
        var = await switch.new_switch(conf)
        await cg.register_parented(var, prog)
        cg.add(prog.set_enabled_switch(var))
