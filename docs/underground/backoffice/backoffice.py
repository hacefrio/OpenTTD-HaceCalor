#!/usr/bin/env python3
"""Backoffice: the web page to look after an OpenTTD Underground server.

It needs nothing but Python 3.9 or newer. It talks to the game through files in the folder "backoffice" of the
personal folder of the game, so it has to run on the same computer. See ../server/README.txt.

    python3 backoffice.py --game ~/.local/share/openttd --set-user admin     (asks for a password)
    python3 backoffice.py --game ~/.local/share/openttd                      (serves http://127.0.0.1:8080)
"""

import argparse
import getpass
import hashlib
import hmac
import json
import os
import re
import secrets
import shutil
import sqlite3
import struct
import subprocess
import threading
import time
import zlib
from http import HTTPStatus
from http.cookies import CookieError, SimpleCookie
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, unquote, urlsplit

WEB = Path(__file__).resolve().parent / "web"
KEEP_MONTHS = 600  # Pictures and numbers of every month are kept for this many months; of older ones, one a year.
SESSION_SECONDS = 12 * 3600
MAX_TRIES = 6  # Wrong passwords of one address, or of everybody together ten times as many, before a pause.
TRY_SECONDS = 15 * 60
SAVE_NAME = re.compile(r"[A-Za-z0-9_-][A-Za-z0-9 ._-]{0,79}")
OPTIONS = {"events", "track_wear", "alerts", "town_stops", "town_growth", "rival_road_vehicles", "road_joining", "year_length", "max_companies", "max_clients"}
TYPES = {".html": "text/html; charset=utf-8", ".js": "text/javascript; charset=utf-8", ".css": "text/css; charset=utf-8", ".svg": "image/svg+xml"}


def write_png(path, width, height, palette, pixels):
    """Write a picture with a palette; pixels holds one byte for each point."""
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    pack = zlib.compressobj(6)
    body = bytearray()
    for y in range(height):
        body += pack.compress(b"\0" + pixels[y * width:(y + 1) * width])
    body += pack.flush()
    colours = b"".join(struct.pack(">I", c)[1:] for c in palette)
    temporary = path.with_suffix(".tmp")
    with open(temporary, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 3, 0, 0, 0)))
        f.write(chunk(b"PLTE", colours) + chunk(b"IDAT", bytes(body)) + chunk(b"IEND", b""))
    os.replace(temporary, path)


class Users:
    """The people who may enter, with their passwords as scrypt hashes."""

    def __init__(self, path):
        self.path = path

    def _read(self):
        try:
            return json.loads(self.path.read_text("utf-8"))
        except (OSError, ValueError):
            return {}

    @staticmethod
    def _hash(password, salt):
        return hashlib.scrypt(password.encode("utf-8"), salt=salt, n=2 ** 14, r=8, p=1, dklen=32)

    def set(self, name, password):
        users = self._read()
        salt = secrets.token_bytes(16)
        users[name] = {"salt": salt.hex(), "hash": self._hash(password, salt).hex()}
        temporary = self.path.with_suffix(".tmp")
        with open(os.open(temporary, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600), "w", encoding="utf-8") as f:
            json.dump(users, f, indent=1)
        os.replace(temporary, self.path)

    def check(self, name, password):
        user = self._read().get(name)
        # Take the same time for a name that does not exist.
        salt = bytes.fromhex(user["salt"]) if user else b"\0" * 16
        found = self._hash(password, salt)
        return hmac.compare_digest(found, bytes.fromhex(user["hash"]) if user else b"\1" * 32) and user is not None

    def any(self):
        return bool(self._read())


