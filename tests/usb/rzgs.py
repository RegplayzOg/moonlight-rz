import json
import os
import re
import socket
import ssl
import struct
import subprocess
import sys
import threading
import time
import urllib.parse


class Pc:
    def __init__(self, folder):
        self.folder = folder
        self.lock = threading.RLock()
        self.mode = 'ok'
        self.attach = ['ok']
        self.eject = 'ok'
        self.devices = {}
        self.failed = []
        self.count = 0
        self.door = None
        self.port = 0
        self.context = None

    def tell(self, *words):
        with self.lock:
            print(*words, flush=True)


def make_certificate(folder, name):
    paths = [os.path.join(folder, name + end) for end in ('.crt', '.key', '.der')]
    subprocess.run(['openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-days', '30', '-subj', f'/CN=test {name}',
                    '-keyout', paths[1], '-out', paths[0]], check=True, stderr=subprocess.DEVNULL)
    subprocess.run(['openssl', 'x509', '-in', paths[0], '-outform', 'DER', '-out', paths[2]], check=True)
    return paths


def whole(connection, size):
    data = b''
    while len(data) < size:
        piece = connection.recv(size - len(data))
        if not piece:
            raise ConnectionError('closed')
        data += piece
    return data


def reply(connection, status, body, fields=''):
    data = json.dumps(body).encode()
    connection.sendall(f'HTTP/1.1 {status} X\r\nContent-Type: application/json\r\nContent-Length: {len(data)}\r\n{fields}Connection: close\r\n\r\n'.encode() + data)


def status(pc):
    if pc.mode == 'denied':
        return {'version': 1, 'allowed': False, 'driver': 'ready', 'driver_version': '1', 'devices': []}
    driver = pc.mode if pc.mode in ('missing', 'broken') else 'ready'
    with pc.lock:
        devices = [{'id': key, 'busid': one['busid'], 'name': one['name'], 'state': one['state'], 'error': ''} for key, one in pc.devices.items()]
        devices += pc.failed
    return {'version': 1, 'allowed': True, 'driver': driver, 'driver_version': '1', 'devices': devices}


def talk(pc, connection, key, device):
    connection.sendall(struct.pack('>HHI32s', 0x0111, 0x8003, 0, device['busid'].encode()))
    answer = whole(connection, 320)
    if answer[:8] != b'\x01\x11\x00\x03\x00\x00\x00\x00' or answer[264:296].rstrip(b'\0') != device['busid'].encode():
        pc.tell('bad', 'import')
        return
    connection.sendall(struct.pack('>IIIIIIiiII8s', 1, 1, 0x10002, 1, 0, 0, 18, 0, 0xffffffff, 0, bytes([0x80, 6, 0, 1, 0, 0, 18, 0])))
    head = struct.unpack('>IIIIIiIiiI8x', whole(connection, 48))
    data = whole(connection, head[6])
    if head[0] != 3 or head[1] != 1 or head[5] != 0 or len(data) != 18:
        pc.tell('bad', 'descriptor')
        return
    device['state'] = 'ready'
    pc.tell('ready', device['busid'])
    while connection.recv(4096):
        pass


def speed(args):
    given = [args.get(key) for key in ('vendor', 'product', 'chunk')]
    if given == [None, None, None]:
        return 'none'
    if None in given or args['kind'] != 'storage' or not all(re.fullmatch('[0-9a-fA-F]{4}', one) for one in given[:2]):
        return ''
    if not re.fullmatch('[1-9][0-9]{4,6}', given[2]) or int(given[2]) % 4096 or not 65536 < int(given[2]) <= 1048576:
        return ''
    return ' '.join(given)


