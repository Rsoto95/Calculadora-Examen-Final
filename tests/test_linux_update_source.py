#!/usr/bin/env python3
"""Game-free, no-network checks of scripts/linux/update_source.py and the Flatpak bootstrap."""
import hashlib
import json
import os
import queue
import stat
import subprocess
import sys
import tempfile
import zipfile
from unittest import mock

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO, 'scripts', 'linux'))
import update_source as u  # noqa: E402
import launcher as l  # noqa: E402

SHA = 'a' * 40
SHA2 = 'b' * 40
REQUIREMENTS = b'pillow==1\npyyaml==2\n'


def write_zip(path, files, top='repo-main', extra=None):
    """files: {relative_path: bytes}; extra: callable(zf) for special entries."""
    with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED) as zf:
        for rel, data in files.items():
            info = zipfile.ZipInfo(top + '/' + rel if top else rel)
            info.external_attr = (stat.S_IFREG | 0o644) << 16
            zf.writestr(info, data)
        if extra:
            extra(zf)
    return path


def valid_files(**overrides):
    files = {
        'scripts/setup.py': b'print("setup")\n',
        'requirements.txt': REQUIREMENTS,
    }
    files.update(overrides)
    return files


def test_host_constants_and_api():
    assert u.UPDATE_HOST == 'github'
    assert u.UPDATE_REPO == 'Rsoto95/Calculadora-Examen-Final'
    assert u.UPDATE_BRANCH == 'main'
    assert u.archive_url(SHA) == 'https://github.com/Rsoto95/Calculadora-Examen-Final/archive/%s.zip' % SHA

    response = mock.Mock()
    response.read.return_value = json.dumps({'sha': SHA}).encode()
    response.__enter__ = mock.Mock(return_value=response)
    response.__exit__ = mock.Mock(return_value=False)
    with mock.patch('urllib.request.urlopen', return_value=response) as urlopen:
        assert u.latest_commit(timeout=5) == SHA
        request = urlopen.call_args[0][0]
        assert request.full_url == 'https://api.github.com/repos/%s/commits/%s' % (u.UPDATE_REPO, u.UPDATE_BRANCH)
        assert urlopen.call_args[1]['timeout'] == 5

    bad = mock.Mock()
    bad.read.return_value = json.dumps({'sha': 'not-a-sha'}).encode()
    bad.__enter__ = mock.Mock(return_value=bad)
    bad.__exit__ = mock.Mock(return_value=False)
    with mock.patch('urllib.request.urlopen', return_value=bad):
        try:
            u.latest_commit()
            raise AssertionError('malformed SHA accepted')
        except u.UpdateError:
            pass

    with mock.patch('urllib.request.urlopen', side_effect=OSError('offline')):
        try:
            u.latest_commit()
            raise AssertionError('network error did not raise UpdateError')
        except u.UpdateError as error:
            assert 'Could not check' in str(error)


def test_download_archive_mocked():
    class Response:
        def __init__(self, chunks):
            self.chunks = list(chunks)

        def __enter__(self):
            return self

        def __exit__(self, *_):
            return False

        def read(self, _size):
            return self.chunks.pop(0) if self.chunks else b''

    with tempfile.TemporaryDirectory() as tmp:
        with mock.patch('urllib.request.urlopen', return_value=Response([b'abc', b'def'])):
            path = u.download_archive(SHA, tmp)
        assert os.path.dirname(path) == tmp
        with open(path, 'rb') as stream:
            assert stream.read() == b'abcdef'
        os.unlink(path)
        with mock.patch.object(u, 'MAX_ARCHIVE_BYTES', 4), \
                mock.patch('urllib.request.urlopen', return_value=Response([b'abc', b'def'])):
            try:
                u.download_archive(SHA, tmp)
                raise AssertionError('large archive accepted')
            except u.UpdateError as error:
                assert 'too large' in str(error)
        assert not [n for n in os.listdir(tmp) if n.startswith('ssbu-update-')]


