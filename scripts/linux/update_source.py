"""Check, download and apply game/recomp source updates to the Flatpak's writable overlay.

The source tree lives in <data root>/src (seeded from /app/share/ssbu by the Flatpak launcher).
The host is one constant at the top: GitHub now; the private Gitea server later.
"""
import hashlib
import importlib.util
import json
import os
import re
import stat
import sys
import tempfile
import time
import urllib.error
import urllib.request
import zipfile

UPDATE_HOST = 'github'  # 'github' now; change to 'gitea' (private server via scripts/acceso.py) later
UPDATE_REPO = 'Rsoto95/Calculadora-Examen-Final'
UPDATE_BRANCH = 'main'

APP_ROOT = '/app/share/ssbu'
MAX_ARCHIVE_BYTES = 200 * 1024 * 1024
MAX_UNCOMPRESSED_BYTES = 512 * 1024 * 1024
ARCHIVE_TIMEOUT = 60
UA = 'ssbu-recomp-update'
PROTECTED_ROOTS = (
    '.git', 'build', 'build-linux', 'deps', 'config', 'saves', 'userdata*',
    'build_location.txt', 'update_channel.txt', 'dump', 'logs', 'nsz_cache',
)


class UpdateError(Exception):
    pass


def bundled_root():
    return os.path.abspath(os.environ.get('SSBU_BUNDLED_ROOT') or APP_ROOT)


def _check_sha(sha):
    if not isinstance(sha, str) or not re.fullmatch(r'[0-9a-f]{40}', sha):
        raise UpdateError('Invalid commit id in the update response')
    return sha


def latest_commit(timeout=15):
    """Return the 40-character SHA of UPDATE_BRANCH on UPDATE_HOST, or raise UpdateError."""
    if UPDATE_HOST == 'github':
        url = 'https://api.github.com/repos/%s/commits/%s' % (UPDATE_REPO, UPDATE_BRANCH)
        req = urllib.request.Request(url, headers={
            'User-Agent': UA,
            'Accept': 'application/vnd.github+json',
        })
        try:
            with urllib.request.urlopen(req, timeout=timeout) as response:
                data = json.loads(response.read().decode('utf-8'))
            return _check_sha(data.get('sha'))
        except UpdateError:
            raise
        except (urllib.error.URLError, OSError, ValueError, KeyError, TypeError, AttributeError) as error:
            raise UpdateError('Could not check %s: %s' % (UPDATE_REPO, error)) from error
    # Future 'gitea': use scripts/acceso.py (ensure, urlopen) and the Gitea branches API here.
    raise UpdateError('Unsupported update host: %s' % UPDATE_HOST)


def archive_url(sha):
    _check_sha(sha)
    if UPDATE_HOST == 'github':
        return 'https://github.com/%s/archive/%s.zip' % (UPDATE_REPO, sha)
    # Future 'gitea': acceso.git_url(UPDATE_REPO) + '/archive/%s.zip'.
    raise UpdateError('Unsupported update host: %s' % UPDATE_HOST)


def download_archive(sha, dest=None):
    """Download the commit archive, streaming to a temp file and returning its path."""
    url = archive_url(sha)
    target = None
    directory = None
    if dest is not None:
        if os.path.isdir(dest) or dest.endswith(os.sep):
            directory = dest
            os.makedirs(directory, exist_ok=True)
        else:
            target = dest
            directory = os.path.dirname(os.path.abspath(dest))
            os.makedirs(directory, exist_ok=True)
    temp_path = None
    try:
        fd, temp_path = tempfile.mkstemp(prefix='ssbu-update-', suffix='.zip', dir=directory)
        total = 0
        req = urllib.request.Request(url, headers={'User-Agent': UA})
        with os.fdopen(fd, 'wb') as out:
            with urllib.request.urlopen(req, timeout=ARCHIVE_TIMEOUT) as response:
                while True:
                    chunk = response.read(64 * 1024)
                    if not chunk:
                        break
                    total += len(chunk)
                    if total > MAX_ARCHIVE_BYTES:
                        raise UpdateError('The update archive is too large')
                    out.write(chunk)
        if target is not None:
            os.replace(temp_path, target)
            temp_path = None
            return target
        result, temp_path = temp_path, None
        return result
    except UpdateError:
        raise
    except Exception as error:
        raise UpdateError('Could not download the update: %s' % error) from error
    finally:
        if temp_path:
            try:
                os.unlink(temp_path)
            except OSError:
                pass


