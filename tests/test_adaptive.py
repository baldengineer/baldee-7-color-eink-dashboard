"""Run the actual adaptive publisher templates against local Home Assistant fixtures."""

import ast
from datetime import datetime, timedelta
import json
import math
import os
from pathlib import Path
import unittest
from zoneinfo import ZoneInfo

from jinja2 import StrictUndefined
from jinja2.sandbox import ImmutableSandboxedEnvironment
import yaml


SOURCE = Path(__file__).resolve().parents[1] / "home-assistant" / "eink-adaptive.yaml"
ZONE = ZoneInfo("America/Chicago")
GARAGE = "sensor.garage_baldsense_garage_temperature"
MACHINE = "sensor.kitchen_dishwasher_machine_state"
ETA = "sensor.kitchen_dishwasher_completion_time"
FINISHED = "input_datetime.eink_wash_finished"
EXPIRES = "input_datetime.eink_test_until"
PRINTER = "sensor.lab_octoprint_current_state"
PRINTING = "binary_sensor.lab_octoprint_printing"
PRINT_ERROR = "binary_sensor.lab_octoprint_printing_error"
PRINT_END = "sensor.lab_octoprint_estimated_finish_time"


def as_function(macro):
    def call(*args):
        returned = []
        macro(*args, returns=returned.append)
        return returned[0]

    return call


def as_datetime(value, default=None):
    if isinstance(value, datetime):
        return value
    if isinstance(value, (float, int)):
        return datetime.fromtimestamp(value, ZONE)
    try:
        return datetime.fromisoformat(value)
    except (ValueError, TypeError):
        return default


def as_timestamp(value, default=None):
    stamp = as_datetime(value)
    return stamp.timestamp() if stamp else default


def is_number(value):
    try:
        return math.isfinite(float(value))
    except (TypeError, ValueError):
        return False


class AdaptiveTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.config = yaml.safe_load(SOURCE.read_text(encoding="utf-8"))
        cls.actions = cls.config["actions"]
        env = ImmutableSandboxedEnvironment(undefined=StrictUndefined, extensions=["jinja2.ext.do"])
        env.filters.update(as_function=as_function, to_json=json.dumps)
        env.globals.update(
            as_local=lambda value: value.astimezone(ZONE), as_timestamp=as_timestamp,
            as_datetime=as_datetime, is_number=is_number, timedelta=timedelta,
        )
        source = next(a["variables"]["rendered"] for a in cls.actions if "variables" in a)
        # Windows uses %# rather than %- to suppress zero padding.
        cls.rendered = env.from_string(source.replace("%-", "%#") if os.name == "nt" else source)
        cls.publish = next(a for a in cls.actions if a.get("action") == "mqtt.publish")
        cls.payload = env.from_string(cls.publish["data"]["payload"])
        cls.cadence = env.from_string(cls.config["conditions"][0]["conditions"][1]["value_template"])

    def setUp(self):
        self.now = datetime(2026, 12, 18, 17, 45, tzinfo=ZONE)
        self.states = {
            "weather.home": "cloudy",
            "sun.sun": "below_horizon",
            "sensor.sun_next_rising": "2026-12-19T13:13:00+00:00",
            "sensor.sun_next_setting": "2026-12-19T22:21:00+00:00",
            "sensor.eink_bright_today": "5.16",
            GARAGE: "1.5",
            MACHINE: "run",
            ETA: "2026-12-19T00:40:00+00:00",
        }
        for name in ["tomorrow", "rain", "snow", "garage_graph", "dishwasher", "dishwasher_eta",
                     "batteries", "battery_trisensor", "battery_side", "battery_front",
                     "battery_fridge", "battery_back"] + [f"dynamic_{i}" for i in range(1, 7)]:
            self.states["input_boolean.eink_" + name] = "on"
        self.attrs = {
            ("weather.home", "temperature_unit"): "°C",
            ("weather.home", "temperature"): -1.5,
            (GARAGE, "unit_of_measurement"): "°C",
        }
        self.responses = {}

    def hourly(self, *periods):
        self.responses["hourly"] = {"weather.home": {"forecast": [
            {"datetime": stamp, "condition": condition, "precipitation_probability": probability}
            for stamp, condition, probability in periods
        ]}}

    def sample(self):
        raw = self.rendered.render(
            now=lambda: self.now, states=lambda e: self.states.get(e, "unknown"),
            is_state=lambda e, s: self.states.get(e) == s,
            has_value=lambda e: self.states.get(e) not in (None, "unknown", "unavailable"),
            state_attr=lambda e, k: self.attrs.get((e, k)), **self.responses,
        )
        # Home Assistant uses native values between actions, then serializes once for MQTT.
        self.result = ast.literal_eval(raw.strip())
        self.preview = self.result["preview"]
        self.assertLessEqual(len(self.preview), 255)
        self.assertEqual(len(self.preview.splitlines()), 7)
        self.wire = self.payload.render(rendered=self.result)
        self.assertLessEqual(len(self.wire.encode()), 1024)
        self.packet = json.loads(self.wire)
        self.assertEqual(self.result["snapshot"], self.packet)
        self.assertLessEqual(len((self.packet["footer"] or "").encode("ascii")), 47)
        ui = self.packet["ui"]
        for key in ("sun", "p", "w"):
            self.assertLessEqual(len((ui[key] or "").encode("ascii")), 12)
        self.assertEqual(len(ui["t"]), 6)
        return ui

    def test_publisher_and_presence(self):
        self.assertEqual(self.config["mode"], "restart")
        events = {t["trigger"]: t for t in self.config["triggers"]}
        self.assertEqual(events["time_pattern"]["minutes"], "/5")
        self.assertEqual(events["time"]["at"], EXPIRES)
        self.assertEqual(events["homeassistant"]["event"], "start")
        for key in ["zone.entered", "zone.left"]:
            self.assertEqual(events[key]["target"]["entity_id"], "device_tracker.cmiyc")
        pause, before, daily, hourly, render, after = self.actions[:6]
        for gate in (before, after):
            off, home = gate["conditions"]
            self.assertEqual(gate["condition"], "or")
            self.assertEqual(off["entity_id"], "input_boolean.eink_pause_away")
            self.assertEqual(off["state"], "off")
            self.assertEqual(home["condition"], "zone.in_zone")
        self.assertEqual(pause["if"][1]["condition"], "zone.not_in_zone")
        self.assertIn("stop", pause["then"][-1])
        hold = pause["then"][0]["data"]
        for data in (hold, self.publish["data"]):
            self.assertEqual(data["topic"], "eink/home/v1/snapshot")
            self.assertTrue(data["retain"])
            self.assertEqual(data["qos"], 1)
        held = self.payload.environment.from_string(hold["payload"]).render(now=lambda: self.now)
        self.assertEqual(json.loads(held), {"v": 1, "ts": int(self.now.timestamp()), "paused": True})
        self.assertEqual([daily["response_variable"], hourly["response_variable"]], ["daily", "hourly"])
        self.assertIn("rendered", render["variables"])

    def test_publication_cadence(self):
        for minutes in (5, 10, 15, 30, 0, 97):
            for m in range(0, 60, 5):
                args = dict(states=lambda _: str(minutes), now=lambda: self.now.replace(minute=m))
                scheduled = self.cadence.render(trigger={"id": "cadence"}, **args)
                self.assertEqual(ast.literal_eval(scheduled.strip()), m % (minutes if minutes in (5, 10, 15, 30) else 15) == 0)
                self.assertTrue(ast.literal_eval(self.cadence.render(**args).strip()))
                self.assertTrue(ast.literal_eval(self.cadence.render(trigger={"id": "test"}, **args).strip()))

    def test_busy_evening(self):
        self.hourly(("2026-12-18T18:00:00-06:00", "snowy", 45),
                    ("2026-12-18T19:00:00-06:00", "snowy", 75),
                    ("2026-12-18T20:00:00-06:00", "snowy", 50))
        self.states["sensor.kitchen_trisensor_battery_level"] = "14"
        self.states["sensor.chicago_cart_pickups"] = "Trash 2026-12-22, Recycling 2026-12-24"
        self.responses["daily"] = {"weather.home": {"forecast": [
            {"datetime": "2026-12-19T01:00:00+00:00", "temperature": 4, "templow": -5},
            {"datetime": "2026-12-20T01:00:00+00:00", "temperature": 1, "templow": -6},
        ]}}
        ui = self.sample()
        self.assertEqual(ui, {
            "t": ["date", "precip", "trend", "wash", "plants", "lab"],
            "sun": "7:13 AM", "rise": True, "p": "6-9 PM", "snow": True,
            "w": "6:40 PM", "done": False, "m": 310, "g": 480, "hours": 6,
            "f": False, "step": 1, "alt": "forecast",
        })
        self.assertEqual(self.packet["weather"]["tomorrow"], [33.8, 21.2])
        self.assertEqual(self.packet["weather"]["today"], [39.2, 23])
        self.assertEqual(self.packet["week"], "..T.R..")
        self.assertEqual(self.packet["footer"], "Low battery TriSensor 14%")
        self.assertIn("1. Date - default", self.preview)
        self.assertIn("2. Snow - 75%", self.preview)
        self.assertIn("4. Dishwasher - running", self.preview)

    def test_unknown_data(self):
        self.states.clear()
        self.attrs.clear()
        self.responses = {"hourly": None, "daily": {}}
        ui = self.sample()
        self.assertEqual(ui["t"], ["date", "sun", "garage", "kitchen", "plants", "lab"])
        self.assertTrue(all(ui[k] is None for k in ["sun", "p", "w", "m"]))
        self.assertIsNone(self.packet["footer"])
        self.assertEqual(self.packet["rooms"]["kitchen"], [None, None])
        self.assertEqual(self.packet["weather"]["today"], [None, None])
        self.assertFalse(self.result["cold"])

    def test_precipitation_cutoff_and_gap(self):
        self.hourly(("2026-12-18T18:00:00-06:00", "snowy", 39),
                    ("2026-12-18T19:00:00-06:00", "rainy", 40),
                    ("2026-12-18T20:00:00-06:00", "rainy", None),
                    ("2026-12-18T21:00:00-06:00", "rainy", 95))
        self.assertEqual(self.sample()["p"], "7-8 PM")
        self.assertIn("Rain - 40%", self.preview)
        self.states["input_boolean.eink_rain"] = "off"
        self.assertIsNone(self.sample()["p"])
        self.states["input_number.eink_rain_probability"] = "30"
        self.assertEqual(self.sample()["p"], "6-7 PM")
        self.states["input_boolean.eink_snow"] = "off"
        self.assertEqual(self.sample()["t"][1], "sun")
        self.states["input_boolean.eink_rain"] = "on"
        self.states["input_number.eink_lookahead"] = "1"
        self.assertIsNone(self.sample()["p"])

    def test_met_no_hourly_conditions_without_probabilities(self):
        self.states["input_boolean.eink_condition_only"] = "on"
        self.responses["hourly"] = {"weather.home": {"forecast": [
            {"datetime": "2026-12-18T18:00:00-06:00", "condition": "rainy",
             "precipitation_probability": 10},
            {"datetime": "2026-12-18T19:00:00-06:00", "condition": "snowy", "precipitation": 0},
            {"datetime": "2026-12-18T20:00:00-06:00", "condition": "snowy", "precipitation": 0.1},
            {"datetime": "2026-12-18T21:00:00-06:00", "condition": "cloudy"},
        ]}}
        self.assertEqual(self.sample()["p"], "7-9 PM")
        self.assertIn("2. Snow - forecast", self.preview)
        self.states["input_boolean.eink_condition_only"] = "off"
        self.assertIsNone(self.sample()["p"])

    def test_next_day_and_sunrise(self):
        self.states["input_select.eink_slot_1"] = "Date"
        self.states["input_select.eink_slot_2"] = "Forecast"
        self.now = self.now.replace(hour=23)
        self.hourly(("2026-12-19T01:00:00-06:00", "rainy", 85))
        self.assertEqual(self.sample()["t"][:2], ["date", "tomorrow"])
        self.assertEqual(self.packet["short_date"], "Dec 18")
        self.assertEqual(self.packet["ui"]["p"], "Sat 1-2AM")
        self.now += timedelta(hours=1)
        self.assertEqual(self.sample()["t"][:2], ["date", "today"])
        self.assertEqual(self.packet["short_date"], "Dec 19")
        self.assertEqual(self.packet["ui"]["p"], "1-2 AM")
        self.states["sun.sun"] = "above_horizon"
        self.assertEqual(self.sample()["sun"], "4:21 PM")

    def test_garage_hysteresis_and_units(self):
        self.attrs[(GARAGE, "unit_of_measurement")] = "°F"
        self.states["input_select.eink_units"] = "Fahrenheit"
        self.states["input_select.eink_precision"] = "Half"
        for temp, cold in [("35.6", True), ("37.4", True), ("39.2", False), ("37.4", False)]:
            self.states[GARAGE] = temp
            ui = self.sample()
            self.assertEqual(self.result["cold"], cold)
            self.assertEqual(ui["t"][2], "trend" if cold else "garage")
            self.assertEqual((ui["f"], ui["step"], ui["alt"]), (True, 2, "forecast"))
            self.states["input_boolean.eink_garage_cold"] = "on" if cold else "off"

    def test_printer_transitions_and_cadence(self):
        triggers = [t for t in self.config["triggers"] if t["trigger"] == "state"]
        change, = (t for t in triggers if PRINTER in t["entity_id"])
        self.assertCountEqual(change["entity_id"], [PRINTER, PRINTING, PRINT_ERROR])
        self.assertIsNone(change["to"])
        estimate, = (t for t in triggers if t["entity_id"] == PRINT_END)
        self.assertEqual(estimate["from"], ["unknown", "unavailable"])
        self.assertEqual(estimate["not_to"], estimate["from"])
        gate, = self.config["conditions"]
        self.assertEqual(gate["condition"], "or")
        self.assertEqual(gate["conditions"][0],
                         {"condition": "state", "entity_id": PRINTING, "state": "on"})

    def test_printer_status_and_time_left(self):
        self.now = self.now.replace(microsecond=500000)
        self.states[PRINT_END] = (self.now + timedelta(minutes=85)).isoformat()
        for state in ["offline", "offline_after_error", "unavailable", "unknown", "connecting"]:
            self.states[PRINTER] = state
            self.assertEqual(self.sample()["t"][5], "lab")
            self.assertNotIn("printer", self.packet["ui"])
        self.states[PRINTER] = "operational"
        self.assertEqual(self.sample()["printer"], "idle")
        self.assertIn("6. Printer - idle", self.preview)
        self.states[PRINTING] = "on"
        self.assertEqual(self.sample()["printer"], 85)
        for state in ["printing", "printing_sd", "printing_streaming"]:
            self.states[PRINTER] = state
            self.assertEqual(self.sample()["printer"], 85)
            self.assertEqual(self.packet["ui"]["t"][5], "printer")
            self.assertIn("6. Printer - 85 min left", self.preview)
        self.now += timedelta(minutes=84, seconds=59)
        self.assertEqual(self.sample()["printer"], 1)
        self.now += timedelta(seconds=1)
        self.assertEqual(self.sample()["printer"], "printing")
        for value in ["unavailable", "unknown", "invalid", (self.now + timedelta(days=50)).isoformat()]:
            self.states[PRINT_END] = value
            self.assertEqual(self.sample()["printer"], "printing")
        self.states[PRINTER] = "paused"
        self.assertEqual(self.sample()["printer"], "paused")
        self.states[PRINT_ERROR] = "on"
        self.assertEqual(self.sample()["printer"], "error")
        self.states[PRINTER] = "offline"
        self.assertNotIn("printer", self.sample())

    def test_printer_follows_lab_rules_and_explicit_slot(self):
        self.states[PRINTER] = "operational"
        self.states["input_boolean.eink_dynamic_6"] = "off"
        self.assertNotIn("printer", self.sample())
        self.states["input_select.eink_slot_1"] = "Lab"
        self.assertEqual(self.sample()["t"][0], "printer")
        self.states["input_select.eink_slot_4"] = "Printer"
        self.assertEqual(self.sample()["t"], ["lab", "sun", "trend", "printer", "plants", "lab"])
        self.states[PRINTER] = "unavailable"
        self.assertEqual(self.sample()["t"][3], "lab")
        self.assertNotIn("printer", self.packet["ui"])

    def test_wash_uses_real_finish(self):
        self.states[ETA] = "2026-12-16T10:44:00+00:00"
        self.assertIsNone(self.sample()["w"])
        self.states[MACHINE] = "stop"
        self.assertEqual(self.sample()["t"][3], "kitchen")
        self.attrs[(FINISHED, "timestamp")] = self.now.timestamp() - 900
        ui = self.sample()
        self.assertTrue(ui["done"])
        self.assertEqual(ui["w"], "5:30 PM")
        self.now += timedelta(minutes=45)
        self.assertEqual(self.sample()["t"][3], "kitchen")
        self.states[MACHINE] = "run"
        self.states[ETA] = (self.now + timedelta(minutes=5)).isoformat()
        self.states["input_boolean.eink_dishwasher_eta"] = "off"
        self.assertIsNone(self.sample()["w"])
        self.states["input_boolean.eink_dishwasher"] = "off"
        self.assertEqual(self.sample()["t"][3], "kitchen")

    def test_movable_and_fixed_rules(self):
        names = ["Kitchen", "Lab", "Sun", "Garage", "Forecast", "Plants"]
        for i, name in enumerate(names, 1):
            self.states[f"input_select.eink_slot_{i}"] = name
        self.assertEqual(self.sample()["t"], ["wash", "lab", "sun", "trend", "tomorrow", "plants"])
        for i in [1, 4, 5]:
            self.states[f"input_boolean.eink_dynamic_{i}"] = "off"
        self.assertEqual(self.sample()["t"], ["kitchen", "lab", "sun", "garage", "today", "plants"])

    def test_simulation_is_flagged_and_expires(self):
        self.states[MACHINE] = "stop"
        self.states["input_select.eink_test_slot"] = "6"
        self.attrs[(EXPIRES, "timestamp")] = self.now.timestamp() + 600
        for tile, code in [("Precipitation", "precip"), ("Dishwasher", "wash"), ("Printer", "printer")]:
            self.states["input_select.eink_test_tile"] = tile
            self.assertEqual(self.sample()["t"][-1], code)
            self.assertEqual(self.packet["footer"], "TEST SAMPLE")
            self.assertIn("sample", self.preview)
        self.assertEqual(self.packet["ui"]["printer"], 85)
        self.now += timedelta(minutes=10)
        self.assertEqual(self.sample()["t"][-1], "lab")
        self.assertNotIn("printer", self.packet["ui"])
        self.assertIsNone(self.packet["footer"])
        self.assertIsNone(self.packet["ui"]["w"])

    def test_long_values_and_battery_priority(self):
        self.states.update({
            "sensor.kitchen_trisensor_battery_level": "unavailable",
            "sensor.kitchen_refrigerator_battery": "20",
            "sensor.touchscreen_deadbolt_z_wave_plus_battery_level": "5",
            "sensor.stairs_side_lock_battery_level": "0",
            "input_boolean.eink_battery_side": "off",
            "input_select.eink_test_tile": "Precipitation",
            "input_select.eink_test_slot": "1",
            "weather.home": "lightning-rainy",
            "lock.touchscreen_deadbolt_z_wave_plus": "unlocking",
            "lock.stairs_side_lock": "unlocking",
            "lock.kitchen_rear_door": "unlocking",
            "binary_sensor.living_room_front_door_sensor": "off",
            "binary_sensor.stairs_side_door_sensor2": "off",
            "binary_sensor.sonoff_snzb_04pr2": "off",
            "binary_sensor.kitchen_refrigerator": "off",
        })
        self.attrs[(EXPIRES, "timestamp")] = self.now.timestamp() + 600
        for i in range(1, 6):
            self.states[f"input_select.eink_slot_{i}"] = "Tomorrow"
        self.states[PRINTER] = "printing"
        self.states[PRINT_END] = "unknown"
        self.assertEqual(self.sample()["printer"], "printing")
        self.assertEqual(self.packet["footer"], "TEST SAMPLE | Critical Front lock 5% +1")
        self.states["input_boolean.eink_batteries"] = "off"
        self.sample()
        self.assertEqual(self.packet["footer"], "TEST SAMPLE")


if __name__ == "__main__":
    unittest.main()
