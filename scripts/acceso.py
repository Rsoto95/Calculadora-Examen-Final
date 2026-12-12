#!/usr/bin/env python3
"""This copy's access to the project's private Git server (Gitea on the owner's mini PC).

    python scripts/acceso.py                 says whether this copy has its access (and the user name)
    python scripts/acceso.py --alta          gets it with this game's ladder identity (graphics.ini), nothing to type
    python scripts/acceso.py --login USER    gets it with a user and password the admin gave (the password is asked,
                                             or read from the environment variable SSBU_GIT_PASSWORD; it is not kept)

(2026-12-10, owner) The code, the updates and the release files moved from GitHub to a private Gitea: nothing there can be
seen or downloaded without an account. Every copy keeps its own credentials in config\\acceso.json ({"usuario", "password",
"token"}; config\\ is never written by an update): the token (read-only) goes with every update request, the user and the
password are shown in F1 > About so the player can log in on the web page or install on another PC.

A copy that already played online has a ladder identity (graphics.ini ladder_id / ladder_key): the alta service
(tools/net/alta.py) gives it its account when it proves the key (HMAC-SHA256(key, nonce), as with the lobby), so the
friends who already have the game get theirs by themselves at the first start after the update. Anyone else gets a user
and a password from the admin and types them once in the installer (--login).

Standard library only.
"""
import argparse
import base64
import getpass
import hashlib
import hmac
import json
import os
import platform
import sys
import time
import urllib.error
import urllib.request

REPO_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HOST = 'elvergalarga.tailea9178.ts.net'
PORT = 10000
BASE = 'https://%s:%d' % (HOST, PORT)
REPO = 'Rsoto95/latam-smash-club'
ALTA = BASE + '/alta'
FILE = os.path.join(REPO_DIR, 'config', 'acceso.json')
UA = 'ssbu-recomp-acceso'


def say(msg=''):
    print(plain(msg), flush=True)


def plain(msg):
    """msg for the console: accents taken off (a cmd window's code page shows them as other characters)"""
    import unicodedata
    return unicodedata.normalize('NFKD', str(msg)).encode('ascii', 'ignore').decode('ascii')


# (2026-12-12, owner: "pon un mensaje para estos casos para que sepan que paso y que tienen que hacer asi no me preguntan")
# A friend's game was a new installation (an identity the server had never seen): all it said was "Access refused: esta
# copia del juego no esta en la lista: pidele acceso al admin", and he asked the owner. REFUSED = why the server said no
# in this run ('unknown' / 'banned' / 'key'), so it is asked once only and run.py can tell the player in a window.
REFUSED = None
REFUSED_ID = ''


def no_access_text(code=''):
    """(title, text) for the player whose copy has no access: what happened and what to do, Spanish then English"""
    code = code or REFUSED_ID or '(el nombre de tu PC)'
    return ('Latam Smash Club: esta copia no tiene acceso / this copy has no access',
            'ESTA COPIA DEL JUEGO NO TIENE ACCESO AL SERVIDOR DEL CLUB\n'
            '\n'
            'Qué pasó: el servidor no conoce esta instalación. Pasa cuando es una instalación nueva (otra carpeta, otra PC, '
            'Windows reinstalado) o cuando este juego nunca jugó en línea en el servidor del club antes del 10 de diciembre.\n'
            '\n'
            'Puedes jugar sin conexión con la versión que tienes. Sin acceso no llegan las actualizaciones y no puedes '
            'entrar a la Ranked Room.\n'
            '\n'
            'QUÉ HACER (una sola vez):\n'
            '1. Si tienes el usuario y la contraseña de tu invitación: cierra el juego, abre "Install SSBU.bat", haz clic '
            'en Resume y escríbelos en la ventanita "Latam Smash Club - access".\n'
            '2. Si tienes otra instalación que sí funciona: tu usuario y tu contraseña salen ahí en F1 > About (úsalos en '
            'el paso 1), o copia su archivo config\\acceso.json a la carpeta config de esta.\n'
            '3. Si no tienes ninguno: pide un link de invitación a un miembro del club, o escríbele al organizador con tu '
            'nombre del ranking y este código: %s\n'
            '\n'
            '--- English ---\n'
            'THIS COPY OF THE GAME HAS NO ACCESS TO THE CLUB SERVER\n'
            'The server does not know this installation: it is a new one (another folder, another PC, Windows installed '
            'again), or it never played online on the club server before December 10. You can play offline; updates and '
            'the Ranked Room need the access.\n'
            'WHAT TO DO (once):\n'
            '1. With the user and password of your invitation: close the game, open "Install SSBU.bat", click Resume and '
            'type them in the small window "Latam Smash Club - access".\n'
            '2. With another installation that works: F1 > About shows your user and password there (use them in step 1), '
            'or copy its file config\\acceso.json into this one\'s config folder.\n'
            '3. With neither: ask a club member for an invitation link, or write to the organizer with your ranking name '
            'and this code: %s' % (code, code))


