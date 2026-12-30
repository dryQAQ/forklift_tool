"""Readiness checks and authenticated access to the vehicle's file system."""

import base64
import hashlib
import ipaddress
import json
import os
import socket
import struct
import time
from dataclasses import dataclass
from pathlib import Path

import paramiko
import psutil


@dataclass(frozen=True)
class Endpoint:
    ip: str
    port: int

    @classmethod
    def from_inputs(cls, ip, port):
        address = str(ipaddress.ip_address(ip.strip()))
        port = int(port)
        if not 1 <= port <= 65535:
            raise ValueError('网关端口应在 1 到 65535 之间。')
        return cls(address, port)


@dataclass(frozen=True)
class Readiness:
    ant_running: bool
    gateway_online: bool
    gateway_detail: str
    config_candidates: tuple = ()

    @property
    def ready(self):
        return self.ant_running and self.gateway_online


def ant_processes():
    return [process for process in psutil.process_iter(['name', 'exe', 'cmdline'])
            if (process.info['name'] or '').lower() in ('ant_ui.exe', 'ant_ui')]


def ant_files(processes):
    candidates = []
    for process in processes:
        args = process.info['cmdline'] or []
        explicit = ''
        for index, arg in enumerate(args):
            if arg == '--config' and index + 1 < len(args):
                explicit = args[index + 1]
                break
            if arg.startswith('--config='):
                explicit = arg.split('=', 1)[1]
                break
        try:
            working_dir = Path(process.cwd())
        except (psutil.Error, OSError):
            working_dir = None
        if explicit:
            override = Path(explicit)
            if override.is_absolute():
                candidates.append(override)
            elif working_dir is not None:
                candidates.append(working_dir / override)
        executable = process.info['exe']
        if executable:
            candidates.append(Path(executable).with_name('ant_ui.json'))
        if working_dir is not None:
            candidates.append(working_dir / 'ant_ui.json')
    if os.getenv('APPDATA'):
        candidates.append(Path(os.environ['APPDATA']) / 'forklift_nav_deploy' / 'ant_ui' / 'ant_ui.json')
    return tuple(dict.fromkeys(str(path) for path in candidates if path.is_file()))


MAGIC = b'\xaa\x55'


def receive_exact(connection, count, deadline):
    data = bytearray()
    while len(data) < count:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise TimeoutError('等待网关回复超时')
        connection.settimeout(remaining)
        chunk = connection.recv(min(count - len(data), 65536))
        if not chunk:
            raise ConnectionError('网关关闭了连接')
        data.extend(chunk)
    return data


def ping_once(endpoint, v2, timeout):
    timestamp = int(time.time() * 1000)
    seq = timestamp % 2147483647
    request = json.dumps({'topic': '/ant_ui/link', 'op': 'ping', 'msg_type': 'ant_ui/Ping',
                          'content': {'seq': seq, 'ts_ms': timestamp}}, separators=(',', ':')).encode()
    suffix = b'\x01' + b'\0' * 9 if v2 else b'\0' * 2
    deadline = time.monotonic() + timeout
    with socket.create_connection((endpoint.ip, endpoint.port), timeout) as connection:
        connection.sendall(struct.pack('>2sI', MAGIC, len(request)) + suffix + request)
        while True:
            header = receive_exact(connection, 6 + len(suffix), deadline)
            magic, length = struct.unpack('>2sI', header[:6])
            if magic != MAGIC or not 0 < length <= 4 * 1024 * 1024:
                raise ValueError('端口回复的总线帧无效')
            body = receive_exact(connection, length, deadline)
            try:
                envelope = json.loads(body)
            except (UnicodeError, ValueError):
                continue
            if not isinstance(envelope, dict) or envelope.get('op') != 'pong':
                continue
            content = envelope.get('content')
            if (envelope.get('topic') == '/ant_ui/link' and isinstance(content, dict)
                    and content.get('seq') == seq and content.get('ts_ms') == timestamp):
                return


def probe_gateway(endpoint):
    error = ''
    for v2 in (False, True):
        try:
            ping_once(endpoint, v2, 1.6)
            return True, '在线 · ' + ('V2' if v2 else 'Pong 已验证')
        except (OSError, ValueError) as exc:
            error = str(exc) or '连接超时'
    return False, f'离线 · {error}'


def readiness(endpoint):
    processes = ant_processes()
    online, detail = probe_gateway(endpoint) if endpoint else (False, '等待连接')
    return Readiness(bool(processes), online, detail, ant_files(processes))


def require_ready(endpoint):
    if not ant_processes():
        raise ConnectionError('请先启动 ant_ui.exe。')
    online, detail = probe_gateway(endpoint)
    if not online:
        raise ConnectionError(f'请启动所选 IP 上的车体网关。{detail}')


@dataclass(frozen=True, repr=False)
class SshOptions:
    host: str
    port: int
    user: str
    password: str = ''
    identity: str = ''


class UnknownHostKey(paramiko.SSHException):
    def __init__(self, hostname, key):
        super().__init__(hostname)
        self.hostname = hostname
        self.key = key
        digest = hashlib.sha256(key.asbytes()).digest()
        self.fingerprint = 'SHA256:' + base64.b64encode(digest).decode().rstrip('=')


class HostKeyPolicy(paramiko.MissingHostKeyPolicy):
    def __init__(self, approved):
        self.approved = approved

    def missing_host_key(self, client, hostname, key):
        approved_key = self.approved.get(hostname)
        if approved_key is None:
            raise UnknownHostKey(hostname, key)
        if key != approved_key:
            raise ValueError('SSH 主机密钥已变化，请与车体管理员核对。')


class SshAccess:
    def __init__(self, options, approved):
        self.options = options
        self.approved = approved

    def connect(self):
        client = paramiko.SSHClient()
        try:
            client.load_system_host_keys()
            client.set_missing_host_key_policy(HostKeyPolicy(self.approved))
            client.connect(self.options.host, port=self.options.port, username=self.options.user,
                           password=self.options.password or None,
                           key_filename=self.options.identity or None,
                           timeout=5, banner_timeout=5, auth_timeout=5, channel_timeout=6)
            sftp = client.open_sftp()
            sftp.get_channel().settimeout(8)
            return client, sftp
        except BaseException:
            client.close()
            raise
