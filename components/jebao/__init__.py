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
    CONF_ICON,
    CONF_ID,
    CONF_INITIAL_OPTION,
    CONF_INITIAL_VALUE,
    CONF_MAX_VALUE,
    CONF_MIN_VALUE,
    CONF_MODE,
    CONF_MODEL,
    CONF_NAME,
    CONF_OPTIONS,
    CONF_PLATFORM,
    CONF_RX_BUFFER_SIZE,
    CONF_TIME_ID,
    CONF_UART_ID,
    CONF_VALUE,
    ENTITY_CATEGORY_CONFIG,
)
from esphome.core import CORE
import esphome.final_validate as fv
from esphome.types import ConfigType

CODEOWNERS = ["@Bl00d-B0b"]
DEPENDENCIES = ["uart"]
DOMAIN = "jebao"

CONF_JEBAO_ID = "jebao_id"
CONF_FIELD = "field"
CONF_STATUS_FIELDS = "status_fields"
CONF_ERROR_FIELD = "error_field"
CONF_PROGRAM_FIELD = "program_field"
CONF_CLOCK = "clock"
CONF_WIFI_BYTE = "wifi_byte"
CONF_WIFI_CONNECTED = "wifi_connected"
CONF_WIFI_DISCONNECTED = "wifi_disconnected"
CONF_API_BYTE = "api_byte"
CONF_API_CONNECTED = "api_connected"
CONF_API_DISCONNECTED = "api_disconnected"
CONF_PROGRAM = "program"
CONF_SLOTS = "slots"
CONF_SLOT_ENTITIES = "slot_entities"
CONF_SLOT_NAME = "slot_name"
CONF_VALUES = "values"
CONF_OVERRIDES = "overrides"
CONF_CHANNELS = "channels"
CONF_MCU_WATCHDOG = "mcu_watchdog"
CONF_MISSED_POLLS = "missed_polls"
CONF_RESET_TIME = "reset_time"
ACTION_REBOOT = "reboot"
ACTION_RESET = "reset"

# MD-4 doser: Gizwits serial protocol v4, UART 115200. Without a model the hub is a pump on the F5 0A link.
MODEL_MD4 = "md4"
# Gizwits product key of the MD-4 ("4-Head Dosing Pump (WiFi+BLE)"); another key blocks every write
MD4_PRODUCT_KEY = "1aa33c38ba9d4b78a9e7796705b2fad7"
MD4_BAUD_RATE = 115200
# a full status frame is about 800 bytes
MD4_RX_BUFFER_MIN = 1024
# channels of the schema (channelTTL 1-8)
MD4_CHANNELS = 8

# F5 0A link: most fields a status can carry (MAX_FIELDS in frame.h)
MAX_FIELDS = 30
# most fields a program slot sets besides its mode (PROGRAM_MAX_FIELDS in program.h)
PROGRAM_MAX_FIELDS = 6

jebao_ns = cg.esphome_ns.namespace("jebao")
JebaoHub = jebao_ns.class_("JebaoHub", cg.Component, uart.UARTDevice)
Jebao = jebao_ns.class_("Jebao", JebaoHub)
JebaoDoser = jebao_ns.class_("JebaoDoser", JebaoHub)
JebaoProgram = jebao_ns.class_("JebaoProgram", cg.Component)
ProgramSwitch = jebao_ns.class_("ProgramSwitch", switch_.Switch)
ProgramSelect = jebao_ns.class_("ProgramSelect", select_.Select)
ProgramNumber = jebao_ns.class_("ProgramNumber", number_.Number)
ProgramTime = jebao_ns.class_("ProgramTime", datetime_.TimeEntity)

# index of a data byte in the status frame (command 01)
field = cv.int_range(min=1, max=MAX_FIELDS)


def options_map(value):
    """Field value: option name, in the order shown."""
    count = len(value) if isinstance(value, dict) else 0
    value = cv.Schema({cv.uint8_t: cv.All(cv.string_strict, cv.Length(min=1))})(value)
    if not value:
        raise cv.Invalid("At least one option is needed")
    if len(value) != count:
        raise cv.Invalid("A value is given twice")
    if len(set(value.values())) != len(value):
        raise cv.Invalid("Option names must differ")
    return value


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
    ProgramNumber, entity_category=ENTITY_CATEGORY_CONFIG
)