def test_apply_archive():
    with tempfile.TemporaryDirectory() as tmp:
        overlay = os.path.join(tmp, 'src')
        os.makedirs(os.path.join(overlay, 'scripts'))
        os.makedirs(os.path.join(overlay, 'media'))
        for rel, data in (
            ('scripts/old.py', b'old'), ('scripts/dropped.py', b'gone'), ('media/keep.png', b'same'),
            ('unrelated.txt', b'mine'), ('build-linux/artifact', b'build'), ('config/keep', b'config'),
            ('userdata/save/save.bin', b'save'), ('saves/s.dat', b's'), ('deps/lib', b'dep'),
        ):
            path = os.path.join(overlay, rel)
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, 'wb') as stream:
                stream.write(data)
        u.write_manifest(overlay, {'commit': SHA, 'files': {
            'scripts/old.py': hashlib.sha256(b'old').hexdigest(),
            'scripts/dropped.py': hashlib.sha256(b'gone').hexdigest(),
            'config/keep': hashlib.sha256(b'config').hexdigest(),
        }})
        requirements = os.path.join(tmp, 'requirements.txt')
        with open(requirements, 'wb') as stream:
            stream.write(REQUIREMENTS)
        zip_path = os.path.join(tmp, 'update.zip')
        write_zip(zip_path, {
            'scripts/setup.py': b'print("setup")\n',
            'scripts/old.py': b'new',
            'scripts/new.py': b'added',
            'media/keep.png': b'same',
            'requirements.txt': REQUIREMENTS,
            'build/evil': b'never',
            'config/evil': b'never',
        })
        result = u.apply_archive(overlay, zip_path, SHA2, requirements)
        assert result['added'] == 3, result
        assert result['updated'] == 1, result
        assert result['unchanged'] == 1, result
        assert result['deleted'] == 1, result
        assert result['protected'] == 2, result
        assert result['changed'] == ['requirements.txt', 'scripts/dropped.py', 'scripts/new.py',
                                     'scripts/old.py', 'scripts/setup.py'], result
        with open(os.path.join(overlay, 'scripts/old.py'), 'rb') as stream:
            assert stream.read() == b'new'
        assert not os.path.exists(os.path.join(overlay, 'scripts/dropped.py'))
        assert not os.path.exists(os.path.join(overlay, 'build/evil'))
        assert not os.path.exists(os.path.join(overlay, 'config/evil'))
        for rel, data in (('build-linux/artifact', b'build'), ('config/keep', b'config'),
                          ('userdata/save/save.bin', b'save'), ('saves/s.dat', b's'),
                          ('deps/lib', b'dep'), ('unrelated.txt', b'mine')):
            with open(os.path.join(overlay, rel), 'rb') as stream:
                assert stream.read() == data, rel
        manifest = u.read_manifest(overlay)
        assert manifest['commit'] == SHA2
        assert manifest['host'] == u.UPDATE_HOST and manifest['repo'] == u.UPDATE_REPO
        assert manifest['branch'] == u.UPDATE_BRANCH
        assert 'build/evil' not in manifest['files'] and 'config/evil' not in manifest['files']
        assert manifest['files']['scripts/new.py'] == hashlib.sha256(b'added').hexdigest()
        assert u.current_version(overlay) == SHA2


def test_first_update_deletes_nothing():
    with tempfile.TemporaryDirectory() as tmp:
        overlay = os.path.join(tmp, 'src')
        os.makedirs(overlay)
        with open(os.path.join(overlay, 'unrelated.txt'), 'wb') as stream:
            stream.write(b'mine')
        requirements = os.path.join(tmp, 'requirements.txt')
        with open(requirements, 'wb') as stream:
            stream.write(REQUIREMENTS)
        zip_path = write_zip(os.path.join(tmp, 'u.zip'), valid_files())
        result = u.apply_archive(overlay, zip_path, SHA, requirements)
        assert result['deleted'] == 0
        assert result['added'] == 2
        assert os.path.isfile(os.path.join(overlay, 'unrelated.txt'))
        assert u.current_version(overlay) == SHA
        assert u.current_version(os.path.join(tmp, 'nothing')) == 'bundled'