def _manifest_path(overlay):
    return os.path.join(overlay, 'build', 'update_manifest.json')


def read_manifest(overlay):
    try:
        with open(_manifest_path(overlay), encoding='utf-8') as stream:
            data = json.load(stream)
        return data if isinstance(data, dict) else {}
    except (OSError, ValueError):
        return {}


def write_manifest(overlay, data):
    path = _manifest_path(overlay)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    fd, temporary = tempfile.mkstemp(prefix='update_manifest.', dir=os.path.dirname(path))
    try:
        with os.fdopen(fd, 'w', encoding='utf-8') as stream:
            json.dump(data, stream, indent=1, sort_keys=True)
            stream.write('\n')
        os.replace(temporary, path)
    finally:
        if os.path.exists(temporary):
            try:
                os.unlink(temporary)
            except OSError:
                pass


def current_version(overlay):
    return read_manifest(overlay).get('commit') or 'bundled'


def _is_protected(rel):
    first = rel.split('/', 1)[0].lower()
    for rule in PROTECTED_ROOTS:
        if rule.endswith('*'):
            if first.startswith(rule[:-1]):
                return True
        elif first == rule:
            return True
    return False


def _safe_rel(name):
    if not name or name.startswith(('/', '\\')) or '\\' in name or '\x00' in name:
        raise UpdateError('Unsafe path in update archive: %r' % name)
    parts = name.split('/')
    if any(part in ('', '.', '..') or ':' in part for part in parts):
        raise UpdateError('Unsafe path in update archive: %r' % name)
    return '/'.join(parts)


def _validate_archive(zf):
    """Validate every member and return {relative_path: ZipInfo}."""
    if not zf.infolist():
        raise UpdateError('The update archive is empty')
    seen = set()
    top_dirs = set()
    file_paths = {}
    dir_paths = set()
    top = None
    total_size = 0
    for info in zf.infolist():
        raw = info.filename
        if not raw:
            raise UpdateError('The update archive contains an empty path')
        is_dir = raw.endswith('/')
        name = raw[:-1] if is_dir else raw
        _safe_rel(name)
        first = name.split('/', 1)[0]
        if top is None:
            top = first
        elif first != top:
            raise UpdateError('The update archive must contain exactly one top-level directory')
        if info.flag_bits & 0x1:
            raise UpdateError('The update archive contains an encrypted file: %s' % raw)
        mode = info.external_attr >> 16
        kind = stat.S_IFMT(mode)
        if stat.S_ISLNK(mode) or kind not in (0, stat.S_IFREG, stat.S_IFDIR):
            raise UpdateError('The update archive contains a link or special file: %s' % raw)
        if is_dir and kind == stat.S_IFREG:
            raise UpdateError('Invalid directory entry in update archive: %s' % raw)
        if not is_dir and kind == stat.S_IFDIR:
            raise UpdateError('Invalid file entry in update archive: %s' % raw)
        if '/' not in name:
            if is_dir:
                if name in top_dirs:
                    raise UpdateError('Duplicate path in update archive: %s' % name)
                top_dirs.add(name)
                continue
            raise UpdateError('The update archive must contain a top-level directory')
        inside = name.split('/', 1)[1]
        if inside in seen:
            raise UpdateError('Duplicate path in update archive: %s' % inside)
        seen.add(inside)
        if is_dir:
            dir_paths.add(inside)
        else:
            if info.file_size < 0:
                raise UpdateError('Invalid file size in update archive: %s' % inside)
            total_size += info.file_size
            if total_size > MAX_UNCOMPRESSED_BYTES:
                raise UpdateError('The update archive is too large when unpacked')
            file_paths[inside] = info
    if not file_paths:
        raise UpdateError('The update archive is empty')
    if 'scripts/setup.py' not in file_paths:
        raise UpdateError('The update archive has no scripts/setup.py')
    all_paths = set(file_paths) | dir_paths
    for path in all_paths:
        parts = path.split('/')
        for index in range(1, len(parts)):
            parent = '/'.join(parts[:index])
            if parent in file_paths:
                raise UpdateError('Conflicting paths in update archive: %s and %s' % (parent, path))
    if set(file_paths) & dir_paths:
        raise UpdateError('Conflicting file and directory paths in update archive')
    return file_paths


