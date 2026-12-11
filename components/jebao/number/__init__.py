import esphome.codegen as cg
from esphome.components import number
import esphome.config_validation as cv
from esphome.const import ENTITY_CATEGORY_CONFIG, UNIT_MINUTE, UNIT_PERCENT
from esphome.types import ConfigType

from .. import (
    CONF_JEBAO_ID,
    FIELD_FEED_TIME,
    FIELD_FLOW,
    FIELD_FREQUENCY,
    FLOW_MAX,
    FLOW_MIN,
    FREQUENCY_MAX,
    FREQUENCY_MIN,
    HUB_CHILD_SCHEMA,
    MD4_CHANNELS,
    MDP_FIELD_FEED_TIME,
    MDP_FIELD_SPEED,
    MDP_SPEED_MAX,
    MDP_SPEED_MIN,
    MODEL_MD4,
    MODEL_MDP,
    final_validate_model_keys,
    hub_model,
    jebao_ns,
)

DEPENDENCIES = ["jebao"]

JebaoNumber = jebao_ns.class_("JebaoNumber", number.Number)
JebaoDoserNumber = jebao_ns.class_("JebaoDoserNumber", number.Number)

# key: (status field, min, max, schema options)
TYPES = {
    "flow": (
        FIELD_FLOW,
        FLOW_MIN,
        FLOW_MAX,
        {"icon": "mdi:pump", "unit_of_measurement": UNIT_PERCENT},
    ),
    # wave speed
    "frequency": (
        FIELD_FREQUENCY,
        FREQUENCY_MIN,
        FREQUENCY_MAX,
        {"icon": "mdi:sine-wave", "unit_of_measurement": UNIT_PERCENT},
    ),
    "feed_time": (
        FIELD_FEED_TIME,
        1,
        60,
        {
            "icon": "mdi:timer-outline",
            "unit_of_measurement": UNIT_MINUTE,
            "entity_category": ENTITY_CATEGORY_CONFIG,
        },
    ),
}

# MDP, key: (status field, min, max); schema options as the MOW key of the same name
MDP_TYPES = {
    # Motor_Speed, the manual speed; kept while the pump is off
    "speed": (MDP_FIELD_SPEED, MDP_SPEED_MIN, MDP_SPEED_MAX),
    "feed_time": (MDP_FIELD_FEED_TIME, 1, 60),
}
MDP_SPEED_OPTIONS = {"icon": "mdi:pump", "unit_of_measurement": UNIT_PERCENT}

UNIT_DAY = "d"
UNIT_MILLILITER = "mL"

# MD-4, key: (attribute id, byte, min, max, step, schema options)
MD4_TYPES = {
    # IntervalTN: 0 = every day, N = skip N days (dose every N + 1 days); restarts after a power loss
    **{
        f"interval_{n}": (
            19 + n,
            3 + n,
            0,
            30,
            1,
            {
                "icon": "mdi:calendar-refresh",
                "unit_of_measurement": UNIT_DAY,
                "entity_category": ENTITY_CATEGORY_CONFIG,
            },
        )
        for n in range(1, MD4_CHANNELS + 1)
    },
    # Calib1, the volume of a calibration run
    "calibration_volume": (
        28,
        12,
        10,
        100,
        1,
        {
            "icon": "mdi:beaker-outline",
            "unit_of_measurement": UNIT_MILLILITER,
            "entity_category": ENTITY_CATEGORY_CONFIG,
        },
    ),
}

CONFIG_SCHEMA = HUB_CHILD_SCHEMA.extend(
    {
        **{
            cv.Optional(key): number.number_schema(JebaoNumber, **opts)
            for key, (_, _, _, opts) in TYPES.items()
        },
        **{
            cv.Optional(key): number.number_schema(JebaoDoserNumber, **opts)
            for key, (_, _, _, _, _, opts) in MD4_TYPES.items()
        },
        cv.Optional("speed"): number.number_schema(JebaoNumber, **MDP_SPEED_OPTIONS),
    }
)

FINAL_VALIDATE_SCHEMA = final_validate_model_keys(
    set(TYPES), set(MD4_TYPES), set(MDP_TYPES)
)


async def to_code(config: ConfigType) -> None:
    parent = await cg.get_variable(config[CONF_JEBAO_ID])
    if hub_model() == MODEL_MD4:
        for key, (attr, offset, min_value, max_value, step, _) in MD4_TYPES.items():
            if (conf := config.get(key)) is None:
                continue
            var = await number.new_number(
                conf, min_value=min_value, max_value=max_value, step=step
            )
            await cg.register_parented(var, parent)
            cg.add(var.set_attr(attr, offset))
        return
    if hub_model() == MODEL_MDP:
        for key, (field, min_value, max_value) in MDP_TYPES.items():
            if (conf := config.get(key)) is None:
                continue
            var = await number.new_number(
                conf, min_value=min_value, max_value=max_value, step=1
            )
            await cg.register_parented(var, parent)
            cg.add(var.set_field(field))
        return
    for key, (field, min_value, max_value, _) in TYPES.items():
        if (conf := config.get(key)) is None:
            continue
        var = await number.new_number(
            conf, min_value=min_value, max_value=max_value, step=1
        )
        await cg.register_parented(var, parent)
        cg.add(var.set_field(field))
