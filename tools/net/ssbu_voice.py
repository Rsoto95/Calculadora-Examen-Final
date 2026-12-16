#!/usr/bin/env python3
"""ssbu_voice.py: the club's voice chat (2026-12-16, owner: "ponerle voice chat": the rooms by nearness, a fight's
watchers among themselves, whoever fights hears nobody). Lobby 3.13, runtime/voice.c.

A process and a UDP port of its own beside the lobby (ssbu_lobby.py --voice-port): the lobby's one thread carries the
fights' messages, voice never waits in front of them. It decodes nothing: a game's Opus frames go on, as they came, to
the games that hear it. Who hears whom is the lobby's word: five times a second it sends this process (127.0.0.1 only)
the table of the games with voice: where each one is.

  kind 1, a room's map: the games of the same room (the same key) no farther than the radius hear it; a game hears at
          most MOST voices at once, the nearest ones.
  kind 2, a fight's watchers (the key is the fight's group): all of them hear each other.
  kind 0 (a fight being played, no map open, no voice): nothing sent on, nothing received.

Wire (UDP, big-endian; every packet starts 'S' 'U' 1 <type>):
  70 VOICE_UP    game:  cookie u64, seq u16, flags u8, Opus frame (0..MAX_FRAME bytes; none: "I am here", once a second,
                        so this process knows the game's address and its router keeps the way open)
  71 VOICE_DOWN  here:  the speaker's virtual ip u32, seq u16, flags u8, the frame      (ip 0, no frame: the answer to
                        an "I am here": the game knows voice reaches the server)
  72 VOICE_TABLE lobby (127.0.0.1): radius u16, n u16, n x {cookie u64, ip u32, part u32, kind u8, key u64, x u16, y u16,
                        flags u8 (1 = may not speak, 2 = does not listen)}        -> the same type back, empty: alive

A game is known by its lobby cookie (the 64-bit secret of its WELCOME), as on the lobby's own port. Nothing is kept.

Run:  python3 ssbu_voice.py [--port 39501]      (deploy_lobby.sh installs it as the service ssbu-voice)
"""
import argparse
import asyncio
import logging
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ratelimit import Bucket  # noqa: E402

T_UP, T_DOWN, T_TABLE = 70, 71, 72
HDR = b'SU\x01'
ENTRY = struct.Struct('>QIIBQHHB')
MAX_FRAME = 200          # bytes of one Opus frame (40 ms at 20 kbit/s is ~100)
MOST = 6                 # voices one game hears at once on a map: the nearest
TALK_S = 0.6             # a game that sent a frame this recently is speaking
TABLE_OLD_S = 3.0        # no table from the lobby for this long: nothing is sent on
ADDR_OLD_S = 10.0        # a game not heard from for this long is not sent to
ROUTE_S = 0.2            # a speaker's list of listeners is worked out again this often
PER_S, BURST = 30, 60    # datagrams a second from one game (it sends 25 while speaking)
NO_SPEAK, NO_LISTEN = 1, 2

log = logging.getLogger('voice')


class Router:
    """who hears whom (no sockets: tools/net/test_voice.py)"""

    def __init__(self, most=MOST):
        self.most = most
        self.radius = 160
        self.who = {}            # cookie -> (ip, part, kind, key, x, y, flags)
        self.chan = {}           # (part, kind, key) -> [cookie]
        self.table_at = -1e9
        self.gen = 0
        self.addr = {}           # cookie -> (address, last time)
        self.talk = {}           # cookie -> last frame's time
        self.routes = {}         # cookie -> (generation, time, [address])

    def table(self, entries, radius, now):
        """the lobby's table: [(cookie, ip, part, kind, key, x, y, flags)]"""
        self.who, self.chan = {}, {}
        for cookie, ip, part, kind, key, x, y, flags in entries:
            self.who[cookie] = (ip, part, kind, key, x, y, flags)
            if kind:
                self.chan.setdefault((part, kind, key), []).append(cookie)
        self.radius, self.table_at = radius, now
        self.gen += 1
        for gone in [c for c in self.addr if c not in self.who and now - self.addr[c][1] > ADDR_OLD_S]:
            del self.addr[gone]
        for gone in [c for c in self.talk if now - self.talk[c] > 5]:
            del self.talk[gone]
        for gone in [c for c in self.routes if c not in self.who]:
            del self.routes[gone]

    def here(self, cookie, addr, now):
        """a datagram of that game came from addr: True when the game is in the table"""
        if cookie not in self.who:
            return False
        self.addr[cookie] = (addr, now)
        return True

    def near(self, a, b):
        dx, dy = a[4] - b[4], a[5] - b[5]
        return dx * dx + dy * dy

    def listeners(self, cookie, now):
        """the cookies of the games that hear a frame of that game now"""
        me = self.who.get(cookie)
        if me is None or now - self.table_at > TABLE_OLD_S or not me[2] or me[6] & NO_SPEAK:
            return []
        same = [c for c in self.chan.get((me[1], me[2], me[3]), ()) if c != cookie and not self.who[c][6] & NO_LISTEN]
        if me[2] != 1:
            return same
        r2 = self.radius * self.radius
        out = []
        talking = [c for c in self.chan.get((me[1], 1, me[3]), ()) if c != cookie and now - self.talk.get(c, -1e9) <= TALK_S
                   and not self.who[c][6] & NO_SPEAK]
        for c in same:
            him = self.who[c]
            d = self.near(me, him)
            if d > r2:
                continue
            if len(talking) >= self.most:               # (more voices around that game than it hears: the nearest ones)
                nearer = sum(1 for t in talking if t != c and self.near(self.who[t], him) < d)
                if nearer >= self.most:
                    continue
            out.append(c)
        return out

    def route(self, cookie, now):
        """a frame of that game: the addresses it goes to"""
        self.talk[cookie] = now
        r = self.routes.get(cookie)
        if r is None or r[0] != self.gen or now - r[1] > ROUTE_S:
            to = [self.addr[c][0] for c in self.listeners(cookie, now) if c in self.addr and now - self.addr[c][1] <= ADDR_OLD_S]
            r = self.routes[cookie] = (self.gen, now, to)
        return r[2]


