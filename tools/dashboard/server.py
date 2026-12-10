#!/usr/bin/env python3
"""Test dashboard: a web page for sending ROS messages and watching the results.

It is a stand-alone tool. It is not a ROS package, nothing in src/ depends on it, and it
only talks to the rest of the machine through ROS. See README.md in this folder.

    browser  <-- HTTP -->  this server (a ROS node called "test_dashboard")  <-- ROS -->  stack

  GET  /              the page (index.html)
  GET  /api/events    a live stream (Server-Sent Events) of ROS messages and node logs
  POST /api/publish   {"topic": "/teensy/lamp_0", "data": {"value": 30, "period_ms": 0}}
  POST /api/clip      {"clip_id": "sfx_ding", "loop": false}  or  {"cancel": true}
  GET  /api/show      every clip in clips.yaml, in the order of the show
  GET  /api/camera.jpg  camera_node's newest debug picture (boxes drawn); 404 if there is none
  GET  /api/camera/settings   camera_node's thresholds (nearby, at_machine, hysteresis)
  POST /api/camera/calibrate  {"level": "nearby" | "at_machine"}: sets that threshold from where
                              the person stands now, live and in camera.yaml
  POST /api/show      {"start": 0, "gap_sec": 1.0}  or  {"stop": true}: play them one after another

SAFETY: this page can move real hardware. By default it only accepts connections from
the same computer. To use it on the Pi from a laptop, use an SSH tunnel (see README.md).
"""

import argparse
import datetime
import json
import os
import queue
import re
import statistics
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

# Make ROS messages reject out-of-range numbers. Without this, a brightness of 300 in a
# uint8 field is silently sent as 44. Must be set before the message types are used.
os.environ['ROS_PYTHON_CHECK_FIELDS'] = '1'

import rclpy
import yaml
from rclpy.action import ActionClient
from rclpy.executors import ExternalShutdownException
from rclpy.node import Node
from rcl_interfaces.msg import Log, Parameter, ParameterType, ParameterValue
from rcl_interfaces.srv import GetParameters, SetParameters
from rosidl_runtime_py.convert import message_to_ordereddict
from rosidl_runtime_py.set_message import set_message_fields
from sensor_msgs.msg import CompressedImage
from std_msgs.msg import Empty, Float32, String, UInt8, UInt32

from fun_interfaces.action import PlayClip
from fun_interfaces.msg import (AnalogReading, ButtonEvent, KeyEvent, LampCommand, LedCommand,
                                MatrixCommand, Presence, RunDone, SoundLoop, StripCommand,
                                TimedRun)

PAGE = Path(__file__).with_name('index.html')
MAX_BODY = 4096
CAMERA_WATCH_SEC = 5.0  # the camera picture is received this long after the page last asked
CALIBRATE_SEC = 3.0  # calibration uses the closeness readings of this many seconds
CALIBRATE_FACTOR = 0.9  # threshold = this x the closeness measured on the spot, so it counts there
CAMERA_THRESHOLDS = ('nearby', 'at_machine', 'hysteresis')

# ---------- the whole show's clips ----------
CLIPS_YAML = Path(__file__).resolve().parents[2] / 'src' / 'fun_hardware' / 'config' / 'clips.yaml'
CAMERA_YAML = CLIPS_YAML.with_name('camera.yaml')  # camera_node's settings, next to clips.yaml
# Scenes in the order the show runs them, and the start of their clip IDs. Within a scene the
# clips keep their order in clips.yaml. Clip IDs that match no scene come last, under "Other".
SHOW_ORDER = [
    ('Press the Button', ('pb_',)),
    ('Startup Sequence', ('startup_',)),
    ('A Big Problem', ('bp_',)),
    ('AUGHHH', ('ah_',)),
    ('Dollar Eater', ('de_',)),
    ('Sliders', ('sliders_', 'sfx_')),
]
IMAGE_EXTENSIONS = ('.png', '.jpg', '.jpeg', '.bmp', '.webp')
IMAGE_SEC = 3.0  # a picture stays up until something replaces it: show it this long, then go on
CLIP_TIMEOUT_SEC = 120.0  # a clip that has not ended by then is stopped, and the next one plays
CLIP_STATUS = {0: 'completed', 1: 'canceled / replaced', 2: 'failed'}


