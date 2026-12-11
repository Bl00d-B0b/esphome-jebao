import esphome.codegen as cg
from esphome.components import sensor
import esphome.config_validation as cv
from esphome.const import (
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    UNIT_PERCENT,
    UNIT_SECOND,
)
from esphome.types import ConfigType

from .. import (
    CONF_JEBAO_ID,
    FIELD_AUTO_FLOW,
    FIELD_AUTO_FREQUENCY,
    HUB_CHILD_SCHEMA,
    MD4_CHANNELS,
    MDP_FIELD_AUTO_GEARS,
    MODEL_MD4,
    MODEL_MDP,
    final_validate_model_keys,
    hub_model,
    jebao_ns,
)

DEPENDENCIES = ["jebao"]

JebaoSensor = jebao_ns.class_("JebaoSensor", sensor.Sensor)
JebaoDoserSensor = jebao_ns.class_("JebaoDoserSensor", sensor.Sensor)
JebaoDoserDailyVolumeSensor = jebao_ns.class_(
    "JebaoDoserDailyVolumeSensor", sensor.Sensor
)

# a state class makes Home Assistant show the values as integers (16, not 16.0)
_DIAG = {
    "accuracy_decimals": 0,
    "state_class": STATE_CLASS_MEASUREMENT,
    "entity_category": ENTITY_CATEGORY_DIAGNOSTIC,
}

# the error byte as the main board reports it (bits 0-5; 0 = no error, bit 4 = LCD ER04)
_ERROR_CODE = {"icon": "mdi:alert", **_DIAG}

# auto fields as the main board reports them (the running program slot; kept between slots)
# MOW, key: (status field, schema options)
TYPES = {
    "error_code": (jebao_ns.FIELD_ERROR, _ERROR_CODE),
    # Feed slot: the feed minutes, Stop slot: 0
    "auto_flow": (
        FIELD_AUTO_FLOW,
        {"icon": "mdi:pump", "unit_of_measurement": UNIT_PERCENT, **_DIAG},
    ),
    "auto_frequency": (
        FIELD_AUTO_FREQUENCY,
        {"icon": "mdi:sine-wave", "unit_of_measurement": UNIT_PERCENT, **_DIAG},
    ),
}
# MDP
MDP_TYPES = {
    "error_code": (jebao_ns.MDP_FIELD_ERROR, _ERROR_CODE),
    # 0 in Stop and Feed slots
    "auto_gears": (
        MDP_FIELD_AUTO_GEARS,
        {"icon": "mdi:pump", "unit_of_measurement": UNIT_PERCENT, **_DIAG},
    ),
}

# MD-4, key: (byte, schema options)
MD4_TYPES = {
    # time1: seconds of the last calibration run (one value for all channels)
    "last_calibration_duration": (
        789,
        {"icon": "mdi:timer-outline", "unit_of_measurement": UNIT_SECOND, **_DIAG},
    ),
}
# MD-4: sum of the channel's schedule slots
MD4_DAILY_KEYS = {f"daily_volume_{n}": n for n in range(1, MD4_CHANNELS + 1)}

CONFIG_SCHEMA = HUB_CHILD_SCHEMA.extend(
    {
        **{
            cv.Optional(key): sensor.sensor_schema(JebaoDoserSensor, **opts)
            for key, (_, opts) in MD4_TYPES.items()
        },
        **{
            cv.Optional(key): sensor.sensor_schema(
                JebaoDoserDailyVolumeSensor,
                icon="mdi:cup-water",
                unit_of_measurement="mL",
                accuracy_decimals=0,
                state_class=STATE_CLASS_MEASUREMENT,
            )
            for key in MD4_DAILY_KEYS
        },
        **{
            cv.Optional(key): sensor.sensor_schema(JebaoSensor, **opts)
            for key, (_, opts) in (MDP_TYPES | TYPES).items()
        },
    }
)

FINAL_VALIDATE_SCHEMA = final_validate_model_keys(
    set(TYPES), set(MD4_TYPES) | set(MD4_DAILY_KEYS), set(MDP_TYPES)
)


async def to_code(config: ConfigType) -> None:
    parent = await cg.get_variable(config[CONF_JEBAO_ID])
    if hub_model() == MODEL_MD4:
        for key, (offset, _) in MD4_TYPES.items():
            if (conf := config.get(key)) is None:
                continue
            var = await sensor.new_sensor(conf)
            await cg.register_parented(var, parent)
            cg.add(var.set_offset(offset))
        for key, n in MD4_DAILY_KEYS.items():
            if (conf := config.get(key)) is None:
                continue
            var = await sensor.new_sensor(conf)
            await cg.register_parented(var, parent)
            cg.add(var.set_channel(n))
        return
    types = MDP_TYPES if hub_model() == MODEL_MDP else TYPES
    for key, (field, _) in types.items():
        if (conf := config.get(key)) is None:
            continue
        var = await sensor.new_sensor(conf)
        await cg.register_parented(var, parent)
        cg.add(var.set_field(field))
