import esphome.codegen as cg
from esphome.components import sensor
from esphome.types import ConfigType

from .. import (
    BYTE_SCHEMA,
    CONF_BYTE,
    CONF_FIELD,
    CONF_JEBAO_ID,
    CONF_SCHEDULE_BYTE,
    FIELD_SCHEMA,
    HUB_CHILD_SCHEMA,
    SCHEDULE_SCHEMA,
    final_validate_platform,
    jebao_ns,
    platform_schema,
)

DEPENDENCIES = ["jebao"]

JebaoSensor = jebao_ns.class_("JebaoSensor", sensor.Sensor)
JebaoDoserSensor = jebao_ns.class_("JebaoDoserSensor", sensor.Sensor)
JebaoDoserDailyVolumeSensor = jebao_ns.class_(
    "JebaoDoserDailyVolumeSensor", sensor.Sensor
)

# Pump: the value of one status field
_FIELD_SCHEMA = sensor.sensor_schema(JebaoSensor, accuracy_decimals=0).extend(
    FIELD_SCHEMA
)

# Gizwits: the value of one status byte
_BYTE_SCHEMA = sensor.sensor_schema(JebaoDoserSensor, accuracy_decimals=0).extend(
    BYTE_SCHEMA
)
# Gizwits: the volumes of one schedule added up, computed on the ESP
_SCHEDULE_SCHEMA = sensor.sensor_schema(
    JebaoDoserDailyVolumeSensor, unit_of_measurement="mL", accuracy_decimals=0
).extend(SCHEDULE_SCHEMA)


def _datapoint_schema(config: ConfigType) -> ConfigType:
    if CONF_SCHEDULE_BYTE in config:
        return _SCHEDULE_SCHEMA(config)
    return _BYTE_SCHEMA(config)


CONFIG_SCHEMA = platform_schema(_FIELD_SCHEMA, HUB_CHILD_SCHEMA, _datapoint_schema)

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
    elif CONF_SCHEDULE_BYTE in config:
        var = await sensor.new_sensor(config)
        await cg.register_parented(var, parent)
        cg.add(var.set_schedule(config[CONF_SCHEDULE_BYTE]))
