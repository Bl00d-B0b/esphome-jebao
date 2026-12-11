import esphome.codegen as cg
from esphome.components import binary_sensor
import esphome.config_validation as cv
from esphome.types import ConfigType

from .. import (
    BYTE_SCHEMA,
    CONF_BYTE,
    CONF_FIELD,
    CONF_JEBAO_ID,
    FIELD_SCHEMA,
    HUB_CHILD_SCHEMA,
    final_validate_platform,
    jebao_ns,
    platform_schema,
)

DEPENDENCIES = ["jebao"]

JebaoSerialBinarySensor = jebao_ns.class_(
    "JebaoSerialBinarySensor", binary_sensor.BinarySensor
)

JebaoGizwitsBinarySensor = jebao_ns.class_(
    "JebaoGizwitsBinarySensor", binary_sensor.BinarySensor
)

CONF_BITMASK = "bitmask"
_BITMASK_SCHEMA = {
    cv.Optional(CONF_BITMASK, default=0xFF): cv.int_range(min=1, max=0xFF)
}

# Pump: one status field, on while any bit of the mask is set
_FIELD_SCHEMA = (
    binary_sensor.binary_sensor_schema(JebaoSerialBinarySensor)
    .extend(FIELD_SCHEMA)
    .extend(_BITMASK_SCHEMA)
)

# Gizwits: one status byte, on while any bit of the mask is set
_DATAPOINT_SCHEMA = (
    binary_sensor.binary_sensor_schema(JebaoGizwitsBinarySensor)
    .extend(BYTE_SCHEMA)
    .extend(_BITMASK_SCHEMA)
)

CONFIG_SCHEMA = platform_schema(_FIELD_SCHEMA, HUB_CHILD_SCHEMA, _DATAPOINT_SCHEMA)

FINAL_VALIDATE_SCHEMA = final_validate_platform(set())


async def to_code(config: ConfigType) -> None:
    parent = await cg.get_variable(config[CONF_JEBAO_ID])
    if CONF_FIELD in config:
        var = await binary_sensor.new_binary_sensor(config)
        await cg.register_parented(var, parent)
        cg.add(var.set_field(config[CONF_FIELD], config[CONF_BITMASK]))
        return
    if CONF_BYTE in config:
        var = await binary_sensor.new_binary_sensor(config)
        await cg.register_parented(var, parent)
        cg.add(var.set_datapoint(config[CONF_BYTE], config[CONF_BITMASK]))