def _sha256_file(path):
    digest = hashlib.sha256()
    with open(path, 'rb') as stream:
        for chunk in iter(lambda: stream.read(1 << 20), b''):
            digest.update(chunk)
    return digest.hexdigest()


def _sha256_zip_member(zf, info):
    digest = hashlib.sha256()
    with zf.open(info) as stream:
        for chunk in iter(lambda: stream.read(1 << 20), b''):
            digest.update(chunk)
    return digest.hexdigest()


def _inside_overlay(root_real, path):
    parent_real = os.path.realpath(os.path.dirname(path))
    try:
        return os.path.commonpath([root_real, parent_real]) == root_real
    except ValueError:
        return False


def apply_archive(overlay, zip_path, sha, bundled_requirements_path=None):
    """Validate and apply an update ZIP to overlay. Nothing is written until validation passes."""
    _check_sha(sha)
    overlay = os.path.abspath(overlay)
    requirements_path = (bundled_requirements_path
                         or os.environ.get('SSBU_BUNDLED_REQUIREMENTS')
                         or os.path.join(bundled_root(), 'requirements.txt'))
    try:
        with zipfile.ZipFile(zip_path) as zf:
            bad = zf.testzip()
            if bad is not None:
                raise UpdateError('Corrupt file in update archive: %s' % bad)
            files = _validate_archive(zf)
            try:
                archive_requirements = zf.read(files['requirements.txt'])
            except KeyError:
                raise UpdateError('The update archive has no requirements.txt') from None
            except (OSError, RuntimeError, zipfile.BadZipFile) as error:
                raise UpdateError('Corrupt update archive: %s' % error) from error
            try:
                with open(requirements_path, 'rb') as stream:
                    bundled_requirements = stream.read()
            except OSError as error:
                raise UpdateError('Could not read the bundled requirements.txt: %s' % error) from error
            if archive_requirements != bundled_requirements:
                raise UpdateError('This update needs a newer Flatpak')

            archive_hashes = {}
            for rel, info in files.items():
                try:
                    archive_hashes[rel] = _sha256_zip_member(zf, info)
                except (OSError, RuntimeError, zipfile.BadZipFile) as error:
                    raise UpdateError('Corrupt update archive: %s' % error) from error

            applied = {rel: info for rel, info in files.items() if not _is_protected(rel)}
            skipped_protected = len(files) - len(applied)
            root_real = os.path.realpath(overlay)
            old_manifest = read_manifest(overlay)
            old_files = old_manifest.get('files') if isinstance(old_manifest.get('files'), dict) else {}

            writes = []
            for rel in sorted(applied):
                dst = os.path.join(overlay, rel.replace('/', os.sep))
                if not _inside_overlay(root_real, dst):
                    raise UpdateError('Refusing to write outside the source overlay: %s' % rel)
                if os.path.isdir(dst):
                    raise UpdateError('A directory blocks the updated file: %s' % rel)
                existing = _sha256_file(dst) if os.path.isfile(dst) else None
                if existing != archive_hashes[rel]:
                    writes.append((rel, dst, existing is not None))

            deletions = []
            for rel in sorted(old_files):
                if not isinstance(rel, str) or rel in applied or _is_protected(rel):
                    continue
                try:
                    _safe_rel(rel)
                except UpdateError:
                    continue
                dst = os.path.join(overlay, rel.replace('/', os.sep))
                if _inside_overlay(root_real, dst) and os.path.isfile(dst):
                    deletions.append((rel, dst))

            added = updated = 0
            for rel, dst, existed in writes:
                temporary = dst + '.upd_tmp'
                try:
                    os.makedirs(os.path.dirname(dst), exist_ok=True)
                    digest = hashlib.sha256()
                    with zf.open(applied[rel]) as source, open(temporary, 'wb') as target:
                        for chunk in iter(lambda: source.read(1 << 20), b''):
                            digest.update(chunk)
                            target.write(chunk)
                    if digest.hexdigest() != archive_hashes[rel]:
                        raise UpdateError('Archive content changed while applying: %s' % rel)
                    mode = (applied[rel].external_attr >> 16) & 0o777
                    if mode:
                        os.chmod(temporary, mode)
                    os.replace(temporary, dst)
                except UpdateError:
                    try:
                        os.unlink(temporary)
                    except OSError:
                        pass
                    raise
                except (OSError, RuntimeError, zipfile.BadZipFile) as error:
                    try:
                        os.unlink(temporary)
                    except OSError:
                        pass
                    raise UpdateError('Could not write %s (%s)' % (rel, error)) from error
                if existed:
                    updated += 1
                else:
                    added += 1

            for rel, dst in deletions:
                try:
                    os.remove(dst)
                except FileNotFoundError:
                    pass
                except OSError as error:
                    raise UpdateError('Could not delete %s (%s)' % (rel, error)) from error

            manifest = {
                'host': UPDATE_HOST,
                'repo': UPDATE_REPO,
                'branch': UPDATE_BRANCH,
                'commit': sha,
                'updated': time.strftime('%Y-%m-%d %H:%M:%S'),
                'files': {rel: archive_hashes[rel] for rel in sorted(applied)},
            }
            try:
                write_manifest(overlay, manifest)
            except OSError as error:
                raise UpdateError('Could not write the update manifest: %s' % error) from error
            changed_paths = sorted({rel for rel, _, _ in writes} | {rel for rel, _ in deletions})
            return {
                'added': added,
                'updated': updated,
                'unchanged': len(applied) - len(writes),
                'deleted': len(deletions),
                'protected': skipped_protected,
                'changed': changed_paths,
            }
    except UpdateError:
        raise
    except (zipfile.BadZipFile, OSError) as error:
        raise UpdateError('Invalid update archive: %s' % error) from error


