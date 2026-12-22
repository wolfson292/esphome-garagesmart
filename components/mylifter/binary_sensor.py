import esphome.codegen as cg
from esphome.components import binary_sensor
import esphome.config_validation as cv
from esphome.const import ENTITY_CATEGORY_DIAGNOSTIC

from . import CONF_MYLIFTER_ID, MYLIFTER_CHILD_SCHEMA

DEPENDENCIES = ["mylifter"]

CONFIG_SCHEMA = MYLIFTER_CHILD_SCHEMA.extend(
    {
        cv.Optional("moving"): binary_sensor.binary_sensor_schema(icon="mdi:elevator"),
        cv.Optional("connected"): binary_sensor.binary_sensor_schema(
            icon="mdi:bluetooth-connect", entity_category=ENTITY_CATEGORY_DIAGNOSTIC
        ),
        cv.Optional("paired"): binary_sensor.binary_sensor_schema(
            icon="mdi:link-variant", entity_category=ENTITY_CATEGORY_DIAGNOSTIC
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_MYLIFTER_ID])
    for key in ("moving", "connected", "paired"):
        if conf := config.get(key):
            var = await binary_sensor.new_binary_sensor(conf)
            cg.add(getattr(hub, f"set_{key}_binary_sensor")(var))
