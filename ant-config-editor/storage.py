"""Read and atomically replace the selected local or SFTP configuration."""

import os
import posixpath
import stat
from contextlib import contextmanager
from dataclasses import dataclass
from datetime import datetime
from pathlib import Path
from uuid import uuid4


MAX_BYTES = 16 * 1024 * 1024


def read_config(stream):
    data = stream.read(MAX_BYTES + 1)
    if len(data) > MAX_BYTES:
        raise ValueError('配置文件大小超过 16 MiB。')
    return data


def assert_unchanged(actual, original):
    if actual != original:
        raise ValueError('文件在打开后已被其他程序修改。请保留需要的改动，重新读取文件后再编辑。')


def paths_for(path):
    stamp = datetime.now().strftime('%Y%m%d-%H%M%S')
    nonce = uuid4().hex[:12]
    name = posixpath.basename(path.replace('\\', '/'))
    return f'.{name}.{nonce}.tmp', f'{name}.bak-{stamp}-{nonce}', f'.{name}.ant-config.lock'


@dataclass(frozen=True)
class LocalTarget:
    path: Path

    @classmethod
    def select(cls, path):
        return cls(Path(path).resolve(strict=True))

    @property
    def label(self):
        return str(self.path)

    def read(self):
        if not stat.S_ISREG(self.path.lstat().st_mode):
            raise ValueError('请选择配置文件。')
        with self.path.open('rb') as stream:
            return read_config(stream)

    def write(self, data, original, ensure_online):
        temporary, backup, lock = (self.path.with_name(name) for name in paths_for(self.label))
        try:
            lock.touch(exist_ok=False)
        except FileExistsError:
            raise ValueError(f'此文件已有写入锁：{lock}') from None
        try:
            assert_unchanged(self.read(), original)
            mode = stat.S_IMODE(self.path.stat().st_mode)
            if not mode & stat.S_IWUSR:
                raise PermissionError('原配置文件是只读文件。')
            for output, contents in ((temporary, data), (backup, original)):
                flags = os.O_WRONLY | os.O_CREAT | os.O_EXCL | getattr(os, 'O_BINARY', 0)
                fd = os.open(output, flags, 0o600)
                with os.fdopen(fd, 'wb') as stream:
                    stream.write(contents)
                    stream.flush()
                    os.fsync(stream.fileno())
                output.chmod(mode)
            ensure_online()
            assert_unchanged(self.read(), original)
            os.replace(temporary, self.path)
        finally:
            temporary.unlink(missing_ok=True)
            lock.unlink(missing_ok=True)
        return str(backup)


@contextmanager
def sftp_session(access):
    client, sftp = access.connect()
    try:
        yield sftp
    finally:
        try:
            sftp.close()
        finally:
            client.close()


def remote_path(sftp, path):
    if path == '~' or path.startswith('~/'):
        return posixpath.join(sftp.normalize('.'), path[2:])
    if not path.startswith('/'):
        raise ValueError('请输入以 / 或 ~/ 开头的车体路径。')
    return path


def list_sftp(access, directory):
    with sftp_session(access) as sftp:
        if not directory:
            home = sftp.normalize('.')
            options = ('~/.config/windows_bus_gateway', '~/.config/forklift_nav_deploy')
            for option in options:
                try:
                    sftp.stat(posixpath.join(remote_path(sftp, option), 'bus.yaml'))
                except (FileNotFoundError, PermissionError):
                    continue
                directory = option
                break
            directory = directory or home
        current = sftp.normalize(remote_path(sftp, directory))
        entries = sftp.listdir_attr(current)
        results = [(entry.filename, stat.S_ISDIR(entry.st_mode), stat.S_ISLNK(entry.st_mode))
                   for entry in entries]
    return current, sorted(results, key=lambda entry: (not entry[1], entry[0].casefold()))


@dataclass(frozen=True)
class RemoteTarget:
    access: object
    path: str
    resolved_path: str

    @property
    def label(self):
        opts = self.access.options
        host = f'[{opts.host}]' if ':' in opts.host else opts.host
        return f'sftp://{opts.user}@{host}:{opts.port}{self.resolved_path}'

    @classmethod
    def select(cls, access, path):
        with sftp_session(access) as sftp:
            path = remote_path(sftp, path)
            resolved = sftp.normalize(path)
            return cls(access, path, resolved), cls.read_path(sftp, resolved)

    @staticmethod
    def read_path(sftp, path):
        if not stat.S_ISREG(sftp.stat(path).st_mode):
            raise ValueError('请选择普通配置文件。')
        with sftp.open(path, 'rb') as stream:
            return read_config(stream)

    def verified_path(self, sftp):
        if sftp.normalize(self.path) != self.resolved_path:
            raise ValueError('所选符号链接的目标已变化，请重新选择配置文件。')
        return self.resolved_path

    def read(self):
        with sftp_session(self.access) as sftp:
            return self.read_path(sftp, self.verified_path(sftp))

    def write(self, data, original, ensure_online):
        with sftp_session(self.access) as sftp:
            path = self.verified_path(sftp)
            folder = posixpath.dirname(path)
            temporary, backup, lock = (posixpath.join(folder, name) for name in paths_for(path))
            with sftp.open(lock, 'wx'):
                pass
            prepared = False
            try:
                assert_unchanged(self.read_path(sftp, path), original)
                metadata = sftp.stat(path)
                self.write_new(sftp, temporary, data, metadata)
                prepared = True
                self.write_new(sftp, backup, original, metadata)
                ensure_online()
                assert_unchanged(self.read_path(sftp, self.verified_path(sftp)), original)
                sftp.posix_rename(temporary, path)
                prepared = False
            finally:
                if prepared:
                    self.cleanup(sftp, temporary)
                self.cleanup(sftp, lock)
        return backup

    @staticmethod
    def cleanup(sftp, path):
        # A lost SSH connection may leave a staging file or lock on the vehicle.
        try:
            sftp.remove(path)
        except (OSError, EOFError):
            pass

    @classmethod
    def write_new(cls, sftp, path, data, metadata):
        stream = sftp.open(path, 'wx')
        try:
            with stream:
                sftp.chmod(path, 0o600)
                stream.write(data)
                stream.flush()
            current = sftp.stat(path)
            if (current.st_uid, current.st_gid) != (metadata.st_uid, metadata.st_gid):
                sftp.chown(path, metadata.st_uid, metadata.st_gid)
            sftp.chmod(path, stat.S_IMODE(metadata.st_mode))
        except BaseException:
            cls.cleanup(sftp, path)
            raise
