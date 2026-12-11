from collections.abc import Callable
from itertools import pairwise

from esphome import automation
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
    CONF_TIME,
    CONF_TIME_ID,
    CONF_UART_ID,
    CONF_VALUE,
    ENTITY_CATEGORY_CONFIG,
)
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
CONF_PRODUCT_KEY = "product_key"
CONF_STATUS_BYTES = "status_bytes"
CONF_WRITABLE_BYTES = "writable_bytes"
CONF_WRITABLE_ATTRIBUTES = "writable_attributes"
CONF_BIT_BYTES = "bit_bytes"
CONF_MCU_CLOCK = "mcu_clock"
CONF_DATE = "date"
CONF_ATTRIBUTE = "attribute"
CONF_BYTE = "byte"
CONF_BIT = "bit"
CONF_WIDTH = "width"
CONF_SCHEDULES = "schedules"
CONF_MCU_WATCHDOG = "mcu_watchdog"
CONF_MISSED_POLLS = "missed_polls"
CONF_RESET_TIME = "reset_time"
ACTION_REBOOT = "reboot"
ACTION_RESET = "reset"

# Gizwits serial protocol v4, UART 115200: a hub with 'product_key'. Without it the hub is a pump on the F5 0A link.
GIZWITS_BAUD_RATE = 115200
# longest status (GIZWITS_STATUS_MAX in gizwits.h)
GIZWITS_STATUS_MAX = 2048
# the uart buffer holds a status frame: status_bytes + this
GIZWITS_RX_BUFFER_EXTRA = 64
# a schedule: 24 slots of [hour, minute, mL (uint16 BE)]
GIZWITS_SCHEDULE_SIZE = 96
GIZWITS_SCHEDULE_SLOTS = 24
# a clock datapoint
GIZWITS_CLOCK_SIZE = 4
# most a slot doses, as the app
GIZWITS_SLOT_MAX_ML = 9999

# F5 0A link: most fields a status can carry (MAX_FIELDS in jebao_serial_frame.h)
MAX_FIELDS = 30
# most fields a program slot sets besides its mode (PROGRAM_MAX_FIELDS in program.h)
PROGRAM_MAX_FIELDS = 6

jebao_ns = cg.esphome_ns.namespace("jebao")
JebaoHub = jebao_ns.class_("JebaoHub", cg.Component, uart.UARTDevice)
JebaoSerial = jebao_ns.class_("JebaoSerial", JebaoHub)
JebaoGizwits = jebao_ns.class_("JebaoGizwits", JebaoHub)
JebaoProgram = jebao_ns.class_("JebaoProgram", cg.Component)
ProgramSwitch = jebao_ns.class_("ProgramSwitch", switch_.Switch)
ProgramSelect = jebao_ns.class_("ProgramSelect", select_.Select)
ProgramNumber = jebao_ns.class_("ProgramNumber", number_.Number)
ProgramTime = jebao_ns.class_("ProgramTime", datetime_.TimeEntity)
DoserSlotTime = jebao_ns.class_("DoserSlotTime", datetime_.TimeEntity)
DoserSlotVolume = jebao_ns.class_("DoserSlotVolume", number_.Number)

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
    if CONF_SCHEDULES in config:
        return ["datetime", "number"]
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
    """Keys of the other kind of slot setting, or of a single entity: refused, not dropped."""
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
        **_not_here(
            CONF_ID,
            CONF_MIN_VALUE,
            CONF_MAX_VALUE,
            CONF_INITIAL_VALUE,
            CONF_OVERRIDES,
        ),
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
        **_not_here(CONF_ID, CONF_MIN_VALUE, CONF_MAX_VALUE, CONF_INITIAL_VALUE),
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
        **_not_here(CONF_ID, CONF_INITIAL_OPTION),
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


def _check_initial_option(config: ConfigType, path: list) -> None:
    initial = config.get(CONF_INITIAL_OPTION)
    if initial is not None and initial not in config[CONF_OPTIONS].values():
        raise cv.Invalid(
            f"'{initial}' is not one of the options", path=[*path, CONF_INITIAL_OPTION]
        )