class Store:
    """The history: numbers and pictures of every month."""

    def __init__(self, game_dir, data_dir):
        self.spool = game_dir / "backoffice"
        self.saves = game_dir / "save"
        self.data = data_dir
        for d in (self.spool / "commands", self.spool / "replies", self.spool / "maps", self.data / "maps"):
            d.mkdir(parents=True, exist_ok=True)
        for old in (self.spool / "commands").glob("*"):
            old.unlink()  # Orders of an earlier run nobody waits for any more.
        self.lock = threading.RLock()
        self.db = sqlite3.connect(self.data / "history.db", check_same_thread=False)
        self.db.executescript("""
            PRAGMA journal_mode = WAL;
            CREATE TABLE IF NOT EXISTS month (id INTEGER PRIMARY KEY, game TEXT, month TEXT, gone INTEGER DEFAULT 0, data TEXT);
            CREATE INDEX IF NOT EXISTS month_game ON month (game, gone, month);
            CREATE TABLE IF NOT EXISTS frame (id INTEGER PRIMARY KEY, game TEXT, date TEXT, gone INTEGER DEFAULT 0, big INTEGER);
            CREATE INDEX IF NOT EXISTS frame_game ON frame (game, gone, date);
            CREATE TABLE IF NOT EXISTS action (id INTEGER PRIMARY KEY, time INTEGER, user TEXT, what TEXT, result TEXT);
        """)
        self.report_time = 0
        self.report = {}

    def query(self, sql, *args):
        with self.lock:
            return self.db.execute(sql, args).fetchall()

    def change(self, sql, *args):
        with self.lock, self.db:
            return self.db.execute(sql, args).lastrowid

    def read_json(self, name):
        try:
            return json.loads((self.spool / name).read_text("utf-8"))
        except (OSError, ValueError):
            return {}

    def status(self):
        status = self.read_json("status.json")
        try:
            age = time.time() - (self.spool / "status.json").stat().st_mtime
        except OSError:
            age = None
        status["online"] = age is not None and age < 15
        status["age"] = age
        status["disk_free"] = shutil.disk_usage(self.data).free
        return status

    def collect(self):
        """Take in what the game has written."""
        path = self.spool / "report.json"
        try:
            changed = path.stat().st_mtime_ns
        except OSError:
            changed = 0
        if changed != self.report_time:
            report = self.read_json("report.json")
            if report:
                self.report_time, self.report = changed, report
                self.add_month(report)
        for raw in sorted((self.spool / "maps").glob("*.raw")):
            try:
                self.add_frame(raw)
            except (ValueError, KeyError, IndexError, struct.error) as e:
                print(f"Picture {raw.name} was not understood: {e}", flush=True)
            raw.unlink()

    def add_month(self, report):
        short = {
            "population": report["population"],
            "companies": [{k: c[k] for k in ("id", "name", "rgb", "founded", "money", "loan", "value", "income", "expenses", "trains", "road", "ships", "aircraft", "stations")} for c in report["companies"]],
            "towns": [{k: t[k] for k in ("id", "name", "population")} for t in report["towns"][:10]],
        }
        game, month = report["game"], report["month"]
        with self.lock, self.db:
            # After an older savegame is loaded the months are played again: the first ones are kept, but not shown.
            self.db.execute("UPDATE month SET gone = 1 WHERE game = ? AND gone = 0 AND month >= ?", (game, month))
            self.db.execute("INSERT INTO month (game, month, data) VALUES (?, ?, ?)", (game, month, json.dumps(short)))
            self.db.execute("""DELETE FROM month WHERE game = ?1 AND month NOT LIKE '%-01' AND id NOT IN
                (SELECT id FROM month WHERE game = ?1 ORDER BY id DESC LIMIT ?2)""", (game, KEEP_MONTHS))

    def add_frame(self, raw):
        with open(raw, "rb") as f:
            head = json.loads(f.readline())
            pixels = f.read()
        width, height, small_width, small_height = (int(head[k]) for k in ("width", "height", "small_width", "small_height"))
        if len(pixels) != width * height + small_width * small_height:
            raise ValueError("wrong size")
        game, date = str(head["game"]), str(head["date"])
        maps = self.data / "maps"
        with self.lock:
            before = self.query("SELECT id, date FROM frame WHERE game = ? AND big = 1 ORDER BY id", game)
            self.change("UPDATE frame SET gone = 1 WHERE game = ? AND gone = 0 AND date >= ?", game, date)
            frame = self.change("INSERT INTO frame (game, date, big, gone) VALUES (?, ?, ?, 2)", game, date, 1 if small_width else 0)
        if small_width:
            write_png(maps / f"{frame}.png", small_width, small_height, head["palette"], pixels[width * height:])
            write_png(maps / f"{frame}_big.png", width, height, head["palette"], pixels)
        else:
            write_png(maps / f"{frame}.png", width, height, head["palette"], pixels)
        self.change("UPDATE frame SET gone = 0 WHERE id = ?", frame)
        # Big pictures are only kept for the last one and for one of every ten years.
        for old, old_date in before:
            if not re.fullmatch(r"\d*0-01-\d\d", old_date):
                (maps / f"{old}_big.png").unlink(missing_ok=True)
                self.change("UPDATE frame SET big = 0 WHERE id = ?", old)
        old = self.query("""SELECT id FROM frame WHERE game = ?1 AND date NOT LIKE '%-01-__' AND id NOT IN
            (SELECT id FROM frame WHERE game = ?1 ORDER BY id DESC LIMIT ?2)""", game, KEEP_MONTHS)
        for (i,) in old:
            (maps / f"{i}.png").unlink(missing_ok=True)
            (maps / f"{i}_big.png").unlink(missing_ok=True)
            self.change("DELETE FROM frame WHERE id = ?", i)

    def games(self):
        """The games there are pictures or numbers of, the last one first."""
        now = self.read_json("status.json").get("game")
        rows = self.query("SELECT game, min(date), max(date), count(*), max(id) FROM frame WHERE gone = 0 GROUP BY game ORDER BY max(id) DESC")
        return [{"game": g, "from": a, "to": b, "frames": n, "current": g == now} for g, a, b, n, _ in rows]

    def order(self, order, wait=20):
        """Give an order to the game and wait for its answer."""
        if not self.status()["online"]:
            return {"ok": False, "error": "offline"}
        name = f"{time.time_ns():020d}-{secrets.token_hex(4)}.json"
        path, reply = self.spool / "commands" / name, self.spool / "replies" / name
        path.with_suffix(".tmp").write_text(json.dumps(order), "utf-8")
        os.replace(path.with_suffix(".tmp"), path)
        end = time.monotonic() + wait
        while time.monotonic() < end:
            try:
                answer = json.loads(reply.read_text("utf-8"))
                reply.unlink()
                return answer
            except (OSError, ValueError):
                time.sleep(0.1)
        path.unlink(missing_ok=True)
        return {"ok": False, "error": "no answer"}

    def list_saves(self):
        found = []
        for kind, folder in (("save", self.saves), ("autosave", self.saves / "autosave")):
            for f in folder.glob("*.sav"):
                try:
                    s = f.stat()
                except OSError:
                    continue
                found.append({"kind": kind, "name": f.stem, "time": int(s.st_mtime), "size": s.st_size, "usable": bool(SAVE_NAME.fullmatch(f.stem))})
        return sorted(found, key=lambda s: -s["time"])[:200]


