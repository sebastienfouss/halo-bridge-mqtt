#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Isolate field conversion logic from the serial hardware.
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
sed '/^int main()/,$d' tests/check.cpp > "$tmp/test.cpp"
sed -n '/^int HaloBridge::observed/,/^void HaloBridge::start_pairing/{/start_pairing/!p;}' components/halo_bridge/halo_bridge.cpp >> "$tmp/test.cpp"
sed -n '/^int main()/,$p' tests/check.cpp >> "$tmp/test.cpp"
cc -c components/halo_bridge/halo_payload.c -o "$tmp/halo_payload.o"
# Modified 2026-12-27: with the levels shown (components/halo_bridge/halo_levels.cpp).
c++ -std=c++17 -Wall -Wextra -Werror -Icomponents/halo_bridge -c components/halo_bridge/halo_levels.cpp -o "$tmp/halo_levels.o"
c++ -std=c++17 -Icomponents/halo_bridge "$tmp/test.cpp" "$tmp/halo_payload.o" "$tmp/halo_levels.o" -o "$tmp/check"
"$tmp/check"
# Added 2026-12-31: the lamp as one mode (components/halo_bridge/halo_mode.h).
c++ -std=c++17 -Wall -Wextra -Werror -Icomponents/halo_bridge tests/mode_check.cpp components/halo_bridge/halo_mode.cpp -o "$tmp/mode_check"
"$tmp/mode_check"
# Added 2026-12-27: the web page's API (components/halo_web).
c++ -std=c++17 -Wall -Wextra -Werror -Icomponents/halo_web tests/web_check.cpp components/halo_web/halo_web_logic.cpp components/halo_mqtt/halo_mqtt_logic.cpp -o "$tmp/web_check"
"$tmp/web_check"
# Added 2026-12-27: the MQTT topics and checks (components/halo_mqtt).
c++ -std=c++17 -Wall -Wextra -Werror -Icomponents/halo_mqtt tests/mqtt_check.cpp components/halo_mqtt/halo_mqtt_logic.cpp -o "$tmp/mqtt_check"
"$tmp/mqtt_check"
# Added 2026-12-27: every message the C3 API can send (halo_web, and halo_mqtt when it saves the settings)
# has an English translation in the page (ERREURS_EN).
{ grep -hv 'ESP_LOG' components/halo_web/halo_web.cpp components/halo_web/halo_web_logic.cpp
  grep -h 'return "' components/halo_mqtt/halo_mqtt.cpp; } \
  | grep -o '"[^"%\\]*"' | grep "[[:alpha:]'] [[:alpha:]]" | grep -v '^"[0-9]' | sort -u > "$tmp/messages"
test -s "$tmp/messages"
while IFS= read -r m; do
  grep -qF "$m:\"" web/index.html || { echo "web/index.html: no English for $m"; exit 1; }
done < "$tmp/messages"
echo "OK page ($(wc -l < "$tmp/messages" | tr -d ' ') messages)"
# Added 2026-12-29: the refusals the page leaves to the bridge's log (DU_PONT) are ones the
# bridge sends, word for word: else the page would note none of them.
awk '/^const DU_PONT=new Set\(\[/{f=1} f{print} f&&/\]\);/{exit}' web/index.html \
  | sed 's/^const DU_PONT=new Set(\[//' | grep -o "'[^']*'\|\"[^\"]*\"" | sed 's/^.//; s/.$//' > "$tmp/du_pont"
test "$(wc -l < "$tmp/du_pont" | tr -d ' ')" -eq 8
while IFS= read -r m; do
  grep -qF "\"$m\"" components/halo_web/halo_web.cpp || { echo "web/index.html: DU_PONT has \"$m\", which the bridge never sends"; exit 1; }
done < "$tmp/du_pont"
echo "OK log ($(wc -l < "$tmp/du_pont" | tr -d ' ') refusals left to the bridge)"
# Added 2026-12-29: while the default password is in use, the page shows only the password and the
# language blocks of Settings. Every other block there must be hidden by imposerMdp(): their API
# calls answer 403 until then, so a block left out would stay on "Chargement…".
awk '/<section data-vue="reglages"/{f=1} f&&/<\/section>/{exit} f' web/index.html \
  | grep -o 'class="bloc" id="[A-Za-z]*"' | sed 's/.*id="//; s/"$//' > "$tmp/blocs"
test -s "$tmp/blocs"
while IFS= read -r b; do
  case "$b" in mdpBloc|lBloc) continue ;; esac
  grep -qF "\$('$b').hidden=f;" web/index.html || { echo "web/index.html: $b stays shown while the default password is in use"; exit 1; }
done < "$tmp/blocs"
echo "OK default password ($(wc -l < "$tmp/blocs" | tr -d ' ') blocks in Settings)"