def _check_program(config: ConfigType) -> ConfigType:
    mode = config[CONF_MODE]
    _check_initial_option(mode, [CONF_MODE])
    fields = [mode[CONF_FIELD]]
    for index, value in enumerate(config[CONF_VALUES]):
        path = [CONF_VALUES, index]
        if value[CONF_FIELD] in fields:
            raise cv.Invalid("Field is used twice", path=[*path, CONF_FIELD])
        fields.append(value[CONF_FIELD])
        if CONF_OPTIONS in value:
            _check_initial_option(value, path)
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
                number = override.get(CONF_FIELD, 0)
                if number > fields:
                    reason = f"The status has {fields} fields"
                elif number == flag:
                    reason = "The program sets the program field itself"
                else:
                    continue
                raise cv.Invalid(
                    reason, path=[CONF_PROGRAM, *path, CONF_OVERRIDES, n, CONF_FIELD]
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
            cv.GenerateID(): cv.declare_id(JebaoSerial),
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


_DOSE_TIME = datetime_.time_schema(DoserSlotTime)
_DOSE_VOLUME = number_.number_schema(
    DoserSlotVolume,
    icon="mdi:cup-water",
    unit_of_measurement="mL",
    entity_category=ENTITY_CATEGORY_CONFIG,
)


def _dose_builder(config: ConfigType) -> ConfigType:
    """A time and a volume entity per slot, named <slot_name> <n> ..., on the schedule's device if it has one."""
    device = (
        {CONF_DEVICE_ID: config[CONF_DEVICE_ID]} if CONF_DEVICE_ID in config else {}
    )
    config[CONF_SLOT_ENTITIES] = [
        {
            CONF_TIME: _DOSE_TIME(
                {
                    CONF_NAME: f"{config[CONF_SLOT_NAME]} {n} Time",
                    "entity_category": ENTITY_CATEGORY_CONFIG,
                    **device,
                }
            ),
            CONF_VALUE: _DOSE_VOLUME(
                {
                    CONF_NAME: f"{config[CONF_SLOT_NAME]} {n} Volume",
                    CONF_MODE: "BOX",
                    **device,
                }
            ),
        }
        for n in range(1, config[CONF_SLOTS] + 1)
    ]
    return config


# A schedule datapoint of the main board, set from Home Assistant: 24 slots of hour, minute and volume
_SCHEDULE_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.Required(CONF_ATTRIBUTE): cv.uint8_t,
            cv.Required(CONF_BYTE): cv.int_range(
                min=0, max=GIZWITS_STATUS_MAX - GIZWITS_SCHEDULE_SIZE
            ),
            # the first slots get entities; the others are left as they are
            cv.Optional(CONF_SLOTS, default=6): cv.int_range(
                min=1, max=GIZWITS_SCHEDULE_SLOTS
            ),
            # slot entity names: "<slot_name> <n> Time" and "<slot_name> <n> Volume"
            cv.Optional(CONF_SLOT_NAME, default="Program"): cv.string_strict,
            # puts the slot entities on a sub-device (esphome: devices:)
            cv.Optional(CONF_DEVICE_ID): cv.string_strict,
        }
    ),
    _dose_builder,
)


def _product_key(value):
    value = cv.string_strict(value).lower()
    if len(value) != 32 or any(c not in "0123456789abcdef" for c in value):
        raise cv.Invalid("A product key is 32 hex characters")
    return value


# a clock datapoint: 4 bytes, written with its own flag
_CLOCK_DATAPOINT_SCHEMA = cv.Schema(
    {
        cv.Required(CONF_ATTRIBUTE): cv.uint8_t,
        cv.Required(CONF_BYTE): cv.int_range(
            min=0, max=GIZWITS_STATUS_MAX - GIZWITS_CLOCK_SIZE
        ),
    }
)


