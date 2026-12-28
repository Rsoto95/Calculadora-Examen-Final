#!/usr/bin/env python3
"""Unit tests of the club's invitations (2026-12-10): who may invite (shop.py invite_progress), the link's limits, the code
(club_code, checked by alta.py), the guest's account linked at its first JOIN (ladder.identify) and the reward for both.
    python -m unittest tools/net/test_club.py        (standard library only)"""
import os
import sys
import tempfile
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import alta as AL  # noqa: E402
import ladder as LD  # noqa: E402
import shop as S  # noqa: E402

SECRET = b"s" * 32
T0 = 1797829200.0


class Clock:
    def __init__(self, t=T0):
        self.t = t

    def __call__(self):
        return self.t


class ClubTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.clock = Clock()
        self.ld = LD.Ladder(os.path.join(self.tmp, "ladder.db"), open_signup=True, now=self.clock)
        self.shop = S.Shop(self.ld.db, None, now=self.clock)
        self.seed = 1
        self.a = self.account(b"A" * 16, "Ana", 1)

    def account(self, pid, name, n, invite=None):
        acc, why = self.ld.identify(pid, name, key=bytes([n]) * 32, machine=bytes([n]) * 16, ip="10.0.%d.5" % n, invite=invite)
        self.assertIsNotNone(acc, why)
        return acc

    def games(self, acc, n, at=None):
        for _ in range(n):
            self.seed += 1
            self.ld.db.execute("INSERT INTO games (seed, at, state, p1, p2, winner) VALUES (?, ?, 'ok', ?, ?, 0)",
                               (self.seed, self.clock() if at is None else at, acc, b"Z" * 16))
        self.ld.db.commit()

    def member(self, acc):
        """a member who may invite: 10 games, the first 8 days ago, 5 days of the last 7, an elo"""
        self.games(acc, 6, self.clock() - 8 * S.DAY)
        for d in range(5):
            self.games(acc, 1, self.clock() - d * S.DAY - 3600)
        self.ld.db.execute("UPDATE players SET rank = 5 WHERE id = ?", (acc,))
        self.ld.db.commit()

    def test_who_may_invite(self):
        why = self.shop.invite_progress(self.a)[0]
        self.assertIn("10 partidas", why)
        self.games(self.a, 10)
        self.assertIn("clasificacion", self.shop.invite_progress(self.a)[0])
        self.ld.db.execute("UPDATE players SET rank = 5 WHERE id = ?", (self.a,))
        self.assertIn("faltan", self.shop.invite_progress(self.a)[0])          # (all played today: not a week yet)
        self.games(self.a, 1, self.clock() - 8 * S.DAY)
        self.assertIn("dias distintos", self.shop.invite_progress(self.a)[0])  # (one day of the last 7)
        for d in range(1, 5):
            self.games(self.a, 1, self.clock() - d * S.DAY)
        self.assertIsNone(self.shop.invite_progress(self.a)[0])

    def test_once_able_always_able(self):
        """(2026-12-27) the week of 5 days is asked once: weeks without playing do not take the invitations away"""
        self.member(self.a)
        self.clock.t += 60 * S.DAY
        why, _, _, days = self.shop.invite_progress(self.a)                      # (no link made yet: its games say it)
        self.assertIsNone(why)
        self.assertEqual(days, S.INV_ACTIVE_DAYS)
        self.assertIsNone(self.shop.invite_issue(self.a, SECRET)[1])
        self.ld.db.execute("DELETE FROM games")
        self.games(self.a, 10, T0)
        self.assertIsNone(self.shop.invite_progress(self.a)[0])                  # (a link made before is enough)
        self.ld.db.execute("UPDATE players SET banned = 1 WHERE id = ?", (self.a,))
        self.assertIn("cuenta ranked", self.shop.invite_progress(self.a)[0])     # (a banned one never)

    def test_spread_days_are_not_a_week(self):
        for d in range(0, 50, 5):
            self.games(self.a, 1, self.clock() - d * S.DAY)
        self.ld.db.execute("UPDATE players SET rank = 5 WHERE id = ?", (self.a,))
        self.assertIn("dias distintos", self.shop.invite_progress(self.a)[0])

    def test_paid_and_expired_links_do_not_count(self):
        self.member(self.a)
        with mock.patch.object(S, "INV_DAILY", 2), mock.patch.object(S, "INV_OPEN_MAX", 2):
            code, _ = self.shop.invite_issue(self.a, SECRET)
            self.assertIsNone(self.shop.invite_issue(self.a, SECRET)[1])
            self.assertIsNotNone(self.shop.invite_issue(self.a, SECRET)[1])      # (two waiting: full)
            g = self.account(b"G" * 16, "Gus", 7, invite=code)
            self.assertIn("Hoy ya creaste", self.shop.invite_issue(self.a, SECRET)[1])
            self.games(g, 10)
            self.shop.invite_rewards()
            self.assertIsNone(self.shop.invite_issue(self.a, SECRET)[1])         # (paid: its place is free the same day)
            self.assertIn("sin usar", self.shop.invite_issue(self.a, SECRET)[1])
            self.clock.t += (S.INV_TTL_DAYS + 1) * S.DAY
            self.assertIsNone(self.shop.invite_issue(self.a, SECRET)[1])         # (expired: they do not count)

    def test_streamers(self):
        self.assertEqual(self.shop.streamer_lines(self.a), [])                  # (no shop folder: nobody)
        d = tempfile.mkdtemp()
        sh = S.Shop(self.ld.db, d, now=self.clock)
        self.assertEqual(sh.streamer_lines(self.a), [])
        with open(os.path.join(d, "streamers.txt"), "w", encoding="utf-8") as f:
            f.write("# who may stream\n  ANA \nOtro\n")
        self.assertEqual(sh.streamer_lines(self.a), ["cap 1"])                   # (case and spaces do not matter)

    def test_link_limits_and_code(self):
        with mock.patch.object(S, "INV_DAILY", 3), mock.patch.object(S, "INV_OPEN_MAX", 5):      # (the rule, with small numbers)
            self.link_limits_and_code()

    def link_limits_and_code(self):
        self.assertIsNotNone(self.shop.invite_issue(self.a, SECRET)[1])          # (not a member yet)
        self.member(self.a)
        self.assertIn("no estan activas", self.shop.invite_issue(self.a, None)[1])
        code, why = self.shop.invite_issue(self.a, SECRET)
        self.assertIsNone(why)
        self.assertLessEqual(len(code), 40)                                      # (the game's ladder_invite)
        for _ in range(S.INV_DAILY - 1):
            self.assertIsNone(self.shop.invite_issue(self.a, SECRET)[1])
        self.assertIn("Hoy ya creaste", self.shop.invite_issue(self.a, SECRET)[1])      # (INV_DAILY a day)
        for _ in range(S.INV_OPEN_MAX - S.INV_DAILY):
            self.clock.t += S.DAY + 1
            self.games(self.a, 1)                                                # (still playing every day)
            self.assertIsNone(self.shop.invite_issue(self.a, SECRET)[1])
        self.assertIn("sin usar", self.shop.invite_issue(self.a, SECRET)[1])     # (INV_OPEN_MAX open at most)
        # alta.py checks the code with the same secret and the inviter's name
        exp = AL.club_check(SECRET, code, "Ana")
        self.assertEqual(exp, int(T0 + S.INV_TTL_DAYS * S.DAY))
        self.assertIsNone(AL.club_check(SECRET, code, "Beto"))
        self.assertIsNone(AL.club_check(b"x" * 32, code, "Ana"))
        self.assertIsNone(AL.club_check(SECRET, code[:-1] + chr(ord(code[-1]) ^ 1), "Ana"))     # (the spare bit: one spelling)
        self.assertIsNone(AL.club_check(SECRET, code[:9] + ("A" if code[9] != "A" else "B") + code[10:], "Ana"))
        lines = self.shop.invite_lines(self.a)
        self.assertTrue(lines[0].startswith("ivp 1 "))
        self.assertEqual(sum(1 for l in lines if l.startswith("ivl 0 ")), S.INV_OPEN_MAX)
        self.assertIn("unirse/" + code + "?de=Ana", "\n".join(lines))

    def test_guest_joins_and_both_get_coins(self):
        self.member(self.a)
        code, _ = self.shop.invite_issue(self.a, SECRET)
        g = self.account(b"G" * 16, "Gus", 7, invite=code)
        row = self.ld.db.execute("SELECT account FROM club_invites WHERE code = ?", (code,)).fetchone()
        self.assertEqual(bytes(row[0]), g)
        lines = self.shop.invite_lines(self.a)
        self.assertIn("ivt 1 0|Gus", lines)
        self.assertNotIn("ivt 1 0|Gus", self.shop.invite_lines(self.a))          # (told once)
        self.games(g, 9)
        self.assertEqual(self.shop.invite_rewards(), [])
        self.games(g, 1)
        self.assertEqual(len(self.shop.invite_rewards()), 1)
        self.assertEqual(self.shop.balance(self.a), S.INV_REWARD)
        self.assertEqual(self.shop.balance(g), S.INV_WELCOME)
        self.assertEqual(self.shop.invite_rewards(), [])                         # (once)
        self.assertIn("ivt 2 %d|Gus" % S.INV_REWARD, self.shop.invite_lines(self.a))
        self.assertIn("ivw %d|Ana" % S.INV_WELCOME, self.shop.invite_lines(g))

    def test_same_home_no_reward_and_bad_codes(self):
        self.member(self.a)
        code, _ = self.shop.invite_issue(self.a, SECRET)
        g, _ = self.ld.identify(b"H" * 16, "Hugo", key=b"h" * 32, machine=b"h" * 16, ip="10.0.1.5", invite=code)   # (Ana's home)
        self.games(g, 10)
        self.shop.invite_rewards()
        self.assertEqual(self.shop.balance(self.a), 0)
        self.assertTrue(self.shop.invite_lines(self.a)[1].startswith("ivl 4 "))
        # a used, unknown or very old club code: the guest still gets an account, not linked to anyone
        x = self.account(b"X" * 16, "Xavi", 9, invite=code)
        y = self.account(b"Y" * 16, "Yuri", 10, invite="Q" * 29)
        self.assertEqual(self.ld.db.execute("SELECT COUNT(*) FROM club_invites WHERE account IN (?, ?)", (x, y)).fetchone()[0], 0)
        # a closed ladder: a valid club link still brings the guest in
        closed = LD.Ladder(os.path.join(self.tmp, "closed.db"), open_signup=False, now=self.clock)
        self.assertEqual(closed.identify(b"K" * 16, "Kim", key=b"k" * 32)[1], "not invited")


