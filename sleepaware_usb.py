#!/usr/bin/env python3
"""Serve the SleepAware dashboard and forward its requests over USB."""
import errno
import fcntl
import glob
import json
import os
import re
import secrets
import select
import sys
import termios
import threading
import time
import tty
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

PAGE = Path(__file__).with_name('dashboard.html').read_bytes()
HOSTS = {'localhost:8080', '127.0.0.1:8080'}
ORIGINS = {'http://' + host for host in HOSTS}
ROUTES = {
    ('GET', '/api/olcumler'): 'STATUS',
    ('GET', '/api/buttons'): 'BUTTONS',
    ('GET', '/api/weather'): 'WEATHER',
    ('GET', '/api/wifi/aglar'): 'NETWORKS',
    ('POST', '/api/wifi/aglar'): 'SCAN',
    ('GET', '/api/wifi/kayitli'): 'SAVED',
}
for action in ('clock', 'sensors', 'weather', 'device', 'prev', 'next', 'auto', 'day', 'night', 'wake', 'lang-en', 'lang-tr'):
    ROUTES['POST', '/api/display/' + action] = 'PANEL ' + action.upper()


class UsbDevice:
    def __init__(self):
        self.lock = threading.Lock()
        self.request_lock = threading.Lock()
        self.fd = None
        self.busy = False
        self.pending = {}

    def request(self, command):
        with self.request_lock:
            return self.exchange(command)

    def exchange(self, command):
        token = secrets.token_hex(4).encode()
        event = threading.Event()
        with self.lock:
            if self.fd is None:
                message = 'The USB port is busy.' if self.busy else 'Could not find the device over USB.'
                return 503, {'mesaj': message}
            frame = b'USB ' + token + b' ' + command.encode() + b'\n'
            try:
                if os.write(self.fd, frame) != len(frame):
                    return 503, {'mesaj': 'The USB request timed out.'}
            except OSError:
                return 503, {'mesaj': 'Could not send the USB request.'}
            self.pending[token] = [event, None]
        event.wait(2)
        with self.lock:
            _, response = self.pending.pop(token)
        return response or (503, {'mesaj': 'The device did not answer the USB request.'})

    def handle_line(self, line):
        for prefix in (b'Wi-Fi disconnect reason: ', b'Wi-Fi baglanti hatasi/kopma nedeni: '):
            if line.startswith(prefix):
                reason = line[len(prefix):].strip()
                if reason.isdigit():
                    print('SleepAware Wi-Fi reason:', int(reason), file=sys.stderr, flush=True)
                return
        weather_prefix = b'Hava HTTPS yaniti: '
        if line.startswith(weather_prefix):
            status = line[len(weather_prefix):].strip()
            if status.lstrip(b'-').isdigit():
                print('SleepAware weather HTTP result:', int(status), file=sys.stderr, flush=True)
            return
        if not line.startswith(b'USB '):
            return
        try:
            _, token, status, body = line.split(b' ', 3)
            response = int(status), json.loads(body)
            if not 200 <= response[0] <= 599:
                return
        except (ValueError, UnicodeError):
            return
        with self.lock:
            pending = self.pending.get(token)
            if pending is not None:
                pending[1] = response
                pending[0].set()

    def read_port(self, port):
        fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        original = None
        locked = False
        try:
            fcntl.ioctl(fd, termios.TIOCEXCL)
            locked = True
            original = termios.tcgetattr(fd)
            tty.setraw(fd)
            settings = termios.tcgetattr(fd)
            settings[4] = settings[5] = termios.B115200
            termios.tcsetattr(fd, termios.TCSANOW, settings)
            with self.lock:
                self.fd = fd
                self.busy = False
            pending = b''
            while True:
                if not select.select([fd], [], [], 8)[0]:
                    if not os.path.exists(port):
                        return
                    continue
                block = os.read(fd, 4096)
                if not block:
                    return
                *lines, pending = (pending + block).split(b'\n')
                if len(pending) > 65536:
                    pending = b''
                for line in lines:
                    self.handle_line(line)
        finally:
            with self.lock:
                self.fd = None
                for event, _ in self.pending.values():
                    event.set()
            try:
                if original is not None:
                    termios.tcsetattr(fd, termios.TCSANOW, original)
            except (OSError, termios.error):
                pass
            try:
                if locked:
                    fcntl.ioctl(fd, termios.TIOCNXCL)
            except OSError:
                pass
            finally:
                os.close(fd)

    def run(self):
        while True:
            busy = False
            for port in sorted(glob.glob('/dev/cu.usbmodem*')):
                try:
                    self.read_port(port)
                except (OSError, termios.error) as error:
                    busy |= bool(error.args) and error.args[0] in (errno.EBUSY, errno.EACCES)
            with self.lock:
                self.busy = busy
            time.sleep(1)


