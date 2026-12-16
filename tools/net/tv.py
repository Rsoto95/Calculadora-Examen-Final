"""(2026-12-16, owner: "el tele que dice replays ... un tele para ver youtube ... que todo mundo pueda unirse y que cuando te
sentes se mira youtube algo que alguien haya puesto y que se puedan buscar videos y ponerlos y que si se pausa se pause para
todos") The Ranked Room's YouTube TV, for ssbu_lobby.py.

Everyone seated at the TV watches the same video at the same moment. The video itself never passes through this server:
each game shows YouTube's own player (a small page of this server, /tv/p/<key>, holding YouTube's IFrame player) in a
browser window, and the page follows this room's clock (GET /tv/s/<key>, once a second). This module keeps the clock, the
queue and the search.

Rules (owner 2026-12-16): one video of each player in the queue (a second one takes the first one's place); whoever put
the video playing, or an admin, pauses / moves / skips it; the others skip with the votes of half the seated players. No
SotoCoins, no length limit. Nobody seated: the video waits where it was (KEEP s at most).

TV game -> lobby: cookie u64, op u8, arg i32, video id[12], length s u32, title[60] (UTF-8). op: 1 queue (id, length,
title: a search result's, or an id / link typed in the title with an empty id), 2 take mine out of the queue, 3 skip (a
vote; at once for whoever put it or an admin), 4 just send me the state, 5 pause (arg 1) / go on (arg 0), 6 move (arg:
seconds, + forward / - back), 7 I sat down, 8 I stood up, 9 search (the text in the title), 10 my volume (arg 0..100: only
this game's page hears it; the page is told with the room's clock).
TV_STATE lobby -> each game of the room with the map, text lines (tab-separated where a name or a title is):
  st <playing 0|1> <paused 0|1> <elapsed ms> <length ms> <seated> <votes> <need> <my flags> <my place> <queue length> <key> <mine>
       key: the room's TV; mine: this game's own word. Its page is /tv/p/<key>/<mine>
       my flags: 1 I voted, 2 I am an admin, 4 the video playing is mine, 8 I am seated
  now <video id>\t<who>\t<title>
  q <video id>\t<length s>\t<who>\t<title>             (the first ROWS of the queue)
  w <ip hex> ...                                        (who is seated)
  ms <n> <text>                                         (a message for this game, shown when n changes)
and, to the game that searched only, a packet of its own:
  sr <n> <the text>                                     (n: counts this game's searches)
  r <video id>\t<length s>\t<channel>\t<title>
Standard library only."""
import html
import json
import os
import re
import struct
import threading
import time
import urllib.parse
import urllib.request
import weakref

TV, TV_STATE = 64, 65
ROWS = 6
RESULTS = 8
PACKET_MOST = 1150              # bytes of one TV_STATE packet
STATE_EVERY = 5.0
QUEUE_EVERY = 2.0               # s between two videos asked for by one player
SEARCH_EVERY = 2.0              # s between two searches of one player
SEARCH_KEEP = 600.0             # s a search's results are kept
MOVE_MOST = 600                 # s one move may jump
KEEP = 1800.0                   # s a video waits, nobody seated
UNKNOWN_MOST = 4 * 3600.0       # s a video of unknown length may stay
END_SLACK = 1.5
TITLE_MOST = 60
NAME = 20
VIDEO_RE = re.compile(r"^[\w-]{11}$")
LINK_RE = re.compile(r"(?:youtu\.be/|[?&]v=|/shorts/|/embed/|/live/)([\w-]{11})(?![\w-])")
YT_HEADERS = {"User-Agent": "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0 Safari/537.36",
              "Accept-Language": "es-419,es;q=0.9,en;q=0.6", "Cookie": "SOCS=CAI; CONSENT=YES+1"}

KEYS = weakref.WeakValueDictionary()        # key -> Tv (the web page's requests)


def tidy(text, most=TITLE_MOST):
    return " ".join("".join(ch if ch.isprintable() and ch != "\t" else " " for ch in str(text)).split())[:most]


def video_id(text):
    """the video id in what a player typed (an id, or any YouTube link), or None"""
    t = str(text).strip()
    if VIDEO_RE.match(t):
        return t
    m = LINK_RE.search(t)
    return m.group(1) if m else None