def test_requirements_mismatch():
    with tempfile.TemporaryDirectory() as tmp:
        overlay = os.path.join(tmp, 'src')
        os.makedirs(os.path.join(overlay, 'scripts'))
        with open(os.path.join(overlay, 'scripts/old.py'), 'wb') as stream:
            stream.write(b'old')
        u.write_manifest(overlay, {'commit': SHA, 'files': {'scripts/old.py': 'x'}})
        requirements = os.path.join(tmp, 'requirements.txt')
        with open(requirements, 'wb') as stream:
            stream.write(REQUIREMENTS)
        zip_path = write_zip(os.path.join(tmp, 'u.zip'), valid_files(**{'requirements.txt': b'new-package==9\n'}))
        try:
            u.apply_archive(overlay, zip_path, SHA2, requirements)
            raise AssertionError('requirements mismatch accepted')
        except u.UpdateError as error:
            assert 'newer Flatpak' in str(error)
        with open(os.path.join(overlay, 'scripts/old.py'), 'rb') as stream:
            assert stream.read() == b'old'
        assert not os.path.exists(os.path.join(overlay, 'scripts/setup.py'))
        assert u.read_manifest(overlay)['commit'] == SHA


def test_invalid_archives():
    with tempfile.TemporaryDirectory() as tmp:
        requirements = os.path.join(tmp, 'requirements.txt')
        with open(requirements, 'wb') as stream:
            stream.write(REQUIREMENTS)
        overlay = os.path.join(tmp, 'src')
        os.makedirs(overlay)
        sentinel = os.path.join(overlay, 'keep.txt')
        with open(sentinel, 'wb') as stream:
            stream.write(b'keep')

        corrupt = os.path.join(tmp, 'corrupt.zip')
        with open(corrupt, 'wb') as stream:
            stream.write(b'not a zip')
        two_tops = write_zip(os.path.join(tmp, 'two.zip'), {'scripts/setup.py': b'x'})
        with zipfile.ZipFile(two_tops, 'a') as zf:
            info = zipfile.ZipInfo('other/file.txt')
            info.external_attr = (stat.S_IFREG | 0o644) << 16
            zf.writestr(info, b'x')
        no_setup = write_zip(os.path.join(tmp, 'nosetup.zip'), {'scripts/other.py': b'x',
                                                                'requirements.txt': REQUIREMENTS})
        traversal = write_zip(os.path.join(tmp, 'trav.zip'), valid_files())
        with zipfile.ZipFile(traversal, 'a') as zf:
            info = zipfile.ZipInfo('repo-main/../evil.txt')
            info.external_attr = (stat.S_IFREG | 0o644) << 16
            zf.writestr(info, b'x')
        absolute = write_zip(os.path.join(tmp, 'abs.zip'), valid_files())
        with zipfile.ZipFile(absolute, 'a') as zf:
            info = zipfile.ZipInfo('/tmp/evil.txt')
            info.external_attr = (stat.S_IFREG | 0o644) << 16
            zf.writestr(info, b'x')
        symlink = write_zip(os.path.join(tmp, 'link.zip'), valid_files())
        with zipfile.ZipFile(symlink, 'a') as zf:
            info = zipfile.ZipInfo('repo-main/link')
            info.external_attr = (stat.S_IFLNK | 0o777) << 16
            zf.writestr(info, b'/etc/passwd')
        empty = os.path.join(tmp, 'empty.zip')
        with zipfile.ZipFile(empty, 'w'):
            pass
        for label, bad in (('corrupt', corrupt), ('two tops', two_tops), ('no setup', no_setup),
                           ('traversal', traversal), ('absolute', absolute), ('symlink', symlink),
                           ('empty', empty)):
            try:
                u.apply_archive(overlay, bad, SHA, requirements)
                raise AssertionError('%s archive accepted' % label)
            except u.UpdateError:
                pass
            with open(sentinel, 'rb') as stream:
                assert stream.read() == b'keep', label
            assert os.listdir(overlay) == ['keep.txt'], label
            assert u.read_manifest(overlay) == {}, label


def test_same_commit_is_up_to_date():
    app = object.__new__(l.Launcher)
    app.q = queue.Queue()
    with mock.patch.object(u, 'latest_commit', return_value=SHA), \
            mock.patch.object(u, 'download_archive', side_effect=AssertionError('downloaded')):
        app._update_worker('/tmp/overlay', None, 4, SHA, '/tmp/requirements.txt')
    kind, value = app.q.get_nowait()
    assert kind == 'update_done' and value == (SHA, 'up_to_date'), (kind, value)