def _check_gizwits(config: ConfigType) -> ConfigType:
    if config[CONF_WRITABLE_BYTES] > config[CONF_STATUS_BYTES]:
        raise cv.Invalid(
            f"The status has {config[CONF_STATUS_BYTES]} bytes",
            path=[CONF_WRITABLE_BYTES],
        )
    if config[CONF_BIT_BYTES] > config[CONF_WRITABLE_BYTES]:
        raise cv.Invalid(
            f"The writable part has {config[CONF_WRITABLE_BYTES]} bytes",
            path=[CONF_BIT_BYTES],
        )
    seen = set()
    for index, schedule in enumerate(config.get(CONF_SCHEDULES, [])):
        path = [CONF_SCHEDULES, index]
        if schedule[CONF_ATTRIBUTE] >= config[CONF_WRITABLE_ATTRIBUTES]:
            reason = f"There are {config[CONF_WRITABLE_ATTRIBUTES]} writable attributes"
        elif schedule[CONF_ATTRIBUTE] in seen:
            reason = "Attribute is used twice"
        elif schedule[CONF_BYTE] + GIZWITS_SCHEDULE_SIZE > config[CONF_WRITABLE_BYTES]:
            raise cv.Invalid(
                f"The writable part has {config[CONF_WRITABLE_BYTES]} bytes",
                path=[*path, CONF_BYTE],
            )
        else:
            seen.add(schedule[CONF_ATTRIBUTE])
            continue
        raise cv.Invalid(reason, path=[*path, CONF_ATTRIBUTE])
    if (clock := config.get(CONF_MCU_CLOCK)) is not None:
        if CONF_TIME_ID not in config:
            raise cv.Invalid(f"'{CONF_MCU_CLOCK}' needs '{CONF_TIME_ID}'")
        for key in (CONF_DATE, CONF_TIME):
            if clock[key][CONF_ATTRIBUTE] >= config[CONF_WRITABLE_ATTRIBUTES]:
                raise cv.Invalid(
                    f"There are {config[CONF_WRITABLE_ATTRIBUTES]} writable attributes",
                    path=[CONF_MCU_CLOCK, key, CONF_ATTRIBUTE],
                )
            if clock[key][CONF_BYTE] + GIZWITS_CLOCK_SIZE > config[CONF_WRITABLE_BYTES]:
                raise cv.Invalid(
                    f"The writable part has {config[CONF_WRITABLE_BYTES]} bytes",
                    path=[CONF_MCU_CLOCK, key, CONF_BYTE],
                )
    return config


# Gizwits serial protocol v4. The status (P0) layout is the one of the device's Gizwits datapoint list:
# an attribute is the index of a writable datapoint (its write flag), a byte or a bit its place in the status.
_GIZWITS_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(JebaoGizwits),
            # the key the main board reports; with another one every write is blocked
            cv.Required(CONF_PRODUCT_KEY): _product_key,
            cv.Required(CONF_STATUS_BYTES): cv.int_range(min=1, max=GIZWITS_STATUS_MAX),
            # bytes from 0 that go into a write
            cv.Required(CONF_WRITABLE_BYTES): cv.int_range(
                min=1, max=GIZWITS_STATUS_MAX
            ),
            cv.Required(CONF_WRITABLE_ATTRIBUTES): cv.int_range(min=1, max=255),
            # the bool and enum datapoints at the start of the status
            cv.Optional(CONF_BIT_BYTES, default=0): cv.int_range(min=0, max=4),
            # answers the MCU's network time request
            cv.Optional(CONF_TIME_ID): cv.use_id(time.RealTimeClock),
            # date and time datapoints of the main board, set by jebao.sync_clock
            cv.Optional(CONF_MCU_CLOCK): cv.Schema(
                {
                    cv.Required(CONF_DATE): _CLOCK_DATAPOINT_SCHEMA,
                    cv.Required(CONF_TIME): _CLOCK_DATAPOINT_SCHEMA,
                }
            ),
            # schedules set from Home Assistant
            cv.Optional(CONF_SCHEDULES): cv.ensure_list(_SCHEDULE_SCHEMA),
            # missed_polls: heartbeats or handshakes in a row without an answer
            cv.Optional(CONF_MCU_WATCHDOG): MCU_WATCHDOG_SCHEMA,
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(uart.UART_DEVICE_SCHEMA),
    _check_gizwits,
)


def CONFIG_SCHEMA(config):
    # first release with uart.request_tx_break()
    cv.require_esphome_version(2026, 12, 0)(config)
    if isinstance(config, dict) and CONF_MODEL in config:
        raise cv.Invalid(
            f"'{CONF_MODEL}' is gone: a Gizwits device is described by '{CONF_PRODUCT_KEY}', its status "
            "layout and the datapoint of each entity, see docs/devices/md4.md",
            path=[CONF_MODEL],
        )
    if isinstance(config, dict) and CONF_PRODUCT_KEY in config:
        return _GIZWITS_SCHEMA(config)
    return _PUMP_SCHEMA(config)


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


