#!/usr/bin/env python3
"""A stand-in for mpv's JSON IPC, for test_mpv_session.

Answers every command, and plays every loadfile at once (start-file, file-loaded,
playback-restart), except the first N loadfiles (--stall=N): those are taken and never start,
like the sound that never played on the Pi.
With --eof every file that starts also ends at once (eof-reached), and --log=FILE writes every
command it gets to FILE, one JSON line each. --remaining=SEC answers every get_property
time-remaining with SEC (default: no data, which the session reads as 0).
"""
import json
import os
import socket
import sys

stall = 0
path = None
eof = False
log = None
remaining = None
for arg in sys.argv[1:]:
    if arg.startswith('--input-ipc-server='):
        path = arg.split('=', 1)[1]
    elif arg.startswith('--stall='):
        stall = int(arg.split('=', 1)[1])
    elif arg == '--eof':
        eof = True
    elif arg.startswith('--remaining='):
        remaining = float(arg.split('=', 1)[1])
    elif arg.startswith('--log='):
        log = open(arg.split('=', 1)[1], 'w', buffering=1)

if os.path.exists(path):
    os.unlink(path)
server = socket.socket(socket.AF_UNIX)
server.bind(path)
server.listen(1)
conn, _ = server.accept()
entry = 0
buf = b''


def send(obj):
    conn.sendall((json.dumps(obj, separators=(',', ':')) + '\n').encode())


while True:
    data = conn.recv(65536)
    if not data:
        break
    buf += data
    while b'\n' in buf:
        line, buf = buf.split(b'\n', 1)
        msg = json.loads(line)
        if log:
            log.write(line.decode() + '\n')
        command = msg.get('command', [])
        request_id = msg.get('request_id', 0)
        if command and command[0] == 'loadfile':
            entry += 1
            send({'data': {'playlist_entry_id': entry}, 'request_id': request_id,
                  'error': 'success'})
            send({'event': 'start-file', 'playlist_entry_id': entry})
            if stall > 0:
                stall -= 1
                continue
            send({'event': 'file-loaded'})
            send({'event': 'playback-restart'})
            if eof:
                send({'event': 'property-change', 'name': 'eof-reached', 'data': True})
        elif command == ['get_property', 'time-remaining'] and remaining is not None:
            send({'data': remaining, 'request_id': request_id, 'error': 'success'})
        else:
            send({'request_id': request_id, 'error': 'success'})
