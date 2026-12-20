"""Bounded local composition activity log, including input and selected text.

The agent writes one ``*.event`` JSON file per occurrence into ``root/ipc``
(file stem = 32 hex chars).  :meth:`ActivityLog.tick` validates every spool
file, appends the accepted record - stamped with a server-side UTC timestamp -
to ``root/logs/activity.jsonl`` and consumes the spool file.  Anything that is
not strictly well formed is dropped.  The log rotates at 2 MiB and keeps at
most ``MAX_ROTATED`` rotated files.

Validation is strict.  ``sensitive`` is mandatory and must be exactly ``false``:
an absent flag means the producer did not assert that the event is
non-sensitive, so the event is refused.  ``sequence`` and ``elapsed_ms`` are
optional non-negative integers (``bool`` is not accepted, since it is not a
count) and are copied into the record verbatim.

Spool files are consumed in ``st_mtime_ns`` order, so a burst of keystrokes is
logged in the order it was produced.  Retention removes whole files - the
current log included - once they are older than seven days.  A rotated file's
age is taken from the ``timestamp`` of its first record (falling back to the
file mtime when no such record exists), so a rotated file that still holds
recent events is not thrown away and an old file cannot survive by being
touched.  Creating ``root/clear-logs.signal`` makes the next tick delete every
log file and every spooled event, then remove the signal; this works even while
logging is disabled.

Only ``*.event`` files whose stem is 32 hex characters are touched, so other
producers in ``root/ipc`` are never disturbed.  Tick never raises: a corrupt,
oversized, sensitive or hostile event is consumed and skipped, never retried in
a loop and never propagated to the caller.  This module reads nothing outside
its own tree and has no UI or credential access.
"""
import json
import time
from collections import OrderedDict
from datetime import datetime, timezone
from pathlib import Path

ACTIONS = frozenset({"input", "candidates", "commit", "cancel", "focus", "recompose"})
ALLOWED_FIELDS = frozenset(
    {"session", "event_id", "position", "action", "input", "candidates", "selected", "source", "sensitive", "sequence", "elapsed_ms", "explicit", "fragments"}
)

MAX_FILES_PER_TICK = 128
MAX_EVENT_BYTES = 32768
MAX_INPUT_CHARS = 240
MAX_CANDIDATES = 9
MAX_CANDIDATE_CHARS = 160
MAX_SELECTED_CHARS = 240
MAX_SOURCE_CHARS = 24
MAX_SEQUENCE = 2**31 - 1
MAX_ELAPSED_MS = 24 * 60 * 60 * 1000

LOG_NAME = "activity.jsonl"
CLEAR_SIGNAL = "clear-logs.signal"
MAX_ROTATED = 3
MAX_LOG_BYTES = 2 * 1024 * 1024
RETENTION_SECONDS = 7 * 24 * 60 * 60

HEX_DIGITS = frozenset("0123456789abcdefABCDEF")


def _is_hex32(value):
    return isinstance(value, str) and len(value) == 32 and all(c in HEX_DIGITS for c in value)


def _bounded_text(value, limit):
    return isinstance(value, str) and len(value) <= limit


def _bounded_count(value, limit):
    """True for a non-negative integer count; ``bool`` is explicitly not a count."""
    return type(value) is int and 0 <= value <= limit


def _utc_stamp():
    now = datetime.now(timezone.utc)
    return now.strftime("%Y-%m-%dT%H:%M:%S.") + f"{now.microsecond // 1000:03d}Z"


def parse_timestamp(value):
    """Return POSIX seconds for a canonical ``...Z`` stamp, else ``None``."""
    if not isinstance(value, str) or not value.endswith("Z"):
        return None
    try:
        parsed = datetime.fromisoformat(value[:-1] + "+00:00")
    except ValueError:
        return None
    if parsed.tzinfo is None:
        return None
    return parsed.timestamp()


