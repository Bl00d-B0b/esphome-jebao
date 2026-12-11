import esphome.codegen as cg
from esphome.components import number
import esphome.config_validation as cv
from esphome.const import (
    CONF_MAX_VALUE,
    CONF_MIN_VALUE,
    CONF_STEP,
    ENTITY_CATEGORY_CONFIG,
)
from esphome.types import ConfigType

from .. import (
    CONF_FIELD,
    CONF_JEBAO_ID,
    FIELD_SCHEMA,
    HUB_CHILD_SCHEMA,
    MD4_CHANNELS,
    final_validate_platform,
    jebao_ns,
    platform_schema,
)

DEPENDENCIES = ["jebao"]

JebaoNumber = jebao_ns.class_("JebaoNumber", number.Number)
JebaoDoserNumber = jebao_ns.class_("JebaoDoserNumber", number.Number)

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


def _check_range(config: ConfigType) -> ConfigType:
    if config[CONF_MIN_VALUE] >= config[CONF_MAX_VALUE]:
        raise cv.Invalid("min_value must be below max_value", path=[CONF_MIN_VALUE])
    return config


# Pump: one byte field
_FIELD_SCHEMA = cv.All(
    number.number_schema(JebaoNumber)
    .extend(FIELD_SCHEMA)
    .extend(
        {
            cv.Required(CONF_MIN_VALUE): cv.uint8_t,
            cv.Required(CONF_MAX_VALUE): cv.uint8_t,
            cv.Optional(CONF_STEP, default=1): cv.int_range(min=1, max=255),
        }
    ),
    _check_range,
)

_MD4_SCHEMA = HUB_CHILD_SCHEMA.extend(
    {
        cv.Optional(key): number.number_schema(JebaoDoserNumber, **opts)
        for key, (_, _, _, _, _, opts) in MD4_TYPES.items()
    }
)

CONFIG_SCHEMA = platform_schema(_FIELD_SCHEMA, _MD4_SCHEMA)

FINAL_VALIDATE_SCHEMA = final_validate_platform(set(MD4_TYPES), writable=True)


async def to_code(config: ConfigType) -> None:
    parent = await cg.get_variable(config[CONF_JEBAO_ID])
    if CONF_FIELD in config:
        var = await number.new_number(
            config,
            min_value=config[CONF_MIN_VALUE],
            max_value=config[CONF_MAX_VALUE],
            step=config[CONF_STEP],
        )
        await cg.register_parented(var, parent)
        cg.add(var.set_field(config[CONF_FIELD]))
        return
    for key, (attr, offset, min_value, max_value, step, _) in MD4_TYPES.items():
        if (conf := config.get(key)) is None:
            continue
        var = await number.new_number(
            conf, min_value=min_value, max_value=max_value, step=step
        )
        await cg.register_parented(var, parent)
        cg.add(var.set_attr(attr, offset))