def test_rebuild_decisions():
    with tempfile.TemporaryDirectory() as tmp:
        overlay = os.path.join(tmp, 'src')
        build = os.path.join(tmp, 'storage', 'build-linux')
        os.makedirs(os.path.join(overlay, 'scripts', 'linux'))
        os.makedirs(os.path.join(build, 'work'))
        with open(os.path.join(build, 'state.json'), 'w', encoding='utf-8') as stream:
            json.dump({'dump': {'exefs': '/d/exefs', 'romfs': '/d/romfs', 'sysdata': '/d/sysdata'}}, stream)
        with open(os.path.join(build, 'work', 'ssbu_native'), 'wb') as stream:
            stream.write(b'exe')

        assert u.rebuild_command(overlay, os.path.join(tmp, 'missing'), 4) is None
        no_state = os.path.join(tmp, 'state-less')
        os.makedirs(os.path.join(no_state, 'work'))
        assert u.rebuild_command(overlay, no_state, 4) is None
        no_exe = os.path.join(tmp, 'exe-less')
        os.makedirs(os.path.join(no_exe, 'work'))
        with open(os.path.join(no_exe, 'state.json'), 'w', encoding='utf-8') as stream:
            stream.write('{}')
        assert u.rebuild_command(overlay, no_exe, 4) is None

        runtime = mock.Mock()
        runtime.status.return_value = (False, 'runtime sources changed')
        runtime.needs_game_setup.return_value = True
        installer = mock.Mock()
        installer.build_env.return_value = {'IMGUI_ROOT': '/app/share/ssbu/imgui'}
        with mock.patch.object(u, '_runtime_module', return_value=runtime), \
                mock.patch.object(u, '_install_module', return_value=installer):
            command, env = u.rebuild_command(overlay, build, 7)
        assert command[0] == sys.executable and command[1] == '-u'
        assert command[2] == os.path.join(overlay, 'scripts', 'setup.py')
        assert command[command.index('--target') + 1] == 'linux'
        assert command[command.index('--build') + 1] == build
        assert command[command.index('--exefs') + 1] == '/d/exefs'
        assert command[command.index('--romfs') + 1] == '/d/romfs'
        assert command[command.index('--sysdata') + 1] == '/d/sysdata'
        assert command[command.index('--from') + 1] == 'tables'
        assert command[command.index('--imgui') + 1] == os.path.join(u.bundled_root(), 'imgui')
        assert command[command.index('--suyu') + 1] == os.path.join(u.bundled_root(), 'suyu')
        assert command[command.index('--jobs') + 1] == '7'
        assert env == installer.build_env.return_value
        installer.build_env.assert_called_once_with(os.path.dirname(build))

        runtime.status.return_value = (False, 'runtime sources changed')
        runtime.needs_game_setup.return_value = False
        with mock.patch.object(u, '_runtime_module', return_value=runtime), \
                mock.patch.object(u, '_install_module', return_value=installer):
            command, env = u.rebuild_command(overlay, build, 7)
        assert command[2] == os.path.join(overlay, 'scripts', 'linux', 'prepare_current_runtime.py')
        assert command[command.index('--build') + 1] == build
        assert command[command.index('--jobs') + 1] == '7'
        assert env == installer.build_env.return_value

        runtime.status.return_value = (True, 'matches')
        runtime.needs_game_setup.return_value = False
        with mock.patch.object(u, '_runtime_module', return_value=runtime), \
                mock.patch.object(u, '_install_module', return_value=installer):
            assert u.rebuild_command(overlay, build, 7) is None


FAKE_LAUNCHER = """import os, sys
def main():
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    print(__LABEL__ + root + ':' + ','.join(sys.argv[1:]))
    return 0
"""