class Video:
    """Makes the film of the pictures with ffmpeg, one at a time."""

    def __init__(self, store):
        self.store = store
        self.program = shutil.which("ffmpeg")
        self.lock = threading.Lock()
        self.state = {"state": "none"}

    def start(self, game, fps):
        if self.program is None:
            return {"ok": False, "error": "no ffmpeg"}
        with self.lock:
            if self.state["state"] == "working":
                return {"ok": False, "error": "busy"}
            self.state = {"state": "working"}
        threading.Thread(target=self._make, args=(game, fps), daemon=True).start()
        return {"ok": True}

    def _make(self, game, fps):
        target = self.store.data / "timelapse.mp4"
        temporary = self.store.data / "timelapse.new.mp4"
        listing = self.store.data / "timelapse.txt"
        try:
            frames = self.store.query("SELECT id FROM frame WHERE game = ? AND gone = 0 ORDER BY date, id", game)
            lines = [f"file 'maps/{i}.png'\nduration {1 / fps:.5f}" for (i,) in frames]
            listing.write_text("ffconcat version 1.0\n" + "\n".join(lines + [f"file 'maps/{frames[-1][0]}.png'"]) + "\n", "utf-8")
            command = [self.program, "-hide_banner", "-loglevel", "error", "-y", "-f", "concat", "-safe", "0", "-i", str(listing),
                       "-vf", f"fps={fps},scale='max(iw,512)':-2:flags=neighbor,pad=ceil(iw/2)*2:ceil(ih/2)*2,format=yuv420p",
                       "-c:v", "libx264", "-preset", "veryfast", "-crf", "20", "-threads", "1", "-movflags", "+faststart", str(temporary)]
            done = subprocess.run(command, stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=1800)
            if done.returncode != 0:
                raise RuntimeError(done.stderr.strip()[-300:] or "ffmpeg failed")
            os.replace(temporary, target)
            self.state = {"state": "ready", "size": target.stat().st_size, "time": int(time.time())}
        except Exception as e:  # Whatever goes wrong is shown on the page.
            print(f"No video: {e}", flush=True)
            self.state = {"state": "failed"}


