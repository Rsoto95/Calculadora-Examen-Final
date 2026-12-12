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

(2026-12-10, owner: the club grows by invitation, "solo con el link de invitacion") A member's game asks the lobby for a link
(shop.py invite_issue): .../unirse/<code>?de=<member>. The code is signed with the secret both servers share
(--club-invite-secret), so this service checks it without asking the lobby. Used codes: invitados.json.
    GET  .../unirse/<code>?de=<name>    the invitation page (a button)
    POST .../unirse/<code>?de=<name>    the guest's user, password and a download key (once: the link is used)
    GET  .../descargar/<code>?k=<key>   the project's ZIP (24 h after the link was used)
    GET  .../mi-invitacion   (Authorization: Basic user:password)   {"code"}: the game sends it at its first online
                                        JOIN, so the lobby links the guest's ranked account to the member (the reward)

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
import urllib.parse
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

NONCE_TTL = 300
NONCE_MAX = 20000
RATE_WINDOW, RATE_MAX = 600, 40          # per address: at most 40 requests in 10 minutes
ID_LEN, KEY_LEN = 16, 32
NAME_OK = re.compile(r'[^A-Za-z0-9_.-]+')
INV_DOWNLOAD_S = 24 * 3600
GUIA = 'guia.pdf'
# (2026-12-10, owner: "las personas van a perder sus usuarios y el que los invito les va a tener que generar otro link") until the
# guest's installer logs in once, the same link opens again and gives the SAME user a new password (the old one stops working):
# still one account per link, and nobody else can install with it once the guest did. After that the user is in F1 > About.
INV_REOPEN_S = 7 * 24 * 3600
INV_REOPEN_MAX = 5                        # the players' guide (dist/Guia_SSBU_en_linea.pdf), beside alta.py
BASE_URL = 'https://elvergalarga.tailea9178.ts.net:10000'
RESERVED = {'admin', 'api', 'assets', 'attachments', 'avatars', 'explore', 'help', 'install', 'issues', 'login', 'notifications',
            'org', 'pulls', 'repo', 'user', 'raw', 'releases', 'swagger', 'rsoto95', 'ghost', 'gitea-actions', 'prueba'}


def say(msg):
    print(time.strftime('%Y-%m-%d %H:%M:%S ') + msg, flush=True)


def proof_of(key, nonce):
    """ladder.join_proof: HMAC-SHA256(key, nonce)"""
    return hmac.new(key, nonce, hashlib.sha256).digest()


def club_check(secret, code, inviter_name):
    """the expiry (unix s) of a member's invitation code (shop.py club_code), None when the signature is wrong"""
    try:
        raw = base64.b32decode(code.upper() + '=' * (-len(code) % 8))
    except (ValueError, TypeError):
        return None
    if len(raw) != 18 or base64.b32encode(raw).decode().rstrip('=') != code.upper():   # (one spelling: the last letter's spare bit)
        return None
    body, sig = raw[:10], raw[10:]
    want = hmac.new(secret, body + inviter_name.encode('utf-8'), hashlib.sha256).digest()[:8]
    return int.from_bytes(body[6:10], 'big') if hmac.compare_digest(want, sig) else None


def user_name(ladder_name, taken):
    """a Gitea user name from a ladder name: letters, digits, _ . - only, 2..30 long, not reserved, not taken"""
    # (2026-12-11, "Mr. F" -> "Mr.-F": Gitea refuses two symbols in a row with 422) a run of _ . - becomes one -
    base = re.sub(r'[-._]{2,}', '-', NAME_OK.sub('-', ladder_name or '')).strip('-._')[:30].strip('-._') or 'jugador'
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
        if st not in (201, 409, 422):       # 409 / 422: it exists (a run cut short): the password is set again below
            raise RuntimeError('create user: HTTP %d' % st)
        if st in (409, 422) and not self.user_exists(name):      # (422 is also a name Gitea does not accept)
            raise RuntimeError('create user: HTTP %d, name %s refused' % (st, name))
        if st in (409, 422):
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