def load():
    try:
        with open(FILE, encoding='utf-8') as f:
            d = json.load(f)
        return d if isinstance(d, dict) else {}
    except (OSError, ValueError):
        return {}


def save(d):
    os.makedirs(os.path.dirname(FILE), exist_ok=True)
    tmp = FILE + '.tmp'
    with open(tmp, 'w', encoding='utf-8') as f:
        json.dump(d, f, indent=1, sort_keys=True)
    os.replace(tmp, FILE)


CA_FILE = os.path.join(REPO_DIR, 'scripts', 'certs', 'letsencrypt_roots.pem')
_ctx = None


def ssl_context():
    """the system's trusted roots plus Let's Encrypt's (scripts/certs): the server's certificate is checked on a PC whose
    Windows lacks them too (2026-12-08: a friend's PC could not check a Let's Encrypt certificate)"""
    global _ctx
    if _ctx is None:
        import ssl
        c = ssl.create_default_context()
        try:
            c.load_verify_locations(cafile=CA_FILE)
        except (OSError, ssl.SSLError):
            pass
        _ctx = c
    return _ctx


def urlopen(url, headers=None, timeout=60, data=None, method=None):
    """urllib.request.urlopen for the project server: this copy's token and the certificate check above"""
    h = {'User-Agent': UA}
    if url.startswith(BASE + '/'):
        h.update(auth_headers())
    h.update(headers or {})
    req = urllib.request.Request(url, data=data, headers=h, method=method)
    if url.startswith(BASE + '/'):
        # (2026-12-10) a request the server refuses is sent to its login page (a redirect to an HTML page that would be
        # read as the file): no redirects are followed for the project server, a refusal is an error
        import ssl
        op = urllib.request.build_opener(urllib.request.HTTPSHandler(context=ssl_context()), _NoRedirect)
        return op.open(req, timeout=timeout)
    return urllib.request.urlopen(req, timeout=timeout, context=ssl_context() if url.startswith('https://') else None)


class _NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        raise urllib.error.HTTPError(req.full_url, code, 'the project server refused (no access: %s)' % newurl.split('?')[0], headers, fp)


def token():
    t = os.environ.get('SSBU_GIT_TOKEN') or load().get('token')
    return t if t and all(c in '0123456789abcdefABCDEF' for c in t) else None


def auth_headers():
    t = token()
    return {'Authorization': 'token ' + t} if t else {}


def git_url(repo=REPO):
    """the repository's git URL with this copy's credentials (git sends the token as the password); None without access"""
    d, t = load(), token()
    if not t:
        return None
    return '%s/%s.git' % (BASE.replace('https://', 'https://%s:%s@' % (d.get('usuario') or 'jugador', t)), repo)


def _json(url, body=None, headers=None, timeout=30):
    h = {'User-Agent': UA, 'Accept': 'application/json'}
    h.update(headers or {})
    data = None
    if body is not None:
        data = json.dumps(body).encode()
        h['Content-Type'] = 'application/json'
    try:
        with urlopen(url, headers=h, timeout=timeout, data=data, method='POST' if data is not None else 'GET') as r:
            return r.status, json.loads(r.read() or b'{}')
    except urllib.error.HTTPError as e:
        try:
            return e.code, json.loads(e.read() or b'{}')
        except ValueError:
            return e.code, {}


def ladder_identity(ini_paths=None):
    """(id bytes, key bytes) from the first graphics.ini that has both, else None"""
    if ini_paths is None:
        ini_paths = []
        try:
            sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
            import build_location
            ini_paths.append(os.path.join(os.path.abspath(build_location.get()), 'config', 'graphics.ini'))
        except Exception:
            pass
        ini_paths += [os.path.join(REPO_DIR, 'build', 'config', 'graphics.ini'), os.path.join(REPO_DIR, 'config', 'graphics.ini')]
    for p in ini_paths:
        vals = {}
        try:
            with open(p, encoding='utf-8-sig', errors='replace') as f:
                for line in f:
                    k, sep, v = line.partition('=')
                    if sep and k.strip().lower() in ('ladder_id', 'ladder_key'):
                        vals[k.strip().lower()] = v.split('#')[0].split(';')[0].strip()
        except OSError:
            continue
        try:
            i, k = bytes.fromhex(vals.get('ladder_id', '')), bytes.fromhex(vals.get('ladder_key', ''))
        except ValueError:
            continue
        if len(i) == 16 and len(k) == 32:
            return i, k
    return None


