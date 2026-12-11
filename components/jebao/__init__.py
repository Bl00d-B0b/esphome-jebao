from collections.abc import Callable

import esphome.codegen as cg
from esphome.components import (
    datetime as datetime_,
    number as number_,
    select as select_,
    switch as switch_,
    time,
    uart,
)
import esphome.config_validation as cv
from esphome.const import (
    CONF_ACTION,
    CONF_DEVICE_ID,
    CONF_ID,
    CONF_MODEL,
    CONF_NAME,
    CONF_RX_BUFFER_SIZE,
    CONF_TIME_ID,
    CONF_UART_ID,
    ENTITY_CATEGORY_CONFIG,
    UNIT_PERCENT,
)
from esphome.core import CORE
import esphome.final_validate as fv
from esphome.types import ConfigType

CODEOWNERS = ["@Bl00d-B0b"]
DEPENDENCIES = ["uart"]
DOMAIN = "jebao"

CONF_JEBAO_ID = "jebao_id"
CONF_PROGRAM = "program"
CONF_SLOTS = "slots"
CONF_SLOT_ENTITIES = "slot_entities"
CONF_SLOT_NAME = "slot_name"
CONF_CHANNELS = "channels"
CONF_MCU_WATCHDOG = "mcu_watchdog"
CONF_MISSED_POLLS = "missed_polls"
CONF_RESET_TIME = "reset_time"
ACTION_REBOOT = "reboot"
ACTION_RESET = "reset"

# Device family; it sets the protocol, the status field map and the entity keys
MODEL_MOW = "mow"
# MD-4 doser: Gizwits serial protocol v4, UART 115200
MODEL_MD4 = "md4"
# MDP return pump: the MOW's F5 0A link with its own status layout
MODEL_MDP = "mdp"
# Gizwits product key of the MD-4 ("4-Head Dosing Pump (WiFi+BLE)"); another key blocks every write
MD4_PRODUCT_KEY = "1aa33c38ba9d4b78a9e7796705b2fad7"
MD4_BAUD_RATE = 115200
# a full status frame is about 800 bytes
MD4_RX_BUFFER_MIN = 1024
# channels of the schema (channelTTL 1-8)
MD4_CHANNELS = 8

jebao_ns = cg.esphome_ns.namespace("jebao")
JebaoHub = jebao_ns.class_("JebaoHub", cg.Component, uart.UARTDevice)
Jebao = jebao_ns.class_("Jebao", JebaoHub)
JebaoDoser = jebao_ns.class_("JebaoDoser", JebaoHub)
JebaoProgram = jebao_ns.class_("JebaoProgram", cg.Component)
ProgramSwitch = jebao_ns.class_("ProgramSwitch", switch_.Switch)
ProgramSelect = jebao_ns.class_("ProgramSelect", select_.Select)
ProgramNumber = jebao_ns.class_("ProgramNumber", number_.Number)
ProgramTime = jebao_ns.class_("ProgramTime", datetime_.TimeEntity)

# MOW: data byte index in the status frame (see StatusField in jebao.h)
FIELD_POWER = 1
FIELD_MODE = 2
FIELD_FLOW = 3
FIELD_FREQUENCY = 4
FIELD_FEED_TIME = 5
FIELD_LINKAGE = 6
FIELD_WAVE = 7
FIELD_FEED = 9
FIELD_PROGRAM = 10
FIELD_AUTO_MODE = 11
FIELD_AUTO_FLOW = 12
FIELD_AUTO_FREQUENCY = 13
FIELD_AUTO_WAVE = 14

# MDP: data byte index in the status frame (see MdpField in jebao.h)
MDP_FIELD_POWER = 1
MDP_FIELD_FEED = 2
MDP_FIELD_SPEED = 3
MDP_FIELD_FEED_TIME = 4
MDP_FIELD_PROGRAM = 6
MDP_FIELD_AUTO_MODE = 7
MDP_FIELD_AUTO_GEARS = 8
# Motor_Speed, as the app's dial
MDP_SPEED_MIN = 30
MDP_SPEED_MAX = 100