UNKNOWN_ID_TEXT = (
    'esta copia del juego no tiene acceso al servidor del club.\n'
    '  QUE PASO: el servidor no conoce esta instalacion. Pasa cuando es una instalacion nueva (otra carpeta, otra PC,\n'
    '  Windows reinstalado) o cuando este juego nunca jugo en linea en el servidor del club antes del 10 de diciembre.\n'
    '  Puedes jugar sin conexion; sin acceso no llegan las actualizaciones y no puedes entrar a la Ranked Room.\n'
    '  QUE HACER (una sola vez):\n'
    '  1. Si tienes el usuario y la contrasena de tu invitacion: cierra el juego, abre "Install SSBU.bat", haz clic en\n'
    '     Resume y escribelos en la ventanita "Latam Smash Club - access".\n'
    '  2. Si tienes otra instalacion que si funciona: tu usuario y tu contrasena salen ahi en F1 > About (usalos en el\n'
    '     paso 1), o copia su archivo config\\acceso.json a la carpeta config de esta.\n'
    '  3. Si no tienes ninguno: pide un link de invitacion a un miembro del club, o escribele al organizador con tu\n'
    '     nombre del ranking y este codigo: %s')


class Alta:
    def __init__(self, confianza, cuentas_path, pendientes_path, gitea, now=time.time, club_secret=None, invitados_path=None):
        self.conf = confianza
        self.club_secret = club_secret
        self.invitados_path = invitados_path or os.path.join(os.path.dirname(os.path.abspath(cuentas_path)), 'invitados.json')
        self.invitados = load_json(self.invitados_path, {})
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
            # (2026-12-12, owner: "pon un mensaje para estos casos para que sepan que paso y que tienen que hacer asi no me
            # preguntan") the text is all a copy without access ever shows (its scripts cannot update): why, and the steps.
            # 'code' lets a newer scripts/acceso.py say it in its own words (and in a window)
            return 403, {'code': 'unknown_id', 'error': UNKNOWN_ID_TEXT % pid.hex()[:8]}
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


    # ---- (2026-12-10) a member's invitation link
    def invitation(self, code, de):
        """('ok' | 'used' | 'expired' | 'bad', expiry)"""
        if not self.club_secret or not code or len(code) > 40:
            return 'bad', None
        exp = club_check(self.club_secret, code, de)
        if exp is None:
            return 'bad', None
        e = self.invitados.get(code.upper())
        if e:
            if not e.get('instalado') and self.now() - e.get('at', 0) < INV_REOPEN_S and e.get('reabierto', 0) < INV_REOPEN_MAX:
                return 'again', exp
            return 'used', exp
        return ('ok' if exp > self.now() else 'expired'), exp

    def join(self, code, de, addr='?'):
        """(status, dict) for POST unirse: a new user for the guest; the link is used after it"""
        code = code.upper()
        with self.lock:
            st, _ = self.invitation(code, de)
            if st == 'again':                                  # the guest lost the user: same user, a new password
                e = self.invitados[code]
                pw = secrets.token_urlsafe(12)
                try:
                    self.gitea.make_user(e['usuario'], pw)
                except (RuntimeError, OSError) as ex:
                    say('alta: Gitea refused the new password of %s: %s' % (e['usuario'], ex))
                    return 'error', {}
                e['descarga'] = k = secrets.token_urlsafe(16)
                e['reabierto'] = e.get('reabierto', 0) + 1
                e['at'] = self.now()
                e.pop('descargado', None)
                save_json(self.invitados_path, self.invitados)
                say('alta: the guest %s of %s asked again (new password, %d)' % (e['usuario'], de, e['reabierto']))
                return 'ok', {'usuario': e['usuario'], 'password': pw, 'k': k}
            if st != 'ok':
                return st, {}
            taken = {c['usuario'].lower() for c in self.cuentas.values()} | {v['usuario'].lower() for v in self.invitados.values()}
            name = user_name('invitado-' + secrets.token_hex(2), taken)
            while self.gitea.user_exists(name):
                taken.add(name.lower())
                name = user_name('invitado-' + secrets.token_hex(2), taken)
            pw = secrets.token_urlsafe(12)
            try:
                self.gitea.make_user(name, pw)
            except (RuntimeError, OSError) as e:
                say('alta: Gitea refused the guest of %s: %s' % (de, e))
                return 'error', {}
            k = secrets.token_urlsafe(16)
            self.invitados[code] = {'usuario': name, 'de': de, 'creada': time.strftime('%Y-%m-%d %H:%M:%S'), 'at': self.now(),
                                    'descarga': k}
            save_json(self.invitados_path, self.invitados)
        say('alta: %s invited a friend: new user %s' % (de, name))
        return 'ok', {'usuario': name, 'password': pw, 'k': k}

    def download_ok(self, code, k):
        e = self.invitados.get((code or '').upper())
        return bool(e and k and not e.get('descargado') and hmac.compare_digest(e.get('descarga', ''), k) and self.now() - e.get('at', 0) < INV_DOWNLOAD_S)

    def download_done(self, code):
        """(owner: "solo funciona una vez, no se tiene que poder distribuir") the page's download button works once; later the guest
        downloads from the Gitea page with its user and password"""
        with self.lock:
            e = self.invitados.get((code or '').upper())
            if e:
                e['descargado'] = time.strftime('%Y-%m-%d %H:%M:%S')
                save_json(self.invitados_path, self.invitados)

    def my_invitation(self, auth):
        """the code a guest came with, from its Authorization header (Basic user:password: Gitea says who it is; the game's
        read-only token cannot ask /user)"""
        if not auth or not auth.startswith('Basic ') or len(auth) > 300:
            return None
        st, js = self.gitea.call('GET', '/api/v1/user', auth=auth)
        if st != 200 or not js:
            return None
        who = (js.get('login') or '').lower()
        for code, e in self.invitados.items():
            if e['usuario'].lower() == who:
                if not e.get('instalado'):                     # (the installer logged in: the link stops opening again)
                    with self.lock:
                        e['instalado'] = time.strftime('%Y-%m-%d %H:%M:%S')
                        save_json(self.invitados_path, self.invitados)
                return code
        return None