def validate_event(payload):
    """Return the canonical record for a valid event, else ``None``.

    Validation is strict: an unknown field, a missing/non-``false``
    ``sensitive`` flag, a non-conforming session or action, a negative or
    non-integer ``sequence``/``elapsed_ms``, or any field over its bound
    rejects the whole event.
    """
    if not isinstance(payload, dict):
        return None
    if set(payload) - ALLOWED_FIELDS:
        return None
    session = payload.get("session")
    action = payload.get("action")
    if not _is_hex32(session) or action not in ACTIONS:
        return None
    if payload.get("sensitive") is not False:
        return None

    record = {"session": session, "action": action}
    if 'fragments' in payload:
        parts=payload['fragments']
        if action!='recompose' or not isinstance(parts,list) or not 2<=len(parts)<=9:return None
        if any(not isinstance(p,dict) or set(p)!={'input','text'} or not _bounded_text(p['input'],240) or not _bounded_text(p['text'],64) or not p['text'] for p in parts):return None
        if sum(len(p['text']) for p in parts)>64:return None
        record['fragments']=[dict(p) for p in parts]
    elif action=='recompose':return None
    if 'explicit' in payload:
        if type(payload['explicit']) is not bool:return None
        record['explicit']=payload['explicit']
    if "event_id" in payload:
        if not _is_hex32(payload["event_id"]):return None
        record["event_id"]=payload["event_id"]
    if "position" in payload:
        if not _bounded_count(payload["position"],MAX_CANDIDATES):return None
        record["position"]=payload["position"]
    if "input" in payload:
        if not _bounded_text(payload["input"], MAX_INPUT_CHARS):
            return None
        record["input"] = payload["input"]
    if "candidates" in payload:
        candidates = payload["candidates"]
        if not isinstance(candidates, list) or len(candidates) > MAX_CANDIDATES:
            return None
        if not all(_bounded_text(item, MAX_CANDIDATE_CHARS) for item in candidates):
            return None
        record["candidates"] = list(candidates)
    for key, limit in (("selected", MAX_SELECTED_CHARS), ("source", MAX_SOURCE_CHARS)):
        if key in payload:
            if not _bounded_text(payload[key], limit):
                return None
            record[key] = payload[key]
    for key, limit in (("sequence", MAX_SEQUENCE), ("elapsed_ms", MAX_ELAPSED_MS)):
        if key in payload:
            if not _bounded_count(payload[key], limit):
                return None
            record[key] = payload[key]
    return record