# what the field carries in a slot of this mode, instead of the slot's setting
_OVERRIDE_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.Required(CONF_MODE): cv.string_strict,
            # a fixed value
            cv.Optional(CONF_VALUE): cv.uint8_t,
            # or the value of another status field
            cv.Optional(CONF_FIELD): field,
        }
    ),
    cv.has_exactly_one_key(CONF_VALUE, CONF_FIELD),
)


def _not_here(*keys: str) -> dict:
    """Keys of the other kind of slot setting: refused, not dropped."""
    return {
        cv.Optional(key): cv.invalid("Not an option of this setting") for key in keys
    }


# Slot settings. The other options (icon, unit_of_measurement, ...) go to the slot's entity.
_PROGRAM_MODE_SCHEMA = cv.Schema(
    {
        cv.Optional(CONF_NAME, default="Mode"): cv.string_strict,
        cv.Required(CONF_FIELD): field,
        cv.Required(CONF_OPTIONS): options_map,
        cv.Optional(CONF_INITIAL_OPTION): cv.string_strict,
        cv.Optional(CONF_ICON, default="mdi:calendar-clock"): cv.icon,
        **_not_here(CONF_MIN_VALUE, CONF_MAX_VALUE, CONF_INITIAL_VALUE, CONF_OVERRIDES),
    },
    extra=cv.ALLOW_EXTRA,
)
_PROGRAM_SELECT_SCHEMA = cv.Schema(
    {
        cv.Required(CONF_NAME): cv.string_strict,
        cv.Required(CONF_FIELD): field,
        cv.Required(CONF_OPTIONS): options_map,
        cv.Optional(CONF_INITIAL_OPTION): cv.string_strict,
        cv.Optional(CONF_OVERRIDES, default=[]): cv.ensure_list(_OVERRIDE_SCHEMA),
        **_not_here(CONF_MIN_VALUE, CONF_MAX_VALUE, CONF_INITIAL_VALUE),
    },
    extra=cv.ALLOW_EXTRA,
)
_PROGRAM_NUMBER_SCHEMA = cv.Schema(
    {
        cv.Required(CONF_NAME): cv.string_strict,
        cv.Required(CONF_FIELD): field,
        cv.Required(CONF_MIN_VALUE): cv.uint8_t,
        cv.Required(CONF_MAX_VALUE): cv.uint8_t,
        cv.Optional(CONF_INITIAL_VALUE): cv.uint8_t,
        cv.Optional(CONF_OVERRIDES, default=[]): cv.ensure_list(_OVERRIDE_SCHEMA),
        **_not_here(CONF_INITIAL_OPTION),
    },
    extra=cv.ALLOW_EXTRA,
)
# keys of the settings above that are not entity options
_PROGRAM_KEYS = {
    CONF_NAME,
    CONF_FIELD,
    CONF_OPTIONS,
    CONF_INITIAL_OPTION,
    CONF_MIN_VALUE,
    CONF_MAX_VALUE,
    CONF_INITIAL_VALUE,
    CONF_OVERRIDES,
}


def _program_value(value):
    """A select (with options) or a number (with a range)."""
    if isinstance(value, dict) and CONF_OPTIONS in value:
        return _PROGRAM_SELECT_SCHEMA(value)
    return _PROGRAM_NUMBER_SCHEMA(value)


def _check_initial_option(config: ConfigType) -> None:
    initial = config.get(CONF_INITIAL_OPTION)
    if initial is not None and initial not in config[CONF_OPTIONS].values():
        raise cv.Invalid(
            f"'{initial}' is not one of the options", path=[CONF_INITIAL_OPTION]
        )


def _check_program(config: ConfigType) -> ConfigType:
    mode = config[CONF_MODE]
    _check_initial_option(mode)
    fields = [mode[CONF_FIELD]]
    for index, value in enumerate(config[CONF_VALUES]):
        path = [CONF_VALUES, index]
        if value[CONF_FIELD] in fields:
            raise cv.Invalid("Field is used twice", path=[*path, CONF_FIELD])
        fields.append(value[CONF_FIELD])
        if CONF_OPTIONS in value:
            _check_initial_option(value)
        else:
            low, high = value[CONF_MIN_VALUE], value[CONF_MAX_VALUE]
            if low >= high:
                raise cv.Invalid(
                    "min_value must be below max_value", path=[*path, CONF_MIN_VALUE]
                )
            if not low <= value.get(CONF_INITIAL_VALUE, low) <= high:
                raise cv.Invalid(
                    "initial_value is outside the range",
                    path=[*path, CONF_INITIAL_VALUE],
                )
        seen = set()
        for n, override in enumerate(value[CONF_OVERRIDES]):
            if override[CONF_MODE] not in mode[CONF_OPTIONS].values():
                reason = f"'{override[CONF_MODE]}' is not a mode option"
            elif override[CONF_MODE] in seen:
                reason = f"'{override[CONF_MODE]}' has an override already"
            else:
                seen.add(override[CONF_MODE])
                continue
            raise cv.Invalid(reason, path=[*path, CONF_OVERRIDES, n, CONF_MODE])
    # a copied field is read from the status, so it is not one the program sets
    for index, value in enumerate(config[CONF_VALUES]):
        for n, override in enumerate(value[CONF_OVERRIDES]):
            if override.get(CONF_FIELD) in fields:
                raise cv.Invalid(
                    "The program sets this field itself",
                    path=[CONF_VALUES, index, CONF_OVERRIDES, n, CONF_FIELD],
                )
    return config


