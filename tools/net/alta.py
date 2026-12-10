#!/usr/bin/env python3
"""Alta: a game that already has a ladder identity gets its own account on the project's Git server (Gitea).

    python alta.py --confianza confianza.json --cuentas cuentas.json --gitea http://127.0.0.1:3300 --admin-token-file admin.secret
                   [--repo Rsoto95/latam-smash-club] [--port 3310]

(2026-12-10, owner: the code moved from GitHub to a private Gitea on the owner's mini PC; "los que ya tienen el juego
instalado son safe", "todas las cuentas que hoy existen son safe") Every game has a ladder identity in its graphics.ini
(ladder_id, 16 random bytes, and ladder_key, 32 random bytes; tools/net/ladder.py). confianza.json is a copy of the ladder's
accounts taken when the code moved: {"accounts": {account hex: {"name", "banned"}}, "ids": {id hex: {"key", "account"}}}
(an account's own id and its aliases). A game proves it holds the key of one of those ids, exactly as it does with the
lobby: HMAC-SHA256(key, nonce) (ladder.join_proof), with a nonce this service gave it. The account then gets a Gitea user
(its ladder name, a random password, read access to the repository) and a read-only token; the game keeps the three in
config\\acceso.json (scripts/acceso.py) and updates with the token. The same account asking again gets the same
credentials (cuentas.json). An id that is not in the copy gets nothing: it is written to pendientes.json for the owner.

Endpoints (any path prefix: the HTTPS front may keep /alta or strip it):
    GET  .../nonce                  {"nonce": 32 hex}           single use, 5 minutes
    POST .../cuenta   {"id", "nonce", "proof"} (hex)  ->  200 {"usuario", "password", "token"} | 403 {"error"}

Standard library only. Secrets (keys, passwords, tokens) are never printed.
"""
import argparse
import base64
import hashlib
import hmac
import json
import os
import re
import secrets
import sys
import threading
import time
import urllib.error
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

NONCE_TTL = 300
NONCE_MAX = 20000
RATE_WINDOW, RATE_MAX = 600, 40          # per address: at most 40 requests in 10 minutes
ID_LEN, KEY_LEN = 16, 32
NAME_OK = re.compile(r'[^A-Za-z0-9_.-]+')
RESERVED = {'admin', 'api', 'assets', 'attachments', 'avatars', 'explore', 'help', 'install', 'issues', 'login', 'notifications',
            'org', 'pulls', 'repo', 'user', 'raw', 'releases', 'swagger', 'rsoto95', 'ghost', 'gitea-actions', 'prueba'}


def say(msg):
    print(time.strftime('%Y-%m-%d %H:%M:%S ') + msg, flush=True)


def proof_of(key, nonce):
    """ladder.join_proof: HMAC-SHA256(key, nonce)"""
    return hmac.new(key, nonce, hashlib.sha256).digest()


def user_name(ladder_name, taken):
    """a Gitea user name from a ladder name: letters, digits, _ . - only, 2..30 long, not reserved, not taken"""
    base = NAME_OK.sub('-', ladder_name or '').strip('-._')[:30] or 'jugador'
    if len(base) < 2:
        base = 'jugador-' + base
    n, cand = 1, base
    while cand.lower() in taken or cand.lower() in RESERVED:
        n += 1
        cand = '%s-%d' % (base[:27], n)
    return cand


def load_json(path, default):
    try:
        with open(path, encoding='utf-8') as f:
            return json.load(f)
    except (OSError, ValueError):
        return default


def save_json(path, data):
    tmp = path + '.tmp'
    fd = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, 'w', encoding='utf-8') as f:
        json.dump(data, f, indent=1, sort_keys=True)
    os.replace(tmp, path)