def load_show(path):
    """Every clip in clips.yaml, in show order: [{"scene", "id", "takes", "image"}]."""
    with open(path, encoding='utf-8') as file:
        clips = yaml.safe_load(file)['clip_player']['ros__parameters']['clips']
    show = []
    used = set()
    for scene, prefixes in SHOW_ORDER + [('Other', ('',))]:
        for clip_id, files in clips.items():
            if clip_id in used or not clip_id.startswith(prefixes):
                continue
            files = files if isinstance(files, list) else [files]
            used.add(clip_id)
            show.append({'scene': scene, 'id': clip_id, 'takes': len(files),
                         'image': all(f.lower().endswith(IMAGE_EXTENSIONS) for f in files)})
    return show


def topic_table():
    """Every topic the dashboard knows: name -> message type. Must match teensy_node."""
    table = {}
    # What teensy_node reports.
    table.update({f'/teensy/btn_{i}': ButtonEvent for i in range(8)})
    table.update({f'/teensy/hall_{i}': ButtonEvent for i in range(2)})
    table.update({f'/teensy/slider_{i}': AnalogReading for i in range(3)})
    table['/teensy/key'] = KeyEvent
    table['/teensy/done'] = RunDone
    table.update({f'/button_leds/led_{i}': LedCommand for i in range(4)})
    # What teensy_node accepts.
    table.update({f'/teensy/lamp_{i}': LampCommand for i in range(2)})
    table.update({f'/teensy/act_{i}': TimedRun for i in range(2)})
    table.update({
        '/teensy/strip': StripCommand,
        '/teensy/magnet': UInt8,
        '/teensy/motor_0': TimedRun,
        '/teensy/solenoid': UInt32,
        '/teensy/snapshot': Empty,
        '/teensy/stop': Empty,
        '/teensy/sim_line': String,   # fake Teensy line, heard for components set to simulated
        '/teensy/source': String,     # "hall_1 sim" / "hall_1 real" / "all sim"
        '/teensy/sources': String,    # the simulated components, comma separated (1 per second)
        # The brain side.
        '/presence': Presence,   # by hand here; camera_node sends it when the camera is on
        '/audio/loop': SoundLoop,
        '/matrix/command': MatrixCommand,
    })
    return table


def check_types(msg, data):
    """Reject values of the wrong type. set_message_fields() would convert them instead:
    1.5 would become 1, and the text "false" would become True."""
    fields = msg.get_fields_and_field_types()
    for name, value in data.items():
        if name not in fields:
            raise ValueError(f'unknown field {name!r}')
        kind = fields[name]
        if kind == 'boolean':
            ok = type(value) is bool
        elif kind.startswith(('int', 'uint', 'octet')):
            ok = type(value) is int
        elif kind in ('float', 'double'):
            ok = type(value) in (int, float)
        elif kind.startswith('string'):
            ok = type(value) is str
        else:
            ok = False   # the page never needs to send nested fields such as stamps
        if not ok:
            raise ValueError(f'field {name!r} needs a value of type {kind}')


class Hub:
    """Passes events from ROS to every open browser tab."""

    def __init__(self):
        self._lock = threading.Lock()
        self._clients = []
        self._latest = {}   # topic -> last event, so a new tab sees the current values

    def add(self):
        client = queue.Queue(maxsize=1000)
        with self._lock:
            for event in self._latest.values():
                client.put_nowait({**event, 'replay': True})
            self._clients.append(client)
        return client

    def remove(self, client):
        with self._lock:
            if client in self._clients:
                self._clients.remove(client)

    def send(self, event):
        event.setdefault('time', time.time())
        with self._lock:
            if event['type'] == 'msg':
                self._latest[event['topic']] = event
            for client in self._clients:
                try:
                    client.put_nowait(event)
                except queue.Full:
                    pass   # a tab that stopped reading must not block ROS