def _slot_builder(config: ConfigType) -> ConfigType:
    """One entity set per slot, named <slot_name> <n> ..., on the program's device if it has one."""
    device = (
        {CONF_DEVICE_ID: config[CONF_DEVICE_ID]} if CONF_DEVICE_ID in config else {}
    )

    def entity(schema, conf: ConfigType, slot: str) -> ConfigType:
        opts = {key: opt for key, opt in conf.items() if key not in _PROGRAM_KEYS}
        return schema({**opts, CONF_NAME: f"{slot} {conf[CONF_NAME]}", **device})

    slots = []
    for n in range(1, config[CONF_SLOTS] + 1):
        name = f"{config[CONF_SLOT_NAME]} {n}"
        time_opts = {"entity_category": ENTITY_CATEGORY_CONFIG, **device}
        slots.append(
            {
                "enabled": _SLOT_SWITCH({CONF_NAME: name, **device}),
                "start": _SLOT_TIME({CONF_NAME: f"{name} Start", **time_opts}),
                "end": _SLOT_TIME({CONF_NAME: f"{name} Stop", **time_opts}),
                CONF_MODE: entity(_SLOT_SELECT, config[CONF_MODE], name),
                CONF_VALUES: [
                    entity(
                        _SLOT_SELECT if CONF_OPTIONS in value else _SLOT_NUMBER,
                        value,
                        name,
                    )
                    for value in config[CONF_VALUES]
                ],
            }
        )
    config[CONF_SLOT_ENTITIES] = slots
    return config


PROGRAM_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(JebaoProgram),
            # stock keeps 48
            cv.Optional(CONF_SLOTS, default=6): cv.int_range(min=1, max=48),
            # slot entity names: "<slot_name> <n> Start" and so on
            cv.Optional(CONF_SLOT_NAME, default="Program"): cv.string_strict,
            # puts the slot entities on a sub-device (esphome: devices:)
            cv.Optional(CONF_DEVICE_ID): cv.string_strict,
            # the main board's program mode field and its values
            cv.Required(CONF_MODE): _PROGRAM_MODE_SCHEMA,
            # the other fields a slot sets, each a number or a select
            cv.Optional(CONF_VALUES, default=[]): cv.All(
                cv.ensure_list(_program_value), cv.Length(max=PROGRAM_MAX_FIELDS)
            ),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    _check_program,
    _slot_builder,
)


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
        ACTION_RESET: cv.All(
            # first release with uart.request_tx_break()
            cv.require_esphome_version(2026, 12, 0),
            _MISSED_POLLS_SCHEMA.extend(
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
        ),
    },
    key=CONF_ACTION,
    default_type=ACTION_REBOOT,
    lower=True,
)

# Time frame 04 h m s b1 b2 b3: which of the three bytes carry the Wi-Fi and the API state, and their values
_CLOCK_SCHEMA = cv.Schema(
    {
        cv.Optional(CONF_WIFI_BYTE): cv.int_range(min=1, max=3),
        # default 3 and 2, as stock
        cv.Optional(CONF_WIFI_CONNECTED): cv.uint8_t,
        cv.Optional(CONF_WIFI_DISCONNECTED): cv.uint8_t,
        # on while an API client (Home Assistant) is connected
        cv.Optional(CONF_API_BYTE): cv.int_range(min=1, max=3),
        cv.Optional(CONF_API_CONNECTED): cv.uint8_t,
        cv.Optional(CONF_API_DISCONNECTED): cv.uint8_t,
    }
)


