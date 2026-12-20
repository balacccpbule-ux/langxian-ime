"""IME-LOG-09: real-file tests for agent.activity_log.ActivityLog."""
import json
import os
import tempfile
import time
import unittest
from pathlib import Path

from agent.activity_log import (
    CLEAR_SIGNAL,
    LOG_NAME,
    MAX_ELAPSED_MS,
    MAX_EVENT_BYTES,
    MAX_FILES_PER_TICK,
    MAX_LOG_BYTES,
    MAX_ROTATED,
    RETENTION_SECONDS,
    ActivityLog,
)

SESSION = "ab12" * 8
OTHER = "cd34" * 8


class ActivityLogTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.ipc = self.root / "ipc"
        self.ipc.mkdir()
        self.logs = self.root / "logs"
        self.on = True
        self.log = ActivityLog(self.root, lambda: self.on)

    def tearDown(self):
        self.temp.cleanup()

    def test_clear_also_removes_imported_log_copies(self):
        imported=self.logs/'imported-1';imported.mkdir(parents=True)
        path=imported/'activity.jsonl';path.write_text('{}',encoding='utf-8')
        (self.root/CLEAR_SIGNAL).write_text('')
        self.log.tick()
        self.assertFalse(path.exists())

    # helpers -----------------------------------------------------------
    def event(self, stem, payload, raw=None):
        path = self.ipc / f"{stem}.event"
        data = raw if raw is not None else json.dumps(payload, ensure_ascii=False)
        path.write_text(data, encoding="utf-8")
        return path

    def records(self):
        target = self.logs / LOG_NAME
        if not target.exists():
            return []
        return [json.loads(line) for line in target.read_text(encoding="utf-8").splitlines() if line]

    def fill_current(self, size):
        self.logs.mkdir(parents=True, exist_ok=True)
        line = json.dumps({"session": SESSION, "action": "focus"}) + "\n"
        body = (line * (size // len(line) + 1))[:size]
        (self.logs / LOG_NAME).write_bytes(body.encode("utf-8"))

    def write_log(self, name, body):
        self.logs.mkdir(parents=True, exist_ok=True)
        path = self.logs / name
        path.write_text(body, encoding="utf-8")
        return path

    @staticmethod
    def age(path, seconds):
        """Set both atime and mtime ``seconds`` in the past with nanosecond precision."""
        when = time.time() - seconds
        os.utime(path, ns=(int(when * 1e9), int(when * 1e9)))

    # valid events ------------------------------------------------------
    def test_input_keystrokes_and_commit_are_logged_with_timestamp(self):
        self.event("01" * 16, {"session": SESSION, "action": "input", "input": "ni", "sensitive": False})
        self.event("02" * 16, {"session": SESSION, "action": "input", "input": "nihao", "sensitive": False})
        self.event(
            "03" * 16,
            {
                "session": SESSION,
                "action": "commit",
                "input": "nihao",
                "candidates": ["你好", "你号"],
                "selected": "你好",
                "source": "flash",
                "sensitive": False,
            },
        )
        written = self.log.tick()

        self.assertEqual(written, 3)
        got = self.records()
        self.assertEqual([r["action"] for r in got], ["input", "input", "commit"])
        self.assertEqual([r["input"] for r in got[:2]], ["ni", "nihao"])
        self.assertEqual(got[2]["candidates"], ["你好", "你号"])
        self.assertEqual(got[2]["selected"], "你好")
        self.assertEqual(got[2]["source"], "flash")
        self.assertTrue(all(r["session"] == SESSION for r in got))
        for r in got:
            self.assertIn("timestamp", r)
            self.assertTrue(r["timestamp"].endswith("Z"))
            self.assertNotIn("sensitive", r)
        # consumed events never replay
        self.assertEqual(self.log.tick(), 0)
        self.assertEqual(len(self.records()), 3)

    def test_action_vocabulary_is_enforced(self):
        for i, action in enumerate(("input", "candidates", "commit", "cancel", "focus")):
            self.event(f"{i:032x}", {"session": SESSION, "action": action, "sensitive": False})
        self.event("ff" * 16, {"session": SESSION, "action": "delete", "sensitive": False})
        self.log.tick()
        self.assertEqual({r["action"] for r in self.records()}, {"input", "candidates", "commit", "cancel", "focus"})
        self.assertEqual(list(self.ipc.iterdir()), [])

    # rejection ---------------------------------------------------------
    def test_missing_sensitive_is_rejected(self):
        self.event("e1" * 16, {"session": SESSION, "action": "input", "input": "secret"})
        self.event("e2" * 16, {"session": SESSION, "action": "commit", "candidates": ["a"]})
        self.event("e3" * 16, {"session": SESSION, "action": "focus"})
        self.event("e4" * 16, {"session": SESSION, "action": "input", "input": "ok", "sensitive": False})
        self.assertEqual(self.log.tick(), 1, "only the explicitly non-sensitive event may be written")
        self.assertEqual([r["input"] for r in self.records()], ["ok"])
        self.assertEqual(list(self.ipc.iterdir()), [])

    def test_sensitive_bad_json_and_oversized_are_discarded(self):
        self.event(
            "11" * 16,
            {"session": SESSION, "action": "input", "input": "secret", "sensitive": True},
        )
        self.event(
            "12" * 16,
            {"session": SESSION, "action": "input", "input": "secret", "sensitive": "false"},
        )
        self.event("13" * 16, None, raw="{not json")
        self.event("14" * 16, None, raw="[1,2,3]")
        self.event("15" * 16, {"session": SESSION, "sensitive": False})
        self.event("16" * 16, {"action": "commit", "sensitive": False})
        self.event("17" * 16, {"session": "not-hex", "action": "commit", "sensitive": False})
        self.event("18" * 16, {"session": SESSION, "action": "input", "input": "x" * 241, "sensitive": False})
        self.event("19" * 16, {"session": SESSION, "action": "input", "candidates": ["a"] * 10, "sensitive": False})
        self.event("1a" * 16, {"session": SESSION, "action": "input", "candidates": ["a" * 161], "sensitive": False})
        self.event("1b" * 16, {"session": SESSION, "action": "input", "selected": "s" * 241, "sensitive": False})
        self.event("1c" * 16, {"session": SESSION, "action": "input", "source": "s" * 25, "sensitive": False})
        self.event("1d" * 16, {"session": SESSION, "action": "input", "keylog": "unexpected", "sensitive": False})
        self.event("1e" * 16, {"session": SESSION, "action": "input", "input": "ok", "sensitive": False})
        self.event("1f" * 16, {"session": SESSION, "action": "commit", "sensitive": False}, raw="x" * (MAX_EVENT_BYTES + 1))

        self.assertEqual(self.log.tick(), 1, "only the valid event may be written")
        self.assertEqual([r["input"] for r in self.records()], ["ok"])
        self.assertEqual(list(self.ipc.iterdir()), [], "every spool file is consumed")

    def test_foreign_ipc_files_are_left_alone(self):
        foreign = self.ipc / "nothex.event"
        foreign.write_text("{}", encoding="utf-8")
        other = self.ipc / ("ab" * 16 + ".event.bak")
        other.write_text("{}", encoding="utf-8")
        self.log.tick()
        self.assertTrue(foreign.exists())
        self.assertTrue(other.exists())

    def test_tick_is_bounded_to_128_files(self):
        for i in range(MAX_FILES_PER_TICK + 5):
            self.event(f"{i:032x}", {"session": SESSION, "action": "focus", "sensitive": False})
        self.log.tick()
        self.assertEqual(len(self.records()), MAX_FILES_PER_TICK)
        self.assertEqual(len(list(self.ipc.iterdir())), 5)
        self.log.tick()
        self.assertEqual(len(self.records()), MAX_FILES_PER_TICK + 5)

    # optional ordering counters ----------------------------------------
    def test_sequence_and_elapsed_ms_are_recorded(self):
        self.event(
            "71" * 16,
            {"session": SESSION, "action": "input", "input": "ni", "sensitive": False, "sequence": 0},
        )
        self.event(
            "72" * 16,
            {"session": SESSION, "action": "commit", "sensitive": False, "elapsed_ms": 0},
        )
        self.event(
            "73" * 16,
            {
                "session": SESSION,
                "action": "input",
                "input": "hao",
                "sensitive": False,
                "sequence": 7,
                "elapsed_ms": 250,
            },
        )
        self.assertEqual(self.log.tick(), 3)
        got = self.records()
        self.assertEqual(got[0]["sequence"], 0)
        self.assertNotIn("elapsed_ms", got[0])
        self.assertEqual(got[1]["elapsed_ms"], 0)
        self.assertNotIn("sequence", got[1])
        self.assertEqual((got[2]["sequence"], got[2]["elapsed_ms"]), (7, 250))

    def test_sequence_and_elapsed_ms_must_be_non_negative_integers(self):
        rejected = (
            {"sequence": -1},
            {"sequence": 1.5},
            {"sequence": "3"},
            {"sequence": None},
            {"sequence": True},
            {"sequence": 2**31},
            {"elapsed_ms": -1},
            {"elapsed_ms": 0.5},
            {"elapsed_ms": "10"},
            {"elapsed_ms": None},
            {"elapsed_ms": True},
            {"elapsed_ms": MAX_ELAPSED_MS + 1},
        )
        for i, extra in enumerate(rejected):
            self.event(f"{i + 80:032x}", {"session": SESSION, "action": "focus", "sensitive": False, **extra})
        self.assertEqual(self.log.tick(), 0)
        self.assertEqual(self.records(), [])
        self.assertEqual(list(self.ipc.iterdir()), [])

    def test_spool_files_are_consumed_in_mtime_order(self):
        first = self.event("91" * 16, {"session": SESSION, "action": "input", "input": "first", "sensitive": False})
        second = self.event("92" * 16, {"session": SESSION, "action": "input", "input": "second", "sensitive": False})
        self.age(first, 120)
        self.age(second, 60)
        self.assertEqual(self.log.tick(), 2)
        self.assertEqual([r["input"] for r in self.records()], ["first", "second"])

    # disabled ----------------------------------------------------------
    def test_disabled_discards_events_without_writing(self):
        self.on = False
        self.assertEqual(self.log.tick(), 0)
        self.event(
            "21" * 16,
            {"session": SESSION, "action": "input", "input": "ni", "sensitive": False},
        )
        self.event(
            "22" * 16,
            {"session": SESSION, "action": "commit", "input": "nihao", "sensitive": False},
        )
        self.assertEqual(self.log.tick(), 0)
        self.assertFalse(self.logs.exists(), "no log directory when disabled")
        self.assertEqual(list(self.ipc.iterdir()), [])

        self.on = True
        self.event(
            "23" * 16,
            {"session": SESSION, "action": "commit", "input": "nihao", "sensitive": False},
        )
        self.assertEqual(self.log.tick(), 1)
        self.assertEqual(len(self.records()), 1)

    def test_enabled_callable_failure_is_treated_as_disabled(self):
        def boom():
            raise RuntimeError("no config")
        ActivityLog(self.root, boom).tick()
        self.assertFalse(self.logs.exists())

    # explicit log clearing ---------------------------------------------
    def test_clear_signal_removes_logs_events_and_signal(self):
        self.fill_current(4)
        self.write_log(f"{LOG_NAME}.1", "{}\n")
        self.write_log(f"{LOG_NAME}.2", "{}\n")
        self.event("a1" * 16, {"session": SESSION, "action": "focus", "sensitive": False})
        self.event("a2" * 16, {"session": SESSION, "action": "focus", "sensitive": False})
        foreign = self.ipc / "nothex.event"
        foreign.write_text("{}", encoding="utf-8")
        (self.root / CLEAR_SIGNAL).write_text("", encoding="utf-8")

        self.assertEqual(self.log.tick(), 0)
        self.assertFalse((self.logs / LOG_NAME).exists())
        self.assertFalse((self.logs / f"{LOG_NAME}.1").exists())
        self.assertFalse((self.logs / f"{LOG_NAME}.2").exists())
        self.assertEqual(list(self.ipc.iterdir()), [foreign], "spooled events are cleared, foreign files survive")
        self.assertFalse((self.root / CLEAR_SIGNAL).exists(), "the signal is consumed")

        self.event("a3" * 16, {"session": SESSION, "action": "focus", "sensitive": False})
        self.assertEqual(self.log.tick(), 1)
        self.assertEqual([r["action"] for r in self.records()], ["focus"])

    def test_clear_signal_is_honoured_while_disabled(self):
        self.on = False
        self.fill_current(2)
        self.event("b1" * 16, {"session": SESSION, "action": "focus", "sensitive": False})
        (self.root / CLEAR_SIGNAL).write_text("", encoding="utf-8")

        self.assertEqual(self.log.tick(), 0)
        self.assertFalse((self.logs / LOG_NAME).exists())
        self.assertEqual(list(self.ipc.iterdir()), [])
        self.assertFalse((self.root / CLEAR_SIGNAL).exists())

    # rotation and retention --------------------------------------------
    def test_rotation_keeps_at_most_three_bounded_files(self):
        for index in range(MAX_ROTATED + 2):
            self.fill_current(MAX_LOG_BYTES - 1)
            self.event(
                f"{index+310:032x}",
                {"session": SESSION, "action": "commit", "input": "nihao", "sensitive": False},
            )
            self.log.tick()

        rotated = sorted(p.name for p in self.logs.glob(LOG_NAME + ".*"))
        self.assertEqual(rotated, [f"{LOG_NAME}.{i}" for i in range(1, MAX_ROTATED + 1)])
        for name in rotated:
            self.assertLessEqual((self.logs / name).stat().st_size, MAX_LOG_BYTES)
        for name in [LOG_NAME] + rotated:
            self.assertLessEqual((self.logs / name).stat().st_size, MAX_LOG_BYTES)
        self.assertEqual(self.records()[-1]["input"], "nihao")

    def test_rotated_files_older_than_seven_days_are_cleaned(self):
        self.fill_current(1)
        for i in (1, 2, 3):
            (self.logs / f"{LOG_NAME}.{i}").write_text("{}\n", encoding="utf-8")
        stale = self.logs / f"{LOG_NAME}.{2}"
        self.age(stale, RETENTION_SECONDS + 60)

        self.event("41" * 16, {"session": SESSION, "action": "focus", "sensitive": False})
        self.log.tick()

        self.assertFalse(stale.exists())
        self.assertTrue((self.logs / f"{LOG_NAME}.1").exists())
        self.assertTrue((self.logs / f"{LOG_NAME}.3").exists())

    def test_current_log_older_than_seven_days_is_cleaned(self):
        self.fill_current(4)
        self.age(self.logs / LOG_NAME, RETENTION_SECONDS + 60)

        self.event("42" * 16, {"session": SESSION, "action": "focus", "sensitive": False})
        self.log.tick()

        self.assertEqual(len(self.records()), 1, "old contents are removed and fresh event is retained")
        self.assertEqual(self.records()[0]["action"], "focus")

    def test_retention_uses_first_record_timestamp_over_mtime(self):
        old_stamp = "2000-01-01T00:00:00.000Z"
        fresh_stamp = "2999-01-01T00:00:00.000Z"
        fresh_by_record = self.write_log(
            f"{LOG_NAME}.1", json.dumps({"action": "focus", "timestamp": fresh_stamp}) + "\n"
        )
        stale_by_record = self.write_log(
            f"{LOG_NAME}.2", json.dumps({"action": "focus", "timestamp": old_stamp}) + "\n"
        )
        self.age(fresh_by_record, RETENTION_SECONDS + 600)
        self.age(stale_by_record, 0)

        self.event("43" * 16, {"session": SESSION, "action": "focus", "sensitive": False})
        self.log.tick()

        self.assertTrue(fresh_by_record.exists(), "a recent first-record timestamp keeps the whole file")
        self.assertFalse(stale_by_record.exists(), "an old first-record timestamp expires the whole file")

    def test_other_session_events_are_recorded_independently(self):
        self.event("51" * 16, {"session": SESSION, "action": "cancel", "sensitive": False})
        self.event("52" * 16, {"session": OTHER, "action": "focus", "source": "tsf", "sensitive": False})
        self.log.tick()
        self.assertEqual([r["session"] for r in self.records()], [SESSION, OTHER])


if __name__ == "__main__":
    unittest.main()
