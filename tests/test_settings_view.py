"""Check native dashboard controls and render the publication and test summaries."""

import unittest
from datetime import datetime, timezone
from pathlib import Path

import yaml
from jinja2 import Environment, StrictUndefined


HA = Path(__file__).resolve().parents[1] / "home-assistant"


def load(name):
    return yaml.safe_load((HA / name).read_text(encoding="utf-8"))


class SettingsViewTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.views = load("eink-settings-view.yaml")
        cls.cards = [
            card
            for view in cls.views
            for section in view["sections"]
            for card in section["cards"]
        ]

    def test_controls_match_helper_manifest(self):
        manifest = load("eink-helpers.yaml")
        features = {
            "input_select": "select-options",
            "input_boolean": "toggle",
            "input_number": "numeric-input",
        }
        expected = [
            f"{domain}.eink_{key}"
            for domain in features
            for key in manifest[domain]
            if key != "garage_cold"  # Retained hysteresis state, not a user setting.
        ]
        found = []
        for card in self.cards:
            entity = card.get("entity", "")
            if not entity.startswith("input_"):
                continue
            found.append(entity)
            self.assertEqual(card["type"], "tile")
            self.assertTrue(card["name"].strip())
            self.assertEqual(card["features"][0]["type"], features[entity.split(".")[0]])
        self.assertCountEqual(found, expected)

    def test_layout_order_and_controls(self):
        self.assertEqual([view["path"] for view in self.views], ["settings", "rules"])
        slots = [c for c in self.cards if c.get("entity", "").startswith(
            ("input_select.eink_slot_", "input_boolean.eink_dynamic_")
        )]
        self.assertEqual(len(slots), 12)
        for i in range(1, 7):
            select, toggle = slots[2 * i - 2:2 * i]
            self.assertEqual(select["entity"], f"input_select.eink_slot_{i}")
            self.assertEqual(toggle["entity"], f"input_boolean.eink_dynamic_{i}")
            self.assertEqual(sum(c["grid_options"]["columns"] for c in (select, toggle)), 12)

    def test_shortcuts(self):
        buttons = set()
        destinations = set()
        for card in self.cards:
            if card["type"] != "shortcut":
                continue
            action = card["tap_action"]
            if action["action"] == "navigate":
                destinations.add(action["navigation_path"])
            else:
                self.assertEqual(action["action"], "perform-action")
                self.assertEqual(action["perform_action"], "input_button.press")
                buttons.add(action["target"]["entity_id"])
        self.assertEqual(buttons, {
            "input_button.eink_test", "input_button.eink_cancel_test", "input_button.eink_publish"
        })
        self.assertEqual(destinations, {f"/dashboard-eink/{v['path']}" for v in self.views})

    def test_buttons_control_publisher_and_expiry(self):
        controls = load("eink-controls.yaml")
        triggers = {t["id"]: t["target"]["entity_id"] for t in controls["triggers"]}
        self.assertEqual(triggers, {"test": "input_button.eink_test",
                                    "cancel": "input_button.eink_cancel_test",
                                    "publish": "input_button.eink_publish"})
        choose, publish = controls["actions"]
        start, cancel = choose["choose"]
        self.assertEqual(start["conditions"][0]["id"], "test")
        self.assertEqual(cancel["conditions"][0]["id"], "cancel")
        timer, clear = start["sequence"][0], cancel["sequence"][0]
        expiry = "input_datetime.eink_test_until"
        for change in [timer, clear]:
            self.assertEqual(change["action"], "input_datetime.set_datetime")
            self.assertEqual(change["target"]["entity_id"], expiry)
        now = datetime(2026, 12, 18, 23, 55, tzinfo=timezone.utc)
        template = Environment(undefined=StrictUndefined).from_string(timer["data"]["timestamp"])
        end = int(template.render(now=lambda: now, as_timestamp=datetime.timestamp))
        self.assertEqual(end, now.timestamp() + 600)
        self.assertLess(datetime.fromisoformat(clear["data"]["datetime"]).year, now.year)
        self.assertEqual(publish["target"]["entity_id"], "automation.e_paper_dashboard_snapshot")
        self.assertFalse(publish["data"]["skip_condition"])
        self.assertIn(expiry, [t.get("at") for t in load("eink-adaptive.yaml")["triggers"]])

    def test_helper_defaults_and_light_threshold(self):
        manifest = load("eink-helpers.yaml")
        selectors = manifest["input_select"]
        self.assertNotIn("alternate", selectors)
        for key in ["test_tile"] + [f"slot_{i}" for i in range(1, 7)]:
            self.assertIn("Printer", selectors[key]["options"])
        for helper in manifest["input_select"].values():
            self.assertIn(helper["default"], helper["options"])
        for helper in manifest["input_number"].values():
            self.assertLessEqual(helper["min"], helper["default"])
            self.assertGreaterEqual(helper["max"], helper["default"])
        bright, history = manifest["flows"]
        template = Environment(undefined=StrictUndefined).from_string(bright["config"]["state"])
        for lux, expected in [(2999, "False"), (3000, "True"), ("unavailable", "False")]:
            readings = {"sensor.trisensor_illuminance": str(lux), "input_number.eink_plant_lux": "3000"}
            actual = template.render(states=readings.get, is_number=str.isnumeric)
            self.assertEqual(actual.strip(), expected)
        self.assertEqual(history["config"][0]["entity_id"], "binary_sensor.eink_bright_light")
        self.assertEqual(history["config"][1]["state"], ["on"])

    def render(self, entity, value):
        source, = (c["content"] for c in self.cards if entity in c.get("content", ""))
        now = datetime(2026, 12, 18, 17, 45, tzinfo=timezone.utc)
        env = Environment(undefined=StrictUndefined)
        env.globals.update(
            states=lambda key: {entity: value}[key],
            state_attr=lambda key, attribute: {(entity, "timestamp"): value}[key, attribute],
            now=lambda: now,
            as_timestamp=datetime.timestamp,
        )
        # Exercise the local clock format on Windows, which lacks %-I.
        env.filters["timestamp_custom"] = lambda stamp, fmt, local: datetime.fromtimestamp(
            stamp, timezone.utc
        ).strftime(fmt.replace("%-I", "%I")).lstrip("0")
        return env.from_string(source).render().strip()

    def test_publication_preview(self):
        key = "input_text.eink_preview"
        decision = (
            "Fri 5:45 PM\n1. Tomorrow - after sunset\n2. Snow - 75%\n"
            "3. Garage graph - cold\n4. Dishwasher - sample\n"
            "5. Plants - default\n6. Lab - default"
        )
        lines = self.render(key, decision).splitlines()
        self.assertEqual(lines[0], "**Fri 5:45 PM**")
        # A blank line between any rows breaks the Markdown table.
        self.assertEqual(lines[4:], [
            "| 1 | Tomorrow | after sunset |", "| 2 | Snow | 75% |",
            "| 3 | Garage graph | cold |", "| 4 | Dishwasher | sample |",
            "| 5 | Plants | default |", "| 6 | Lab | default |",
        ])
        paused = "Fri 6:00 PM - paused while away"
        self.assertEqual(self.render(key, paused), paused)
        for missing in ("", "unknown", "unavailable"):
            self.assertIn("Waiting", self.render(key, missing))

    def test_temporary_override(self):
        key = "input_datetime.eink_test_until"
        now = datetime(2026, 12, 18, 17, 45, tzinfo=timezone.utc).timestamp()
        self.assertIn("Test active until 5:55 PM", self.render(key, now + 600))
        for expiry in (now, now - 1, None):
            self.assertNotIn("Test active", self.render(key, expiry))


if __name__ == "__main__":
    unittest.main()