class Handler(BaseHTTPRequestHandler):
    server_version = "Backoffice"
    sys_version = ""
    protocol_version = "HTTP/1.1"
    timeout = 30

    def log_message(self, *args):
        pass

    # The four below are set on the class by main().
    store = None
    users = None
    video = None
    sessions = {}
    tries = {}
    guard = threading.Lock()

    def answer(self, code, body=b"", kind="application/json", headers=()):
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("X-Frame-Options", "DENY")
        self.send_header("Referrer-Policy", "no-referrer")
        self.send_header("Content-Security-Policy", "default-src 'none'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; connect-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'")
        headers = dict(headers)
        headers.setdefault("Cache-Control", "no-store")
        for k, v in headers.items():
            self.send_header(k, v)
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(body)

    def json(self, data, code=200, headers=()):
        self.answer(code, json.dumps(data).encode("utf-8"), headers=headers)

    def file(self, path, kind, headers=()):
        try:
            f = open(path, "rb")
        except OSError:
            return self.json({"error": "not found"}, 404)
        with f:
            self.send_response(200)
            self.send_header("Content-Type", kind)
            self.send_header("Content-Length", str(os.fstat(f.fileno()).st_size))
            self.send_header("X-Content-Type-Options", "nosniff")
            for k, v in dict(headers).items():
                self.send_header(k, v)
            self.end_headers()
            shutil.copyfileobj(f, self.wfile, 1 << 18)

    def address(self):
        """Who is asking: a web server in front of this one tells it in the last part of X-Forwarded-For."""
        peer = self.client_address[0]
        forwarded = self.headers.get("X-Forwarded-For")
        return forwarded.split(",")[-1].strip() if forwarded and peer in ("127.0.0.1", "::1") else peer

    def token(self):
        try:
            cookie = SimpleCookie(self.headers.get("Cookie", "")).get("backoffice")
        except CookieError:
            return None
        return cookie.value if cookie else None

    def user(self):
        with self.guard:
            user, end = self.sessions.get(self.token(), (None, 0))
        return user if time.time() < end else None

    def body(self):
        try:
            length = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            length = -1
        if not 0 <= length <= 1 << 16:
            self.close_connection = True
            return None
        data = self.rfile.read(length)
        # Another page can not send this header, so it can not give orders in the name of somebody who is logged in.
        if self.headers.get("X-Backoffice") != "1":
            return None
        try:
            data = json.loads(data or b"{}")
        except ValueError:
            return None
        return data if isinstance(data, dict) else None

    def login(self, data):
        now, who = time.time(), self.address()
        with self.guard:
            for k in [k for k, v in self.tries.items() if now - v[-1] > TRY_SECONDS]:
                del self.tries[k]
            recent = [t for v in self.tries.values() for t in v if now - t < TRY_SECONDS]
            if len(self.tries.get(who, ())) >= MAX_TRIES or len(recent) >= MAX_TRIES * 10:
                return self.json({"error": "wait"}, 429)
            # Counted before looking, so many at once do not get more tries.
            self.tries.setdefault(who, []).append(now)
        name, password = str(data.get("user", ""))[:100], str(data.get("password", ""))[:1000]
        if not self.users.check(name, password):
            return self.json({"error": "no user" if not self.users.any() else "wrong"}, 403)
        token = secrets.token_urlsafe(32)
        with self.guard:
            self.tries.pop(who, None)
            for k in [k for k, v in self.sessions.items() if v[1] < now]:
                del self.sessions[k]
            self.sessions[token] = (name, now + SESSION_SECONDS)
        secure = "; Secure" if self.headers.get("X-Forwarded-Proto") == "https" else ""
        self.json({"user": name}, headers={"Set-Cookie": f"backoffice={token}; Path=/; HttpOnly; SameSite=Strict; Max-Age={SESSION_SECONDS}{secure}"})

    def do_GET(self):
        url = urlsplit(self.path)
        path, query = unquote(url.path), parse_qs(url.query)
        store = self.store
        if path == "/":
            path = "/index.html"
        page = WEB / path[1:]
        if re.fullmatch(r"/[a-z]+\.(html|js|css|svg)", path) and page.is_file():
            return self.answer(200, page.read_bytes(), TYPES[page.suffix], {"Cache-Control": "no-cache"})
        user = self.user()
        if user is None:
            return self.json({"error": "login"}, 401)
        game = query.get("game", [""])[0]
        if path == "/api/status":
            return self.json({**store.status(), "user": user})
        if path == "/api/report":
            return self.json(store.report)
        if path == "/api/games":
            return self.json(store.games())
        if path == "/api/history":
            rows = store.query("SELECT month, data FROM month WHERE game = ? AND gone = 0 ORDER BY month, id", game)
            return self.json([{"month": m, **json.loads(d)} for m, d in rows])
        if path == "/api/frames":
            rows = store.query("SELECT id, date, big FROM frame WHERE game = ? AND gone = 0 ORDER BY date, id", game)
            return self.json([{"id": i, "date": d, "big": bool(b)} for i, d, b in rows])
        if path == "/api/saves":
            return self.json(store.list_saves())
        if path == "/api/actions":
            return self.json([{"time": t, "user": u, "what": w, "result": r} for t, u, w, r in store.query("SELECT time, user, what, result FROM action ORDER BY id DESC LIMIT 100")])
        if path == "/api/video":
            return self.json({**self.video.state, "possible": self.video.program is not None})
        if path == "/timelapse.mp4":
            return self.file(store.data / "timelapse.mp4", "video/mp4", {"Content-Disposition": 'attachment; filename="timelapse.mp4"', "Cache-Control": "no-store"})
        picture = re.fullmatch(r"/map/(\d{1,12}(_big)?)\.png", path)
        if picture:
            return self.file(store.data / "maps" / f"{picture[1]}.png", "image/png", {"Cache-Control": "private, max-age=31536000, immutable"})
        self.json({"error": "not found"}, 404)

    do_HEAD = do_GET

    def do_POST(self):
        data = self.body()
        if data is None:
            return self.json({"error": "wrong request"}, 400)
        if self.path == "/api/login":
            return self.login(data)
        user = self.user()
        if user is None:
            return self.json({"error": "login"}, 401)
        if self.path == "/api/logout":
            with self.guard:
                self.sessions.pop(self.token(), None)
            return self.json({"ok": True})
        if self.path == "/api/video":
            fps = data.get("fps")
            return self.json(self.video.start(str(data.get("game")), fps if isinstance(fps, int) and 1 <= fps <= 60 else 12))
        if self.path == "/api/order":
            order, what = self.check_order(data)
            if order is None:
                return self.json({"ok": False, "error": what})
            result = self.store.order(order)
            self.store.change("INSERT INTO action (time, user, what, result) VALUES (?, ?, ?, ?)", int(time.time()), user, what, "" if result.get("ok") else str(result.get("error")))
            return self.json(result)
        self.json({"error": "not found"}, 404)

    def check_order(self, data):
        """Only let through what the game knows, as (order, text for the list of what was done)."""
        action = data.get("action")
        if action in ("pause", "unpause", "picture", "newgame"):
            return {"action": action}, action
        if action == "option":
            name, value = data.get("name"), data.get("value")
            if name in OPTIONS and type(value) is int and 0 <= value <= 65535:
                return {"action": action, "name": name, "value": value}, f"{name} = {value}"
        elif action == "say":
            text = " ".join(str(data.get("text", "")).split())[:200]
            if text:
                return {"action": action, "text": text}, f"say: {text}"
        elif action in ("kick", "ban"):
            client = data.get("client")
            if type(client) is int and client > 1:
                reason = " ".join(str(data.get("text", "")).split())[:100]
                name = next((c["name"] for c in self.store.status().get("clients", []) if c["id"] == client), "?")
                return {"action": action, "client": client, "text": reason}, f"{action}: {name}"
        elif action in ("save", "load"):
            name = str(data.get("name", ""))
            if not SAVE_NAME.fullmatch(name):
                return None, "wrong name"
            if action == "load" and data.get("kind") == "autosave":
                # The game only loads by name from its own folder of savegames.
                source, copy = self.store.saves / "autosave" / f"{name}.sav", f"from-{name}"[:80]
                try:
                    shutil.copyfile(source, self.store.saves / f"{copy}.sav")
                except OSError:
                    return None, "no such savegame"
                return {"action": action, "name": copy}, f"load: {name}"
            return {"action": action, "name": name}, f"{action}: {name}"
        return None, "unknown order"