# AutoMode values, also the program slot modes
AUTO_MODES = ["Stop", "Classic", "Sine", "Random", "Constant", "Feed"]
WAVES = ["Pulse", "Cross-flow"]
# MDP AutoMode values, also its program slot modes
MDP_AUTO_MODES = ["Stop", "Auto", "Feed"]

# Limits for every flow and frequency entity (manual, auto, program slots): the pump does not run below 30 %
# flow, and the main board ignores frequencies below 5 %.
FLOW_MIN = 30
FLOW_MAX = 100
FREQUENCY_MIN = 5
FREQUENCY_MAX = 100


def AUTO_LOAD(config: ConfigType) -> list[str]:
    if CONF_PROGRAM in config:
        return ["datetime", "number", "select", "switch"]
    return []


_SLOT_SWITCH = switch_.switch_schema(
    ProgramSwitch,
    icon="mdi:calendar-clock",
    entity_category=ENTITY_CATEGORY_CONFIG,
    default_restore_mode="DISABLED",
)
_SLOT_TIME = datetime_.time_schema(ProgramTime)
_SLOT_SELECT = select_.select_schema(
    ProgramSelect, entity_category=ENTITY_CATEGORY_CONFIG
)
_SLOT_NUMBER = number_.number_schema(
    ProgramNumber,
    entity_category=ENTITY_CATEGORY_CONFIG,
    unit_of_measurement=UNIT_PERCENT,
)


def _slot_builder(mdp: bool) -> Callable[[ConfigType], ConfigType]:
    """One entity set per slot, named <slot_name> <n> ..., on the program's device if it has one.
    MDP slots have one number, the Auto slot's gears; MOW slots flow, frequency and wave."""

    def build(config: ConfigType) -> ConfigType:
        slots = []
        for n in range(1, config[CONF_SLOTS] + 1):
            name = f"{config[CONF_SLOT_NAME]} {n}"
            device = (
                {CONF_DEVICE_ID: config[CONF_DEVICE_ID]}
                if CONF_DEVICE_ID in config
                else {}
            )
            time_opts = {"entity_category": ENTITY_CATEGORY_CONFIG, **device}
            slot = {
                "enabled": _SLOT_SWITCH({CONF_NAME: name, **device}),
                "start": _SLOT_TIME({CONF_NAME: f"{name} Start", **time_opts}),
                "end": _SLOT_TIME({CONF_NAME: f"{name} Stop", **time_opts}),
                "mode": _SLOT_SELECT(
                    {CONF_NAME: f"{name} Mode", "icon": "mdi:calendar-clock", **device}
                ),
            }
            if mdp:
                slot["gears"] = _SLOT_NUMBER(
                    {CONF_NAME: f"{name} Gears", "icon": "mdi:pump", **device}
                )
            else:
                # Feed slots pause for Feed Time; Stop sends 0
                slot["flow"] = _SLOT_NUMBER(
                    {CONF_NAME: f"{name} Flow", "icon": "mdi:pump", **device}
                )
                slot["frequency"] = _SLOT_NUMBER(
                    {CONF_NAME: f"{name} Frequency", "icon": "mdi:sine-wave", **device}
                )
                slot["wave"] = _SLOT_SELECT(
                    {CONF_NAME: f"{name} Wave", "icon": "mdi:waves", **device}
                )
            slots.append(slot)
        config[CONF_SLOT_ENTITIES] = slots
        return config

    return build


_PROGRAM_BASE_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(JebaoProgram),
        # stock keeps 48
        cv.Optional(CONF_SLOTS, default=6): cv.int_range(min=1, max=48),
        # slot entity names: "<slot_name> <n> Start" and so on
        cv.Optional(CONF_SLOT_NAME, default="Program"): cv.string_strict,
        # puts the slot entities on a sub-device (esphome: devices:)
        cv.Optional(CONF_DEVICE_ID): cv.string_strict,
    }
).extend(cv.COMPONENT_SCHEMA)


def _empty_dict(value):
    """`program:` with no options."""
    return {} if value is None else value


PROGRAM_SCHEMA = cv.All(_empty_dict, _PROGRAM_BASE_SCHEMA, _slot_builder(mdp=False))
MDP_PROGRAM_SCHEMA = cv.All(_empty_dict, _PROGRAM_BASE_SCHEMA, _slot_builder(mdp=True))