class FakeGitea:
    def __init__(self):
        self.users = {}

    def user_exists(self, name):
        return name in self.users

    def make_user(self, name, pw):
        self.users[name] = pw

    def call(self, method, path, body=None, auth=None):
        if path == '/api/v1/user' and auth == 'Basic good':
            return 200, {'login': next(iter(self.users))}
        return 401, None


class AltaJoinTest(unittest.TestCase):
    """alta.py's side: the invitation page, the guest's user once, the download key, the code given back to the guest's game"""
    def setUp(self):
        self.dir = tempfile.mkdtemp()
        self.t = [T0]
        self.g = FakeGitea()
        self.a = AL.Alta({'accounts': {}, 'ids': {}}, os.path.join(self.dir, 'cuentas.json'), os.path.join(self.dir, 'p.json'),
                         self.g, now=lambda: self.t[0], club_secret=SECRET)
        self.code = S.club_code(SECRET, "Ana", T0 + 7 * S.DAY)

    def test_join_once(self):
        self.assertEqual(self.a.invitation(self.code, "Ana")[0], 'ok')
        self.assertEqual(self.a.invitation(self.code, "Beto")[0], 'bad')       # (the name is signed too)
        st, got = self.a.join(self.code, "Ana")
        self.assertEqual(st, 'ok')
        self.assertTrue(got['usuario'].startswith('invitado-'))
        self.assertEqual(self.g.users[got['usuario']], got['password'])
        self.assertEqual(self.a.invitation(self.code, "Ana")[0], 'again')     # (lost before installing: the same user again)
        st2, got2 = self.a.join(self.code, "Ana")
        self.assertEqual((st2, got2['usuario']), ('ok', got['usuario']))
        self.assertNotEqual(got2['password'], got['password'])
        self.assertEqual(self.g.users[got['usuario']], got2['password'])       # (the old password stops working)
        got = got2
        self.assertEqual(len(self.g.users), 1)
        self.assertFalse(self.a.download_ok(self.code, 'x' + got['k']))
        self.assertTrue(self.a.download_ok(self.code, got['k']))
        self.a.download_done(self.code)
        self.assertFalse(self.a.download_ok(self.code, got['k']))               # (one download: the button is not passed around)
        self.assertEqual(self.a.my_invitation('Basic good'), self.code)
        self.assertEqual(self.a.join(self.code, "Ana")[0], 'used')             # (installed: the link is closed for good)
        self.assertIsNone(self.a.my_invitation('Basic bad'))
        self.assertIsNone(self.a.my_invitation('token ' + 'ab' * 20))
        again = AL.Alta({'accounts': {}, 'ids': {}}, os.path.join(self.dir, 'cuentas.json'), os.path.join(self.dir, 'p.json'),
                        self.g, now=lambda: self.t[0], club_secret=SECRET)
        self.assertEqual(again.invitation(self.code, "Ana")[0], 'used')         # (kept on disk)

    def test_expired_and_off(self):
        self.t[0] = T0 + 8 * S.DAY
        self.assertEqual(self.a.join(self.code, "Ana")[0], 'expired')
        off = AL.Alta({'accounts': {}, 'ids': {}}, os.path.join(self.dir, 'c2.json'), os.path.join(self.dir, 'p.json'), self.g)
        self.assertEqual(off.invitation(self.code, "Ana")[0], 'bad')
        self.assertIn(b'Fight Club', AL.page_invite("Ana", self.code, 'ok'))
        self.assertIn(b'&lt;b&gt;', AL.page_invite("<b>", self.code, 'ok'))  # (the name is escaped)


if __name__ == "__main__":
    unittest.main()
