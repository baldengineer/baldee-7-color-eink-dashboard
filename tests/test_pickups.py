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
        return json.loads(payload)

    def render(self, day, pickups):
        label = self.payload(day, pickups)["pickup"]
        if label is not None:
            self.assertLessEqual(len(label.encode("ascii")), 47)
        return label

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
        self.assertEqual(self.render("2026-12-22", schedule), "Trash tomorrow")
        self.assertEqual(self.render("2026-12-23", schedule), "Trash today")

    def test_display_window(self):
        pickups = "Recycling 2026-12-17, Trash 2026-12-22"
        for day, expected in [
            ("2026-12-16", "Recycling tomorrow"),
            ("2026-12-17", "Recycling today"),
            ("2026-12-18", None),
            ("2026-12-21", None),
            ("2026-12-22", None),
        ]:
            with self.subTest(day=day):
                self.assertEqual(self.render(day, pickups), expected)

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
        self.assertEqual(saturday["pickup"], "Trash today / Recycling + trash tomorrow")
        sunday = self.payload("2026-12-27", schedule)
        self.assertEqual(sunday["weekday"], 0)
        self.assertEqual(sunday["week"], "B....T.")

    def test_crossovers(self):
        self.assertIsNone(self.render("2026-12-17", "unavailable"))
        self.assertEqual(
            self.render("2026-12-31", "Recycling 2027-01-01, Trash 2027-01-01"),
            "Recycling + trash tomorrow",
        )
        self.assertEqual(
            self.render("2027-01-19", "Recycling 2027-01-19, Trash 2027-01-19, Trash 2027-01-20"),
            "Recycling today / Trash tomorrow",
        )
        self.assertEqual(
            self.render("2027-03-14", "Recycling 2027-03-15"), "Recycling tomorrow"
        )


if __name__ == "__main__":
    unittest.main()
