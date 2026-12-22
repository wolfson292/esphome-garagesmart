"""Shared by the per-lifter platforms."""

import esphome.config_validation as cv
from esphome.const import CONF_ID
import esphome.final_validate as fv

from . import CONF_LIFTERS, CONF_MYLIFTER_ID, MAX_LIFTERS

CONF_LIFTER = "lifter"
LIFTER_NUMBER = cv.int_range(min=1, max=MAX_LIFTERS)


def validate_lifter_number(config):
    for hub in fv.full_config.get().get("mylifter", []):
        if hub[CONF_ID] == config[CONF_MYLIFTER_ID] and config[CONF_LIFTER] > len(
            hub[CONF_LIFTERS]
        ):
            raise cv.Invalid(
                f"lifter {config[CONF_LIFTER]} doesn't exist: this mylifter has "
                f"{len(hub[CONF_LIFTERS])}",
                path=[CONF_LIFTER],
            )
    return config