def _check_pump(config: ConfigType) -> ConfigType:
    fields = config[CONF_STATUS_FIELDS]
    error = config.get(CONF_ERROR_FIELD)
    flag = config.get(CONF_PROGRAM_FIELD)
    for key in (CONF_ERROR_FIELD, CONF_PROGRAM_FIELD):
        if config.get(key, 0) > fields:
            raise cv.Invalid(f"The status has {fields} fields", path=[key])
    if flag is not None and flag == error:
        raise cv.Invalid(
            "The error field is not in the set frame", path=[CONF_PROGRAM_FIELD]
        )
    if CONF_CLOCK in config:
        if CONF_TIME_ID not in config:
            raise cv.Invalid(f"'{CONF_CLOCK}' needs '{CONF_TIME_ID}'")
        clock = config[CONF_CLOCK]
        for byte, values in (
            (CONF_WIFI_BYTE, (CONF_WIFI_CONNECTED, CONF_WIFI_DISCONNECTED)),
            (CONF_API_BYTE, (CONF_API_CONNECTED, CONF_API_DISCONNECTED)),
        ):
            for key in values:
                if key in clock and byte not in clock:
                    raise cv.Invalid(f"Needs '{byte}'", path=[CONF_CLOCK, key])
        if CONF_WIFI_BYTE not in clock and CONF_API_BYTE not in clock:
            raise cv.Invalid(
                f"Needs '{CONF_WIFI_BYTE}' or '{CONF_API_BYTE}'", path=[CONF_CLOCK]
            )
        if clock.get(CONF_WIFI_BYTE, 0) == clock.get(CONF_API_BYTE, -1):
            raise cv.Invalid(
                "The Wi-Fi and the API state need a byte each",
                path=[CONF_CLOCK, CONF_API_BYTE],
            )
    if (program := config.get(CONF_PROGRAM)) is not None:
        for key in (CONF_TIME_ID, CONF_PROGRAM_FIELD):
            if key not in config:
                raise cv.Invalid(f"'{CONF_PROGRAM}' needs '{key}'")
        used = [program[CONF_MODE], *program[CONF_VALUES]]
        paths = [[CONF_MODE], *([CONF_VALUES, i] for i in range(len(used) - 1))]
        for conf, path in zip(used, paths, strict=True):
            for n, override in enumerate(conf.get(CONF_OVERRIDES, [])):
                if override.get(CONF_FIELD, 0) > fields:
                    raise cv.Invalid(
                        f"The status has {fields} fields",
                        path=[CONF_PROGRAM, *path, CONF_OVERRIDES, n, CONF_FIELD],
                    )
            number = conf[CONF_FIELD]
            if number > fields:
                reason = f"The status has {fields} fields"
            elif number == error:
                reason = "The error field is not in the set frame"
            elif number == flag:
                reason = "The program sets the program field itself"
            else:
                continue
            raise cv.Invalid(reason, path=[CONF_PROGRAM, *path, CONF_FIELD])
    return config


# Pump on the F5 0A link. A field is the index of its data byte in the status frame (command 01).
_PUMP_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(Jebao),
            # fields in a status; one unused byte may follow them
            cv.Required(CONF_STATUS_FIELDS): field,
            # read-only; the set frame is the status without it
            cv.Optional(CONF_ERROR_FIELD): field,
            # the main board's program flag: sent as 0 unless 'program' sets it
            cv.Optional(CONF_PROGRAM_FIELD): field,
            # sends the local time to the main board, as the stock firmware does
            cv.Optional(CONF_TIME_ID): cv.use_id(time.RealTimeClock),
            cv.Optional(CONF_CLOCK): _CLOCK_SCHEMA,
            # day schedule on the ESP, as stock; runs while the Enabled switch is on
            cv.Optional(CONF_PROGRAM): PROGRAM_SCHEMA,
            cv.Optional(CONF_MCU_WATCHDOG): MCU_WATCHDOG_SCHEMA,
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(uart.UART_DEVICE_SCHEMA),
    _check_pump,
)

_MD4_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(JebaoDoser),
            cv.Required(CONF_MODEL): cv.one_of(MODEL_MD4, lower=True),
            # answers the MCU's network time request (its schedules run on it)
            cv.Optional(CONF_TIME_ID): cv.use_id(time.RealTimeClock),
            # dosing heads: the calibration channel options (MD-4: 4)
            cv.Optional(CONF_CHANNELS, default=4): cv.int_range(1, MD4_CHANNELS),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(uart.UART_DEVICE_SCHEMA)
)