def length_s(text):
    """"1:02:03" / "4:05" -> seconds (0: not a length: a live stream)"""
    try:
        n = 0
        for part in str(text).strip().split(":"):
            n = n * 60 + int(part)
        return n
    except ValueError:
        return 0


def parse_results(page, most=RESULTS):
    """the videos of a YouTube results page: [{"id", "s", "by", "title"}]"""
    m = re.search(r"ytInitialData\s*=\s*(\{.*?\});\s*</script>", page, re.S)
    if not m:
        return []
    try:
        doc = json.loads(m.group(1))
    except ValueError:
        return []
    out, seen = [], set()

    def text_of(node):
        if not isinstance(node, dict):
            return ""
        if "simpleText" in node:
            return str(node["simpleText"])
        return "".join(str(r.get("text", "")) for r in node.get("runs", []) if isinstance(r, dict))

    def walk(node):
        if len(out) >= most:
            return
        if isinstance(node, dict):
            v = node.get("videoRenderer")
            if isinstance(v, dict) and VIDEO_RE.match(str(v.get("videoId", ""))) and v["videoId"] not in seen:
                seen.add(v["videoId"])
                out.append({"id": v["videoId"], "s": length_s(text_of(v.get("lengthText"))),
                            "by": tidy(text_of(v.get("ownerText")) or text_of(v.get("longBylineText")), 30),
                            "title": tidy(text_of(v.get("title")))})
                return
            for x in node.values():
                walk(x)
        elif isinstance(node, list):
            for x in node:
                walk(x)

    walk(doc)
    return out


def fetch(url, timeout=8.0, most=4 << 20):
    req = urllib.request.Request(url, headers=YT_HEADERS)
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return r.read(most).decode("utf-8", "replace")


def search_youtube(text, get=fetch):
    """-> rows. A link or an id: that video (its title from YouTube's oEmbed; its length comes from the player)."""
    vid = video_id(text)
    if vid:
        title, by = "", ""
        try:
            doc = json.loads(get("https://www.youtube.com/oembed?format=json&url=" + urllib.parse.quote("https://www.youtube.com/watch?v=" + vid, safe="")))
            title, by = tidy(doc.get("title", "")), tidy(doc.get("author_name", ""), 30)
        except (OSError, ValueError):
            pass
        return [{"id": vid, "s": 0, "by": by, "title": title or "YouTube " + vid}]
    return parse_results(get("https://www.youtube.com/results?search_query=" + urllib.parse.quote_plus(text)))


class Searcher:
    """the searches, off the lobby's thread: ask() queues one, done() gives back what is ready [(who, n, text, rows)]"""

    def __init__(self, get=fetch, log=None):
        self.get, self.log = get, log
        self.lock = threading.Lock()
        self.todo, self.ready = [], []
        self.cache = {}                 # text -> (when, rows)
        self.asked_at = weakref.WeakKeyDictionary()
        self.count = weakref.WeakKeyDictionary()
        self.wake = threading.Event()
        self.thread = None

    def ask(self, who, text, now):
        """-> "" or why not"""
        text = tidy(text)
        if len(text) < 2:
            return "type at least 2 letters"
        if now - self.asked_at.get(who, -99.0) < SEARCH_EVERY:
            return "too fast"
        self.asked_at[who] = now
        n = self.count.get(who, 0) + 1
        self.count[who] = n
        with self.lock:
            hit = self.cache.get(text.lower())
            if hit is not None and now - hit[0] < SEARCH_KEEP:
                self.ready.append((who, n, text, hit[1]))
                return ""
            if len(self.todo) >= 20:
                return "too many searches at once: try again"
            self.todo.append((who, n, text))
        if self.thread is None or not self.thread.is_alive():
            self.thread = threading.Thread(target=self.run, name="tv-search", daemon=True)
            self.thread.start()
        self.wake.set()
        return ""

    def run(self):
        while True:
            with self.lock:
                job = self.todo.pop(0) if self.todo else None
            if job is None:
                self.wake.clear()
                if not self.wake.wait(60.0):
                    return
                continue
            who, n, text = job
            try:
                rows = search_youtube(text, self.get)
            except Exception as e:      # (YouTube not reached, a page of another shape: no results, said in the log)
                rows = []
                if self.log:
                    self.log("tv: the search \"%s\" failed: %s" % (text, e))
            with self.lock:
                if rows:
                    if len(self.cache) > 300:
                        self.cache.clear()
                    self.cache[text.lower()] = (time.monotonic(), rows)
                self.ready.append((who, n, text, rows))

    def done(self):
        with self.lock:
            out, self.ready = self.ready, []
        return out


