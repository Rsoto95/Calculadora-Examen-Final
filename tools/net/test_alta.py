#!/usr/bin/env python3
"""Unit tests of alta.py: a trusted ladder id with the right proof gets a Gitea user and token (the same ones when it asks
again, also through an alias of the same account), a wrong proof, an unknown id (written as pending), a used or expired
nonce and a banned account get nothing; user names are cleaned and never collide.
    python -m unittest tools/net/test_alta.py        (standard library only)"""
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import alta as A  # noqa: E402
import ladder as LD  # noqa: E402


class FakeGitea:
    def __init__(self):
        self.users, self.tokens, self.fail = {}, 0, False

    def user_exists(self, name):
        return name in self.users

    def make_user(self, name, pw):
        if self.fail:
            raise RuntimeError('down')
        self.users[name] = pw

    def make_token(self, name, pw):
        assert self.users[name] == pw
        self.tokens += 1
        return 'tok%d' % self.tokens


ACC1, KEY1 = 'aa' * 16, bytes(range(32))
ALIAS1, KEYA = 'ab' * 16, bytes(range(1, 33))
ACC2, KEY2 = 'bb' * 16, bytes(range(2, 34))
BANNED, KEYB = 'cc' * 16, bytes(range(3, 35))


class AltaTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()
        self.t = [1000.0]
        conf = {'accounts': {ACC1: {'name': 'Soto 95!', 'banned': 0}, ACC2: {'name': 'Soto-95', 'banned': 0},
                             BANNED: {'name': 'Malo', 'banned': 1}},
                'ids': {ACC1: {'key': KEY1.hex(), 'account': ACC1}, ALIAS1: {'key': KEYA.hex(), 'account': ACC1},
                        ACC2: {'key': KEY2.hex(), 'account': ACC2}, BANNED: {'key': KEYB.hex(), 'account': BANNED}}}
        self.g = FakeGitea()
        self.cuentas = os.path.join(self.dir, 'cuentas.json')
        self.pend = os.path.join(self.dir, 'pendientes.json')
        self.a = A.Alta(conf, self.cuentas, self.pend, self.g, now=lambda: self.t[0])

    def ask(self, pid, key, nonce=None):
        n = nonce or self.a.new_nonce()
        return self.a.cuenta(pid, n, LD.join_proof(key, bytes.fromhex(n)).hex())

    def test_trusted_gets_user_and_same_again(self):
        st, b = self.ask(ACC1, KEY1)
        self.assertEqual(st, 200)
        self.assertEqual(b['usuario'], 'Soto-95')
        self.assertEqual(b['token'], 'tok1')
        st2, b2 = self.ask(ACC1, KEY1)
        self.assertEqual((st2, b2), (200, b))
        st3, b3 = self.ask(ALIAS1, KEYA)               # a reinstall of the same PC: the same account
        self.assertEqual((st3, b3), (200, b))
        self.assertEqual(self.g.tokens, 1)
        saved = A.load_json(self.cuentas, {})
        self.assertEqual(saved[ACC1]['usuario'], 'Soto-95')

    def test_names_do_not_collide(self):
        self.assertEqual(self.ask(ACC1, KEY1)[1]['usuario'], 'Soto-95')
        self.assertEqual(self.ask(ACC2, KEY2)[1]['usuario'], 'Soto-95-2')

    def test_existing_gitea_user_is_skipped(self):
        self.g.users['Soto-95'] = 'x'
        self.assertEqual(self.ask(ACC1, KEY1)[1]['usuario'], 'Soto-95-2')

    def test_wrong_proof(self):
        st, b = self.ask(ACC1, KEY2)
        self.assertEqual(st, 403)
        self.assertNotIn('token', b)

    def test_unknown_id_is_pending(self):
        st, b = self.ask('dd' * 16, KEY1)
        self.assertEqual(st, 403)
        self.assertEqual(b['code'], 'unknown_id')                # (2026-12-12) why, the steps and the code the owner needs
        self.assertIn('QUE HACER', b['error'])
        self.assertIn('dddddddd', b['error'])
        b['error'].encode('ascii')
        self.assertIn('dd' * 16, A.load_json(self.pend, {}))
        self.assertEqual(self.g.users, {})

    def test_banned(self):
        self.assertEqual(self.ask(BANNED, KEYB)[0], 403)

    def test_nonce_single_use_and_expiry(self):
        n = self.a.new_nonce()
        self.assertEqual(self.ask(ACC1, KEY1, n)[0], 200)
        self.assertEqual(self.ask(ACC1, KEY1, n)[0], 403)
        n2 = self.a.new_nonce()
        self.t[0] += A.NONCE_TTL + 1
        self.assertEqual(self.ask(ACC2, KEY2, n2)[0], 403)

    def test_bad_input(self):
        self.assertEqual(self.a.cuenta('zz', 'zz', 'zz')[0], 400)
        self.assertEqual(self.a.cuenta('aa', self.a.new_nonce(), '00' * 32)[0], 400)

    def test_gitea_down_saves_nothing(self):
        self.g.fail = True
        self.assertEqual(self.ask(ACC1, KEY1)[0], 502)
        self.g.fail = False
        self.assertEqual(self.ask(ACC1, KEY1)[0], 200)

    def test_rate_limit(self):
        for _ in range(A.RATE_MAX):
            self.assertFalse(self.a.limited('1.2.3.4'))
        self.assertTrue(self.a.limited('1.2.3.4'))
        self.assertFalse(self.a.limited('5.6.7.8'))
        self.t[0] += A.RATE_WINDOW + 1
        self.assertFalse(self.a.limited('1.2.3.4'))

    def test_user_name_cleaning(self):
        self.assertEqual(A.user_name('ñ', set()), 'jugador')
        self.assertEqual(A.user_name('admin', set()), 'admin-2')
        self.assertEqual(A.user_name('x', set()), 'jugador-x')


if __name__ == '__main__':
    unittest.main()
