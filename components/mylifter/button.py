import esphome.codegen as cg
from esphome.components import button
import esphome.config_validation as cv
from esphome.const import ENTITY_CATEGORY_CONFIG, ENTITY_CATEGORY_DIAGNOSTIC

from . import CONF_MYLIFTER_ID, MYLIFTER_CHILD_SCHEMA, mylifter_ns

DEPENDENCIES = ["mylifter"]

Request = mylifter_ns.enum("Request", is_class=True)
MyLifterButton = mylifter_ns.class_("MyLifterButton", button.Button)
MyLifterStopButton = mylifter_ns.class_("MyLifterStopButton", button.Button)

CONF_STOP = "stop"
REQUESTS = {
    "raise": (Request.RAISE, "mdi:arrow-up-bold-box", None),
    "lower": (Request.LOWER, "mdi:arrow-down-bold-box", None),
    "jog_up": (Request.JOG_UP, "mdi:chevron-up", None),
    "jog_down": (Request.JOG_DOWN, "mdi:chevron-down", None),
    "pair": (Request.PAIR, "mdi:link-variant", ENTITY_CATEGORY_CONFIG),
    "clear_error": (Request.CLEAR_ERROR, "mdi:alert-remove", ENTITY_CATEGORY_CONFIG),
    "refresh": (Request.REFRESH, "mdi:refresh", ENTITY_CATEGORY_DIAGNOSTIC),
}


def _schema(cls, icon, category):
    if category is None:
        return button.button_schema(cls, icon=icon)
    return button.button_schema(cls, icon=icon, entity_category=category)


CONFIG_SCHEMA = MYLIFTER_CHILD_SCHEMA.extend(
    {
        cv.Optional(key): _schema(MyLifterButton, icon, category)
        for key, (_, icon, category) in REQUESTS.items()
    }
).extend({cv.Optional(CONF_STOP): _schema(MyLifterStopButton, "mdi:stop-circle", None)})


async def to_code(config):
    for key, (request, _, _) in REQUESTS.items():
        if conf := config.get(key):
            var = await button.new_button(conf, request)
            await cg.register_parented(var, config[CONF_MYLIFTER_ID])
    if conf := config.get(CONF_STOP):
        var = await button.new_button(conf)
        await cg.register_parented(var, config[CONF_MYLIFTER_ID])
