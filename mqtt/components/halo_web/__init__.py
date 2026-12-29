# SPDX-License-Identifier: GPL-3.0-only
"""Added 2026-12-27: the Halo web page on the C3, behind a password.

The page starts with admin/admin and makes the user choose a password on first use.
Its MQTT settings (broker, port, user, password, topic prefix) belong to halo_mqtt.
2026-12-29: the Wi-Fi network, and with ota_id, updates over the network take the
page's password.
"""

import gzip
from pathlib import Path

import esphome.codegen as cg
from esphome.components import web_server_base
from esphome.components.esphome.ota import ESPHomeOTAComponent
from esphome.components.halo_bridge import CONF_HALO_BRIDGE_ID, HaloBridge
from esphome.components.halo_mqtt import CONF_HALO_MQTT_ID, HaloMqtt
from esphome.components.web_server_base import CONF_WEB_SERVER_BASE_ID
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_PASSWORD, CONF_RAW_DATA_ID, CONF_USERNAME
from esphome.core import HexInt

DEPENDENCIES = ["network", "halo_bridge", "halo_mqtt"]
AUTO_LOAD = ["web_server_base"]

CONF_PAGE = "page"
CONF_SETUP_PAGE = "setup_page"
CONF_SETUP_DATA_ID = "setup_data_id"
CONF_AUTH = "auth"
CONF_RESET_PASSWORD = "reset_password"
CONF_OTA_ID = "ota_id"

halo_web_ns = cg.esphome_ns.namespace("halo_web")
HaloWeb = halo_web_ns.class_("HaloWeb", cg.Component)


def _consume_sockets(config):
    """The page polls once a second and posts commands; the listening socket is web_server_base's."""
    from esphome.components import socket

    socket.consume_sockets(3, "halo_web")(config)
    return config


def _printable(value):
    value = cv.string_strict(value)
    if any(not 0x20 <= ord(c) <= 0x7E for c in value):
        raise cv.Invalid("use printable ASCII only")
    return value


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(HaloWeb),
            cv.GenerateID(CONF_WEB_SERVER_BASE_ID): cv.use_id(web_server_base.WebServerBase),
            cv.GenerateID(CONF_HALO_BRIDGE_ID): cv.use_id(HaloBridge),
            cv.GenerateID(CONF_HALO_MQTT_ID): cv.use_id(HaloMqtt),
            # The login before the user picks a password in the page. ESPHome lets
            # everyone in when the user name is empty: never allow that.
            cv.Optional(CONF_USERNAME, default="admin"): cv.All(_printable, cv.Length(min=1, max=32)),
            cv.Optional(CONF_PASSWORD, default="admin"): cv.All(_printable, cv.Length(min=1, max=64)),
            # Forgotten password: flash once with true (back to the default), then again with false.
            cv.Optional(CONF_RESET_PASSWORD, default=False): cv.boolean,
            # Digest keeps the password off the wire; plain http otherwise sends it on every request.
            cv.Optional(CONF_AUTH, default="digest"): cv.one_of("digest", "basic", lower=True),
            cv.Optional(CONF_PAGE, default="web/index.html"): cv.file_,
            # Added 2026-12-29: the page of the bridge's own network (captive_portal).
            cv.Optional(CONF_SETUP_PAGE, default="web/setup.html"): cv.file_,
            cv.GenerateID(CONF_SETUP_DATA_ID): cv.declare_id(cg.uint8),
            # Added 2026-12-29: the page's password becomes this OTA's, so an image
            # shared with everyone has no update password of its own. The OTA needs
            # a password key, even "", for ESPHome to build its password check.
            cv.Optional(CONF_OTA_ID): cv.use_id(ESPHomeOTAComponent),
            cv.GenerateID(CONF_RAW_DATA_ID): cv.declare_id(cg.uint8),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    cv.only_on_esp32,
    _consume_sockets,
)


async def to_code(config):
    base = await cg.get_variable(config[CONF_WEB_SERVER_BASE_ID])
    var = cg.new_Pvariable(config[CONF_ID], base)
    await cg.register_component(var, config)
    cg.add(var.set_bridge(await cg.get_variable(config[CONF_HALO_BRIDGE_ID])))
    cg.add(var.set_mqtt(await cg.get_variable(config[CONF_HALO_MQTT_ID])))

    # mtime=0: the same page gives the same bytes, so an unchanged page doesn't force a rebuild.
    page = gzip.compress(Path(config[CONF_PAGE]).read_bytes(), compresslevel=9, mtime=0)
    data = cg.progmem_array(config[CONF_RAW_DATA_ID], [HexInt(x) for x in page])
    cg.add(var.set_page(data, len(page)))
    setup = gzip.compress(Path(config[CONF_SETUP_PAGE]).read_bytes(), compresslevel=9, mtime=0)
    setup_data = cg.progmem_array(config[CONF_SETUP_DATA_ID], [HexInt(x) for x in setup])
    cg.add(var.set_setup_page(setup_data, len(setup)))
    # Here, before App.setup(): the portal can open during the Wi-Fi's setup, and the
    # first handler in the list that says yes gets the request.
    cg.add(base.add_handler_without_auth(var.setup_page()))

    cg.add_define("USE_WEBSERVER_AUTH")
    if config[CONF_AUTH] == "digest":
        cg.add_define("USE_WEBSERVER_AUTH_DIGEST")
    cg.add(var.set_default_login(config[CONF_USERNAME], config[CONF_PASSWORD]))
    cg.add(var.set_reset_password(config[CONF_RESET_PASSWORD]))
    if CONF_OTA_ID in config:
        cg.add_define("USE_HALO_WEB_OTA")
        cg.add(var.set_ota(await cg.get_variable(config[CONF_OTA_ID])))