def _final_validate_datapoints(hub: ConfigType) -> None:
    """Gizwits: one writer per attribute, and none writes the bits of another one."""
    full = fv.full_config.get()
    # (attribute, first bit, bits, name), bits counted from the first byte of the status
    writers = [
        (conf[CONF_ATTRIBUTE], conf[CONF_BYTE] * 8, GIZWITS_SCHEDULE_SIZE * 8, name)
        for index, conf in enumerate(hub.get(CONF_SCHEDULES, []))
        for name in [f"'{CONF_SCHEDULES}' {index + 1}"]
    ]
    for key, conf in hub.get(CONF_MCU_CLOCK, {}).items():
        writers.append(
            (
                conf[CONF_ATTRIBUTE],
                conf[CONF_BYTE] * 8,
                GIZWITS_CLOCK_SIZE * 8,
                f"'{CONF_MCU_CLOCK}' {key}",
            )
        )
    for platform in ("switch", "number", "select"):
        for conf in full.get(platform, []):
            if conf.get(CONF_PLATFORM) != DOMAIN or CONF_ATTRIBUTE not in conf:
                continue
            if CONF_BIT in conf:
                # the block is one big-endian integer: bit 0 is the last one of its bytes
                bits = conf.get(CONF_WIDTH, 1)
                first = hub[CONF_BIT_BYTES] * 8 - conf[CONF_BIT] - bits
            else:
                bits = 8
                first = conf[CONF_BYTE] * 8
            name = f"{platform} '{conf.get(CONF_NAME)}'"
            writers.append((conf[CONF_ATTRIBUTE], first, bits, name))
    seen = {}
    for attribute, _, _, name in writers:
        if attribute in seen:
            raise cv.Invalid(
                f"Attribute {attribute} is set by {seen[attribute]} and by {name}"
            )
        seen[attribute] = name
    writers.sort(key=lambda writer: writer[1])
    for (_, first, bits, name), (_, other_first, _, other) in pairwise(writers):
        if first + bits > other_first:
            raise cv.Invalid(f"{name} and {other} write the same part of the status")