def unpack_table(body):
    """VOICE_TABLE's body -> (radius, entries), or None"""
    if len(body) < 4:
        return None
    radius, n = struct.unpack_from('>HH', body, 0)
    if len(body) < 4 + n * ENTRY.size:
        return None
    return radius, [ENTRY.unpack_from(body, 4 + i * ENTRY.size) for i in range(n)]


def pack_table(radius, entries):
    return struct.pack('>HH', radius, len(entries)) + b''.join(ENTRY.pack(*e) for e in entries)


class Voice(asyncio.DatagramProtocol):
    def __init__(self):
        self.router = Router()
        self.limit = Bucket(PER_S, BURST, max_keys=5000)
        self.stats = dict(frames=0, sent=0, bytes_out=0, dropped=0, unknown=0, here=0)
        self.speakers = set()
        self.transport = None

    def connection_made(self, transport):
        self.transport = transport

    def datagram_received(self, data, addr):
        if len(data) < 4 or data[0:3] != HDR:
            return
        now = time.monotonic()
        t = data[3]
        if t == T_TABLE:
            if addr[0] != '127.0.0.1':
                return
            got = unpack_table(data[4:])
            if got is not None:
                self.router.table(got[1], got[0], now)
                self.transport.sendto(HDR + bytes((T_TABLE,)), addr)
            return
        if t != T_UP or len(data) < 15 or len(data) > 15 + MAX_FRAME:
            return
        cookie, seq, flags = struct.unpack_from('>QHB', data, 4)
        if not self.router.here(cookie, addr, now):
            self.stats['unknown'] += 1
            return
        if not self.limit.allow(cookie):
            self.stats['dropped'] += 1
            return
        if len(data) == 15:
            self.stats['here'] += 1
            self.transport.sendto(HDR + bytes((T_DOWN,)) + struct.pack('>IHB', 0, seq, 0), addr)
            return
        self.stats['frames'] += 1
        self.speakers.add(cookie)
        out = HDR + bytes((T_DOWN,)) + struct.pack('>IHB', self.router.who[cookie][0], seq, flags) + data[15:]
        for to in self.router.route(cookie, now):
            self.transport.sendto(out, to)
            self.stats['sent'] += 1
            self.stats['bytes_out'] += len(out) + 28    # (+ the IP and UDP headers)


async def main(bind, port):
    loop = asyncio.get_running_loop()
    transport, voice = await loop.create_datagram_endpoint(Voice, local_addr=(bind, port))
    log.info('voice on UDP %s:%d', bind, port)
    total = 0
    try:
        while True:
            await asyncio.sleep(60)
            s = voice.stats
            total += s['bytes_out']
            if s['frames'] or s['here']:
                log.info('last minute: %d game(s) with voice, %d spoke, %d frames in, %d sent on (%.1f MB out, %.1f MB since the start), '
                         '%d over the limit, %d from games not in the table', len(voice.router.who), len(voice.speakers), s['frames'],
                         s['sent'], s['bytes_out'] / 1e6, total / 1e6, s['dropped'], s['unknown'])
            voice.stats = dict.fromkeys(s, 0)
            voice.speakers = set()
    finally:
        transport.close()


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--port', type=int, default=39501)
    ap.add_argument('--bind', default='0.0.0.0')
    a = ap.parse_args()
    logging.basicConfig(level=logging.INFO, format='%(asctime)s %(message)s')
    asyncio.run(main(a.bind, a.port))
