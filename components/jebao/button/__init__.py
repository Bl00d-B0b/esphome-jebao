import esphome.codegen as cg
from esphome.components import button
import esphome.config_validation as cv
from esphome.types import ConfigType

from .. import CONF_JEBAO_ID, HUB_CHILD_SCHEMA, final_validate_model_keys, jebao_ns

DEPENDENCIES = ["jebao"]

JebaoDoserSyncClockButton = jebao_ns.class_("JebaoDoserSyncClockButton", button.Button)

# MD-4: also runs by itself after boot, daily at 03:00 and on a UTC offset change
CONF_SYNC_CLOCK = "sync_clock"

CONFIG_SCHEMA = HUB_CHILD_SCHEMA.extend(
    {
        cv.Optional(CONF_SYNC_CLOCK): button.button_schema(
            JebaoDoserSyncClockButton, icon="mdi:clock-check-outline"
        ),
    }
)

FINAL_VALIDATE_SCHEMA = final_validate_model_keys(set(), {CONF_SYNC_CLOCK})


async def to_code(config: ConfigType) -> None:
    parent = await cg.get_variable(config[CONF_JEBAO_ID])
    if (conf := config.get(CONF_SYNC_CLOCK)) is not None:
        var = await button.new_button(conf)
        await cg.register_parented(var, parent)
