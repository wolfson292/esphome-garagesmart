import esphome.codegen as cg
from esphome.components import text_sensor
import esphome.config_validation as cv

from . import CONF_MYLIFTER_ID, MYLIFTER_CHILD_SCHEMA
from ._lifter import CONF_LIFTER, LIFTER_NUMBER, validate_lifter_number

DEPENDENCIES = ["mylifter"]

CONF_STATUS = "status"
CONF_ERROR = "error"

CONFIG_SCHEMA = MYLIFTER_CHILD_SCHEMA.extend(
    {
        # Only applies to `error`; `status` covers the whole group.
        cv.Optional(CONF_LIFTER, default=1): LIFTER_NUMBER,
        cv.Optional(CONF_STATUS): text_sensor.text_sensor_schema(
            icon="mdi:information-outline"
        ),
        cv.Optional(CONF_ERROR): text_sensor.text_sensor_schema(
            icon="mdi:alert-circle-outline"
        ),
    }
)
FINAL_VALIDATE_SCHEMA = validate_lifter_number


async def to_code(config):
    hub = await cg.get_variable(config[CONF_MYLIFTER_ID])
    if conf := config.get(CONF_STATUS):
        cg.add(hub.set_status_text_sensor(await text_sensor.new_text_sensor(conf)))
    if conf := config.get(CONF_ERROR):
        var = await text_sensor.new_text_sensor(conf)
        cg.add(hub.set_error_text_sensor(config[CONF_LIFTER] - 1, var))
