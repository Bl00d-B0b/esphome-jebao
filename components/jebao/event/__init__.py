import esphome.codegen as cg
from esphome.components import event
import esphome.config_validation as cv
from esphome.const import ENTITY_CATEGORY_DIAGNOSTIC
from esphome.types import ConfigType

from .. import CONF_JEBAO_ID, HUB_CHILD_SCHEMA, final_validate_model_keys, jebao_ns

DEPENDENCIES = ["jebao"]

JebaoDoserRequestEvent = jebao_ns.class_("JebaoDoserRequestEvent", event.Event)

# MD-4: the doser's Wi-Fi key, Gizwits 0x09 (config mode) and 0x0B (reset); never acted on
CONF_WIFI_KEY = "wifi_key"
WIFI_REQUESTS = ["config", "reset"]

CONFIG_SCHEMA = HUB_CHILD_SCHEMA.extend(
    {
        cv.Optional(CONF_WIFI_KEY): event.event_schema(
            JebaoDoserRequestEvent,
            icon="mdi:wifi-cog",
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
    }
)

FINAL_VALIDATE_SCHEMA = final_validate_model_keys(set(), {CONF_WIFI_KEY}, set())


async def to_code(config: ConfigType) -> None:
    parent = await cg.get_variable(config[CONF_JEBAO_ID])
    if (conf := config.get(CONF_WIFI_KEY)) is not None:
        var = await event.new_event(conf, event_types=WIFI_REQUESTS)
        await cg.register_parented(var, parent)
        cg.add(var.register_listener())