def main():
    parser = argparse.ArgumentParser(description="Web page to look after an OpenTTD Underground server.")
    parser.add_argument("--game", type=Path, default=Path.home() / ".local/share/openttd", help="personal folder of the game, where its folder 'save' is")
    parser.add_argument("--data", type=Path, help="where the history is kept (default: backoffice/data in the folder of the game)")
    parser.add_argument("--host", default="127.0.0.1", help="address to listen on; leave it, and put a web server with HTTPS in front")
    parser.add_argument("--port", type=int, default=8080)
    parser.add_argument("--set-user", metavar="NAME", help="add a user, or change the password, and stop")
    args = parser.parse_args()
    data = args.data or args.game / "backoffice" / "data"
    data.mkdir(parents=True, exist_ok=True)
    users = Users(data / "users.json")
    if args.set_user:
        password = getpass.getpass("Password: ")
        if len(password) < 10:
            raise SystemExit("Use at least 10 characters.")
        if password != getpass.getpass("Again: "):
            raise SystemExit("They are not the same.")
        users.set(args.set_user, password)
        print(f"{args.set_user} can enter now.")
        return
    if not users.any():
        print("Nobody can enter yet: run this with --set-user NAME first.", flush=True)

    store = Store(args.game, data)
    Handler.store, Handler.users, Handler.video = store, users, Video(store)

    def collect():
        while True:
            try:
                store.collect()
            except Exception as e:  # Keep going: the next month may be fine.
                print(f"Collecting failed: {e!r}", flush=True)
            time.sleep(1)

    threading.Thread(target=collect, daemon=True).start()
    ThreadingHTTPServer.daemon_threads = True
    server = ThreadingHTTPServer((args.host, args.port), Handler)
    print(f"Backoffice on http://{args.host}:{args.port} for the game in {args.game}", flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