def alta(ini_paths=None, quiet=False):
    """this copy's access from its ladder identity; True when config\\acceso.json has it now"""
    global REFUSED, REFUSED_ID
    if token():
        return True
    if REFUSED:                                       # (2026-12-12) the server said no in this run: not asked (and said) again
        return False
    ident = ladder_identity(ini_paths)
    if ident is None:
        REFUSED = 'unknown'
        if not quiet:
            say('This copy has no ladder identity yet (it never played online).')
            say(no_access_text()[1])
        return False
    pid, key = ident
    try:
        st, js = _json(ALTA + '/nonce')
        if st != 200 or 'nonce' not in js:
            raise OSError('nonce: HTTP %d' % st)
        nonce = bytes.fromhex(js['nonce'])
        proof = hmac.new(key, nonce, hashlib.sha256).hexdigest()
        st, js = _json(ALTA + '/cuenta', {'id': pid.hex(), 'nonce': nonce.hex(), 'proof': proof})
    except (urllib.error.URLError, OSError, ValueError) as e:
        if not quiet:
            say('The project server could not be reached (%s): try again later.' % e)
        return False
    if st != 200 or not js.get('token'):
        err = str(js.get('error') or 'HTTP %d' % st)
        if st == 403 and (js.get('code') == 'unknown_id' or 'no esta en la lista' in err or 'no tiene acceso' in err):
            REFUSED, REFUSED_ID = 'unknown', pid.hex()[:8]
            if not quiet:
                say('Access refused: the server does not know this copy of the game.')
                say(no_access_text()[1])
        else:
            if st == 403:                             # a blocked account, a key that does not match: asked once
                REFUSED = 'banned' if 'bloquead' in err else 'key'
            if not quiet:
                say('Access refused: %s' % err)
        return False
    save({'usuario': js['usuario'], 'password': js.get('password', ''), 'token': js['token'], 'desde': 'alta',
          'fecha': time.strftime('%Y-%m-%d %H:%M:%S')})
    say('This copy has its access to the project server now (user %s).' % js['usuario'])
    return True


def login(user, password, keep_password=True):
    """this copy's access from a user and password the admin gave: a read-only token is made with them"""
    basic = 'Basic ' + base64.b64encode(('%s:%s' % (user, password)).encode()).decode()
    name = 'juego-%s-%d' % ((platform.node() or 'pc')[:20], int(time.time()))
    try:
        st, js = _json('%s/api/v1/users/%s/tokens' % (BASE, user), {'name': name, 'scopes': ['read:repository']},
                       headers={'Authorization': basic})
    except (urllib.error.URLError, OSError) as e:
        say('The project server could not be reached (%s): try again later.' % e)
        return False
    if st == 401:
        say('Wrong user or password.')
        return False
    if st != 201 or not js.get('sha1'):
        say('The server refused (HTTP %d %s).' % (st, js.get('message', '')))
        return False
    d = {'usuario': user, 'password': password if keep_password else '', 'token': js['sha1'], 'desde': 'login',
         'fecha': time.strftime('%Y-%m-%d %H:%M:%S')}
    code = invitation(basic)
    if code:
        d['invitacion'] = code
    save(d)
    say('This copy has its access to the project server now (user %s).' % user)
    return True


def invitation(basic):
    """(2026-12-10) the code of the member's link this user came with (alta.py mi-invitacion), None when none: the game sends it
    at its first online JOIN (SSBU_LADDER_INVITE, run.py), so the lobby links the new ranked account to the member"""
    try:
        st, js = _json(ALTA + '/mi-invitacion', headers={'Authorization': basic}, timeout=15)
    except (urllib.error.URLError, OSError, ValueError):
        return None
    code = js.get('code') if st == 200 else None
    return code if isinstance(code, str) and code.isalnum() and len(code) <= 40 else None


def check():
    """True when the token opens the repository"""
    if not token():
        return False
    try:
        st, _ = _json('%s/api/v1/repos/%s' % (BASE, REPO), headers=auth_headers(), timeout=15)
    except (urllib.error.URLError, OSError):
        return None
    return st == 200


def ensure(quiet=False):
    """the access this copy needs before an update: kept, or from its ladder identity; True/False"""
    return bool(token()) or alta(quiet=quiet)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--alta', action='store_true', help='get the access with this game\'s ladder identity')
    ap.add_argument('--login', metavar='USER', help='get the access with a user and password from the admin')
    ap.add_argument('--check', action='store_true', help='also ask the server whether the access works')
    a = ap.parse_args()
    if a.login:
        pw = os.environ.get('SSBU_GIT_PASSWORD') or getpass.getpass('Password for %s: ' % a.login)
        return 0 if login(a.login, pw) else 1
    if a.alta:
        return 0 if alta() else 1
    d = load()
    if not token():
        say('This copy has no access to the project server yet (run: python scripts/acceso.py --alta, or --login USER).')
        return 1
    say('Access: user %s (%s, %s)' % (d.get('usuario', '?'), d.get('desde', '?'), d.get('fecha', '?')))
    if a.check:
        ok = check()
        say({True: 'The server accepts it.', False: 'The server REFUSES it: ask the admin.', None: 'The server could not be reached.'}[ok])
        return 0 if ok else 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
