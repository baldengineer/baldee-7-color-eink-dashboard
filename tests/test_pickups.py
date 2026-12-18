"""Exercise the deployed Scrape and MQTT templates offline with PyYAML and Jinja2."""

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
        config = yaml.safe_load((HA / "eink-snapshot.yaml").read_text(encoding="utf-8"))
        # Windows strftime lacks the Linux unpadded day and hour flags used by HA.
        template = config["actions"][-1]["data"]["payload"]
        self.snapshot = env.from_string(template.replace("%-d", "%d").replace("%-I", "%I"))

    def payload(self, day, pickups):
        now = datetime.fromisoformat(day).replace(tzinfo=ZoneInfo("America/Chicago"))
        payload = self.snapshot.render(
            now=lambda: now,
            states=lambda entity: pickups if entity == "sensor.chicago_cart_pickups" else "unknown",
        )
        self.assertLessEqual(len(payload.encode()), 1024)
        data = json.loads(payload)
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
