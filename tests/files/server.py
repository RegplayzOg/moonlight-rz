import argparse
import hashlib
import json
import os
import posixpath
import random
import shutil
import socket
import ssl
import subprocess
import sys
import threading
import time
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

TYPES = {'.png': 'image/png', '.jpg': 'image/jpeg', '.txt': 'text/plain', '.mp4': 'video/mp4'}
BAD = set('<>:"/\\|?*')


class Problem(Exception):
    def __init__(self, code, status=400):
        super().__init__(code)
        self.code = code
        self.status = status


class Host:
    def __init__(self, root, options):
        self.root = os.path.abspath(root)
        self.options = options
        self.lock = threading.Lock()
        self.jobs = {}
        self.requests = []
        self.live = 0
        self.most = 0
        self.connections = 0

    def local(self, path):
        if len(path) < 2 or path[1] != ':' or path[0].upper() != 'D':
            raise Problem('bad_path')
        parts = [part for part in path[2:].replace('/', '\\').split('\\') if part]
        if any(part in ('.', '..') or set(part) & BAD for part in parts):
            raise Problem('bad_path')
        return os.path.join(self.root, *parts)

    def remote(self, local):
        rest = os.path.relpath(local, self.root)
        return 'D:\\' if rest == '.' else 'D:\\' + rest.replace(os.sep, '\\')

    def name(self, name):
        if not name.strip() or set(name) & BAD or name.endswith(('.', ' ')):
            raise Problem('bad_name')
        return name

    def item(self, folder, name):
        path = os.path.join(folder, name)
        info = os.stat(path)
        item = {'n': name, 'm': int(info.st_mtime * 1000)}
        if os.path.isdir(path):
            item['d'] = 1
        else:
            item['s'] = info.st_size
        if name.startswith('.'):
            item['h'] = 1
        return item

    def free(self, folder, name):
        stem, end = os.path.splitext(name)
        option, number = name, 2
        while os.path.exists(os.path.join(folder, option)):
            option = f'{stem} ({number}){end}'
            number += 1
        return option