GEO = None                               # geo.Geo (main): who may open an invitation

PAGE = """<!DOCTYPE html><html lang="es"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<meta name="robots" content="noindex"><title>Fight Club</title><style>
body{margin:0;background:#0d1016;color:#e8e6e0;font:17px/1.5 system-ui,sans-serif;display:flex;justify-content:center}
main{max-width:620px;padding:40px 22px}h1{font-size:28px;margin:0 0 6px;color:#f2c14e}h2{font-size:19px;margin:28px 0 8px}
.card{background:#171c25;border:1px solid #2a3140;border-radius:12px;padding:18px 20px;margin:18px 0}
button,.btn{display:inline-block;background:#f2c14e;color:#1a1300;border:0;border-radius:10px;padding:12px 22px;font:600 17px system-ui;
cursor:pointer;text-decoration:none}code{background:#0d1016;border:1px solid #2a3140;border-radius:6px;padding:2px 8px;font-size:18px}
.warn{color:#ffb4a2}.muted{color:#9aa3b2;font-size:15px}ol li{margin:6px 0}a{color:#f2c14e}
</style></head><body><main>%s</main></body></html>"""

# (2026-12-10, owner: "esta pantalla no tiene que hacer nada de referencia a smash: te han invitado al fight club"; the button
# "no tiene que decir descargar el juego ... descargar guia") nothing on these pages names the game, the console or the club


def page_invite(de, code, st):
    if st == 'used':
        body = ('<h1>Este enlace ya se usó</h1><p>Con este enlace ya se instaló. Si fuiste tú, tu usuario y tu contraseña están en '
                '<b>F1 → About</b>.</p><p class="muted">¿Cambiaste de PC y los perdiste? Pídele a %s un enlace nuevo.</p>' % esc(de))
    elif st == 'again':
        body = ('<h1>Ya abriste esta invitación</h1><p>¿Perdiste tu usuario o tu contraseña? Pulsa el botón: tu usuario es el mismo y '
                'te damos una <b>contraseña nueva</b> (la anterior deja de servir).</p><div class="card"><form method="post">'
                '<button>Recuperar mi acceso</button></form></div><p class="muted">Esto funciona hasta que instales. Después tu usuario '
                'y tu contraseña están en <b>F1 → About</b>.</p>')
    elif st == 'expired':
        body = '<h1>Este enlace venció</h1><p>Los enlaces duran 7 días. Pídele a <b>%s</b> uno nuevo.</p>' % esc(de)
    elif st != 'ok':
        body = '<h1>Enlace no válido</h1><p>Revisa que lo copiaste completo, o pide uno nuevo a quien te invitó.</p>'
    else:
        body = ('<h1>Te han invitado al Fight Club</h1><p><b>%s</b> te mandó esta invitación. Es privada: solo entra quien la recibe.</p>'
                '<div class="card"><form method="post"><p>Al pulsar el botón recibes <b>tu usuario</b>, <b>tu contraseña</b> y la '
                '<b>guía con los archivos</b> para empezar.</p><p class="warn">Este enlace funciona una sola vez y es solo para ti: '
                'no lo reenvíes.</p><button>Obtener mi acceso</button></form></div>'
                '<p class="muted">La primera regla del Fight Club: no compartas tu acceso ni este enlace.</p>' % esc(de))
    return (PAGE % body).encode()


