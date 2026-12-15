"""(2026-12-15, owner: "una rockola que podas elegir la cancion de los ranked rooms y tenes que poder poner rolas en cola y
saber quien puso la rola"; "each one of the persons can upload their songs") The Ranked Room's jukebox, for ssbu_lobby.py.

Everyone in the room hears the same song at the same moment. A song is either
  - a Smash song (kind 0): the game's own sound, played by every game from its own data.arc; its id is the stream file's
    hash40 (juke_songs.tsv, made by tools/juke/make_songs.py with the length of each), or
  - a club song (kind 1): an MP3 a player sent from the game (POST /api/juke/up), kept in <dir>/<n>.mp3 and listed in
    <dir>/songs.json; the games fetch it from GET /juke/<n>.mp3 and the list from GET /juke.tsv.
The queue holds at most one song of each player (a second one replaces the first, in its place). When the queue is empty
a random song plays (a Smash one, now and then a club one). Skipping: whoever asked for the song playing, an admin (the
tournament organizers), or the votes of half the players in the room.

JUKE game -> lobby: cookie u64, op u8, kind u8, id u64, title[60] (UTF-8). op: 1 queue (kind, id; the title only for a
Smash song, as its game shows it), 2 take mine out of the queue, 3 skip (a vote; at once for whoever asked for it or an
admin), 4 just send me the state, 5 (admin) take the club song playing out of the library.
JUKE_STATE lobby -> each game of the room with the map (on a change and every STATE_EVERY s): version u8 (1), flags u8
(bit 0 a song plays, 1 I voted, 2 I am an admin, 3 the song playing is mine), votes u8, need u8, my place in the queue u8
(1.., 0 none), queue length u8, rows u8; the song playing: kind u8, id u64, elapsed ms u32, length ms u32, who[20],
title[60]; then rows x the same without the elapsed ms (the first ROWS of the queue)."""
import hashlib
import json
import os
import random
import struct
import threading
import time

JUKE, JUKE_STATE = 60, 61
ROWS = 10
BROKE_SHOWN = 4.0                   # s the game is told "no SotoCoin for that song"
SONG_COINS = 1                      # (2026-12-15, owner) what a song in the queue costs
STATE_EVERY = 5.0
QUEUE_EVERY = 2.0             # s between two songs asked for by one player
UP_MOST = 15 << 20            # bytes of one MP3
UP_SHORTEST, UP_LONGEST = 15000, 12 * 60000      # ms
UP_PER_ACCOUNT = 40           # songs kept per account (its oldest go first)
LIBRARY_MOST = 4 << 30        # bytes of the whole library
CLUB_SHARE = 0.3              # of the random songs (when the library has some)
PAUSE_KEEP = 600.0            # (2026-12-15) s a song waits, paused, for someone to come back to the room
TITLE_MOST = 60
NAME = 20

HERE = os.path.dirname(os.path.abspath(__file__))


def load_game_songs(path=None):
    """juke_songs.tsv: hash40 hex, length ms"""
    out = {}
    try:
        with open(path or os.path.join(HERE, "juke_songs.tsv"), encoding="utf-8") as f:
            for line in f:
                a = line.split("\t")
                if len(a) >= 2:
                    out[int(a[0], 16)] = int(a[1])
    except (OSError, ValueError):
        pass
    return out


# ---- MP3 check: frame headers walked (MPEG 1/2/2.5 layer III), the length from the frames' samples
_BR = {(1, 3): [0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320],
       (2, 3): [0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160]}
_SR = {3: [44100, 48000, 32000], 2: [22050, 24000, 16000], 0: [11025, 12000, 8000]}


