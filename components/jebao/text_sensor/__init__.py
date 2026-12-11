import esphome.codegen as cg
from esphome.components import text_sensor
import esphome.config_validation as cv
from esphome.const import CONF_MODEL, ENTITY_CATEGORY_DIAGNOSTIC
from esphome.types import ConfigType

from .. import (
    AUTO_MODES,
    CONF_JEBAO_ID,
    FIELD_AUTO_MODE,
    FIELD_AUTO_WAVE,
    HUB_CHILD_SCHEMA,
    MD4_CHANNELS,
    MDP_AUTO_MODES,
    MDP_FIELD_AUTO_MODE,
    MODEL_MDP,
    WAVES,
    final_validate_model_keys,
    hub_model,
    jebao_ns,
)

DEPENDENCIES = ["jebao"]

# the error byte as text: OK, or the meaning of each set bit ("Undervoltage, Locked rotor")
CONF_ERROR_MESSAGE = "error_message"
# MD-4: the MCU clock (YMDData / HMSData)
CONF_CLOCK = "clock"
# MD-4: CHnSWTime as "08:00 1ml, 20:30 300ml"
MD4_SCHEDULE_KEYS = {f"schedule_times_{n}": n for n in range(1, MD4_CHANNELS + 1)}

JebaoModelTextSensor = jebao_ns.class_("JebaoModelTextSensor", text_sensor.TextSensor)
JebaoErrorTextSensor = jebao_ns.class_("JebaoErrorTextSensor", text_sensor.TextSensor)
JebaoFieldTextSensor = jebao_ns.class_("JebaoFieldTextSensor", text_sensor.TextSensor)

# auto fields as the main board reports them (the running program slot; kept between slots)
# MOW, key: (status field, names in value order)
TYPES = {
    "auto_mode": (FIELD_AUTO_MODE, AUTO_MODES),
    "auto_wave": (FIELD_AUTO_WAVE, WAVES),
}
# MDP
MDP_TYPES = {
    "auto_mode": (MDP_FIELD_AUTO_MODE, MDP_AUTO_MODES),
}
JebaoDoserClockTextSensor = jebao_ns.class_(
    "JebaoDoserClockTextSensor", text_sensor.TextSensor
)
JebaoDoserScheduleTextSensor = jebao_ns.class_(
    "JebaoDoserScheduleTextSensor", text_sensor.TextSensor
)

CONFIG_SCHEMA = HUB_CHILD_SCHEMA.extend(
    {
        cv.Optional(CONF_MODEL): text_sensor.text_sensor_schema(
            JebaoModelTextSensor,
            icon="mdi:information-outline",
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_ERROR_MESSAGE): text_sensor.text_sensor_schema(
            JebaoErrorTextSensor,
            icon="mdi:alert-circle",
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        **{
            cv.Optional(key): text_sensor.text_sensor_schema(
                JebaoFieldTextSensor,
                icon="mdi:calendar-clock",
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            )
            for key in TYPES
        },
        cv.Optional(CONF_CLOCK): text_sensor.text_sensor_schema(
            JebaoDoserClockTextSensor,
            icon="mdi:clock-outline",
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        **{
            cv.Optional(key): text_sensor.text_sensor_schema(
                JebaoDoserScheduleTextSensor,
                icon="mdi:calendar-text",
            )
            for key in MD4_SCHEDULE_KEYS
        },
    }
)

FINAL_VALIDATE_SCHEMA = final_validate_model_keys(
    {CONF_MODEL, CONF_ERROR_MESSAGE, *TYPES},
    {CONF_MODEL, CONF_CLOCK, *MD4_SCHEDULE_KEYS},
    {CONF_MODEL, CONF_ERROR_MESSAGE, *MDP_TYPES},
)


async def to_code(config: ConfigType) -> None:
    parent = await cg.get_variable(config[CONF_JEBAO_ID])
    for key in (CONF_MODEL, CONF_ERROR_MESSAGE, CONF_CLOCK):
        if (conf := config.get(key)) is not None:
            var = await text_sensor.new_text_sensor(conf)
            await cg.register_parented(var, parent)
            cg.add(var.register_listener())
    for key, n in MD4_SCHEDULE_KEYS.items():
        if (conf := config.get(key)) is not None:
            var = await text_sensor.new_text_sensor(conf)
            await cg.register_parented(var, parent)
            cg.add(var.set_channel(n))
    types = MDP_TYPES if hub_model() == MODEL_MDP else TYPES
    for key, (field, names) in types.items():
        if (conf := config.get(key)) is not None:
            var = await text_sensor.new_text_sensor(conf)
            await cg.register_parented(var, parent)
            cg.add(var.set_field(field, names))