def CONFIG_SCHEMA(config):
    if not isinstance(config, dict) or CONF_MODEL not in config:
        return _PUMP_SCHEMA(config)
    if str(config[CONF_MODEL]).lower() != MODEL_MD4:
        raise cv.Invalid(
            f"'{CONF_MODEL}' is only for the doser ({MODEL_MD4}); a pump is described by "
            f"'{CONF_STATUS_FIELDS}' and the '{CONF_FIELD}' of each entity",
            path=[CONF_MODEL],
        )
    return _MD4_SCHEMA(config)


def _final_validate_entities(config: ConfigType) -> None:
    """Pump: one writable entity per field, and one Enabled switch with a program."""
    full = fv.full_config.get()
    writers = {}
    enabled = 0
    for platform in ("switch", "number", "select"):
        for conf in full.get(platform, []):
            if conf.get(CONF_PLATFORM) != DOMAIN:
                continue
            if CONF_PROGRAM in conf:
                enabled += 1
            if (number := conf.get(CONF_FIELD)) is None:
                continue
            name = f"{platform} '{conf.get(CONF_NAME)}'"
            if number in writers:
                raise cv.Invalid(
                    f"Field {number} is set by {writers[number]} and by {name}"
                )
            writers[number] = name
    if CONF_PROGRAM in config and enabled != 1:
        raise cv.Invalid(
            f"'{CONF_PROGRAM}' needs one switch with '{CONF_PROGRAM}:' (the Enabled switch), found {enabled}",
            path=[CONF_PROGRAM],
        )


def _final_validate(config: ConfigType) -> ConfigType:
    md4 = config.get(CONF_MODEL) == MODEL_MD4
    if md4:
        uart.final_validate_device_schema(
            DOMAIN, baud_rate=MD4_BAUD_RATE, require_tx=True, require_rx=True
        )(config)
    else:
        uart.final_validate_device_schema(
            DOMAIN,
            baud_rate=9600,
            require_tx=True,
            require_rx=True,
            data_bits=8,
            parity="NONE",
            stop_bits=1,
        )(config)
        _final_validate_entities(config)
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

# a pump entity: one status field
FIELD_SCHEMA = HUB_CHILD_SCHEMA.extend({cv.Required(CONF_FIELD): field})


def hub_is_md4() -> bool:
    """The hub is the doser, for the platforms' code generation."""
    return CORE.config[DOMAIN].get(CONF_MODEL) == MODEL_MD4


def hub_channels() -> int:
    """MD-4: number of dosing heads."""
    return CORE.config[DOMAIN][CONF_CHANNELS]


def platform_schema(field_schema, keyed_schema) -> Callable[[ConfigType], ConfigType]:
    """An entry with 'field' is one pump entity; any other entry holds the keyed entities."""

    def validator(config):
        if isinstance(config, dict) and CONF_FIELD in config:
            return field_schema(config)
        return keyed_schema(config)

    return validator


def final_validate_platform(
    md4_keys: set[str], pump_keys: set[str] = frozenset(), writable: bool = False
) -> Callable[[ConfigType], ConfigType]:
    """Platform check: a field entry fits the pump's status, a keyed entry belongs to the hub."""

    def validator(config: ConfigType) -> ConfigType:
        hub = fv.full_config.get()[DOMAIN]
        md4 = hub.get(CONF_MODEL) == MODEL_MD4
        if CONF_FIELD in config:
            if md4:
                raise cv.Invalid(
                    f"'{CONF_FIELD}' is for pumps, not model {MODEL_MD4}",
                    path=[CONF_FIELD],
                )
            if config[CONF_FIELD] > hub[CONF_STATUS_FIELDS]:
                raise cv.Invalid(
                    f"The status has {hub[CONF_STATUS_FIELDS]} fields",
                    path=[CONF_FIELD],
                )
            if writable:
                program = hub.get(CONF_PROGRAM, {})
                owned = [
                    conf[CONF_FIELD]
                    for conf in (program.get(CONF_MODE), *program.get(CONF_VALUES, []))
                    if conf is not None
                ]
                if config[CONF_FIELD] == hub.get(CONF_ERROR_FIELD):
                    reason = "The error field is not in the set frame"
                elif config[CONF_FIELD] == hub.get(CONF_PROGRAM_FIELD):
                    reason = "The program field is set by the program only"
                elif config[CONF_FIELD] in owned:
                    reason = "The program sets this field"
                else:
                    return config
                raise cv.Invalid(reason, path=[CONF_FIELD])
            return config
        allowed = md4_keys if md4 else pump_keys
        for key in (md4_keys | pump_keys) - allowed:
            if key in config:
                raise cv.Invalid(f"'{key}' is not available on this hub", path=[key])
        if not md4 and not any(key in config for key in pump_keys):
            raise cv.Invalid(f"A pump entity needs '{CONF_FIELD}'")
        return config

    return validator