class Gitea:
    """the few admin calls alta needs"""

    def __init__(self, base, admin_token, repo):
        self.base, self.tok, self.repo = base.rstrip('/'), admin_token, repo

    def call(self, method, path, body=None, auth=None):
        h = {'Content-Type': 'application/json', 'Accept': 'application/json'}
        h['Authorization'] = auth or ('token ' + self.tok)
        data = json.dumps(body).encode() if body is not None else None
        req = urllib.request.Request(self.base + path, data=data, headers=h, method=method)
        try:
            with urllib.request.urlopen(req, timeout=30) as r:
                raw = r.read()
                return r.status, (json.loads(raw) if raw else None)
        except urllib.error.HTTPError as e:
            return e.code, None

    def user_exists(self, name):
        return self.call('GET', '/api/v1/users/%s' % name)[0] == 200

    def make_user(self, name, password):
        st, _ = self.call('POST', '/api/v1/admin/users', {
            'username': name, 'email': '%s@noreply.local' % name.lower(), 'password': password,
            'must_change_password': False, 'send_notify': False, 'visibility': 'private'})
        if st not in (201, 422):            # 422: it exists (a run cut short): the password is set again below
            raise RuntimeError('create user: HTTP %d' % st)
        if st == 422:
            st, _ = self.call('PATCH', '/api/v1/admin/users/%s' % name, {'login_name': name, 'source_id': 0, 'password': password,
                                                                         'must_change_password': False})
            if st != 200:
                raise RuntimeError('reset user: HTTP %d' % st)
        st, _ = self.call('PUT', '/api/v1/repos/%s/collaborators/%s' % (self.repo, name), {'permission': 'read'})
        if st != 204:
            raise RuntimeError('collaborator: HTTP %d' % st)

    def make_token(self, name, password):
        basic = 'Basic ' + base64.b64encode(('%s:%s' % (name, password)).encode()).decode()
        st, js = self.call('POST', '/api/v1/users/%s/tokens' % name,
                           {'name': 'juego-%d' % int(time.time() * 1000), 'scopes': ['read:repository']}, auth=basic)
        if st != 201 or not js or not js.get('sha1'):
            raise RuntimeError('token: HTTP %d' % st)
        return js['sha1']


class Alta:
    def __init__(self, confianza, cuentas_path, pendientes_path, gitea, now=time.time):
        self.conf = confianza
        self.cuentas_path, self.pendientes_path = cuentas_path, pendientes_path
        self.cuentas = load_json(cuentas_path, {})
        self.gitea, self.now = gitea, now
        self.lock = threading.Lock()
        self.nonces = {}
        self.hits = {}

    def limited(self, addr):
        t = self.now()
        with self.lock:
            q = [x for x in self.hits.get(addr, []) if t - x < RATE_WINDOW]
            q.append(t)
            self.hits[addr] = q
            if len(self.hits) > 5000:
                self.hits = {a: v for a, v in self.hits.items() if v and t - v[-1] < RATE_WINDOW}
            return len(q) > RATE_MAX

    def new_nonce(self):
        t = self.now()
        n = secrets.token_bytes(16)
        with self.lock:
            if len(self.nonces) >= NONCE_MAX:
                self.nonces = {k: v for k, v in self.nonces.items() if v > t}
            self.nonces[n] = t + NONCE_TTL
        return n.hex()

    def take_nonce(self, n):
        with self.lock:
            exp = self.nonces.pop(n, None)
        return exp is not None and exp > self.now()

    def pending(self, pid_hex, addr, why):
        with self.lock:
            p = load_json(self.pendientes_path, {})
            e = p.setdefault(pid_hex, {'primera': time.strftime('%Y-%m-%d %H:%M:%S'), 'veces': 0})
            e.update(ultima=time.strftime('%Y-%m-%d %H:%M:%S'), por=why, desde=addr)
            e['veces'] += 1
            save_json(self.pendientes_path, p)

    def cuenta(self, pid_hex, nonce_hex, proof_hex, addr='?'):
        """(status, body) for POST cuenta"""
        try:
            pid, nonce, proof = bytes.fromhex(pid_hex), bytes.fromhex(nonce_hex), bytes.fromhex(proof_hex)
        except (TypeError, ValueError):
            return 400, {'error': 'datos mal formados'}
        if len(pid) != ID_LEN or len(nonce) != 16 or len(proof) != 32:
            return 400, {'error': 'datos mal formados'}
        if not self.take_nonce(nonce):
            return 403, {'error': 'nonce vencido o usado: pide otro'}
        ent = self.conf['ids'].get(pid.hex())
        if ent is None:
            self.pending(pid.hex(), addr, 'id desconocido')
            say('alta: unknown id %s.. from %s: pending' % (pid.hex()[:8], addr))
            return 403, {'error': 'esta copia del juego no esta en la lista: pidele acceso al admin'}
        if not hmac.compare_digest(proof_of(bytes.fromhex(ent['key']), nonce), proof):
            say('alta: wrong proof for id %s.. from %s' % (pid.hex()[:8], addr))
            return 403, {'error': 'la llave no coincide'}
        acc = ent['account']
        info = self.conf['accounts'].get(acc) or {}
        if info.get('banned'):
            return 403, {'error': 'cuenta bloqueada'}
        with self.lock:
            have = self.cuentas.get(acc)
            if have:
                say('alta: account %s.. (%s) asked again: same credentials' % (acc[:8], have['usuario']))
                return 200, {k: have[k] for k in ('usuario', 'password', 'token')}
            taken = {c['usuario'].lower() for c in self.cuentas.values()}
            name = user_name(info.get('name'), taken)
            while self.gitea.user_exists(name) and name.lower() not in taken:
                taken.add(name.lower())
                name = user_name(info.get('name'), taken)
            pw = secrets.token_urlsafe(12)
            try:
                self.gitea.make_user(name, pw)
                tok = self.gitea.make_token(name, pw)
            except (RuntimeError, OSError) as e:
                say('alta: Gitea refused for %s: %s' % (name, e))
                return 502, {'error': 'el servidor Git no respondio, intenta mas tarde'}
            self.cuentas[acc] = {'usuario': name, 'password': pw, 'token': tok, 'ladder': info.get('name', ''),
                                 'creada': time.strftime('%Y-%m-%d %H:%M:%S')}
            save_json(self.cuentas_path, self.cuentas)
        say('alta: account %s.. (%s) -> new user %s' % (acc[:8], info.get('name', ''), name))
        return 200, {'usuario': name, 'password': pw, 'token': tok}