def _final_validate(config: ConfigType) -> ConfigType:
    gizwits = CONF_PRODUCT_KEY in config
    if gizwits:
        uart.final_validate_device_schema(
            DOMAIN,
            baud_rate=GIZWITS_BAUD_RATE,
            require_tx=True,
            require_rx=True,
            data_bits=8,
            parity="NONE",
            stop_bits=1,
        )(config)
        _final_validate_datapoints(config)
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
    if gizwits:
        full = fv.full_config.get()
        bus = full.get_config_for_path(full.get_path_for_id(config[CONF_UART_ID])[:-1])
        needed = config[CONF_STATUS_BYTES] + GIZWITS_RX_BUFFER_EXTRA
        if bus.get(CONF_RX_BUFFER_SIZE, 0) < needed:
            raise cv.Invalid(
                f"A status of {config[CONF_STATUS_BYTES]} bytes needs '{CONF_RX_BUFFER_SIZE}: {needed}' "
                "or more on its uart"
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


# a Gizwits entity: one datapoint of the status
BYTE_SCHEMA = HUB_CHILD_SCHEMA.extend(
    {cv.Required(CONF_BYTE): cv.int_range(min=0, max=GIZWITS_STATUS_MAX - 1)}
)
_DATAPOINT_KEYS = (CONF_BYTE, CONF_BIT)


def _bit_attribute(config: ConfigType) -> ConfigType:
    # Gizwits numbers the bools first: the attribute of a bit is its number unless given
    config.setdefault(CONF_ATTRIBUTE, config[CONF_BIT])
    return config


def bit_schema(schema: cv.Schema, width: bool = False) -> cv.All:
    """A writable bool (or, with width, enum) datapoint in the bit block."""
    schema = schema.extend(HUB_CHILD_SCHEMA).extend(
        {
            cv.Required(CONF_BIT): cv.int_range(min=0, max=31),
            cv.Optional(CONF_ATTRIBUTE): cv.uint8_t,
        }
    )
    if width:
        schema = schema.extend({cv.Required(CONF_WIDTH): cv.int_range(min=1, max=8)})
    return cv.All(schema, _bit_attribute)


def is_datapoint(config) -> bool:
    return isinstance(config, dict) and any(key in config for key in _DATAPOINT_KEYS)


def platform_schema(
    field_schema, keyed_schema, datapoint_schema=None
) -> Callable[[ConfigType], ConfigType]:
    """An entry with 'field' is one pump entity, one with 'byte' or 'bit' one Gizwits entity; any
    other entry holds the keyed entities."""

    def validator(config):
        if isinstance(config, dict) and CONF_FIELD in config:
            return field_schema(config)
        if datapoint_schema is not None and is_datapoint(config):
            return datapoint_schema(config)
        return keyed_schema(config)

    return validator


def _final_validate_datapoint(config: ConfigType, hub: ConfigType) -> None:
    if CONF_PRODUCT_KEY not in hub:
        raise cv.Invalid(
            f"A datapoint is for a Gizwits hub ('{CONF_PRODUCT_KEY}' under '{DOMAIN}:'); a pump entity "
            f"needs '{CONF_FIELD}'"
        )
    if CONF_BIT in config:
        bits = hub[CONF_BIT_BYTES] * 8
        if config[CONF_BIT] + config.get(CONF_WIDTH, 1) > bits:
            raise cv.Invalid(f"The bit block has {bits} bits", path=[CONF_BIT])
    if CONF_ATTRIBUTE in config:
        if config[CONF_ATTRIBUTE] >= hub[CONF_WRITABLE_ATTRIBUTES]:
            raise cv.Invalid(
                f"There are {hub[CONF_WRITABLE_ATTRIBUTES]} writable attributes",
                path=[CONF_ATTRIBUTE],
            )
        if config.get(CONF_BYTE, 0) >= hub[CONF_WRITABLE_BYTES]:
            raise cv.Invalid(
                f"The writable part has {hub[CONF_WRITABLE_BYTES]} bytes",
                path=[CONF_BYTE],
            )
    if config.get(CONF_BYTE, 0) >= hub[CONF_STATUS_BYTES]:
        raise cv.Invalid(
            f"The status has {hub[CONF_STATUS_BYTES]} bytes", path=[CONF_BYTE]
        )


def final_validate_platform(
    gizwits_keys: set[str],
    pump_keys: set[str] = frozenset(),
    writable: bool = False,
) -> Callable[[ConfigType], ConfigType]:
    """Platform check: a field entry fits the pump's status, a datapoint the Gizwits status, a keyed entry
    belongs to the hub."""

    def validator(config: ConfigType) -> ConfigType:
        hub = fv.full_config.get()[DOMAIN]
        gizwits = CONF_PRODUCT_KEY in hub
        if is_datapoint(config) and CONF_FIELD not in config:
            _final_validate_datapoint(config, hub)
            return config
        if CONF_FIELD in config:
            if gizwits:
                raise cv.Invalid(
                    f"'{CONF_FIELD}' is for pumps; a Gizwits entity needs its datapoint",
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
        allowed = gizwits_keys if gizwits else pump_keys
        for key in (gizwits_keys | pump_keys) - allowed:
            if key in config:
                raise cv.Invalid(f"'{key}' is not available on this hub", path=[key])
        if not any(key in config for key in allowed):
            needed = f"'{CONF_BYTE}' or '{CONF_BIT}'" if gizwits else f"'{CONF_FIELD}'"
            raise cv.Invalid(f"An entity of this hub needs {needed}")
        return config

    return validator


async def to_code(config: ConfigType) -> None:
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await uart.register_uart_device(var, config)
    if CONF_PRODUCT_KEY in config:
        cg.add(var.set_product_key(config[CONF_PRODUCT_KEY]))
        cg.add(
            var.set_layout(
                config[CONF_STATUS_BYTES],
                config[CONF_WRITABLE_BYTES],
                config[CONF_BIT_BYTES],
                config[CONF_WRITABLE_ATTRIBUTES],
            )
        )
        for schedule in config.get(CONF_SCHEDULES, []):
            cg.add_define("USE_JEBAO_SCHEDULE")
            for index, slot in enumerate(schedule[CONF_SLOT_ENTITIES]):
                entities = (
                    await datetime_.new_datetime(slot[CONF_TIME]),
                    await number_.new_number(
                        slot[CONF_VALUE],
                        min_value=0,
                        max_value=GIZWITS_SLOT_MAX_ML,
                        step=1,
                    ),
                )
                for entity in entities:
                    await cg.register_parented(entity, var)
                    cg.add(
                        entity.set_slot(
                            schedule[CONF_ATTRIBUTE], schedule[CONF_BYTE], index
                        )
                    )
        if (mcu_clock := config.get(CONF_MCU_CLOCK)) is not None:
            date, clock_time = mcu_clock[CONF_DATE], mcu_clock[CONF_TIME]
            cg.add(
                var.set_clock(
                    date[CONF_ATTRIBUTE],
                    date[CONF_BYTE],
                    clock_time[CONF_ATTRIBUTE],
                    clock_time[CONF_BYTE],
                )
            )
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


automation.register_apply_action(
    "jebao.sync_clock",
    automation.maybe_simple_id({cv.Required(CONF_ID): cv.use_id(JebaoGizwits)}),
    automation.ApplyCall("sync_clock()"),
)
