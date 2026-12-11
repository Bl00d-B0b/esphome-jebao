import esphome.codegen as cg
from esphome.components import sensor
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

JebaoSerialSensor = jebao_ns.class_("JebaoSerialSensor", sensor.Sensor)
JebaoGizwitsSensor = jebao_ns.class_("JebaoGizwitsSensor", sensor.Sensor)

# Pump: the value of one status field
_FIELD_SCHEMA = sensor.sensor_schema(JebaoSerialSensor, accuracy_decimals=0).extend(
    FIELD_SCHEMA
)

# Gizwits: the value of one status byte
_BYTE_SCHEMA = sensor.sensor_schema(JebaoGizwitsSensor, accuracy_decimals=0).extend(
    BYTE_SCHEMA
)

CONFIG_SCHEMA = platform_schema(_FIELD_SCHEMA, HUB_CHILD_SCHEMA, _BYTE_SCHEMA)

FINAL_VALIDATE_SCHEMA = final_validate_platform(set())


async def to_code(config: ConfigType) -> None:
    parent = await cg.get_variable(config[CONF_JEBAO_ID])
    if CONF_FIELD in config:
        var = await sensor.new_sensor(config)
        await cg.register_parented(var, parent)
        cg.add(var.set_field(config[CONF_FIELD]))
        return
    if CONF_BYTE in config:
        var = await sensor.new_sensor(config)
        await cg.register_parented(var, parent)
        cg.add(var.set_offset(config[CONF_BYTE]))