def handler_for(alta):
    class H(BaseHTTPRequestHandler):
        server_version = 'alta'
        sys_version = ''

        def log_message(self, fmt, *args):          # (no request lines with addresses in the journal; alta says what matters)
            pass

        def addr(self):
            f = self.headers.get('X-Forwarded-For')
            return (f.split(',')[0].strip() if f else self.client_address[0])[:64]

        def reply(self, st, body):
            raw = json.dumps(body).encode()
            self.send_response(st)
            self.send_header('Content-Type', 'application/json')
            self.send_header('Content-Length', str(len(raw)))
            self.send_header('Cache-Control', 'no-store')
            self.end_headers()
            self.wfile.write(raw)

        def do_GET(self):
            if alta.limited(self.addr()):
                return self.reply(429, {'error': 'demasiados intentos, espera unos minutos'})
            if self.path.split('?')[0].rstrip('/').endswith('/nonce'):
                return self.reply(200, {'nonce': alta.new_nonce()})
            self.reply(404, {'error': 'no'})

        def do_POST(self):
            a = self.addr()
            if alta.limited(a):
                return self.reply(429, {'error': 'demasiados intentos, espera unos minutos'})
            if not self.path.split('?')[0].rstrip('/').endswith('/cuenta'):
                return self.reply(404, {'error': 'no'})
            try:
                n = int(self.headers.get('Content-Length') or 0)
                js = json.loads(self.rfile.read(min(n, 4096)) or b'{}')
            except (ValueError, OSError):
                return self.reply(400, {'error': 'datos mal formados'})
            st, body = alta.cuenta(str(js.get('id', '')), str(js.get('nonce', '')), str(js.get('proof', '')), a)
            self.reply(st, body)
    return H


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--confianza', required=True)
    ap.add_argument('--cuentas', required=True)
    ap.add_argument('--pendientes', help='default: pendientes.json next to --cuentas')
    ap.add_argument('--gitea', default='http://127.0.0.1:3300')
    ap.add_argument('--admin-token-file', required=True, help='a file with a line token=<admin token>')
    ap.add_argument('--repo', default='Rsoto95/latam-smash-club')
    ap.add_argument('--host', default='127.0.0.1')
    ap.add_argument('--port', type=int, default=3310)
    a = ap.parse_args()
    tok = [l.split('=', 1)[1].strip() for l in open(a.admin_token_file) if l.startswith('token=')]
    if not tok:
        sys.exit('no token= line in ' + a.admin_token_file)
    conf = load_json(a.confianza, None)
    if not conf or 'ids' not in conf:
        sys.exit('cannot read ' + a.confianza)
    pend = a.pendientes or os.path.join(os.path.dirname(os.path.abspath(a.cuentas)), 'pendientes.json')
    alta = Alta(conf, a.cuentas, pend, Gitea(a.gitea, tok[0], a.repo))
    say('alta: %d accounts (%d ids) trusted, %d already have a user; listening on %s:%d'
        % (len(conf['accounts']), len(conf['ids']), len(alta.cuentas), a.host, a.port))
    ThreadingHTTPServer((a.host, a.port), handler_for(alta)).serve_forever()


if __name__ == '__main__':
    main()
