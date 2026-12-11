import esphome.codegen as cg
from esphome.components import select
import esphome.config_validation as cv
from esphome.const import ENTITY_CATEGORY_CONFIG
from esphome.types import ConfigType

from .. import (
    CONF_JEBAO_ID,
    FIELD_LINKAGE,
    FIELD_MODE,
    FIELD_WAVE,
    HUB_CHILD_SCHEMA,
    MODEL_MD4,
    WAVES,
    final_validate_model_keys,
    hub_channels,
    hub_model,
    jebao_ns,
)

DEPENDENCIES = ["jebao"]

JebaoSelect = jebao_ns.class_("JebaoSelect", select.Select)
JebaoDoserSelect = jebao_ns.class_("JebaoDoserSelect", select.Select)

# MD-4: CALSet, the channel the calibration runs on
CONF_CALIBRATION_CHANNEL = "calibration_channel"

# key: (status field, icon, options in value order)
TYPES = {
    "mode": (FIELD_MODE, "mdi:sine-wave", ["Classic", "Sine", "Random", "Constant"]),
    # used in Classic; the main board picks Cross-flow when Classic is entered
    "wave": (FIELD_WAVE, "mdi:waves", WAVES),
    "linkage": (FIELD_LINKAGE, "mdi:link-variant", ["Independent", "Master", "Slave"]),
}

CONFIG_SCHEMA = HUB_CHILD_SCHEMA.extend(
    {
        **{
            cv.Optional(key): select.select_schema(JebaoSelect, icon=icon)
            for key, (_, icon, _) in TYPES.items()
        },
        cv.Optional(CONF_CALIBRATION_CHANNEL): select.select_schema(
            JebaoDoserSelect,
            icon="mdi:tune-vertical",
            entity_category=ENTITY_CATEGORY_CONFIG,
        ),
    }
)

FINAL_VALIDATE_SCHEMA = final_validate_model_keys(
    set(TYPES), {CONF_CALIBRATION_CHANNEL}
)


async def to_code(config: ConfigType) -> None:
    parent = await cg.get_variable(config[CONF_JEBAO_ID])
    if hub_model() == MODEL_MD4:
        if (conf := config.get(CONF_CALIBRATION_CHANNEL)) is not None:
            options = [f"Channel {n}" for n in range(1, hub_channels() + 1)]
            var = await select.new_select(conf, options=options)
            await cg.register_parented(var, parent)
            cg.add(var.register_listener())
        return
    for key, (field, _, options) in TYPES.items():
        if (conf := config.get(key)) is None:
            continue
        var = await select.new_select(conf, options=options)
        await cg.register_parented(var, parent)
        cg.add(var.set_field(field))
