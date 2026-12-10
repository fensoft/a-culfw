"""Run portable C tests: python run.py [C compiler and optional arguments]."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
compiler = sys.argv[1:] or ["cc"]
if compiler == ["--zig"]:
    import ziglang
    compiler = [str(Path(ziglang.__file__).with_name("zig.exe" if sys.platform == "win32" else "zig")), "cc"]
def unique_object(pairs):
    result = {}
    for key, value in pairs:
        assert key not in result, f"Duplicate JSON key: {key}"
        result[key] = value
    return result

with tempfile.TemporaryDirectory(prefix="cube-mqtt-") as folder:
    for index, (name, flags) in enumerate((("moritz_async", ["-DCUBE_RX_PIPELINE"]), ("bridge", ["-DTEST_RX_PIPELINE"]), ("moritz_pipeline", []), ("moritz_ack", []), ("uip_console", ["-DCUL_TCP_BUFFER_SIZE=208", "-I" + str(HERE / "uip_console_stubs")]), ("tcplink", ["-DTEST_TCP_SMALL"]), ("uip_console", ["-I" + str(HERE / "uip_console_stubs")]), ("uip_poll", ["-I" + str(HERE / "uip_poll_stubs")]), ("tcp_validate", []), ("tcplink", []), ("cube_watchdog_feed", []), ("cube_watchdog_feed", ["-DTEST_NO_AUTO"]), ("cube_retained", []), ("cube_resilience", []), ("clock", []), ("boot", []), ("moritz_rx", []), ("moritz_async", []), ("radio_led", []), ("cdc", []), ("identity", []), ("settings", []), ("transport", []), ("bridge", []), ("bridge", ["-DNO_CREDITS"]), ("transport", ["-DTEST_WITHOUT_HA"]), ("bridge", ["-DTEST_WITHOUT_HA"]))):
        binary = Path(folder) / (str(index) + "_" + name + (".exe" if sys.platform == "win32" else ""))
        version_flags = ['-DVERSION="v11-dev-42"', '-DBUILD_NUMBER="42"'] if name == "bridge" else []
        subprocess.run(compiler + flags + version_flags + (["-I" + str(HERE.parents[2] / "at91lib"), "-I" + str(HERE.parents[2])] if name in ("cube_resilience", "tcplink", "uip_console") else []) + ["-std=c99", "-Wall", "-Wextra", "-Werror", "-g",
                       "-I" + str(HERE / "stubs"), "-I" + str(HERE.parent),
                       str(HERE / ("test_" + name + ".c"))] + ([str(HERE.parents[2] / "clib/cul_tcp_validate.c")] if name in ("tcp_validate", "tcplink", "uip_console") else []) + ["-o", str(binary)], check=True)
        result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=20)
        if result.returncode:
            print("\n".join(result.stdout.splitlines()[-3:]))
            print(result.stderr, file=sys.stderr)
            raise SystemExit(result.returncode)
        configs = {}
        for line in result.stdout.splitlines():
            if "\t" not in line:
                print(line)
                continue
            topic, payload = line.split("\t", 1)
            data = json.loads(payload, object_pairs_hook=unique_object)
            if topic.endswith("/config"):
                assert "avty_t" in data or "availability" in data or topic.endswith("_room/config"), topic
                configs[topic] = data
        if "-DTEST_WITHOUT_HA" in flags:
            assert not configs, "Discovery published without HAS_MQTT_HA"
        if name == "bridge" and "-DTEST_WITHOUT_HA" not in flags:
            climate = configs["homeassistant/climate/max_ABCDEF/config"]
            assert climate["modes"] == ["auto", "heat", "off"]
            assert climate["temp_cmd_t"] == "~/set"
            assert climate["uniq_id"] == "max_ABCDEF_climate"
            # HA rejects discovery that advertises its reserved reset preset.
            assert climate["pr_modes"] == ["eco", "comfort", "Window Open", "On", "boost"]
            assert "none" not in climate["pr_modes"]
            assert "homeassistant/climate/max_445566/config" not in configs
            assert "homeassistant/sensor/max_112233_valve_position/config" not in configs
            assert "homeassistant/binary_sensor/max_445566_window/config" in configs
            for component, key in (("select", "display_mode"), ("text", "vacation"), ("button", "forget")):
                owner = "112233" if key == "display_mode" else "ABCDEF"
                assert f"homeassistant/{component}/max_{owner}_{key}/config" in configs
            assert "homeassistant/select/max_ABCDEF_boost_duration/config" in configs
            assert "homeassistant/select/max_ABCDEF_display_mode/config" not in configs
            assert "homeassistant/switch/max_bridge_filter/config" in configs
            battery_count = configs["homeassistant/sensor/max_bridge_low_battery_devices/config"]
            assert battery_count["stat_t"] == "max/bridge/info"
            assert battery_count["val_tpl"] == "{{ value_json.low_battery_devices }}"
            assert battery_count["dev"]["ids"] == ["max_bridge"]
            bridge = configs["homeassistant/sensor/max_bridge_max_radio_address/config"]
            assert bridge["val_tpl"] == "{{ value_json.max_radio_address }}"
            assert bridge["dev"]["cns"] == [["mac", "00:11:22:33:44:55"]]
            assert bridge["dev"]["sw"] == "v11-dev-42"
            assert bridge["dev"]["serial_number"] == "NKF0015744"
            assert "homeassistant/sensor/max_bridge_serial_number/config" in configs
            room = configs["homeassistant/text/max_ABCDEF_room/config"]
            assert room["cmd_t"] == room["stat_t"] == "~/room"
            assert room["ret"] is True and room["qos"] == 1 and room["min"] == 0
            assert "availability" not in room # Room metadata also works for sleeping devices.
            assert configs["homeassistant/sensor/max_bridge_ip_address/config"]["stat_t"] == "max/bridge/info"
            # HA 2026.11 validates the cached text again when availability changes.
            # Unknown configuration and an unset alias must satisfy discovery too.
            for owner, suffix in (("ABCDEF", "name"), ("ABCDEF", "config_temperatures"), ("ABCDEF", "config_valve")):
                config = configs[f"homeassistant/text/max_{owner}_{suffix}/config"]
                assert config["stat_t"] == "~/attributes"
                for availability in ("offline", "online", "online"):
                    cached_state = ""
                    assert config["min"] <= len(cached_state) <= config["max"], (suffix, availability)
            for key in ("hide_week_profiles", "hide_advanced_settings", "hide_device_settings"):
                assert f"homeassistant/switch/max_bridge_{key}/config" in configs
            print(f"{len(configs)} discovery payloads validated as JSON")
