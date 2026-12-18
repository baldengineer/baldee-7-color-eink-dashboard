"""Exercise the deployed Scrape, MQTT and display header templates offline."""

import json
import unittest
from datetime import datetime, timedelta
from pathlib import Path
from zoneinfo import ZoneInfo

import yaml
from jinja2 import Environment, StrictUndefined


HA = Path(__file__).resolve().parents[1] / "home-assistant"


def as_function(macro):
    def call(*args):
        returned = []
        macro(*args, returns=returned.append)
        return returned[0]

    return call


class PickupTest(unittest.TestCase):
    def setUp(self):
        env = Environment(undefined=StrictUndefined, extensions=["jinja2.ext.do"])
        # Stand in for HA when unrelated entities and forecasts are unavailable.
        env.filters.update(as_function=as_function, to_json=json.dumps)
        env.globals.update(
            timedelta=timedelta,
            as_timestamp=lambda dt: dt.timestamp(),
            state_attr=lambda *_: None,
            has_value=lambda *_: False,
            is_number=lambda *_: False,
        )
        self.source = env.from_string((HA / "chicago-cart-pickups.jinja").read_text())
        self.config = yaml.safe_load((HA / "eink-snapshot.yaml").read_text(encoding="utf-8"))
        # Windows strftime lacks the Linux unpadded day and hour flags used by HA.
        template = self.config["actions"][-1]["data"]["payload"]
        self.snapshot = env.from_string(template.replace("%-d", "%d").replace("%-I", "%I"))

    def test_presence_publisher(self):
        # Both transitions must interrupt a slow forecast, even between quarters.
        self.assertEqual(self.config["mode"], "restart")
        triggers = {t["trigger"]: t for t in self.config["triggers"]}
        self.assertEqual(triggers["time_pattern"]["minutes"], "/15")
        self.assertEqual(triggers["homeassistant"]["event"], "start")
        tracker = {"entity_id": "device_tracker.cmiyc"}
        for name in ("zone.entered", "zone.left"):
            self.assertEqual(triggers[name]["target"], tracker)
            self.assertEqual(triggers[name]["options"]["zone"], "zone.home")
        self.assertEqual(triggers["state"]["entity_id"], tracker["entity_id"])
        self.assertEqual(set(triggers["state"]["from"]), {"unknown", "unavailable"})

        branch, before, forecast, after, home = self.config["actions"]
        self.assertEqual(forecast["action"], "weather.get_forecasts")
        away, stop = branch["then"]
        self.assertIn("stop", stop)
        self.assertEqual(branch["if"][0]["condition"], "zone.not_in_zone")
        for gate in (branch["if"][0], before, after):
            self.assertEqual(gate["target"], tracker)
            self.assertEqual(gate["options"]["zone"], "zone.home")
        for gate in (before, after):
            self.assertEqual(gate["condition"], "zone.in_zone")
        for step in (home, away):
            self.assertEqual(step["action"], "mqtt.publish")
            self.assertEqual(step["data"]["topic"], "eink/home/v1/snapshot")
            self.assertEqual(step["data"]["qos"], 1)
            self.assertIs(step["data"]["retain"], True)

        # The firmware accepts only these three fields in a retained pause.
        instant = datetime.fromtimestamp(1800000000, ZoneInfo("America/Chicago"))
        pause = self.snapshot.environment.from_string(away["data"]["payload"])
        self.assertEqual(json.loads(pause.render(now=lambda: instant)),
                         {"v": 1, "ts": 1800000000, "paused": True})

    def test_presence_header(self):
        header = self.snapshot.environment.from_string(
            (HA / "eink-display-header.jinja").read_text(encoding="utf-8"))
        for phone, hold, status, interval in [
            ("home", "off", "Updates active", "Checks every minute"),
            ("away", "off", "Pause pending", "Checks every minute"),
            ("away", "on", "Updates paused", "Checks every 15 minutes"),
            ("home", "on", "Resume pending", "Checks every 15 minutes"),
            ("unknown", "unavailable", "Waiting for the frame", "Location unavailable"),
        ]:
            with self.subTest(phone=phone, hold=hold):
                values = {
                    "device_tracker.cmiyc": phone,
                    "automation.e_paper_dashboard_snapshot": "on",
                    "binary_sensor.eink_dashboard_feathers3_neo_updates_paused": hold,
                }
                zones = ["zone.home"] if phone == "home" else []
                text = header.render(
                    states=values.get,
                    has_value=lambda e: values.get(e) not in (None, "unknown", "unavailable"),
                    is_state=lambda e, s: values.get(e) == s,
                    state_attr=lambda e, attr: zones if attr == "in_zones" else None,
                )
                self.assertIn(status, text)
                self.assertIn(interval, text)
                if phone != "unknown":
                    self.assertIn("James is " + phone, text)

    def test_away_pause_disabled(self):
        header = self.snapshot.environment.from_string(
            (HA / "eink-display-header.jinja").read_text(encoding="utf-8"))
        values = {"device_tracker.cmiyc": "away",
                  "input_boolean.eink_pause_away": "off",
                  "automation.e_paper_dashboard_snapshot": "on"}
        for hold, expected in [("off", "Updates active"), ("on", "Resume pending")]:
            values["binary_sensor.eink_dashboard_feathers3_neo_updates_paused"] = hold
            text = header.render(states=values.get, has_value=lambda e: e in values,
                                 is_state=lambda e, s: values.get(e) == s,
                                 state_attr=lambda *_: None)
            self.assertIn(expected, text)
            self.assertNotIn("Pause pending", text)

    def payload(self, day, pickups):
        now = datetime.fromisoformat(day).replace(tzinfo=ZoneInfo("America/Chicago"))
        payload = self.snapshot.render(
            now=lambda: now,
            states=lambda entity: pickups if entity == "sensor.chicago_cart_pickups" else "unknown",
        )
        self.assertLessEqual(len(payload.encode()), 1024)
        data = json.loads(payload)
        self.assertNotIn("paused", data)
        self.assertNotIn("pickup", data)
        self.assertIsNone(data["footer"])
        return data

    def test_temperature_precision(self):
        garage = "sensor.garage_baldsense_garage_temperature"
        states = {
            "weather.home": "cloudy",
            garage: "69.875",
            "sensor.garage_baldsense_garage_humidity": "51.6",
        }
        attrs = {
            ("weather.home", "temperature"): -0.125,
            ("weather.home", "temperature_unit"): "°C",
            (garage, "unit_of_measurement"): "°F",
        }
        payload = self.snapshot.render(
            now=lambda: datetime(2026, 12, 17, tzinfo=ZoneInfo("America/Chicago")),
            states=lambda entity: states.get(entity, "unknown"),
            state_attr=lambda entity, key: attrs.get((entity, key)),
            has_value=lambda entity: entity in states,
            is_number=lambda value: value not in (None, "unknown"),
        )
        self.assertLessEqual(len(payload.encode()), 1024)
        data = json.loads(payload)
        self.assertEqual(data["weather"]["temp_f"], 31.775)
        self.assertEqual(data["rooms"]["garage"], [69.875, 52])
        self.assertEqual(data["rooms"]["kitchen"], [None, None])

    def test_live_feed_shape(self):
        # Include a cancellation, a holiday notice, an unrelated drop-off,
        # a replacement date, a duplicate, and a pickup outside the window.
        events = [
            {"date": day, "collections": [{"id": job, "status": status}]}
            for day, job, status in [
                ("2026-12-03", 5276, ""),
                ("2026-12-17", 5276, ""),
                ("2026-12-17", 5276, ""),
                ("2026-12-22", 5273, "is_none"),
                ("2026-12-22", 6012, ""),
                ("2026-12-22", 6634, ""),
                ("2026-12-23", 5273, "is_change"),
                ("2027-01-14", 5276, ""),
            ]
        ]
        schedule = self.source.render(
            now=lambda: datetime(2026, 12, 17),
            value_json={"DATA": [{"months": [{"events": events}]}]},
        ).strip()
        self.assertEqual(schedule, "Recycling 2026-12-17, Trash 2026-12-23")
        self.assertEqual(self.payload("2026-12-22", schedule)["week"], "...T...")
        self.assertEqual(self.payload("2026-12-23", schedule)["week"], "...T...")

    def test_sunday_first_week(self):
        schedule = "Recycling 2026-12-17, Trash 2026-12-22, Recycling 2026-12-24"
        today = self.payload("2026-12-17", schedule)
        self.assertEqual(today["week"], "..T.R..")
        self.assertEqual(today["weekday"], 4)
        self.assertEqual(today["short_date"], "Dec 17")
        self.assertEqual(self.payload("2026-12-22", schedule)["week"], "..T.R..")
        self.assertEqual(self.payload("2026-12-23", schedule)["week"], "....R..")
        self.assertEqual(self.payload("2026-12-23", "unavailable")["week"], ".......")
        self.assertEqual(self.payload("2026-12-17", "Trash 2026-12-24")["week"], ".......")

    def test_week_rollover(self):
        schedule = "Trash 2026-12-26, Recycling 2026-12-27, Trash 2026-12-27, Trash 2027-01-01"
        saturday = self.payload("2026-12-26", schedule)
        self.assertEqual(saturday["weekday"], 6)
        self.assertEqual(saturday["week"], "B....TT")
        sunday = self.payload("2026-12-27", schedule)
        self.assertEqual(sunday["weekday"], 0)
        self.assertEqual(sunday["week"], "B....T.")

    def test_icons_only(self):
        for carts, code in [("Trash", "T"), ("Recycling", "R"), ("Trash, Recycling", "B")]:
            with self.subTest(carts=carts):
                schedule = ", ".join(f"{cart} 2026-12-17" for cart in carts.split(", "))
                self.assertEqual(self.payload("2026-12-17", schedule)["week"], f"....{code}..")

    def test_crossovers(self):
        self.assertEqual(
            self.payload("2026-12-31", "Recycling 2027-01-01, Trash 2027-01-01")["week"],
            ".....B.",
        )
        self.assertEqual(
            self.payload("2027-01-19", "Recycling 2027-01-19, Trash 2027-01-19, Trash 2027-01-20")["week"],
            "..BT...",
        )
        self.assertEqual(
            self.payload("2027-03-14", "Recycling 2027-03-15")["week"], ".R....."
        )


if __name__ == "__main__":
    unittest.main()