def page_welcome(de, code, got):
    body = ('<h1>Bienvenido al Fight Club</h1><p>Te invitó <b>%s</b>. Esto es solo para ti, <b>no lo compartas</b>:</p>'
            '<div class="card"><p>Usuario: <code>%s</code></p><p>Contraseña: <code>%s</code></p>'
            '<p class="warn">Guárdalos ahora (una foto o una nota): esta página no se vuelve a mostrar.</p></div>'
            '<p><a class="btn" href="../guia/%s?k=%s">Descargar la guía (PDF)</a> &nbsp; '
            '<a class="btn" href="../descargar/%s?k=%s">Descargar los archivos (ZIP)</a></p>'
            '<p class="muted">La guía explica todo paso a paso: léela primero. El botón de los archivos funciona una vez; si falla, '
            'entra a <a href="/">la página del club</a> con tu usuario y contraseña y bájalos desde ahí (Code → Download ZIP).</p>'
            '<h2>Primeros pasos</h2><ol>'
            '<li>Crea una carpeta corta en el disco C: (la guía dice cuál) y copia ahí todo lo que trae la carpeta de adentro del ZIP.</li>'
            '<li>Abre el instalador: el archivo <b>Install</b> de esa carpeta. La primera vez te pide tu <b>usuario y contraseña</b>: '
            'escríbelos una vez.</li>'
            '<li>El instalador te dice qué archivos tuyos necesita. Cuando termine, entra con el archivo <b>Play</b>. Se actualiza solo.</li>'
            '<li>Entra a la <b>Ranked Room</b> y juega tus primeras partidas ranked.</li></ol>'
            '<p class="muted">Dudas: pregúntale a quien te invitó. Tu usuario y contraseña también los ves en <b>F1 → About</b>; '
            'no los muestres en stream.</p>'
            % (esc(de), esc(got['usuario']), esc(got['password']), code, got['k'], code, got['k']))
    return (PAGE % body).encode()