def _program_needs_time(config: ConfigType) -> ConfigType:
    if CONF_PROGRAM in config and CONF_TIME_ID not in config:
        raise cv.Invalid(f"'{CONF_PROGRAM}' needs '{CONF_TIME_ID}'")
    return config


_MISSED_POLLS_SCHEMA = cv.Schema(
    {
        # status requests in a row without an answer (one every 1.5 s)
        cv.Optional(CONF_MISSED_POLLS, default=6): cv.int_range(min=1, max=20),
    }
)

# as on Tuya: left out, no watchdog; each action accepts only the options it uses
MCU_WATCHDOG_SCHEMA = cv.typed_schema(
    {
        ACTION_REBOOT: _MISSED_POLLS_SCHEMA,
        # holds TX low for reset_time; three resets without an answer reboot
        ACTION_RESET: _MISSED_POLLS_SCHEMA.extend(
            {
                cv.Optional(CONF_RESET_TIME, default="500ms"): cv.All(
                    cv.positive_time_period_milliseconds,
                    cv.Range(
                        min=cv.TimePeriod(milliseconds=50),
                        max=cv.TimePeriod(seconds=5),
                    ),
                ),
            }
        ),
    },
    key=CONF_ACTION,
    default_type=ACTION_REBOOT,
    lower=True,
)

_MOW_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(Jebao),
            # sends the local time to the main board, as the stock firmware does
            cv.Optional(CONF_TIME_ID): cv.use_id(time.RealTimeClock),
            # day schedule on the ESP, as stock; runs while the Enabled switch is on
            cv.Optional(CONF_PROGRAM): PROGRAM_SCHEMA,
            cv.Optional(CONF_MCU_WATCHDOG): MCU_WATCHDOG_SCHEMA,
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(uart.UART_DEVICE_SCHEMA)
)

_MD4_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(JebaoDoser),
            # answers the MCU's network time request (its schedules run on it)
            cv.Optional(CONF_TIME_ID): cv.use_id(time.RealTimeClock),
            # dosing heads: the calibration channel options (MD-4: 4)
            cv.Optional(CONF_CHANNELS, default=4): cv.int_range(1, MD4_CHANNELS),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(uart.UART_DEVICE_SCHEMA)
)

_MDP_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(Jebao),
            # sends the local time to the main board, as the stock firmware does
            cv.Optional(CONF_TIME_ID): cv.use_id(time.RealTimeClock),
            # day schedule on the ESP, as stock; runs while the Enabled switch is on (state kept on the ESP)
            cv.Optional(CONF_PROGRAM): MDP_PROGRAM_SCHEMA,
            cv.Optional(CONF_MCU_WATCHDOG): MCU_WATCHDOG_SCHEMA,
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(uart.UART_DEVICE_SCHEMA)
)

CONFIG_SCHEMA = cv.All(
    cv.typed_schema(
        {MODEL_MOW: _MOW_SCHEMA, MODEL_MD4: _MD4_SCHEMA, MODEL_MDP: _MDP_SCHEMA},
        key=CONF_MODEL,
        default_type=MODEL_MOW,
        lower=True,
    ),
    _program_needs_time,
)


def _final_validate(config: ConfigType) -> ConfigType:
    md4 = config[CONF_MODEL] == MODEL_MD4
    uart.final_validate_device_schema(
        DOMAIN,
        baud_rate=MD4_BAUD_RATE if md4 else 9600,
        require_tx=True,
        require_rx=True,
    )(config)
    watchdog = config.get(CONF_MCU_WATCHDOG)
    if (
        watchdog is not None
        and watchdog[CONF_ACTION] == ACTION_RESET
        and not hasattr(uart, "request_tx_break")
    ):
        raise cv.Invalid(
            f"'{CONF_ACTION}: {ACTION_RESET}' needs a uart with TX break support",
            path=[CONF_MCU_WATCHDOG, CONF_ACTION],
        )
    if md4:
        full = fv.full_config.get()
        bus = full.get_config_for_path(full.get_path_for_id(config[CONF_UART_ID])[:-1])
        if bus.get(CONF_RX_BUFFER_SIZE, 0) < MD4_RX_BUFFER_MIN:
            raise cv.Invalid(
                f"model {MODEL_MD4} needs '{CONF_RX_BUFFER_SIZE}: {MD4_RX_BUFFER_MIN}' or more on its uart"
            )
    return config


