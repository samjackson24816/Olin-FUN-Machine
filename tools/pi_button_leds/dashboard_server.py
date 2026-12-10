#!/usr/bin/env python3
"""Dashboard for the button NeoPixels. Run on the Pi, open the page from any browser.

    sudo python3 dashboard_server.py             # real LEDs (NeoPixels need root)
    python3 dashboard_server.py --sim            # no hardware, for testing on a Mac

Then open http://<pi address>:8766 (over Tailscale: http://100.90.58.89:8766).
There is no login: it listens on every network interface, so only run it on networks you trust.
Standard library only; the LED libraries are needed only without --sim.
"""

import argparse
import json
import sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from ledlib import Strip

PAGE = Path(__file__).with_name('dashboard.html')
strip = None


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):  # keep the terminal quiet
        pass

    def send_json(self, body, status=200):
        data = json.dumps(body).encode()
        self.send_response(status)
        self.send_header('Content-Type', 'application/json')
        self.send_header('Content-Length', str(len(data)))
        self.send_header('Cache-Control', 'no-store')
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        if self.path == '/api/state':
            return self.send_json(strip.state())
        if self.path in ('/', '/index.html'):
            data = PAGE.read_bytes()
            self.send_response(200)
            self.send_header('Content-Type', 'text/html; charset=utf-8')
            self.send_header('Content-Length', str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            return
        self.send_json({'error': 'not found'}, 404)

    def do_POST(self):
        try:
            length = int(self.headers.get('Content-Length') or 0)
            body = json.loads(self.rfile.read(length) or b'{}')
            if self.path == '/api/color':      # {led: int|null, color: [r,g,b]}
                strip.set_color(body.get('led'), body['color'])
            elif self.path == '/api/mode':     # {mode, speed?, color?}
                strip.set_mode(body['mode'], body.get('color'), body.get('speed'))
            elif self.path == '/api/config':   # {pin?, count?, order?, brightness?}
                strip.configure(body.get('pin'), body.get('count'), body.get('order'),
                                body.get('brightness'))
            elif self.path == '/api/off':
                strip.set_color(None, (0, 0, 0))
            else:
                return self.send_json({'error': 'not found'}, 404)
            self.send_json(strip.state())
        except (KeyError, ValueError, TypeError, json.JSONDecodeError, RuntimeError) as e:
            self.send_json({'error': str(e) or type(e).__name__}, 400)


def main():
    global strip
    ap = argparse.ArgumentParser()
    ap.add_argument('--port', type=int, default=8766)
    ap.add_argument('--host', default='0.0.0.0')
    ap.add_argument('--sim', action='store_true', help='no hardware: simulate the LEDs')
    ap.add_argument('--pin', default='D21')
    ap.add_argument('--count', type=int, default=4)
    ap.add_argument('--brightness', type=int, default=255)
    ap.add_argument('--order', default='RGB', choices=['GRB', 'RGB'])  # the machine's pixels are RGB
    args = ap.parse_args()

    try:
        strip = Strip(args.pin, args.count, args.brightness, args.order, sim=args.sim)
    except RuntimeError as e:
        sys.exit(f'{e}\nNeoPixels need root (sudo) and the libraries; try --sim to test without hardware.')
    server = ThreadingHTTPServer((args.host, args.port), Handler)
    print(f"Button LED dashboard on port {args.port} "
          f"({'SIMULATED' if args.sim else 'pin ' + args.pin}). Ctrl-C to stop.")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        strip.close()
        print('LEDs off.')


if __name__ == '__main__':
    main()