def mp3_length_ms(blob):
    """the length of an MP3 in ms, or None when it is not one (at least 100 frames in a row, layer III)"""
    p = 0
    if blob[:3] == b"ID3" and len(blob) >= 10:
        p = 10 + ((blob[6] & 0x7f) << 21 | (blob[7] & 0x7f) << 14 | (blob[8] & 0x7f) << 7 | (blob[9] & 0x7f))
    n, samples, rate, first = 0, 0, 0, None
    end = len(blob)
    while p + 4 <= end:
        b1, b2, b3 = blob[p + 1], blob[p + 2], blob[p + 3]
        if blob[p] != 0xFF or (b1 & 0xE0) != 0xE0:
            if n >= 100 and end - p < 4096:          # (tags at the end)
                break
            if first is None and p < 64 * 1024:      # (junk before the first frame)
                p += 1
                continue
            if n >= 100:
                break
            return None
        ver, layer = (b1 >> 3) & 3, (b1 >> 1) & 3
        bri, sri, pad = b2 >> 4, (b2 >> 2) & 3, (b2 >> 1) & 1
        if ver == 1 or layer != 1 or bri in (0, 15) or sri == 3:
            if first is None:
                p += 1
                continue
            break                                    # (not a frame any more: the end, counted below)
        sr = _SR[ver][sri]
        br = _BR[(1, 3) if ver == 3 else (2, 3)][bri] * 1000
        spf = 1152 if ver == 3 else 576
        size = (spf // 8) * br // sr + pad
        if size < 24:
            return None
        if first is None:
            first = p
        rate = sr
        samples += spf
        n += 1
        p += size
    if n < 100 or not rate:
        return None
    return samples * 1000 // rate


def tidy_title(text, filt=None):
    t = " ".join("".join(ch if ch.isprintable() else " " for ch in str(text)).split())[:TITLE_MOST]
    return filt(t) if filt else t


class Library:
    """the club songs: <dir>/<n>.mp3 + <dir>/songs.json {n: {title, by, acc, sha, bytes, ms, at}}"""

    def __init__(self, path):
        self.dir = path
        self.lock = threading.Lock()
        self.songs = {}
        self.mtime = 0.0
        self.loaded_at = 0.0
        if path:
            os.makedirs(path, exist_ok=True)
            self.load()

    def index_path(self):
        return os.path.join(self.dir, "songs.json")

    def load(self):
        try:
            st = os.stat(self.index_path())
            with open(self.index_path(), encoding="utf-8") as f:
                raw = json.load(f)
            with self.lock:
                self.songs = {int(k): v for k, v in raw.items()}
                self.mtime = st.st_mtime
        except (OSError, ValueError):
            pass
        self.loaded_at = time.monotonic()

    def maybe_reload(self):
        """the command line (--juke-add / --juke-del) changed the file: read again (at most every 10 s)"""
        if not self.dir or time.monotonic() - self.loaded_at < 10.0:
            return
        try:
            if os.stat(self.index_path()).st_mtime != self.mtime:
                self.load()
                return
        except OSError:
            pass
        self.loaded_at = time.monotonic()

    def save(self):
        tmp = self.index_path() + ".tmp"
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump({str(k): v for k, v in self.songs.items()}, f, ensure_ascii=False, indent=0)
        os.replace(tmp, self.index_path())
        self.mtime = os.stat(self.index_path()).st_mtime

    def get(self, n):
        with self.lock:
            return self.songs.get(n)

    def add(self, blob, title, by, acc, filt=None):
        """-> (n, "") or (None, why). The same file again: the number it already has."""
        if not self.dir:
            return None, "the jukebox library is off on this server"
        if len(blob) > UP_MOST:
            return None, "bigger than %d MB" % (UP_MOST >> 20)
        ms = mp3_length_ms(blob)
        if ms is None:
            return None, "not an MP3 file"
        if ms < UP_SHORTEST or ms > UP_LONGEST:
            return None, "a song from %d s to %d minutes" % (UP_SHORTEST // 1000, UP_LONGEST // 60000)
        sha = hashlib.sha256(blob).hexdigest()
        with self.lock:
            for n, s in self.songs.items():
                if s.get("sha") == sha:
                    return n, ""
            mine = sorted((s["at"], n) for n, s in self.songs.items() if s.get("acc") == acc and acc)
            while len(mine) >= UP_PER_ACCOUNT:
                self._drop(mine.pop(0)[1])
            total = sum(s.get("bytes", 0) for s in self.songs.values())
            if total + len(blob) > LIBRARY_MOST:
                return None, "the club's song library is full"
            n = max(self.songs, default=0) + 1
            with open(os.path.join(self.dir, "%d.mp3" % n), "wb") as f:
                f.write(blob)
            self.songs[n] = {"title": tidy_title(title, filt) or "Song %d" % n, "by": str(by)[:NAME], "acc": acc or "",
                             "sha": sha, "bytes": len(blob), "ms": ms, "at": int(time.time())}
            self.save()
        return n, ""

    def _drop(self, n):
        self.songs.pop(n, None)
        try:
            os.remove(os.path.join(self.dir, "%d.mp3" % n))
        except OSError:
            pass

    def delete(self, n):
        with self.lock:
            if n not in self.songs:
                return False
            self._drop(n)
            self.save()
        return True

    def tsv(self):
        """GET /juke.tsv: number, length ms, bytes, who sent it, title; newest first"""
        with self.lock:
            rows = sorted(self.songs.items(), key=lambda kv: -kv[1].get("at", 0))
            return "".join("%d\t%d\t%d\t%s\t%s\n" % (n, s["ms"], s["bytes"], s["by"].replace("\t", " "), s["title"].replace("\t", " "))
                           for n, s in rows).encode("utf-8")

    def file(self, n):
        if n not in self.songs:
            return None
        try:
            with open(os.path.join(self.dir, "%d.mp3" % n), "rb") as f:
                return f.read(UP_MOST + 1)
        except OSError:
            return None


def _s(text, n):
    return str(text).encode("utf-8", "replace")[:n].ljust(n, b"\0")


class Juke:
    """one room's jukebox"""

    def __init__(self, game_songs, library):
        self.game = game_songs
        self.lib = library
        self.now = None           # {"kind", "id", "ms", "who" (Client or None), "name", "title", "start", "votes": set()}
        self.queue = []           # [{"kind", "id", "ms", "who", "name", "title"}]
        self.sent_at = 0.0
        self.dirty = True
        self.asked_at = {}        # Client -> when it last queued
        self.recent = []          # the last random picks (not again soon): Smash song ids, ("club", number)
        self.paused_at = None     # (2026-12-15) nobody listens since then: the song waits where it was
        self.pay = None           # (2026-12-15) pay(c) -> a ledger ref, or None: no SotoCoin (None: songs are free)
        self.refund = None        # refund(c, ref): a paid song that never played
        self.broke = {}           # Client -> until when its "no SotoCoin" shows

    def song(self, kind, sid, title):
        """-> (ms, title) or None"""
        if kind == 0:
            ms = self.game.get(sid)
            return (ms, title) if ms else None
        if kind == 1 and self.lib is not None:
            s = self.lib.get(sid)
            return (s["ms"], s["title"]) if s else None
        return None

    def queue_song(self, c, name, kind, sid, title, now):
        """-> "" or why not"""
        if now - self.asked_at.get(c, -99.0) < QUEUE_EVERY:
            return "too fast"
        got = self.song(kind, sid, tidy_title(title))
        if got is None:
            return "no such song"
        self.asked_at[c] = now
        row = {"kind": kind, "id": sid, "ms": got[0], "who": c, "name": name, "title": got[1]}
        for i, r in enumerate(self.queue):
            if r["who"] is c:
                row["paid"] = r.get("paid")       # (its coin goes with it: changing the song is free)
                self.queue[i] = row               # (one each: the new one takes the old one's place)
                break
        else:
            if self.pay is not None:              # (2026-12-15, owner: "si queres poner rola cuesta 1 soto coin")
                ref = self.pay(c)
                if ref is None:
                    self.broke[c] = now + BROKE_SHOWN
                    self.dirty = True
                    return "no coins"
                row["paid"] = ref
            self.queue.append(row)
        self.dirty = True
        return ""

    def holds(self, c):
        return any(r["who"] is c for r in self.queue)

    def drop_rows(self, keep):
        """the rows `keep` says no to leave the queue; their coins go back (they never played)"""
        gone = [r for r in self.queue if not keep(r)]
        self.queue = [r for r in self.queue if keep(r)]
        for r in gone:
            if r.get("paid") and self.refund is not None:
                self.refund(r["who"], r["paid"])
        return gone

    def unqueue(self, c):
        n = len(self.queue)
        self.drop_rows(lambda r: r["who"] is not c)
        self.dirty |= len(self.queue) != n
        return len(self.queue) != n

    def drop_member(self, c):
        self.unqueue(c)
        self.asked_at.pop(c, None)
        self.broke.pop(c, None)
        if self.now is not None:
            self.now["votes"].discard(c)

    def need(self, present):
        return max(1, (len(present) + 1) // 2)

    def vote(self, c, admin, present, now):
        """-> "skipped" / "voted" / "" """
        if self.now is None:
            return ""
        if admin or self.now["who"] is c:
            self.next(now)
            return "skipped"
        self.now["votes"].add(c)
        self.dirty = True
        if len(self.now["votes"] & set(present)) >= self.need(present):
            self.next(now)
            return "skipped"
        return "voted"

    def pick_random(self):
        # (2026-12-15, owner: "vuelve a sonar la cancion que yo descargue": with one club song, every club pick was it) a
        # club song played lately is not picked again; none left: a Smash song
        lib = [(n, s) for n, s in (self.lib.songs.items() if self.lib is not None else []) if ("club", n) not in self.recent]
        if lib and random.random() < CLUB_SHARE:
            n, s = random.choice(lib)
            self.recent = (self.recent + [("club", n)])[-50:]
            return {"kind": 1, "id": n, "ms": s["ms"], "who": None, "name": "", "title": s["title"]}
        if not self.game:
            return None
        ids = list(self.game)
        for _ in range(8):
            sid = random.choice(ids)
            if sid not in self.recent:
                break
        self.recent = (self.recent + [sid])[-50:]
        return {"kind": 0, "id": sid, "ms": self.game[sid], "who": None, "name": "", "title": ""}

    def next(self, now):
        row = self.queue.pop(0) if self.queue else self.pick_random()
        self.now = None if row is None else dict(row, start=now, votes=set())
        self.paused_at = None
        if row is not None and row.get("kind") == 1:
            self.recent = (self.recent + [("club", row["id"])])[-50:]
        self.dirty = True

    def tick(self, present, now):
        """-> True when the state should go out now"""
        if self.lib is not None:
            self.lib.maybe_reload()
        if not present:
            # (nobody listens: the song waits where it was, PAUSE_KEEP s at most (2026-12-15: before, it was dropped, and a
            # player back from the Tournament Room heard a new one from its start); the queue waits)
            if self.now is not None and self.paused_at is None:
                self.paused_at = now
                self.dirty = True
            elif self.now is not None and now - self.paused_at > PAUSE_KEEP:
                self.now, self.paused_at = None, None
                self.dirty = True
        else:
            if self.paused_at is not None:        # (someone back: on from where it was)
                if self.now is not None:
                    self.now["start"] += now - self.paused_at
                self.paused_at = None
                self.dirty = True
            if self.now is None or now - self.now["start"] > self.now["ms"] / 1000.0 + 1.0:
                self.next(now)
        if self.dirty or now - self.sent_at > STATE_EVERY:
            self.dirty = False
            self.sent_at = now
            return True
        return False

    def state_for(self, c, admin, present, now):
        flags = 0
        cur = self.now
        body = b""
        if cur is not None:
            flags |= 1
            if c in cur["votes"]:
                flags |= 2
            if cur["who"] is c:
                flags |= 8
        if admin:
            flags |= 4
        if self.broke.get(c, 0) > now:            # (the last song asked for: no SotoCoin for it)
            flags |= 16
        mine = next((i + 1 for i, r in enumerate(self.queue) if r["who"] is c), 0)
        rows = self.queue[:ROWS]
        votes = len(cur["votes"] & set(present)) if cur is not None else 0
        head = struct.pack(">BBBBBBB", 1, flags, min(votes, 255), min(self.need(present), 255), min(mine, 255), min(len(self.queue), 255), len(rows))
        if cur is not None:
            el = int(max(0.0, (self.paused_at if self.paused_at is not None else now) - cur["start"]) * 1000)
            body += struct.pack(">BQII", cur["kind"], cur["id"], el, cur["ms"]) + _s(cur["name"], NAME) + _s(cur["title"], TITLE_MOST)
        else:
            body += struct.pack(">BQII", 0, 0, 0, 0) + _s("", NAME) + _s("", TITLE_MOST)
        for r in rows:
            body += struct.pack(">BQI", r["kind"], r["id"], r["ms"]) + _s(r["name"], NAME) + _s(r["title"], TITLE_MOST)
        return head + body