def _load_module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    if spec is None or spec.loader is None:
        raise UpdateError('Could not load %s' % path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def _runtime_module(overlay):
    return _load_module('ssbu_overlay_runtime', os.path.join(overlay, 'scripts', 'linux',
                                                             'prepare_current_runtime.py'))


def _install_module(overlay):
    return _load_module('ssbu_overlay_install_linux', os.path.join(overlay, 'scripts', 'linux',
                                                                    'install_linux.py'))


def rebuild_command(overlay, build, jobs):
    """Return (argv, env) to rebuild a stale Linux runtime/game setup, or None when nothing is needed."""
    if not build:
        return None
    if not os.path.isfile(os.path.join(build, 'state.json')):
        return None
    if not os.path.isfile(os.path.join(build, 'work', 'ssbu_native')):
        return None
    try:
        runtime = _runtime_module(overlay)
        current, _reason = runtime.status(build)
        if runtime.needs_game_setup(build):
            dump_options = []
            try:
                with open(os.path.join(build, 'state.json'), encoding='utf-8') as stream:
                    dump_paths = json.load(stream).get('dump') or {}
                for name in ('exefs', 'romfs', 'sysdata'):
                    if dump_paths.get(name):
                        dump_options += ['--' + name, dump_paths[name]]
            except (OSError, ValueError):
                pass
            root = bundled_root()
            command = [
                sys.executable, '-u', os.path.join(overlay, 'scripts', 'setup.py'),
                '--target', 'linux', '--build', build,
            ] + dump_options + [
                '--from', 'tables',
                '--imgui', os.path.join(root, 'imgui'),
                '--suyu', os.path.join(root, 'suyu'),
            ]
            if jobs:
                command += ['--jobs', str(jobs)]
        elif not current:
            command = [
                sys.executable, '-u', os.path.join(overlay, 'scripts', 'linux', 'prepare_current_runtime.py'),
                '--build', build,
            ]
            if jobs:
                command += ['--jobs', str(jobs)]
        else:
            return None
        storage = os.path.dirname(os.path.abspath(build))
        env = _install_module(overlay).build_env(storage)
        return command, env
    except UpdateError:
        raise
    except Exception as error:
        raise UpdateError('Could not prepare the rebuild: %s' % error) from error