FINAL_VALIDATE_SCHEMA = _final_validate

HUB_CHILD_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_JEBAO_ID): cv.use_id(JebaoHub),
    }
)


def hub_model() -> str:
    """Model of the hub, for the platforms' code generation."""
    return CORE.config[DOMAIN][CONF_MODEL]


def hub_channels() -> int:
    """MD-4: number of dosing heads."""
    return CORE.config[DOMAIN][CONF_CHANNELS]


def final_validate_model_keys(
    mow_keys: set[str], md4_keys: set[str], mdp_keys: set[str] = frozenset()
) -> Callable[[ConfigType], ConfigType]:
    """Platform check: every key used belongs to the hub's model."""

    def validator(config: ConfigType) -> ConfigType:
        model = fv.full_config.get()[DOMAIN][CONF_MODEL]
        allowed = {MODEL_MD4: md4_keys, MODEL_MDP: mdp_keys}.get(model, mow_keys)
        for key in (mow_keys | md4_keys | mdp_keys) - allowed:
            if key in config:
                raise cv.Invalid(
                    f"'{key}' is not available on model {model}", path=[key]
                )
        return config

    return validator


async def to_code(config: ConfigType) -> None:
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await uart.register_uart_device(var, config)
    if config[CONF_MODEL] == MODEL_MD4:
        cg.add(var.set_product_key(MD4_PRODUCT_KEY))
    if config[CONF_MODEL] == MODEL_MDP:
        cg.add(var.set_mdp())
    if (time_id := config.get(CONF_TIME_ID)) is not None:
        cg.add(var.set_time_id(await cg.get_variable(time_id)))
    if (watchdog := config.get(CONF_MCU_WATCHDOG)) is not None:
        cg.add(var.set_mcu_watchdog(watchdog[CONF_MISSED_POLLS]))
        if watchdog[CONF_ACTION] == ACTION_RESET:
            uart.request_tx_break()
            cg.add(
                var.set_mcu_watchdog_reset(watchdog[CONF_RESET_TIME].total_milliseconds)
            )
    if (program := config.get(CONF_PROGRAM)) is not None:
        await _program_to_code(program, var, config[CONF_TIME_ID])


async def _program_to_code(config: ConfigType, hub, time_id) -> None:
    cg.add_define("USE_JEBAO_PROGRAM")
    prog = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(prog, config)
    await cg.register_parented(prog, hub)
    cg.add(prog.set_time(await cg.get_variable(time_id)))
    for slot in config[CONF_SLOT_ENTITIES]:
        if "gears" in slot:
            entities = [
                await switch_.new_switch(slot["enabled"]),
                await datetime_.new_datetime(slot["start"]),
                await datetime_.new_datetime(slot["end"]),
                await select_.new_select(slot["mode"], options=MDP_AUTO_MODES),
                await number_.new_number(
                    slot["gears"],
                    min_value=MDP_SPEED_MIN,
                    max_value=MDP_SPEED_MAX,
                    step=1,
                ),
            ]
            for entity in entities:
                await cg.register_parented(entity, prog)
            cg.add(prog.add_slot(*entities))
            continue
        entities = [
            await switch_.new_switch(slot["enabled"]),
            await datetime_.new_datetime(slot["start"]),
            await datetime_.new_datetime(slot["end"]),
            await select_.new_select(slot["mode"], options=AUTO_MODES),
            await number_.new_number(
                slot["flow"], min_value=FLOW_MIN, max_value=FLOW_MAX, step=1
            ),
            await number_.new_number(
                slot["frequency"],
                min_value=FREQUENCY_MIN,
                max_value=FREQUENCY_MAX,
                step=1,
            ),
            await select_.new_select(slot["wave"], options=WAVES),
        ]
        for entity in entities:
            await cg.register_parented(entity, prog)
        cg.add(prog.add_slot(*entities))