async def to_code(config: ConfigType) -> None:
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await uart.register_uart_device(var, config)
    if config.get(CONF_MODEL) == MODEL_MD4:
        cg.add(var.set_product_key(MD4_PRODUCT_KEY))
    else:
        cg.add(
            var.set_layout(
                config[CONF_STATUS_FIELDS],
                config.get(CONF_ERROR_FIELD, 0),
                config.get(CONF_PROGRAM_FIELD, 0),
            )
        )
    if (time_id := config.get(CONF_TIME_ID)) is not None:
        cg.add(var.set_time_id(await cg.get_variable(time_id)))
    if (clock := config.get(CONF_CLOCK)) is not None:
        if CONF_WIFI_BYTE in clock:
            cg.add(
                var.set_clock_wifi(
                    clock[CONF_WIFI_BYTE],
                    clock.get(CONF_WIFI_CONNECTED, 3),
                    clock.get(CONF_WIFI_DISCONNECTED, 2),
                )
            )
        if CONF_API_BYTE in clock:
            cg.add(
                var.set_clock_api(
                    clock[CONF_API_BYTE],
                    clock.get(CONF_API_CONNECTED, 1),
                    clock.get(CONF_API_DISCONNECTED, 0),
                )
            )
    if (watchdog := config.get(CONF_MCU_WATCHDOG)) is not None:
        cg.add(var.set_mcu_watchdog(watchdog[CONF_MISSED_POLLS]))
        if watchdog[CONF_ACTION] == ACTION_RESET:
            uart.request_tx_break()
            cg.add(
                var.set_mcu_watchdog_reset(watchdog[CONF_RESET_TIME].total_milliseconds)
            )
    if (program := config.get(CONF_PROGRAM)) is not None:
        await _program_to_code(program, var, config[CONF_TIME_ID])


def _initial_index(conf: ConfigType) -> int:
    names = list(conf[CONF_OPTIONS].values())
    return names.index(conf.get(CONF_INITIAL_OPTION, names[0]))


async def _program_to_code(config: ConfigType, hub, time_id) -> None:
    cg.add_define("USE_JEBAO_PROGRAM")
    prog = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(prog, config)
    await cg.register_parented(prog, hub)
    cg.add(prog.set_time(await cg.get_variable(time_id)))
    mode = config[CONF_MODE]
    modes = {name: value for value, name in mode[CONF_OPTIONS].items()}
    cg.add(prog.set_mode(mode[CONF_FIELD], list(mode[CONF_OPTIONS])))
    for value in config[CONF_VALUES]:
        cg.add(prog.add_field(value[CONF_FIELD], list(value.get(CONF_OPTIONS, []))))
        for override in value[CONF_OVERRIDES]:
            copy = CONF_FIELD in override
            cg.add(
                prog.add_override(
                    modes[override[CONF_MODE]],
                    copy,
                    override[CONF_FIELD] if copy else override[CONF_VALUE],
                )
            )
    for slot in config[CONF_SLOT_ENTITIES]:
        mode_var = await select_.new_select(
            slot[CONF_MODE], options=list(mode[CONF_OPTIONS].values())
        )
        cg.add(mode_var.set_initial(_initial_index(mode)))
        entities = [
            await switch_.new_switch(slot["enabled"]),
            await datetime_.new_datetime(slot["start"]),
            await datetime_.new_datetime(slot["end"]),
            mode_var,
        ]
        for entity in entities:
            await cg.register_parented(entity, prog)
        cg.add(prog.add_slot(*entities))
        for value, conf in zip(config[CONF_VALUES], slot[CONF_VALUES], strict=True):
            if CONF_OPTIONS in value:
                var = await select_.new_select(
                    conf, options=list(value[CONF_OPTIONS].values())
                )
                cg.add(var.set_initial(_initial_index(value)))
            else:
                var = await number_.new_number(
                    conf,
                    min_value=value[CONF_MIN_VALUE],
                    max_value=value[CONF_MAX_VALUE],
                    step=1,
                )
                cg.add(
                    var.set_initial(
                        value.get(CONF_INITIAL_VALUE, value[CONF_MIN_VALUE])
                    )
                )
            await cg.register_parented(var, prog)
            cg.add(prog.add_slot_value(var))