class DashboardNode(Node):
    def __init__(self, hub, show):
        super().__init__('test_dashboard')
        self.hub = hub
        self.show = show
        self.show_lock = threading.Lock()
        self.show_stop = None  # set it to stop the run in progress
        self.show_handles = []  # goals of that run still open (the current clip, pictures)
        self.topics = topic_table()
        self.pubs = {}
        for name, kind in self.topics.items():
            # Publish and subscribe on every topic, so the page also shows what the brain
            # (or a terminal) sends, plus an echo of what the page itself sends.
            self.pubs[name] = self.create_publisher(kind, name, 10)
            self.create_subscription(kind, name, lambda m, n=name: self.on_message(n, m), 50)
        # Every node's log lines. This is where teensy_node reports the Teensy's OK / ERR.
        self.create_subscription(Log, '/rosout', self.on_log, 200)

        self.clip = ActionClient(self, PlayClip, '/play_clip')
        self.clip_lock = threading.Lock()
        self.clip_goal = None
        self.clip_number = 0
        self.create_timer(1.0, self.send_status)

        # The camera: closeness always; the picture only while a page shows it, because
        # camera_node draws pictures only while something subscribes to them.
        self.create_subscription(Float32, '/camera/closeness', self.on_closeness, 10)
        self.closeness = []  # (time, closeness) of the last CALIBRATE_SEC, for calibration
        self.closeness_lock = threading.Lock()
        self.camera_get = self.create_client(GetParameters, '/camera/get_parameters')
        self.camera_set = self.create_client(SetParameters, '/camera/set_parameters')
        self.camera_jpeg = None  # the newest picture, kept only while a page watches
        self.camera_wanted_until = 0.0
        self.camera_sub = None
        self.create_timer(0.5, self.update_camera_subscription)

    def on_message(self, topic, msg):
        data = message_to_ordereddict(msg)
        data.pop('stamp', None)
        self.hub.send({'type': 'msg', 'topic': topic, 'data': data})

    def on_log(self, log):
        if log.name == self.get_name():
            return
        level = log.level if isinstance(log.level, int) else ord(log.level)
        self.hub.send({'type': 'log', 'node': log.name, 'level': level, 'text': log.msg})

    def send_status(self):
        # "Listeners" leaves out the dashboard's own subscription.
        listeners = {n: max(0, p.get_subscription_count() - 1) for n, p in self.pubs.items()}
        self.hub.send({
            'type': 'status',
            'nodes': sorted(n for n in self.get_node_names()
                            if n != self.get_name() and not n.startswith('_')),
            'listeners': listeners,
            'clip_server': self.clip.server_is_ready(),
        })

    def publish(self, topic, data):
        """Publish one message. Raises ValueError on a bad request."""
        if topic not in self.topics:
            raise ValueError(f'unknown topic {topic!r}')
        msg = self.topics[topic]()
        check_types(msg, data)
        try:
            set_message_fields(msg, data)
        except Exception as error:   # wrong field name, wrong type or out of range
            raise ValueError(f'bad message for {topic}: {error}') from error
        if hasattr(msg, 'stamp'):
            msg.stamp = self.get_clock().now().to_msg()
        listeners = max(0, self.pubs[topic].get_subscription_count() - 1)
        self.pubs[topic].publish(msg)
        return {'listeners': listeners}

    # ---------- the camera picture ----------

    def camera_picture(self):
        """For each request from the page: keeps the picture coming for CAMERA_WATCH_SEC more."""
        self.camera_wanted_until = time.monotonic() + CAMERA_WATCH_SEC
        return self.camera_jpeg

    def update_camera_subscription(self):
        # Subscribing and unsubscribing here, in the ROS thread, not in the web server's threads.
        wanted = time.monotonic() < self.camera_wanted_until
        if wanted and self.camera_sub is None:
            self.camera_sub = self.create_subscription(
                CompressedImage, '/camera/debug_image', self.on_camera_picture, 1)
        elif not wanted and self.camera_sub is not None:
            self.destroy_subscription(self.camera_sub)
            self.camera_sub = None
            self.camera_jpeg = None

    def on_camera_picture(self, msg):
        self.camera_jpeg = bytes(msg.data)

    # ---------- camera calibration ----------

    def on_closeness(self, msg):
        now = time.monotonic()
        with self.closeness_lock:
            self.closeness.append((now, msg.data))
            self.closeness = [(t, c) for t, c in self.closeness if now - t <= CALIBRATE_SEC]
        self.on_message('/camera/closeness', msg)

    def call(self, client, request):
        """A service call from a web server thread; the ROS thread completes it."""
        if not client.service_is_ready():
            raise ValueError('camera_node is not running')
        done = threading.Event()
        future = client.call_async(request)
        future.add_done_callback(lambda _: done.set())
        if not done.wait(3.0):
            raise ValueError('camera_node did not answer')
        return future.result()

    def camera_settings(self):
        reply = self.call(self.camera_get, GetParameters.Request(names=list(CAMERA_THRESHOLDS)))
        return {name: round(v.double_value, 3) for name, v in zip(CAMERA_THRESHOLDS, reply.values)}

    def calibrate(self, level):
        """The person stands where `level` should begin: its threshold becomes what they measure."""
        if level not in ('nearby', 'at_machine'):
            raise ValueError('"level" must be "nearby" or "at_machine"')
        now = time.monotonic()
        with self.closeness_lock:
            recent = [c for t, c in self.closeness if now - t <= CALIBRATE_SEC]
        if len(recent) < 5:
            raise ValueError(
                f'no closeness readings in the last {CALIBRATE_SEC:g} s: is camera_node running?')
        measured = statistics.median(recent)
        if measured < 0.05:
            raise ValueError('nobody seen: stand in the middle of the picture, facing the machine')
        threshold = round(measured * CALIBRATE_FACTOR, 2)

        value = ParameterValue(type=ParameterType.PARAMETER_DOUBLE, double_value=threshold)
        request = SetParameters.Request(parameters=[Parameter(name=level, value=value)])
        result = self.call(self.camera_set, request).results[0]
        if not result.successful:
            raise ValueError(f'camera_node refused {level} = {threshold}: {result.reason}')
        settings = self.camera_settings()
        reply = {'level': level, 'measured': round(measured, 3), 'threshold': threshold,
                 'settings': settings}
        try:
            save_camera_threshold(CAMERA_YAML, level, threshold, measured)
            reply['saved'] = str(CAMERA_YAML)
        except (OSError, ValueError) as error:
            reply['save_error'] = str(error)
        if settings['at_machine'] <= settings['nearby'] + settings['hysteresis']:
            reply['warning'] = (
                f'at_machine ({settings["at_machine"]}) should be above nearby'
                f' ({settings["nearby"]}) + hysteresis ({settings["hysteresis"]}): calibrate'
                ' "at the machine" closer, or "nearby" farther away')
        return reply

    # ---------- the /play_clip action ----------

    def clip_event(self, number, clip_id, text):
        self.hub.send({'type': 'clip', 'text': f'#{number} {clip_id}: {text}'})

    def play_clip(self, clip_id, loop):
        if not self.clip.server_is_ready():
            raise ValueError('nothing is serving /play_clip (is clip_player running?)')
        with self.clip_lock:
            self.clip_number += 1
            number = self.clip_number
        goal = PlayClip.Goal(clip_id=clip_id, loop=loop)
        self.clip_event(number, clip_id, 'sent')
        self.clip.send_goal_async(goal).add_done_callback(
            lambda future: self.on_goal_response(future, number, clip_id))

    def on_goal_response(self, future, number, clip_id):
        handle = future.result()
        if not handle.accepted:
            self.clip_event(number, clip_id, 'refused')
            return
        self.clip_goal = (number, clip_id, handle)
        self.clip_event(number, clip_id, 'accepted')
        handle.get_result_async().add_done_callback(
            lambda result: self.on_result(result, number, clip_id))

    def on_result(self, future, number, clip_id):
        status = future.result().result.status
        names = {0: 'completed', 1: 'canceled / replaced', 2: 'failed'}
        self.clip_event(number, clip_id, names.get(status, f'status {status}'))

    def cancel_clip(self):
        if self.clip_goal is None:
            raise ValueError('no clip has been started from the dashboard')
        number, clip_id, handle = self.clip_goal
        handle.cancel_goal_async()
        self.clip_event(number, clip_id, 'cancel requested')

    # ---------- the whole show: every clip, one after another ----------

    def show_event(self, index, state):
        self.hub.send({'type': 'show', 'index': index, 'state': state})

    def start_show(self, first, gap_sec):
        """Play the clips from show[first] to the end in a background thread."""
        if not self.clip.server_is_ready():
            raise ValueError('nothing is serving /play_clip (is clip_player running?)')
        if not 0 <= first < len(self.show):
            raise ValueError(f'"start" must be 0 to {len(self.show) - 1}')
        self.stop_show()
        stop = threading.Event()
        with self.show_lock:
            self.show_stop = stop
        threading.Thread(target=self.run_show, args=(first, gap_sec, stop), daemon=True).start()
        if 'brain' in self.get_node_names():
            return {'warning': 'the brain is running and plays its own clips; they will interrupt'}
        return {}

    def stop_show(self):
        """Stop the run in progress. Returns whether there was one."""
        with self.show_lock:
            stop, handles = self.show_stop, self.show_handles
            self.show_stop, self.show_handles = None, []
        if stop is not None:
            stop.set()
        for handle in handles:
            handle.cancel_goal_async()
        return stop is not None

    def run_show(self, first, gap_sec, stop):
        for index in range(first, len(self.show)):
            if stop.is_set():
                break
            self.show_event(index, 'playing')
            self.show_event(index, self.play_and_wait(self.show[index], stop))
            if stop.wait(gap_sec):
                break
        with self.show_lock:
            handles = self.show_handles if self.show_stop is stop else []
            if self.show_stop is stop:
                self.show_stop, self.show_handles = None, []
        for handle in handles:
            handle.cancel_goal_async()  # a picture left on the screen
        self.show_event(None, 'stopped' if stop.is_set() else 'finished')

    def play_and_wait(self, clip, stop):
        """Play one clip and wait until it ends. Returns how it ended."""
        done = threading.Event()
        outcome = {}

        def on_result(future):
            outcome['state'] = CLIP_STATUS.get(future.result().result.status, 'ended')
            done.set()

        def on_goal(future):
            handle = future.result()
            if not handle.accepted:
                outcome['state'] = 'refused'
                done.set()
                return
            outcome['handle'] = handle
            with self.show_lock:
                if self.show_stop is stop:
                    self.show_handles.append(handle)
                else:
                    handle.cancel_goal_async()  # stopped while the goal was on its way
            handle.get_result_async().add_done_callback(on_result)

        goal = PlayClip.Goal(clip_id=clip['id'], loop=False)
        self.clip.send_goal_async(goal).add_done_callback(on_goal)
        limit = time.monotonic() + (IMAGE_SEC if clip['image'] else CLIP_TIMEOUT_SEC)
        while not done.wait(0.1):
            if stop.is_set():
                return 'stopped'
            if time.monotonic() > limit:
                if clip['image']:
                    return 'shown'  # it stays behind the next clips, as in the show
                if 'handle' in outcome:
                    outcome['handle'].cancel_goal_async()
                return 'timed out'
        with self.show_lock:
            if outcome.get('handle') in self.show_handles:
                self.show_handles.remove(outcome['handle'])
        return outcome['state']