def network_command(action, fields):
    ssid = fields['ag'][0]
    if not 1 <= len(ssid.encode()) <= 32 or '|' in ssid:
        raise ValueError
    password = fields['sifre'][0] if action in ('CONNECT', 'SAVE') else ''
    if password and not 8 <= len(password.encode()) <= 63:
        raise ValueError
    if any(character in ssid + password for character in '\r\n\0'):
        raise ValueError
    return action + ' ' + ssid + ('|' + password if action in ('CONNECT', 'SAVE') else '')


def export_csv(device):
    """Assemble a complete export before sending any bytes to the browser."""
    status, days = device.request('DAYS')
    if status == 404:  # Older firmware exposes HISTORY but no file index.
        status, data = device.request('STATUS')
        if status != 200 or not data.get('kayitBellek') or not data.get('epoch'):
            raise ValueError
        today = data['epoch'] // 86400
        days = list(range(today - 8, today + 1))
    if (status != 200 or not isinstance(days, list) or len(days) > 9 or
            any(type(d) is not int or not 0 < d <= 100000 for d in days)):
        raise ValueError
    rows = {}
    for day in sorted(set(days)):
        offset, parts = 0, []
        while True:
            status, page = device.request(f'HISTORY {day} {offset}')
            if status != 200 or not isinstance(page, dict):
                raise ValueError
            part = page.get('csv')
            if (not isinstance(part, str) or not part.isascii() or
                    page.get('next') != offset + len(part) or
                    type(page.get('more')) is not bool or
                    (page['more'] and not part) or offset + len(part) > 200000):
                raise ValueError
            parts.append(part)
            offset += len(part)
            if not page['more']:
                break
        for line in ''.join(parts).splitlines():
            fields = line.split(',')
            if (len(fields) not in (4, 5) or not fields[0].isdigit() or
                    int(fields[0]) // 86400 != day or
                    any(v and not re.fullmatch(r'-?[0-9]+(?:[.][0-9]+)?', v) for v in fields[1:4])):
                raise ValueError
            rows[int(fields[0]) // 60] = ','.join(fields[:4])
    header = 'unix_time_utc,temperature_c,humidity_percent,light_lux'
    return ('\n'.join([header] + [rows[k] for k in sorted(rows)]) + '\n').encode()


def owner_command(fields):
    action = fields['action'][0]
    if action == 'challenge':
        return 'CHALLENGE'
    proof = fields['proof'][0]
    if not re.fullmatch('[0-9a-f]{64}', proof):
        raise ValueError
    if action == 'claim':
        return 'CLAIM ' + proof
    if action.startswith('MOVE ') and re.fullmatch('[0-9a-f]{64}', action[5:]):
        return f'OWNER {proof} {action}'
    if action not in ('RELEASE', 'READ', 'NIGHT', 'DAY', 'AUTO', 'CLOCK', 'SENSORS', 'WEATHER', 'DEVICE'):
        raise ValueError
    return f'OWNER {proof} {action}'


def main():
    device = UsbDevice()

    class Handler(BaseHTTPRequestHandler):
        def reply(self, status, value, media='application/json; charset=utf-8'):
            body = value if isinstance(value, bytes) else json.dumps(value, ensure_ascii=False).encode()
            self.send_response(status)
            self.send_header('Content-Type', media)
            if media.startswith('text/csv'):
                self.send_header('Content-Disposition', 'attachment; filename="SleepAware.csv"')
            self.send_header('Cache-Control', 'no-store')
            self.send_header('Content-Length', str(len(body)))
            self.end_headers()
            try:
                self.wfile.write(body)
            except (BrokenPipeError, ConnectionResetError):
                pass

        def localhost_request(self):
            if self.headers.get('Host') in HOSTS:
                return True
            self.reply(403, {'mesaj': 'This address is only available on this Mac.'})
            return False

        def do_GET(self):
            if not self.localhost_request():
                return
            if urlsplit(self.path).path == '/':
                self.reply(200, PAGE, 'text/html; charset=utf-8')
            elif self.path == '/gecmis.csv':
                try:
                    body = export_csv(device)
                except (ValueError, TypeError, KeyError):
                    return self.reply(503, {'mesaj': 'USB history export failed.'})
                self.reply(200, body, 'text/csv; charset=utf-8')
            elif self.path == '/cover.jpg':
                self.reply(200, Path(__file__).with_name('design').joinpath('cover-web.jpg').read_bytes(), 'image/jpeg')
            elif urlsplit(self.path).path == '/api/history':
                args = parse_qs(urlsplit(self.path).query)
                try:
                    day, offset = int(args['day'][0]), int(args['offset'][0])
                except (ValueError, KeyError):
                    return self.reply(400, {'mesaj': 'Invalid history request.'})
                self.reply(*device.request(f'HISTORY {day} {offset}'))
            elif self.path == '/api/readings':
                status, response = device.request('STATUS')
                if status == 200:
                    self.reply(200, {'connected': True, 'temperature': response['sicaklik'],
                                     'humidity': response['nem'], 'lux': response['lux']})
                else:
                    self.reply(status, response)
            elif self.path == '/api/diagnostics':
                self.reply(*device.request('I2C'))
            elif command := ROUTES.get(('GET', self.path)):
                self.reply(*device.request(command))
            else:
                self.send_error(404)

        def do_POST(self):
            if not self.localhost_request():
                return
            origin = self.headers.get('Origin')
            if self.headers.get('X-SleepAware') != '1' or (origin and origin not in ORIGINS):
                self.reply(403, {'mesaj': 'Submit this request from the SleepAware form.'})
                return
            network_actions = {
                '/api/wifi': 'CONNECT',
                '/api/wifi/kaydet': 'SAVE',
                '/api/wifi/baglan': 'JOIN',
                '/api/wifi/unut': 'FORGET',
            }
            if self.path in network_actions or self.path in ('/api/weather', '/api/schedule', '/api/owner'):
                try:
                    size = int(self.headers.get('Content-Length', '0'))
                    if not 0 < size <= 1024:
                        raise ValueError
                    fields = parse_qs(self.rfile.read(size).decode('utf-8'),
                                      keep_blank_values=True, errors='strict')
                    if self.path == '/api/owner':
                        command = owner_command(fields)
                    elif self.path == '/api/schedule':
                        command = 'SCHEDULE {} {}'.format(int(fields['bed'][0]), int(fields['wake'][0]))
                    elif self.path == '/api/weather':
                        city = int(fields['city'][0])
                        if not 0 <= city <= 6:
                            raise ValueError
                        command = f'CITY {city}'
                    else:
                        command = network_command(network_actions[self.path], fields)
                except (KeyError, ValueError, UnicodeError):
                    if self.path == '/api/owner':
                        return self.reply(400, {'mesaj': 'Invalid account request.'})
                    self.reply(400, {'mesaj': 'Invalid city.' if self.path == '/api/weather'
                                     else 'Invalid network name or password.'})
                    return
            elif self.path == '/api/display/time':
                command = f'PANEL TIME {int(time.time())}'
            elif not (command := ROUTES.get(('POST', self.path))):
                self.send_error(404)
                return
            self.reply(*device.request(command))

        def log_message(self, *_args):
            pass

    with ThreadingHTTPServer(('127.0.0.1', 8080), Handler) as server:
        threading.Thread(target=device.run, daemon=True).start()
        server.serve_forever()


if __name__ == '__main__':
    main()
