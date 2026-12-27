# SPDX-License-Identifier: GPL-3.0-only
"""Added 2026-12-27: the MQTT topics, under a prefix the web page can change.

The broker, port, user and password come from the YAML's mqtt: section until the
page saves its own. The topics, payloads and retain flags are those the YAML used.
"""

import esphome.codegen as cg
from esphome.components.halo_bridge import CONF_HALO_BRIDGE_ID, HaloBridge
import esphome.config_validation as cv
from esphome.const import CONF_BROKER, CONF_ID, CONF_PASSWORD, CONF_PORT, CONF_USERNAME
from esphome.core import CORE

DEPENDENCIES = ["mqtt", "halo_bridge"]

CONF_PREFIX = "prefix"
CONF_HALO_MQTT_ID = "halo_mqtt_id"

halo_mqtt_ns = cg.esphome_ns.namespace("halo_mqtt")
HaloMqtt = halo_mqtt_ns.class_("HaloMqtt", cg.Component)


def _prefix(value):
    """Same rule as topic_prefix() in halo_mqtt_logic.cpp."""
    value = cv.string_strict(value)
    allowed = set("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_/")
    if (
        not 1 <= len(value) <= 64
        or value[0] == "/"
        or value[-1] == "/"
        or "//" in value
        or not set(value) <= allowed
    ):
        raise cv.Invalid("letters, digits, - _ . and /, no empty level, at most 64 characters")
    return value


CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(HaloMqtt),
        cv.GenerateID(CONF_HALO_BRIDGE_ID): cv.use_id(HaloBridge),
        cv.Optional(CONF_PREFIX, default="benq/halo"): _prefix,
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_bridge(await cg.get_variable(config[CONF_HALO_BRIDGE_ID])))
    mqtt = CORE.config["mqtt"]
    cg.add(
        var.set_firmware(
            mqtt[CONF_BROKER],
            mqtt[CONF_PORT],
            mqtt.get(CONF_USERNAME, ""),
            mqtt.get(CONF_PASSWORD, ""),
            config[CONF_PREFIX],
        )
    )