def save_camera_threshold(path, name, value, measured):
    """Writes `name: value` into camera.yaml, keeping its other lines and comments."""
    text = path.read_text()
    day = datetime.date.today().isoformat()
    line = f'    {name}: {value}  # set on the dashboard {day}: closeness there {measured:.2f}'
    text, count = re.subn(rf'^    {name}:.*$', line, text, count=1, flags=re.M)
    if count != 1:
        raise ValueError(f'no "{name}:" line in {path}')
    path.write_text(text)


def make_handler(node, hub, allowed_hosts):
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass   # keep the terminal quiet

        def host_ok(self):
            # Stops another website from reaching this server through your browser by
            # pointing its own domain name at your computer ("DNS rebinding").
            if allowed_hosts is None:
                return True
            host = self.headers.get('Host', '').rsplit(':', 1)[0].lower()
            return host in allowed_hosts

        def reply(self, code, body, content_type='application/json'):
            if not isinstance(body, bytes):
                body = json.dumps(body).encode()
            self.send_response(code)
            self.send_header('Content-Type', content_type)
            self.send_header('Content-Length', str(len(body)))
            self.send_header('Cache-Control', 'no-store')
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            if not self.host_ok():
                self.reply(403, {'error': 'host not allowed'})
            elif self.path == '/':
                self.reply(200, PAGE.read_bytes(), 'text/html; charset=utf-8')
            elif self.path == '/api/events':
                self.stream()
            elif self.path == '/api/show':
                self.reply(200, node.show)
            elif self.path == '/api/camera/settings':
                try:
                    self.reply(200, node.camera_settings())
                except ValueError as error:
                    self.reply(503, {'error': str(error)})
            elif self.path.split('?')[0] == '/api/camera.jpg':
                picture = node.camera_picture()
                if picture is None:
                    self.reply(404, {'error': 'no camera picture yet'})
                else:
                    self.reply(200, picture, 'image/jpeg')
            else:
                self.reply(404, {'error': 'not found'})

        def stream(self):
            self.send_response(200)
            self.send_header('Content-Type', 'text/event-stream')
            self.send_header('Cache-Control', 'no-store')
            self.end_headers()
            client = hub.add()
            try:
                while rclpy.ok():
                    try:
                        text = 'data: ' + json.dumps(client.get(timeout=2.0)) + '\n\n'
                    except queue.Empty:
                        text = ': keep-alive\n\n'
                    self.wfile.write(text.encode())
                    self.wfile.flush()
            except OSError:
                pass   # the tab was closed
            finally:
                hub.remove(client)

        def do_POST(self):
            # Requiring JSON means another website cannot send commands with a plain form:
            # the browser asks permission first, and this server never grants it.
            if not self.host_ok():
                self.reply(403, {'error': 'host not allowed'})
                return
            if self.headers.get('Content-Type', '').split(';')[0] != 'application/json':
                self.reply(415, {'error': 'send application/json'})
                return
            try:
                length = int(self.headers.get('Content-Length', 0))
                if not 0 < length <= MAX_BODY:
                    raise ValueError('bad request size')
                request = json.loads(self.rfile.read(length))
                if not isinstance(request, dict):
                    raise ValueError('expected a JSON object')
                if self.path == '/api/publish':
                    data = request.get('data', {})
                    if not isinstance(data, dict):
                        raise ValueError('"data" must be an object')
                    self.reply(200, node.publish(request.get('topic'), data))
                elif self.path == '/api/clip':
                    show_stopped = node.stop_show()  # a clip sent by hand ends the whole-show run
                    if request.get('cancel'):
                        if node.clip_goal is not None or not show_stopped:
                            node.cancel_clip()
                    else:
                        clip_id = request.get('clip_id')
                        if not isinstance(clip_id, str) or not clip_id:
                            raise ValueError('"clip_id" is required')
                        node.play_clip(clip_id, bool(request.get('loop', False)))
                    self.reply(200, {})
                elif self.path == '/api/camera/calibrate':
                    self.reply(200, node.calibrate(request.get('level')))
                elif self.path == '/api/show':
                    if request.get('stop'):
                        node.stop_show()
                        self.reply(200, {})
                        return
                    first, gap = request.get('start', 0), request.get('gap_sec', 1.0)
                    if type(first) is not int:
                        raise ValueError('"start" must be a whole number')
                    if type(gap) not in (int, float) or not 0 <= gap <= 30:
                        raise ValueError('"gap_sec" must be 0 to 30')
                    self.reply(200, node.start_show(first, float(gap)))
                else:
                    self.reply(404, {'error': 'not found'})
            except ValueError as error:
                self.reply(400, {'error': str(error)})

    return Handler


