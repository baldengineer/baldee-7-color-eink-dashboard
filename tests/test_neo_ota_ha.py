"""Run the Neo package's actual Jinja and script branches without HA or a broker."""

import ast
import json
import re
import unittest
from datetime import datetime, timedelta, timezone
from pathlib import Path

import yaml
from jinja2 import Environment, StrictUndefined


PACKAGE = Path(__file__).resolve().parents[1] / "home-assistant" / "neo-ota.yaml"
DEVICE = "eink-0123456789ab"
BASE = f"eink/home/v1/{DEVICE}/ota/"
ACTIVE = "input_text.neo_ota_active"
RESULT = "input_text.neo_ota_last_result"


def from_json(text, default):
    try:
        return json.loads(text)
    except ValueError:
        return default


class NeoOtaTest(unittest.TestCase):
    def setUp(self):
        text = PACKAGE.read_text(encoding="utf-8").replace("eink-000000000000", DEVICE)
        self.config = yaml.safe_load(text)
        self.state = {}
        self.sent = []
        self.now = datetime(2026, 12, 17, 22, 30, tzinfo=timezone.utc)
        self.env = Environment(undefined=StrictUndefined)
        self.env.globals.update(
            utcnow=lambda: self.now,
            as_timestamp=datetime.timestamp,
            states=lambda key: self.state.get(key, "unknown"),
            is_state=lambda key, value: self.state.get(key) == value,
        )
        self.env.filters.update(
            from_json=from_json,
            to_json=json.dumps,
            regex_match=lambda s, pat: re.match(pat, s) is not None,
        )

    def render(self, text, variables, *, native=True):
        if not isinstance(text, str) or "{" not in text:
            return text
        rendered = self.env.from_string(text).render(variables).strip()
        if native:
            try:
                return ast.literal_eval(rendered)
            except (SyntaxError, ValueError):
                pass
        return rendered

    def deliver(self, suffix, message):
        sensor, = (s for s in self.config["mqtt"]["sensor"] if s["state_topic"] == BASE + suffix)
        self.assertEqual(sensor["qos"], 1)
        value = json.dumps(message) if message else ""
        args = {"value": value, "value_json": message}
        self.state[sensor["default_entity_id"]] = self.render(sensor["value_template"], args, native=False)

    def run_steps(self, steps, context):
        # Only the package's small subset of HA actions. MQTT echoes immediately.
        for step in steps:
            if "variables" in step:
                for key, value in step["variables"].items():
                    context[key] = self.render(value, context)
            elif "if" in step:
                branch = "then" if self.render(step["if"], context) else "else"
                if self.run_steps(step.get(branch, []), context):
                    return True
            elif "condition" in step:
                self.assertEqual(step["condition"], "template")
                if not self.render(step["value_template"], context):
                    return True
            elif "stop" in step:
                if step.get("error"):
                    raise ValueError(step["stop"])
                return True
            elif "wait_template" in step:
                context["wait"] = {"completed": self.render(step["wait_template"], context)}
                self.assertTrue(context["wait"]["completed"])
            else:
                data = {k: self.render(v, context, native=k != "payload") for k, v in step["data"].items()}
                if step["action"] == "mqtt.publish":
                    self.assertEqual(data["topic"], BASE + "request")
                    self.assertEqual(data["qos"], 1)
                    self.assertIs(data["retain"], True)
                    payload = json.loads(data["payload"]) if data["payload"] else ""
                    self.sent.append(payload)
                    self.deliver("request", payload)
                elif step["action"] == "input_text.set_value":
                    self.assertLessEqual(len(data["value"]), 255)
                    self.state[step["target"]["entity_id"]] = data["value"]
                else:
                    self.assertEqual(step["action"], "script.neo_ota_dispatch")
                    self.dispatch(**data)

    def dispatch(self, **data):
        self.run_steps(self.config["script"]["neo_ota_dispatch"]["sequence"], data)

    def queue(self, build=22):
        self.run_steps(self.config["script"]["queue_neo_update"]["sequence"], {"build": build})
        return self.sent[-1]

    def cancel(self):
        self.run_steps(self.config["script"]["cancel_neo_update"]["sequence"], {})

    def reconcile(self):
        self.run_steps(self.config["automation"][0]["actions"], {})
        sensor = self.config["template"][0]["sensor"][0]
        return {key: self.render(value, {}) for key, value in
                {"stage": sensor["state"], **sensor["attributes"]}.items()}

    def report(self, req, stage, **overrides):
        values = dict(v=1, job=req["job"], running=21, build=req["build"],
                      stage=stage, reason="", ts=int(self.now.timestamp()))
        self.deliver("status", dict(values, **overrides))
        return self.reconcile()

    def test_package_and_wire_contract(self):
        self.assertEqual(self.config["script"]["neo_ota_dispatch"]["mode"], "queued")
        self.assertNotIn("initial", self.config["input_text"]["neo_ota_active"])
        triggers = self.config["automation"][0]["triggers"]
        self.assertEqual({t["trigger"] for t in triggers}, {"state", "homeassistant", "time_pattern"})
        self.assertEqual(self.reconcile()["stage"], "idle")
        for build in [False, 0, -1, 2.5, 2147483648]:
            with self.assertRaises(ValueError):
                self.queue(build)
        request = self.queue(2147483647)
        self.assertRegex(request["job"], r"^[A-Za-z0-9_-]{1,32}$")
        self.assertEqual(request, dict(v=1, device=DEVICE, job=request["job"],
                                       board="um_feathers3neo", build=2147483647,
                                       expires=int(self.now.timestamp()) + 86400))
        with self.assertRaises(ValueError):
            self.queue()
        self.assertEqual(self.sent, [request])

    def test_cancel_and_stale_messages(self):
        old = self.queue()
        row = self.report(old, "deferred", reason="power")
        self.assertEqual((row["stage"], row["reason"]), ("deferred", "power"))
        self.cancel()
        self.assertEqual(self.sent[-1], "")
        self.assertIn("canceled", self.state[RESULT])
        self.assertEqual(self.report(old, "deferred")["stage"], "idle")
        self.now += timedelta(seconds=1)
        new = self.queue()
        self.assertNotEqual(new["job"], old["job"])
        self.dispatch(operation="cancel", expected=old["job"])
        self.assertEqual(self.report(old, "failed")["stage"], "queued")
        self.report(new, "confirmed", running=20)
        self.report(new, "failed", build=33)
        self.assertEqual(self.sent[-1], new)
        for stage in ("starting", "installing"):
            self.assertEqual(self.report(new, stage)["stage"], stage)
            with self.assertRaises(ValueError):
                self.cancel()
        self.assertEqual(self.report(new, "confirmed", running=22)["stage"], "idle")
        self.assertIn("confirmed", self.state[RESULT])
        self.report(new, "confirmed", running=22)
        self.assertEqual(self.sent, [old, "", new, ""])

    def test_restart_and_replay_in_either_order(self):
        req = self.queue()
        self.state.clear()
        self.report(req, "failed", reason="signature")
        self.assertEqual(self.sent, [req])
        self.deliver("request", req)
        self.reconcile()
        self.assertIn("signature", self.state[RESULT])
        self.assertEqual(self.sent, [req, ""])
        self.state = {ACTIVE: "older|20|0|deferred|"}
        self.deliver("request", req)
        self.assertEqual(self.reconcile()["job"], req["job"])
        self.report(req, "rolled_back")
        self.assertIn("rolled_back", self.state[RESULT])
        self.assertEqual(self.sent, [req, "", ""])

    def test_expire_without_neo(self):
        req = self.queue()
        self.state = {ACTIVE: self.state[ACTIVE]}
        self.now += timedelta(days=1)
        with self.assertRaisesRegex(ValueError, "No verified MQTT request"):
            self.cancel()
        self.reconcile()
        self.assertEqual(self.sent, [req])  # No command before retained replay.
        self.deliver("request", req)
        self.assertEqual(self.reconcile()["stage"], "idle")
        self.assertIn("expired", self.state[RESULT])
        self.assertEqual(self.sent, [req, ""])

    def test_restart_during_clear(self):
        req = self.queue()
        active = self.state[ACTIVE]
        self.cancel()
        result = self.state[RESULT]
        # HA stopped after writing the result but before the clear reached MQTT.
        self.state = {ACTIVE: active, RESULT: result}
        self.deliver("request", req)
        self.assertEqual(self.reconcile()["stage"], "idle")
        self.assertEqual(self.sent, [req, "", ""])
        self.assertEqual(self.state[RESULT], result)
        # Or MQTT had already cleared the request and will replay nothing.
        self.state = {ACTIVE: active, RESULT: result}
        self.assertEqual(self.reconcile()["stage"], "idle")
        self.assertEqual(self.sent, [req, "", ""])

    def test_accepted_job_survives_late_status(self):
        req = self.queue()
        self.report(req, "installing")
        self.state = {ACTIVE: self.state[ACTIVE]}
        self.deliver("request", req)
        self.assertEqual(self.reconcile()["stage"], "installing")
        self.assertEqual(self.report(req, "deferred")["stage"], "installing")
        with self.assertRaises(ValueError):
            self.cancel()
        self.assertEqual(self.sent, [req])

    def test_bad_messages_never_clear(self):
        req = self.queue()
        self.report(req, "failed", v=2)
        self.deliver("request", dict(req, device="eink-111111111111"))
        self.report(req, "failed")
        self.assertEqual(self.sent, [req])
        self.assertNotIn(RESULT, self.state)


if __name__ == "__main__":
    unittest.main()
