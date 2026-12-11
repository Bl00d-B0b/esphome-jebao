import esphome.codegen as cg
from esphome.components import binary_sensor
import esphome.config_validation as cv
from esphome.const import DEVICE_CLASS_PROBLEM, ENTITY_CATEGORY_DIAGNOSTIC
from esphome.types import ConfigType

from .. import (
    CONF_JEBAO_ID,
    FIELD_PROGRAM,
    HUB_CHILD_SCHEMA,
    MDP_FIELD_PROGRAM,
    MODEL_MDP,
    final_validate_model_keys,
    hub_model,
    jebao_ns,
)

DEPENDENCIES = ["jebao"]

JebaoFieldBinarySensor = jebao_ns.class_(
    "JebaoFieldBinarySensor", binary_sensor.BinarySensor
)

JebaoDoserBinarySensor = jebao_ns.class_(
    "JebaoDoserBinarySensor", binary_sensor.BinarySensor
)

# the main board's program flag (MDP: TimerON), on while the program runs a slot
CONF_TIMER_ON = "timer_on"
# MD-4: OpenCircuit alert (byte 790)
CONF_OPEN_CIRCUIT = "open_circuit"
MD4_OPEN_CIRCUIT_BYTE = 790

CONFIG_SCHEMA = HUB_CHILD_SCHEMA.extend(
    {
        cv.Optional(CONF_TIMER_ON): binary_sensor.binary_sensor_schema(
            JebaoFieldBinarySensor,
            icon="mdi:calendar-clock",
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_OPEN_CIRCUIT): binary_sensor.binary_sensor_schema(
            JebaoDoserBinarySensor,
            device_class=DEVICE_CLASS_PROBLEM,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
    }
)


FINAL_VALIDATE_SCHEMA = final_validate_model_keys(
    {CONF_TIMER_ON},
    {CONF_OPEN_CIRCUIT},
    {CONF_TIMER_ON},
)


async def to_code(config: ConfigType) -> None:
    parent = await cg.get_variable(config[CONF_JEBAO_ID])
    if (conf := config.get(CONF_OPEN_CIRCUIT)) is not None:
        var = await binary_sensor.new_binary_sensor(conf)
        await cg.register_parented(var, parent)
        cg.add(var.set_offset(MD4_OPEN_CIRCUIT_BYTE))
    if (conf := config.get(CONF_TIMER_ON)) is not None:
        var = await binary_sensor.new_binary_sensor(conf)
        await cg.register_parented(var, parent)
        cg.add(
            var.set_field(
                MDP_FIELD_PROGRAM if hub_model() == MODEL_MDP else FIELD_PROGRAM
            )
        )