def esc(s):
    return (s or '').replace('&', '&amp;').replace('<', '&lt;').replace('>', '&gt;').replace('"', '&quot;')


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

        def html(self, st, raw):
            self.send_response(st)
            self.send_header('Content-Type', 'text/html; charset=utf-8')
            self.send_header('Content-Length', str(len(raw)))
            self.send_header('Cache-Control', 'no-store')
            self.send_header('X-Robots-Tag', 'noindex')
            self.send_header('Referrer-Policy', 'no-referrer')
            self.end_headers()
            self.wfile.write(raw)

        def parts(self):
            """(the last two path parts, the query)"""
            path, _, q = self.path.partition('?')
            seg = [x for x in path.split('/') if x]
            return seg[-2:] if len(seg) >= 2 else ['', ''], urllib.parse.parse_qs(q)

        def geo_refused(self, kind):
            """(2026-12-10, owner: only Latin America may open an invitation; no VPNs) the page that says so, or None"""
            if kind not in ('unirse', 'descargar', 'guia') or GEO is None:
                return None
            ok, c, why = GEO.check(self.addr())
            if ok:
                return None
            say('alta: %s refused (%s, %s) from %s' % (kind, c, why, self.addr()))
            if why == 'vpn':
                body = ('<h1>Apaga tu VPN</h1><p>Esta invitación no se abre con VPN, proxy ni servidores. Apágalo y abre el enlace '
                        'otra vez desde tu internet de casa o del celular.</p>')
            else:
                body = ('<h1>Solo en Latinoamérica</h1><p>Esta invitación solo se puede abrir desde un país de Latinoamérica.</p>'
                        '<p class="muted">Si estás en Latinoamérica y ves esto, avísale a quien te invitó.</p>')
            self.html(403, (PAGE % body).encode())
            return True

        def do_GET(self):
            if alta.limited(self.addr()):
                return self.reply(429, {'error': 'demasiados intentos, espera unos minutos'})
            if self.path.split('?')[0].rstrip('/').endswith('/nonce'):
                return self.reply(200, {'nonce': alta.new_nonce()})
            if self.path.split('?')[0].rstrip('/').endswith('/mi-invitacion'):
                code = alta.my_invitation((self.headers.get('Authorization') or '').strip())
                return self.reply(200, {'code': code}) if code else self.reply(404, {'error': 'sin invitacion'})
            (kind, code), q = self.parts()
            if self.geo_refused(kind):
                return
            if kind == 'unirse':
                de = (q.get('de') or [''])[0][:40]
                return self.html(200, page_invite(de, code, alta.invitation(code, de)[0]))
            if kind == 'guia':                           # (the PDF guide, beside alta.py: any time in the 24 h, not used up)
                e = alta.invitados.get((code or '').upper())
                k = (q.get('k') or [''])[0]
                if not (e and k and hmac.compare_digest(e.get('descarga', ''), k) and alta.now() - e.get('at', 0) < INV_DOWNLOAD_S):
                    return self.html(403, (PAGE % '<h1>Enlace vencido</h1><p>Pídele la guía a quien te invitó.</p>').encode())
                try:
                    with open(GUIA, 'rb') as f:
                        raw = f.read()
                except OSError:
                    return self.html(404, (PAGE % '<h1>La guía no está</h1><p>Pídesela a quien te invitó.</p>').encode())
                self.send_response(200)
                self.send_header('Content-Type', 'application/pdf')
                self.send_header('Content-Disposition', 'attachment; filename="guia-fight-club.pdf"')
                self.send_header('Content-Length', str(len(raw)))
                self.send_header('Cache-Control', 'no-store')
                self.end_headers()
                return self.wfile.write(raw)
            if kind == 'descargar':
                if not alta.download_ok(code, (q.get('k') or [''])[0]):
                    return self.html(403, (PAGE % '<h1>Esta descarga ya se usó</h1><p>El botón funciona una sola vez. Entra a '
                                           '<a href="/">la página del club</a> con tu usuario y contraseña, abre el proyecto y '
                                           'pulsa <b>Code → Download ZIP</b>.</p>').encode())
                if self.stream_zip():
                    alta.download_done(code)
                return None
            self.reply(404, {'error': 'no'})

        def stream_zip(self):
            req = urllib.request.Request(alta.gitea.base + '/api/v1/repos/%s/archive/main.zip' % alta.gitea.repo,
                                         headers={'Authorization': 'token ' + alta.gitea.tok})
            try:
                with urllib.request.urlopen(req, timeout=120) as r:
                    self.send_response(200)
                    self.send_header('Content-Type', 'application/zip')
                    self.send_header('Content-Disposition', 'attachment; filename="fight-club.zip"')
                    n = r.headers.get('Content-Length')
                    if n:
                        self.send_header('Content-Length', n)
                    self.send_header('Cache-Control', 'no-store')
                    self.end_headers()
                    while True:
                        b = r.read(1 << 16)
                        if not b:
                            break
                        self.wfile.write(b)
                return True
            except (urllib.error.URLError, OSError) as e:
                say('alta: the ZIP for a guest failed: %s' % e)
                return False

        def do_POST(self):
            a = self.addr()
            if alta.limited(a):
                return self.reply(429, {'error': 'demasiados intentos, espera unos minutos'})
            (kind, code), q = self.parts()
            if self.geo_refused(kind):
                return
            if kind == 'unirse':
                de = (q.get('de') or [''])[0][:40]
                st, got = alta.join(code, de, a)
                if st == 'ok':
                    return self.html(200, page_welcome(de, code.upper(), got))
                if st == 'error':
                    return self.html(502, (PAGE % '<h1>El servidor no respondió</h1><p>Intenta de nuevo en unos minutos: '
                                           'el enlace sigue sirviendo.</p>').encode())
                return self.html(200, page_invite(de, code, st))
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
    ap.add_argument('--club-invite-secret', help="a file with the secret (hex) shared with the lobby: members' invitation links")
    ap.add_argument('--geo-dir', default='geo', help='geo.py data (geo_update.sh): only Latin America opens an invitation; "off": no check')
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
    club = bytes.fromhex(open(a.club_invite_secret).read().strip()) if a.club_invite_secret else None
    alta = Alta(conf, a.cuentas, pend, Gitea(a.gitea, tok[0], a.repo), club_secret=club)
    global GEO
    if a.geo_dir != 'off':
        import geo
        GEO = geo.Geo(a.geo_dir, log=say)
    say('alta: %d accounts (%d ids) trusted, %d already have a user; listening on %s:%d'
        % (len(conf['accounts']), len(conf['ids']), len(alta.cuentas), a.host, a.port))
    ThreadingHTTPServer((a.host, a.port), handler_for(alta)).serve_forever()


if __name__ == '__main__':
    main()