def make_fake_bundle(root):
    os.makedirs(os.path.join(root, 'scripts', 'linux'))
    os.makedirs(os.path.join(root, 'scripts', '__pycache__'))
    with open(os.path.join(root, 'scripts', '__pycache__', 'junk.pyc'), 'wb') as stream:
        stream.write(b'junk')
    with open(os.path.join(root, 'scripts', 'linux', '__init__.py'), 'w', encoding='utf-8') as stream:
        stream.write('')
    with open(os.path.join(root, 'scripts', 'linux', 'launcher.py'), 'w', encoding='utf-8') as stream:
        stream.write(FAKE_LAUNCHER.replace('__LABEL__', repr('FAKE:')))
    for name in ('runtime', 'fighter_sdk', 'tools', 'tests', 'mods', 'media'):
        os.makedirs(os.path.join(root, name))
    os.makedirs(os.path.join(root, 'imgui'))
    os.makedirs(os.path.join(root, 'suyu'))
    with open(os.path.join(root, 'requirements.txt'), 'wb') as stream:
        stream.write(REQUIREMENTS)
    with open(os.path.join(root, 'LICENSE'), 'wb') as stream:
        stream.write(b'license')


def run_bootstrap(data, bundle, *args):
    env = dict(os.environ, SSBU_DATA_DIR=data, SSBU_BUNDLED_ROOT=bundle,
               FLATPAK_ID='io.test.App', PYTHONDONTWRITEBYTECODE='1')
    script = os.path.join(REPO, 'packaging', 'flatpak', 'ssbu-launcher')
    return subprocess.run([sys.executable, script] + list(args), env=env,
                          capture_output=True, text=True, timeout=30)


def test_bootstrap():
    with tempfile.TemporaryDirectory() as tmp:
        data = os.path.join(tmp, 'data')
        bundle = os.path.join(tmp, 'bundle')
        make_fake_bundle(bundle)
        result = run_bootstrap(data, bundle, '--flag')
        assert result.returncode == 0, result.stderr
        overlay = os.path.join(data, 'src')
        assert result.stdout.strip() == 'FAKE:%s:--flag' % overlay, (result.stdout, result.stderr)
        for name in ('scripts', 'runtime', 'fighter_sdk', 'tools', 'tests', 'mods', 'media',
                     'requirements.txt', 'LICENSE'):
            assert os.path.exists(os.path.join(overlay, name)), name
        assert not os.path.exists(os.path.join(overlay, 'imgui'))
        assert not os.path.exists(os.path.join(overlay, 'suyu'))
        assert not os.path.exists(os.path.join(overlay, 'scripts', '__pycache__'))
        assert not [n for n in os.listdir(data) if n.startswith('.src-')]

        with open(os.path.join(overlay, 'scripts', 'linux', 'launcher.py'), 'w', encoding='utf-8') as stream:
            stream.write(FAKE_LAUNCHER.replace('__LABEL__', repr('FAKE2:')))
        result = run_bootstrap(data, bundle)
        assert result.returncode == 0, result.stderr
        assert result.stdout.strip() == 'FAKE2:%s:' % overlay, result.stdout

        broken_data = os.path.join(tmp, 'broken-data')
        broken_overlay = os.path.join(broken_data, 'src')
        os.makedirs(os.path.join(broken_overlay, 'scripts', 'linux'))
        with open(os.path.join(broken_overlay, 'scripts', 'linux', '__init__.py'), 'w', encoding='utf-8') as stream:
            stream.write('')
        with open(os.path.join(broken_overlay, 'scripts', 'linux', 'launcher.py'), 'w', encoding='utf-8') as stream:
            stream.write('raise RuntimeError("broken")\n')
        result = run_bootstrap(broken_data, bundle)
        assert result.returncode == 0, result.stderr
        assert result.stdout.strip() == 'FAKE:%s:' % bundle, (result.stdout, result.stderr)
        with open(os.path.join(broken_overlay, 'scripts', 'linux', 'launcher.py'), encoding='utf-8') as stream:
            assert 'broken' in stream.read()


if __name__ == '__main__':
    test_host_constants_and_api()
    test_download_archive_mocked()
    test_apply_archive()
    test_first_update_deletes_nothing()
    test_requirements_mismatch()
    test_invalid_archives()
    test_same_commit_is_up_to_date()
    test_rebuild_decisions()
    test_bootstrap()
    print('test_linux_update_source: ok')