class ActivityLog:
    """Consume ``root/ipc/*.event`` into a bounded ``root/logs/activity.jsonl``.

    ``enabled`` is a zero-argument callable owned by the caller: while it
    returns falsy, ticks discard events instead of logging them.
    """

    def __init__(self, root, enabled, preferences=None):
        self.root = Path(root)
        self._enabled = enabled
        self.preferences=preferences
        self._logged_ids=None

    # public ------------------------------------------------------------
    def tick(self):
        """Process at most :data:`MAX_FILES_PER_TICK` spool files; return how many were logged."""
        try:
            self._handle_clear_signal()
        except Exception:
            pass
        try:
            self._cleanup()
        except Exception:
            pass
        written = 0
        if self.preferences:
            try:self.preferences.tick()
            except Exception:return 0
        for path in self._pending():
            try:
                record = self._read(path)
            except Exception:
                self._discard(path)
                continue
            if record is None:
                self._discard(path)
                continue
            if self.preferences:
                try:
                    enabled=self._is_enabled()
                    appended=[]
                    def append(value):appended.append(self._append(value))
                    self.preferences.accept(record,append if enabled else None,created_at=path.stat().st_mtime)
                    written+=bool(appended and appended[0])
                except Exception:continue
            elif self._is_enabled():
                try:
                    appended=self._append(record)
                except Exception:
                    continue  # keep the spool file for a later tick
                written += bool(appended)
            self._discard(path)
        return written

    # internals ---------------------------------------------------------
    def _pending(self):
        ipc = self.root / "ipc"
        try:
            entries = [
                entry
                for entry in ipc.iterdir()
                if entry.is_file() and entry.suffix == ".event" and _is_hex32(entry.stem)
            ]
        except OSError:
            return []

        def order(entry):
            try:
                return (0, entry.stat().st_mtime_ns, entry.name)
            except OSError:
                return (1, 0, entry.name)

        entries.sort(key=order)
        return entries[:MAX_FILES_PER_TICK]

    def _is_enabled(self):
        try:
            return bool(self._enabled())
        except Exception:
            return False

    def _read(self, path):
        """Return a validated record, or ``None`` to drop the file."""
        if path.stat().st_size > MAX_EVENT_BYTES:
            return None
        raw = path.read_bytes()
        if len(raw) > MAX_EVENT_BYTES:
            return None
        record=validate_event(json.loads(raw.decode("utf-8")))
        if record is not None:record.setdefault("event_id",path.stem)
        return record

    def _append(self, record):
        # File appends cannot roll back with the preference transaction. Keep
        # them idempotent even if projection publication later needs a retry.
        if self._logged_ids is None:
            self._logged_ids=OrderedDict()
            for path in reversed(self._log_files(self.root/"logs")):
                try:
                    with path.open(encoding="utf-8") as handle:
                        for line in handle:
                            try:value=json.loads(line);identity=value.get("event_id")
                            except (ValueError,AttributeError):continue
                            if _is_hex32(identity):self._logged_ids[identity]=None
                except (OSError,UnicodeError):continue
            while len(self._logged_ids)>100000:self._logged_ids.popitem(last=False)
        identity=record.get("event_id")
        if identity in self._logged_ids:return False
        logs = self.root / "logs"
        logs.mkdir(parents=True, exist_ok=True)
        target = logs / LOG_NAME
        try:
            size = target.stat().st_size
        except OSError:
            size = 0
        line = json.dumps(
            {**record, "timestamp": _utc_stamp()}, ensure_ascii=False, separators=(",", ":")
        ) + "\n"
        if size > 0 and size + len(line.encode("utf-8")) > MAX_LOG_BYTES:
            self._rotate(logs)
        with open(target, "a", encoding="utf-8", newline="\n") as handle:
            handle.write(line)
        if identity:
            self._logged_ids[identity]=None
            while len(self._logged_ids)>100000:self._logged_ids.popitem(last=False)
        return True

    def _rotate(self, logs):
        oldest = logs / f"{LOG_NAME}.{MAX_ROTATED}"
        if oldest.exists():
            oldest.unlink()
        for index in range(MAX_ROTATED - 1, 0, -1):
            source = logs / f"{LOG_NAME}.{index}"
            if source.exists():
                source.replace(logs / f"{LOG_NAME}.{index + 1}")
        current = logs / LOG_NAME
        if current.exists():
            current.replace(logs / f"{LOG_NAME}.1")

    def _handle_clear_signal(self):
        """Honour ``root/clear-logs.signal``: drop all logs and events, remove the signal."""
        signal = self.root / CLEAR_SIGNAL
        try:
            present = signal.exists()
        except OSError:
            return
        if not present:
            return
        for name in self._log_files(self.root / "logs"):
            self._drop(name)
        for name in (self.root / "logs").glob('imported-*/activity.jsonl*'):
            if name.is_file() and not name.is_symlink():self._drop(name)
        self._logged_ids=None
        try:
            spooled = [
                entry
                for entry in (self.root / "ipc").iterdir()
                if entry.is_file() and entry.suffix == ".event" and _is_hex32(entry.stem)
            ]
        except OSError:
            spooled = []
        for entry in spooled:
            self._drop(entry)
        self._drop(signal)

    def _cleanup(self):
        logs = self.root / "logs"
        if not logs.is_dir():
            return
        cutoff = time.time() - RETENTION_SECONDS
        for path in self._log_files(logs):
            try:
                if self._is_expired(path, cutoff):
                    path.unlink()
            except OSError:
                continue

    @staticmethod
    def _log_files(logs):
        """Every managed log file: the current log plus the rotated ones in range."""
        return [logs / LOG_NAME] + [logs / f"{LOG_NAME}.{index}" for index in range(1, MAX_ROTATED + 1)]

    def _is_expired(self, path, cutoff):
        """Expire a whole file by its first record's timestamp, falling back to mtime."""
        try:
            if not path.is_file():
                return False
        except OSError:
            return False
        stamp = self._first_timestamp(path)
        if stamp is not None:
            return stamp < cutoff
        return path.stat().st_mtime < cutoff

    @staticmethod
    def _first_timestamp(path):
        """POSIX seconds of the first record's timestamp, or ``None`` if unavailable."""
        try:
            with open(path, "r", encoding="utf-8") as handle:
                first = handle.readline().strip()
        except (OSError, UnicodeDecodeError):
            return None
        if not first:
            return None
        try:
            record = json.loads(first)
        except ValueError:
            return None
        if not isinstance(record, dict):
            return None
        return parse_timestamp(record.get("timestamp"))

    @staticmethod
    def _drop(path):
        try:
            path.unlink()
        except OSError:
            pass

    _discard = _drop