class Handler(BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'
    disable_nagle_algorithm = True

    def log_message(self, *args):
        pass

    def setup(self):
        self.request.do_handshake()
        super().setup()
        with self.server.host.lock:
            self.server.host.connections += 1

    def say(self, status, body, kind='application/json', fields=None):
        data = body if isinstance(body, bytes) else json.dumps(body).encode()
        self.send_response(status)
        self.send_header('Content-Type', kind)
        self.send_header('Content-Length', str(len(data)))
        for key, value in (fields or {}).items():
            self.send_header(key, value)
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        self.answer()

    def do_POST(self):
        self.answer()

    def answer(self):
        host = self.server.host
        parts = urllib.parse.urlsplit(self.path)
        args = {key: value[0] for key, value in urllib.parse.parse_qs(parts.query, keep_blank_values=True).items()}
        size = int(self.headers.get('Content-Length') or 0)
        self.body = self.rfile.read(size) if size else b''
        path = posixpath.normpath(parts.path)
        route = path.removeprefix('/files/')
        with host.lock:
            host.live += 1
            host.most = max(host.most, host.live)
            host.requests.append((route, self.headers.get('Range')))
        try:
            if host.options.delay:
                time.sleep(host.options.delay / 1000)
            if path == '/control':
                return self.control(args)
            if not path.startswith('/files/'):
                return self.say(200, b'<?xml version="1.0"?><root status_code="404"/>', 'text/xml')
            if host.options.mode == 'none':
                return self.say(401, {'error': 'no_permission'})
            handler = getattr(self, 'on_' + route.replace('-', '_'), None)
            if not handler:
                return self.say(404, {'error': 'no_route'})
            handler(args)
        except Problem as problem:
            self.say(problem.status, {'error': problem.code})
        except FileNotFoundError:
            self.say(404, {'error': 'not_found'})
        except PermissionError:
            self.say(403, {'error': 'denied'})
        except (ConnectionError, ssl.SSLError):
            self.close_connection = True
        finally:
            with host.lock:
                host.live -= 1

    def control(self, args):
        host = self.server.host
        for key, value in args.items():
            if hasattr(host.options, key):
                setattr(host.options, key, type(getattr(host.options, key))(value))
        with host.lock:
            told = {'requests': len(host.requests), 'most': host.most, 'connections': host.connections,
                    'ranges': [span or '' for route, span in host.requests if route == 'get']}
            if 'reset' in args:
                host.requests.clear()
                host.most = 0
                host.connections = 0
        self.say(200, told)

    def on_places(self, args):
        host = self.server.host
        places = [{'kind': 'home', 'path': 'D:\\'}]
        for kind in ('Desktop', 'Downloads', 'Documents', 'Pictures', 'Videos', 'Music'):
            if os.path.isdir(os.path.join(host.root, kind)):
                places.append({'kind': kind.lower(), 'path': 'D:\\' + kind})
        gigabyte = 1 << 30
        drives = [{'path': 'C:\\', 'type': 'fixed', 'label': 'Windows', 'free': 42 * gigabyte, 'total': 931 * gigabyte},
                  {'path': 'D:\\', 'type': 'fixed', 'label': 'Games', 'free': 861 * gigabyte, 'total': 1863 * gigabyte},
                  {'path': 'E:\\', 'type': 'removable', 'label': '', 'free': 14 * gigabyte, 'total': 29 * gigabyte}]
        self.say(200, {'version': 1, 'pc': 'Gaming PC', 'places': places, 'drives': drives,
                       'write': 'w' in host.options.mode, 'open': 'o' in host.options.mode})

    def on_list(self, args):
        host = self.server.host
        folder = host.local(args.get('path', ''))
        if not os.path.isdir(folder):
            raise Problem('not_found', 404)
        if 'Private' in folder:
            raise Problem('denied', 403)
        names = os.listdir(folder)
        remote = host.remote(folder)
        parent = '' if remote == 'D:\\' else host.remote(os.path.dirname(folder))
        self.say(200, {'path': remote, 'parent': parent, 'items': [host.item(folder, name) for name in names], 'more': False})

    def on_search(self, args):
        host = self.server.host
        words = args.get('q', '').lower()
        found = []
        for folder, folders, files in os.walk(host.local(args.get('path', ''))):
            for name in folders + files:
                if words in name.lower():
                    found.append({**host.item(folder, name), 'p': host.remote(folder)})
        self.say(200, {'items': found[:300], 'more': len(found) > 300})

    def on_get(self, args):
        host = self.server.host
        options = host.options
        path = host.local(args.get('path', ''))
        if os.path.isdir(path):
            raise Problem('is_folder')
        info = os.stat(path)
        size = info.st_size
        etag = '"%x-%x"' % (size, info.st_mtime_ns)
        begin, end, status = 0, size, 200
        span = self.headers.get('Range')
        wanted = self.headers.get('If-Range')
        if span and (not wanted or wanted == etag):
            first, last = span.removeprefix('bytes=').split('-')
            begin = int(first)
            end = min(size, int(last) + 1) if last else size
            status = 206
            if begin >= size:
                return self.say(416, b'', 'text/plain', {'Content-Range': f'bytes */{size}'})
        self.send_response(status)
        self.send_header('Content-Type', TYPES.get(os.path.splitext(path)[1].lower(), 'application/octet-stream'))
        self.send_header('Content-Length', str(end - begin))
        self.send_header('Accept-Ranges', 'bytes')
        self.send_header('ETag', etag)
        self.send_header('X-File-Time', str(int(info.st_mtime * 1000)))
        if status == 206:
            self.send_header('Content-Range', f'bytes {begin}-{end - 1}/{size}')
        self.end_headers()
        cut = None
        with host.lock:
            if options.cuts > 0:
                options.cuts -= 1
                cut = random.randint(0, max(1, min(end - begin, 3 << 20)))
        started, sent = time.monotonic(), 0
        with open(path, 'rb') as file:
            file.seek(begin)
            while begin + sent < end:
                data = file.read(min(64 << 10, end - begin - sent))
                if not data:
                    self.close_connection = True
                    break
                if cut is not None and sent + len(data) > cut:
                    self.connection.shutdown(socket.SHUT_RDWR)
                    raise ConnectionError()
                self.wfile.write(data)
                sent += len(data)
                if options.rate:
                    ahead = sent / options.rate - (time.monotonic() - started)
                    if ahead > 0:
                        time.sleep(ahead)

    def on_thumb(self, args):
        host = self.server.host
        path = host.local(args.get('path', ''))
        tool = shutil.which('ffmpeg')
        if not tool or not os.path.isfile(path):
            raise Problem('no_thumb', 404)
        side = max(32, min(1024, int(args.get('size', '256'))))
        kept = os.path.join(host.options.thumbs, hashlib.sha1(f'{path}{side}'.encode()).hexdigest() + '.jpg')
        if not os.path.exists(kept):
            early = ['-ss', '1'] if path.lower().endswith(('.mp4', '.mkv', '.webm')) else []
            shape = f'scale={side}:{side}:force_original_aspect_ratio=decrease'
            subprocess.run([tool, '-v', 'error', '-y', *early, '-i', path, '-frames:v', '1', '-vf', shape, kept],
                           stdin=subprocess.DEVNULL, capture_output=True)
        if not os.path.exists(kept):
            raise Problem('no_thumb', 404)
        with open(kept, 'rb') as file:
            self.say(200, file.read(), 'image/jpeg')

    def writable(self):
        if 'w' not in self.server.host.options.mode:
            raise Problem('no_permission', 401)

    def on_upload(self, args):
        self.writable()
        host = self.server.host
        folder = host.local(args['dir'])
        name = host.name(args['name'])
        offset, total = int(args['offset']), int(args['total'])
        part = os.path.join(folder, '.' + args['id'] + '.sending')
        have = os.path.getsize(part) if os.path.exists(part) else 0
        if offset < 0:
            return self.say(200, {'have': have})
        with host.lock:
            if host.options.cuts > 0:
                host.options.cuts -= 1
                self.connection.shutdown(socket.SHUT_RDWR)
                raise ConnectionError()
        if offset != have:
            return self.say(200, {'have': have})
        with open(part, 'ab') as file:
            file.write(self.body)
        have += len(self.body)
        if have < total:
            return self.say(200, {'have': have})
        with host.lock:
            name = host.free(folder, name)
            os.rename(part, os.path.join(folder, name))
        stamp = int(args.get('mtime') or 0) / 1000
        if stamp:
            os.utime(os.path.join(folder, name), (stamp, stamp))
        self.say(200, {'have': have, 'name': name})

    def on_upload_cancel(self, args):
        part = os.path.join(self.server.host.local(args['dir']), '.' + args['id'] + '.sending')
        if os.path.exists(part):
            os.remove(part)
        self.say(200, {})

    def on_folder(self, args):
        self.writable()
        host = self.server.host
        path = os.path.join(host.local(args['path']), host.name(args['name']))
        if os.path.exists(path):
            raise Problem('exists', 409)
        os.mkdir(path)
        self.say(200, {'path': host.remote(path)})

    def on_rename(self, args):
        self.writable()
        host = self.server.host
        path = host.local(args['path'])
        target = os.path.join(os.path.dirname(path), host.name(args['name']))
        if os.path.exists(target) and target.lower() != path.lower():
            raise Problem('exists', 409)
        os.rename(path, target)
        self.say(200, {'path': host.remote(target)})

    def on_open(self, args):
        if 'o' not in self.server.host.options.mode:
            raise Problem('no_permission', 401)
        if not os.path.exists(self.server.host.local(args['path'])):
            raise Problem('not_found', 404)
        self.say(200, {})

    def on_job(self, args):
        host = self.server.host
        if self.command == 'GET':
            with host.lock:
                job = host.jobs.get(args.get('id', ''))
            if not job:
                raise Problem('not_found', 404)
            return self.say(200, job)
        self.writable()
        asked = json.loads(self.body)
        paths = [host.local(path) for path in asked['paths']]
        job = {'id': str(len(host.jobs) + 1), 'done': False, 'at': 0, 'of': len(paths), 'error': ''}
        host.jobs[job['id']] = job
        threading.Thread(target=self.work, args=(host, job, asked, paths), daemon=True).start()
        time.sleep(0.05)
        self.say(200, job)

    def work(self, host, job, asked, paths):
        try:
            for path in paths:
                if job.get('stop'):
                    raise Problem('cancelled')
                time.sleep(host.options.slow / 1000)
                if asked['op'] in ('trash', 'erase'):
                    if asked['op'] == 'trash' and host.options.nobin:
                        raise Problem('no_recycle_bin')
                    if os.path.isdir(path):
                        shutil.rmtree(path)
                    else:
                        os.remove(path)
                else:
                    folder = host.local(asked['dest'])
                    if asked['op'] == 'move' and os.path.dirname(path) == folder:
                        raise Problem('same_place')
                    target = os.path.join(folder, host.free(folder, os.path.basename(path)))
                    if asked['op'] == 'move':
                        shutil.move(path, target)
                    elif os.path.isdir(path):
                        shutil.copytree(path, target)
                    else:
                        shutil.copy2(path, target)
                job['at'] += 1
        except Problem as problem:
            job['error'] = problem.code
        except OSError:
            job['error'] = 'failed'
        job['done'] = True

    def on_job_cancel(self, args):
        job = self.server.host.jobs.get(args.get('id', ''))
        if job:
            job['stop'] = True
        self.say(200, {})


class Server(ThreadingHTTPServer):
    daemon_threads = True
    request_queue_size = 64

    def handle_error(self, request, address):
        pass


def certificate(folder, name):
    paths = os.path.join(folder, name + '.crt'), os.path.join(folder, name + '.key')
    if not all(os.path.exists(path) for path in paths):
        subprocess.run(['openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-days', '30', '-subj', f'/CN=test {name}',
                        '-keyout', paths[1], '-out', paths[0]], check=True, capture_output=True)
    return paths


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('root')
    parser.add_argument('certificates')
    parser.add_argument('--port', type=int, default=0)
    parser.add_argument('--mode', default='rwo')
    parser.add_argument('--delay', type=int, default=0)
    parser.add_argument('--rate', type=int, default=0)
    parser.add_argument('--slow', type=int, default=0)
    parser.add_argument('--cuts', type=int, default=0)
    parser.add_argument('--nobin', type=int, default=0)
    parser.add_argument('--thumbs', default='')
    options = parser.parse_args()
    os.makedirs(options.certificates, exist_ok=True)
    os.makedirs(options.root, exist_ok=True)
    options.thumbs = options.thumbs or os.path.join(options.certificates, 'thumbs')
    os.makedirs(options.thumbs, exist_ok=True)

    server_paths = certificate(options.certificates, 'server')
    client_paths = certificate(options.certificates, 'client')
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(*server_paths)
    context.load_verify_locations(client_paths[0])
    context.verify_mode = ssl.CERT_REQUIRED

    server = Server(('127.0.0.1', options.port), Handler)
    server.socket = context.wrap_socket(server.socket, server_side=True, do_handshake_on_connect=False)
    server.host = Host(options.root, options)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    print(server.server_address[1], flush=True)
    sys.stdin.readline()


if __name__ == '__main__':
    main()