def results_text(n, text, rows):
    out = ["sr %d %s" % (n, tidy(text))]
    for r in rows[:RESULTS]:
        out.append("r %s\t%d\t%s\t%s" % (r["id"], r["s"], tidy(r["by"], 30), tidy(r["title"])))
    body = "\n".join(out).encode("utf-8")
    while len(body) > PACKET_MOST and len(out) > 1:
        out.pop()
        body = "\n".join(out).encode("utf-8")
    return body


class Tv:
    """one room's TV"""

    def __init__(self):
        self.lock = threading.RLock()
        self.key = os.urandom(6).hex()
        KEYS[self.key] = self
        self.now = None           # {"vid", "s", "who" (Client or None), "name", "title", "start", "votes": set(), "errs": set(), "ended": bool}
        self.queue = []           # [{"vid", "s", "who", "name", "title"}]
        self.seated = set()
        self.paused = False       # a player paused it
        self.hold = None          # the clock stands since then (paused, or nobody seated)
        self.sent_at = 0.0
        self.dirty = True
        self.n = 0                # counts the changes (the page's "n")
        self.asked_at = {}
        self.msg = {}             # Client -> (n, text)
        self.vols = {}            # a game's own word (st's "mine") -> its volume 0..100

    # ---- helpers
    def tell(self, c, text):
        self.msg[c] = (self.msg.get(c, (0, ""))[0] + 1, text)
        self.dirty = True

    def changed(self):
        self.dirty = True
        self.n += 1

    def elapsed(self, now):
        if self.now is None:
            return 0.0
        return max(0.0, (self.hold if self.hold is not None else now) - self.now["start"])

    def clock(self, now):
        """the clock stands while paused or nobody is seated, and goes on from the same place"""
        stand = self.paused or not self.seated
        if stand and self.hold is None:
            self.hold = now
            self.changed()
        elif not stand and self.hold is not None:
            if self.now is not None:
                self.now["start"] += now - self.hold
            self.hold = None
            self.changed()

    def need(self):
        return max(1, (len(self.seated) + 1) // 2)

    def may(self, c, admin):
        return self.now is not None and (admin or self.now["who"] is c)

    # ---- what the players do
    def sit(self, c, now):
        with self.lock:
            if c not in self.seated:
                self.seated.add(c)
                self.changed()
            self.clock(now)

    def stand(self, c, now):
        with self.lock:
            if c in self.seated:
                self.seated.discard(c)
                if self.now is not None:
                    self.now["votes"].discard(c)
                self.changed()
            self.clock(now)

    def queue_video(self, c, name, vid, secs, title, now):
        """-> "" or why not"""
        with self.lock:
            if not vid:
                vid = video_id(title)           # (an id or a link typed in)
                title = ""
            if not vid or not VIDEO_RE.match(vid):
                return "that is not a YouTube video"
            if now - self.asked_at.get(c, -99.0) < QUEUE_EVERY:
                return "too fast"
            self.asked_at[c] = now
            row = {"vid": vid, "s": max(0, min(int(secs), 24 * 3600)), "who": c, "name": name, "title": tidy(title) or "YouTube " + vid}
            for i, r in enumerate(self.queue):
                if r["who"] is c:
                    self.queue[i] = row         # (one each: the new one takes the old one's place)
                    break
            else:
                self.queue.append(row)
            self.changed()
            if self.now is None:
                self.next(now)
            return ""

    def unqueue(self, c):
        with self.lock:
            n = len(self.queue)
            self.queue = [r for r in self.queue if r["who"] is not c]
            if len(self.queue) != n:
                self.changed()
            return len(self.queue) != n

    def drop_member(self, c, now):
        with self.lock:
            self.unqueue(c)
            self.stand(c, now)
            self.asked_at.pop(c, None)
            self.msg.pop(c, None)

    def vote(self, c, admin, now):
        """-> "skipped" / "voted" / "" """
        with self.lock:
            if self.now is None:
                return ""
            if self.may(c, admin):
                self.next(now)
                return "skipped"
            if c not in self.seated:
                return ""
            self.now["votes"].add(c)
            self.changed()
            if len(self.now["votes"] & self.seated) >= self.need():
                self.next(now)
                return "skipped"
            return "voted"

    def pause(self, c, admin, on, now):
        with self.lock:
            if not self.may(c, admin):
                if self.now is not None:
                    self.tell(c, "Only %s or an admin pauses this video" % (self.now["name"] or "whoever put it"))
                return False
            if self.paused != bool(on):
                self.paused = bool(on)
                self.changed()
                self.clock(now)
            return True

    def move(self, c, admin, secs, now):
        with self.lock:
            if not self.may(c, admin):
                if self.now is not None:
                    self.tell(c, "Only %s or an admin moves this video" % (self.now["name"] or "whoever put it"))
                return False
            secs = max(-MOVE_MOST, min(MOVE_MOST, int(secs)))
            at = self.elapsed(now) + secs
            if self.now["s"]:
                at = min(at, max(0.0, self.now["s"] - 1.0))
            at = max(0.0, at)
            self.now["start"] = (self.hold if self.hold is not None else now) - at
            self.changed()
            return True

    def next(self, now):
        with self.lock:
            row = self.queue.pop(0) if self.queue else None
            self.now = None if row is None else dict(row, start=now, votes=set(), errs=set(), ended=False)
            self.paused = False
            self.hold = None
            self.changed()
            self.clock(now)

    # ---- what the page says (the web server's threads)
    def set_vol(self, mine, vol):
        with self.lock:
            if len(self.vols) > 500:
                self.vols.clear()
            self.vols[mine] = max(0, min(100, int(vol)))

    def web_state(self, mine=""):
        with self.lock:
            now = time.monotonic()
            cur = self.now
            return {"v": cur["vid"] if cur else "", "t": round(self.elapsed(now), 2), "p": bool(self.hold is not None), "n": self.n,
                    "title": cur["title"] if cur else "", "who": cur["name"] if cur else "", "vol": self.vols.get(mine, -1)}

    def web_event(self, vid, what, value, who):
        """the page of one viewer: "d" the video's length (s), "end" it ended, "err" YouTube's error (101 / 150: it may not
        be shown outside YouTube; 100: gone); who: the page's own random id"""
        with self.lock:
            cur = self.now
            if cur is None or cur["vid"] != vid:
                return
            if what == "d" and not cur["s"] and 0 < value < 24 * 3600:
                cur["s"] = int(value)
                self.changed()
            elif what == "end":
                cur["ended"] = True
            elif what == "err":
                cur["errs"].add(str(who)[:16])
                cur["err"] = int(value)

    # ---- the lobby's sweep
    def tick(self, members, now):
        """members: the games that may be seated (in the room, not in a match). -> True when the state should go out now"""
        with self.lock:
            for c in list(self.seated):
                if c not in members:
                    self.stand(c, now)
            self.clock(now)
            cur = self.now
            if cur is not None:
                el = self.elapsed(now)
                if len(cur["errs"]) >= max(1, len(self.seated) // 2):
                    for c in self.seated:
                        self.tell(c, "YouTube does not let that video play here: skipped")
                    self.next(now)
                elif cur["s"] and el > cur["s"] + END_SLACK:
                    self.next(now)
                elif cur["ended"] and (not cur["s"] or el > cur["s"] - 5.0) and el > 5.0:
                    self.next(now)
                elif not cur["s"] and el > UNKNOWN_MOST:
                    self.next(now)
                elif self.hold is not None and not self.seated and now - self.hold > KEEP:
                    self.next(now)
            if self.dirty or now - self.sent_at > STATE_EVERY:
                self.dirty = False
                self.sent_at = now
                return True
            return False

    def state_for(self, c, admin, now, mine="-"):
        with self.lock:
            cur = self.now
            flags = (1 if cur is not None and c in cur["votes"] else 0) | (2 if admin else 0) \
                | (4 if cur is not None and cur["who"] is c else 0) | (8 if c in self.seated else 0)
            place = next((i + 1 for i, r in enumerate(self.queue) if r["who"] is c), 0)
            votes = len(cur["votes"] & self.seated) if cur is not None else 0
            out = ["st %d %d %d %d %d %d %d %d %d %d %s %s" % (
                1 if cur is not None else 0, 1 if self.paused else 0, int(self.elapsed(now) * 1000), (cur["s"] if cur else 0) * 1000,
                len(self.seated), votes, self.need(), flags, place, len(self.queue), self.key, mine or "-")]
            if cur is not None:
                out.append("now %s\t%s\t%s" % (cur["vid"], tidy(cur["name"], NAME), tidy(cur["title"])))
            seats = " ".join("%x" % ip for ip in sorted(getattr(x, "ip", 0) for x in self.seated))[:300]
            if seats:
                out.append("w " + seats)
            m = self.msg.get(c)
            if m is not None:
                out.append("ms %d %s" % (m[0], tidy(m[1], 100)))
            for r in self.queue[:ROWS]:
                out.append("q %s\t%d\t%s\t%s" % (r["vid"], r["s"], tidy(r["name"], NAME), tidy(r["title"])))
            body = "\n".join(out).encode("utf-8")
            while len(body) > PACKET_MOST and len(out) > 1:
                out.pop()
                body = "\n".join(out).encode("utf-8")
            return body


def unpack(p):
    """a TV packet's fields after the cookie (p: from the op): (op, arg, video id, length s, title)"""
    op, arg = struct.unpack_from(">Bi", p, 0)
    vid = p[5:17].split(b"\0")[0].decode("ascii", "replace")
    secs = struct.unpack_from(">I", p, 17)[0]
    title = p[21:81].split(b"\0")[0].decode("utf-8", "replace")
    return op, arg, vid, secs, title


# ---- the page: YouTube's own player, following the room's clock. Nothing of the game.
PAGE = r"""<!doctype html><html><head><meta charset="utf-8"><meta name="robots" content="noindex,nofollow">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>ClubTV</title>
<style>html,body{margin:0;height:100%;background:#000;overflow:hidden;font-family:Segoe UI,Arial,sans-serif}
#p{position:absolute;inset:0;width:100%;height:100%}
#m{position:absolute;inset:0;display:flex;align-items:center;justify-content:center;color:#cfd3e6;font-size:3.2vw;text-align:center;padding:4vw;pointer-events:none}
#u{position:absolute;left:50%;top:50%;transform:translate(-50%,-50%);display:none;font-size:2.6vw;padding:1.2vw 2.4vw;border:0;border-radius:1vw;background:#e33;color:#fff;cursor:pointer}
</style></head><body><div id="p"></div><div id="m"></div><button id="u"></button>
<script>
var ES = (navigator.language || "es").slice(0, 2) != "en";
var T = ES ? {wait: "Nadie ha puesto un video. Busca uno y ponlo en la cola.", gone: "Esta tele ya no está encendida.", tap: "Clic para oír el video", net: "Sin conexión con el club..."}
           : {wait: "Nobody put a video on yet. Search for one and queue it.", gone: "This TV is off now.", tap: "Click to hear the video", net: "No connection to the club..."};
var PP = location.pathname.split("/"), key = PP[3], mine = PP[4] || "", me = Math.random().toString(36).slice(2, 12);
var player = null, ready = false, cur = "", st = null, at = 0, vol = 80, toldD = "", toldE = "", muted = false, stuck = 0;
var M = document.getElementById("m"), U = document.getElementById("u");
document.title = "ClubTV " + key;      /* (the game finds its window by this title) */
function say(t) { M.textContent = t || ""; }
function ev(what, val) { if (cur) fetch("/tv/e/" + key + "/" + cur + "/" + what + "/" + Math.round(val) + "/" + me).catch(function () {}); }
window.tvVol = function (v) { vol = Math.max(0, Math.min(100, v)); if (ready) { player.setVolume(vol); if (vol > 0 && !muted) player.unMute(); } };
var tag = document.createElement("script"); tag.src = "https://www.youtube.com/iframe_api"; document.head.appendChild(tag);
window.onYouTubeIframeAPIReady = function () {
  player = new YT.Player("p", {width: "100%", height: "100%", playerVars: {autoplay: 1, controls: 0, disablekb: 1, fs: 0, rel: 0, playsinline: 1, iv_load_policy: 3, modestbranding: 1},
    events: {onReady: function () { ready = true; player.setVolume(vol); apply(); },
      onStateChange: function (e) {
        if (e.data == 0 && toldE != cur) { toldE = cur; ev("end", 1); }
        if (e.data == 1) { var d = player.getDuration(); if (d > 0 && toldD != cur) { toldD = cur; ev("d", d); }
          if (player.isMuted() && !muted) { player.unMute(); setTimeout(function () { if (player.isMuted()) { muted = true; U.textContent = T.tap; U.style.display = "block"; } }, 600); } }
      },
      onError: function (e) { ev("err", e.data); }}});
};
U.onclick = function () { muted = false; U.style.display = "none"; if (ready) { player.unMute(); player.setVolume(vol); } };
function apply() {
  if (!ready || !st) return;
  if (!st.v) { if (cur) { cur = ""; player.stopVideo(); } document.getElementById("p").style.visibility = "hidden"; say(T.wait); return; }
  say(""); document.getElementById("p").style.visibility = "visible";
  var want = st.t + (st.p ? 0 : (Date.now() - at) / 1000);
  if (st.v != cur) { cur = st.v; player.loadVideoById({videoId: cur, startSeconds: want}); return; }
  var s = player.getPlayerState();
  if (st.p) { if (s == 1 || s == 3) player.pauseVideo(); if (Math.abs(player.getCurrentTime() - want) > 1) player.seekTo(want, true); return; }
  if (s == 2 || s == 5 || s == -1) { player.playVideo(); stuck++; } else stuck = 0;
  if (stuck > 4 && !muted) { muted = true; player.mute(); player.playVideo(); U.textContent = T.tap; U.style.display = "block"; }   /* (a browser that starts no video with sound by itself) */
  if (s == 1 && Math.abs(player.getCurrentTime() - want) > 2) player.seekTo(want, true);
}
function poll() {
  fetch("/tv/s/" + key + (mine ? "/" + mine : ""), {cache: "no-store"}).then(function (r) { if (r.status == 404) { st = {v: ""}; apply(); say(T.gone); return null; } return r.json(); })
    .then(function (j) { if (j) { st = j; at = Date.now(); if (j.vol >= 0 && j.vol != vol) window.tvVol(j.vol); apply(); } }).catch(function () { say(T.net); });
}
setInterval(poll, 1000); poll();
</script></body></html>
"""


def web(path):
    """GET /tv/...: (code, body, content type), or None when the path is not the TV's.
    /tv/p/<key>[/<mine>] the page; /tv/s/<key>[/<mine>] the room's clock (and that game's volume); /tv/e/<key>/<video>/<what>/<value>/<page id> what a page saw"""
    a = path.split("/")
    if len(a) < 4 or a[1] != "tv":
        return None
    if a[2] == "p" and re.match(r"^[0-9a-f]{12}$", a[3]):
        return 200, PAGE.encode("utf-8"), "text/html; charset=utf-8"
    tv = KEYS.get(a[3])
    if tv is None:
        return 404, b'{"error":"no such TV"}', "application/json"
    if a[2] == "s":
        return 200, json.dumps(tv.web_state(a[4] if len(a) > 4 else "")).encode("utf-8"), "application/json"
    if a[2] == "e" and len(a) >= 8 and VIDEO_RE.match(a[4]) and a[5] in ("d", "end", "err") and a[6].lstrip("-").isdigit():
        tv.web_event(a[4], a[5], int(a[6]), html.escape(a[7]))
        return 200, b"{}", "application/json"
    return 404, b'{"error":"?"}', "application/json"