def main():
    parser = argparse.ArgumentParser(description='Test dashboard for the FUN Machine ROS stack.')
    parser.add_argument('--host', default='127.0.0.1',
                        help='address to listen on (default: this computer only)')
    parser.add_argument('--port', type=int, default=8765)
    parser.add_argument('--in-container', action='store_true',
                        help='listen inside Docker; publish the port to 127.0.0.1 only')
    parser.add_argument('--clips', type=Path, default=CLIPS_YAML,
                        help='clips.yaml for the whole-show list (default: the one in src/)')
    args = parser.parse_args()
    try:
        show = load_show(args.clips)
    except (OSError, KeyError, TypeError, yaml.YAMLError) as error:
        print(f'WARNING: no whole-show list, could not read {args.clips}: {error}')
        show = []

    local = {'localhost', '127.0.0.1', '[::1]'}
    if args.in_container:
        args.host, allowed = '0.0.0.0', local
    elif args.host in ('127.0.0.1', 'localhost'):
        allowed = local
    else:
        allowed = None
        print('WARNING: anyone who can reach this address can drive the hardware.')

    rclpy.init()
    hub = Hub()
    node = DashboardNode(hub, show)
    server = ThreadingHTTPServer((args.host, args.port), make_handler(node, hub, allowed))
    server.daemon_threads = True
    threading.Thread(target=server.serve_forever, daemon=True).start()
    print(f'Dashboard: http://localhost:{args.port}   (Ctrl+C to quit)', flush=True)
    try:
        rclpy.spin(node)
    except (KeyboardInterrupt, ExternalShutdownException):
        pass
    finally:
        server.shutdown()
        rclpy.try_shutdown()


if __name__ == '__main__':
    main()