def plug(pc, connection, args, fields):
    if fields.get('upgrade') != 'rz-usb' or fields.get('connection', '').lower() != 'upgrade':
        reply(connection, 400, {'error': 'bad_request'})
        return
    way = pc.attach.pop(0) if len(pc.attach) > 1 else pc.attach[0]
    codes = {'already': (409, 'already_connected'), 'many': (429, 'too_many'), 'denied': (403, 'not_allowed'),
             'missing': (503, 'driver_missing'), 'broken': (503, 'driver_broken')}
    if way in codes:
        pc.tell('refused', way)
        reply(connection, codes[way][0], {'error': codes[way][1]})
        return
    if way != 'early':
        asked = speed(args)
        if not asked:
            pc.tell('bad', 'speed')
            reply(connection, 400, {'error': 'bad_request'})
            return
        pc.tell('speed', asked)
    with pc.lock:
        pc.count += 1
        key = f'd{pc.count}'
        device = {'busid': args['busid'], 'name': args['name'], 'state': 'connecting', 'connection': connection}
        pc.devices[key] = device
        pc.failed = [one for one in pc.failed if one['busid'] != args['busid']]
    pc.tell('attach', args['busid'], args['kind'], args['name'].replace(' ', '_'))
    try:
        connection.sendall(f'HTTP/1.1 101 Switching Protocols\r\nConnection: Upgrade\r\nUpgrade: rz-usb\r\nX-Usb-Id: {key}\r\n\r\n'.encode())
        if way in ('driver_failed', 'timed_out'):
            time.sleep(0.1)
            with pc.lock:
                pc.failed.append({'id': key, 'busid': args['busid'], 'name': args['name'], 'state': 'failed', 'error': way})
        elif way == 'silent':
            connection.recv(1)
        else:
            talk(pc, connection, key, device)
    except (OSError, ValueError, struct.error):
        pass
    with pc.lock:
        pc.devices.pop(key, None)
    pc.tell('gone', args['busid'])


def serve(pc, raw):
    connection = None
    try:
        raw.settimeout(10)
        raw.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        connection = pc.context.wrap_socket(raw, server_side=True)
        connection.settimeout(None)
        text = b''
        while b'\r\n\r\n' not in text:
            piece = connection.recv(1)
            if not piece:
                return
            text += piece
        lines = text.decode().split('\r\n')
        method, target, _ = lines[0].split(' ')
        fields = {line.split(':', 1)[0].strip().lower(): line.split(':', 1)[1].strip() for line in lines[1:] if ':' in line}
        parts = urllib.parse.urlsplit(target)
        args = {key: value[0] for key, value in urllib.parse.parse_qs(parts.query, keep_blank_values=True).items()}
        if pc.mode == 'old':
            reply(connection, 404, {})
        elif pc.mode == 'stopping':
            reply(connection, 503, {'error': 'stopping'})
        elif method == 'GET' and parts.path == '/usb/status':
            reply(connection, 200, status(pc))
        elif method == 'GET' and parts.path == '/usb/attach':
            plug(pc, connection, args, fields)
        elif method == 'POST' and parts.path == '/usb/eject':
            pc.tell('eject', args['id'], args.get('force', '0'))
            with pc.lock:
                device = pc.devices.get(args['id'])
            if not device:
                reply(connection, 404, {'error': 'not_found'})
            elif pc.eject == 'slow':
                time.sleep(5)
            elif pc.eject == 'ok':
                reply(connection, 200, {'ok': True})
                time.sleep(0.05)
                device['connection'].shutdown(socket.SHUT_RDWR)
            else:
                reply(connection, 409 if pc.eject == 'in_use' else 500, {'error': pc.eject})
        else:
            reply(connection, 404, {})
    except (OSError, ValueError):
        pass
    finally:
        try:
            (connection or raw).close()
        except OSError:
            pass


def listen(pc, door):
    while True:
        try:
            raw, _ = door.accept()
        except OSError:
            return
        threading.Thread(target=serve, args=(pc, raw), daemon=True).start()


def up(pc):
    door = socket.socket()
    door.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    door.bind(('127.0.0.1', pc.port))
    door.listen(16)
    pc.port = door.getsockname()[1]
    pc.door = door
    threading.Thread(target=listen, args=(pc, door), daemon=True).start()


def main():
    pc = Pc(sys.argv[1])
    server = make_certificate(pc.folder, 'pc')
    client = make_certificate(pc.folder, 'laptop')
    make_certificate(pc.folder, 'stranger')
    pc.context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    pc.context.load_cert_chain(server[0], server[1])
    pc.context.load_verify_locations(client[0])
    pc.context.verify_mode = ssl.CERT_REQUIRED
    up(pc)
    pc.tell('port', pc.port)
    for line in sys.stdin:
        words = line.split()
        if words[0] == 'mode':
            pc.mode = words[1]
        elif words[0] == 'attach':
            pc.attach = words[1:]
        elif words[0] == 'eject':
            pc.eject = words[1]
        elif words[0] in ('drop', 'close'):
            with pc.lock:
                connections = [one['connection'] for one in pc.devices.values()]
            for connection in connections:
                if words[0] == 'drop':
                    connection.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack('ii', 1, 0))
                    connection.shutdown(socket.SHUT_RD)
                else:
                    connection.shutdown(socket.SHUT_RDWR)
        elif words[0] == 'down':
            pc.door.shutdown(socket.SHUT_RDWR)
            pc.door.close()
        elif words[0] == 'up':
            up(pc)
        pc.tell('done', words[0])


main()
