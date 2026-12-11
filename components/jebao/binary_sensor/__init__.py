import esphome.codegen as cg
from esphome.components import binary_sensor
import esphome.config_validation as cv
from esphome.const import DEVICE_CLASS_PROBLEM, ENTITY_CATEGORY_DIAGNOSTIC
from esphome.types import ConfigType

from .. import (
    CONF_FIELD,
    CONF_JEBAO_ID,
    FIELD_SCHEMA,
    HUB_CHILD_SCHEMA,
    final_validate_platform,
    jebao_ns,
    platform_schema,
)

DEPENDENCIES = ["jebao"]

JebaoFieldBinarySensor = jebao_ns.class_(
    "JebaoFieldBinarySensor", binary_sensor.BinarySensor
)

JebaoDoserBinarySensor = jebao_ns.class_(
    "JebaoDoserBinarySensor", binary_sensor.BinarySensor
)

CONF_BITMASK = "bitmask"
# MD-4: OpenCircuit alert (byte 790)
CONF_OPEN_CIRCUIT = "open_circuit"
MD4_OPEN_CIRCUIT_BYTE = 790

# Pump: one status field, on while any bit of the mask is set
_FIELD_SCHEMA = (
    binary_sensor.binary_sensor_schema(JebaoFieldBinarySensor)
    .extend(FIELD_SCHEMA)
    .extend({cv.Optional(CONF_BITMASK, default=0xFF): cv.int_range(min=1, max=0xFF)})
)

_MD4_SCHEMA = HUB_CHILD_SCHEMA.extend(
    {
        cv.Optional(CONF_OPEN_CIRCUIT): binary_sensor.binary_sensor_schema(
            JebaoDoserBinarySensor,
            device_class=DEVICE_CLASS_PROBLEM,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
    }
)

CONFIG_SCHEMA = platform_schema(_FIELD_SCHEMA, _MD4_SCHEMA)

FINAL_VALIDATE_SCHEMA = final_validate_platform({CONF_OPEN_CIRCUIT})


async def to_code(config: ConfigType) -> None:
    parent = await cg.get_variable(config[CONF_JEBAO_ID])
    if CONF_FIELD in config:
        var = await binary_sensor.new_binary_sensor(config)
        await cg.register_parented(var, parent)
        cg.add(var.set_field(config[CONF_FIELD], config[CONF_BITMASK]))
        return
    if (conf := config.get(CONF_OPEN_CIRCUIT)) is not None:
        var = await binary_sensor.new_binary_sensor(conf)
        await cg.register_parented(var, parent)
        cg.add(var.set_offset(MD4_OPEN_CIRCUIT_BYTE))
