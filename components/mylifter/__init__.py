"""myLIFTER / Garage Smart ceiling lifts over BLE (single lifter or locked group)."""

import re

import esphome.codegen as cg
from esphome.components import ble_client
import esphome.config_validation as cv
from esphome.const import CONF_ID

CODEOWNERS = ["@wolfson292"]
DEPENDENCIES = ["ble_client"]
MULTI_CONF = True

CONF_MYLIFTER_ID = "mylifter_id"
CONF_LIFTERS = "lifters"
CONF_PASSKEY = "passkey"
CONF_PAUSE_CLIENTS = "pause_clients"
CONF_CONNECT_TIMEOUT = "connect_timeout"
CONF_IDLE_DISCONNECT = "idle_disconnect"
CONF_JOG_DURATION = "jog_duration"
CONF_MAX_MOVE_TIME = "max_move_time"

mylifter_ns = cg.esphome_ns.namespace("mylifter")
MyLifter = mylifter_ns.class_("MyLifter", cg.Component)
Lifter = mylifter_ns.class_("Lifter", ble_client.BLEClientNode)

MAX_LIFTERS = 4


def passkey(value):
    """Six bytes in the order they go over the air, e.g. 01:23:45:67:89:AB."""
    value = re.sub(r"[\s:\-]", "", cv.string_strict(value))
    if not re.fullmatch(r"[0-9a-fA-F]{12}", value):
        raise cv.Invalid("passkey must be 6 hex bytes, e.g. 01:23:45:67:89:AB")
    return value.upper()


LIFTER_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(Lifter),
        cv.Optional(CONF_PASSKEY): cv.sensitive(passkey),
    }
).extend(ble_client.BLE_CLIENT_SCHEMA)


def _unique_clients(config):
    ids = [str(x[ble_client.CONF_BLE_CLIENT_ID]) for x in config[CONF_LIFTERS]]
    if len(set(ids)) != len(ids):
        raise cv.Invalid("each lifter needs its own ble_client_id")
    for client in config[CONF_PAUSE_CLIENTS]:
        if str(client) in ids:
            raise cv.Invalid(f"{client} is a lifter; it can't be in {CONF_PAUSE_CLIENTS}")
    return config


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(MyLifter),
            cv.Required(CONF_LIFTERS): cv.All(
                cv.ensure_list(LIFTER_SCHEMA), cv.Length(min=1, max=MAX_LIFTERS)
            ),
            cv.Optional(CONF_PAUSE_CLIENTS, default=[]): cv.ensure_list(
                cv.use_id(ble_client.BLEClient)
            ),
            cv.Optional(
                CONF_CONNECT_TIMEOUT, default="45s"
            ): cv.positive_time_period_milliseconds,
            cv.Optional(
                CONF_IDLE_DISCONNECT, default="30s"
            ): cv.positive_time_period_milliseconds,
            cv.Optional(CONF_JOG_DURATION, default="1500ms"): cv.All(
                cv.positive_time_period_milliseconds,
                cv.Range(
                    min=cv.TimePeriod(milliseconds=200), max=cv.TimePeriod(seconds=10)
                ),
            ),
            cv.Optional(CONF_MAX_MOVE_TIME, default="120s"): cv.All(
                cv.positive_time_period_milliseconds,
                cv.Range(max=cv.TimePeriod(minutes=5)),
            ),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    _unique_clients,
)

MYLIFTER_CHILD_SCHEMA = cv.Schema(
    {cv.GenerateID(CONF_MYLIFTER_ID): cv.use_id(MyLifter)}
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_connect_timeout(config[CONF_CONNECT_TIMEOUT]))
    cg.add(var.set_idle_disconnect(config[CONF_IDLE_DISCONNECT]))
    cg.add(var.set_jog_duration(config[CONF_JOG_DURATION]))
    cg.add(var.set_max_move_time(config[CONF_MAX_MOVE_TIME]))
    for conf in config[CONF_LIFTERS]:
        lifter = cg.new_Pvariable(conf[CONF_ID])
        await ble_client.register_ble_node(lifter, conf)
        if key := conf.get(CONF_PASSKEY):
            # Little-endian: byte 0 on the wire is the lowest byte.
            value = int.from_bytes(bytes.fromhex(key), "little")
            cg.add(lifter.set_passkey(cg.RawExpression(f"0x{value:012X}ULL")))
        cg.add(var.add_lifter(lifter))
    for conf in config[CONF_PAUSE_CLIENTS]:
        cg.add(var.add_pause_client(await cg.get_variable(conf)))
