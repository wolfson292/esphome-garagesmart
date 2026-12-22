import esphome.codegen as cg
from esphome.components import sensor
import esphome.config_validation as cv
from esphome.const import STATE_CLASS_MEASUREMENT

from . import CONF_MYLIFTER_ID, MYLIFTER_CHILD_SCHEMA
from ._lifter import CONF_LIFTER, LIFTER_NUMBER, validate_lifter_number

DEPENDENCIES = ["mylifter"]

CONF_POSITION = "position"
CONF_LOAD = "load"

# Both are the lifter's raw units: encoder counts, and the value behind the app's load gauge.
CONFIG_SCHEMA = MYLIFTER_CHILD_SCHEMA.extend(
    {
        cv.Optional(CONF_LIFTER, default=1): LIFTER_NUMBER,
        cv.Optional(CONF_POSITION): sensor.sensor_schema(
            icon="mdi:arrow-expand-vertical",
            accuracy_decimals=0,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_LOAD): sensor.sensor_schema(
            icon="mdi:weight",
            accuracy_decimals=0,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
    }
)
FINAL_VALIDATE_SCHEMA = validate_lifter_number


async def to_code(config):
    hub = await cg.get_variable(config[CONF_MYLIFTER_ID])
    index = config[CONF_LIFTER] - 1
    if conf := config.get(CONF_POSITION):
        cg.add(hub.set_position_sensor(index, await sensor.new_sensor(conf)))
    if conf := config.get(CONF_LOAD):
        cg.add(hub.set_load_sensor(index, await sensor.new_sensor(conf)))
