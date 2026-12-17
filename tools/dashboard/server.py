#!/usr/bin/env python3
"""Test dashboard: a web page for sending ROS messages and watching the results.

It is a stand-alone tool. It is not a ROS package, nothing in src/ depends on it, and it
only talks to the rest of the machine through ROS. See README.md in this folder.

    browser  <-- HTTP -->  this server (a ROS node called "test_dashboard")  <-- ROS -->  stack

  GET  /              the page: machine.html with --sim, index.html without
  GET  /machine       the visual machine page (machine.html)
  GET  /classic       the component-by-component page (index.html)
  GET  /api/clips     every clip ID in clips.yaml -> the URLs of its files
  GET  /media/<file>  a file from the media folder (the clips), for the page to play
  GET  /api/matrix_font  the LED matrix's two pixel fonts, read from matrix_render.cpp
  POST /api/clip_done {"goal": 3, "how": "completed" | "failed"}: (--sim) a clip ended in the page
  GET  /api/events    a live stream (Server-Sent Events) of ROS messages and node logs.
                      ?player=1: this tab plays the clips (--sim), so they wait for it to end them
  POST /api/publish   {"topic": "/teensy/lamp_0", "data": {"value": 30, "period_ms": 0}}
  POST /api/clip      {"clip_id": "sfx_ding", "loop": false}  or  {"cancel": true}
  GET  /api/show      every clip in clips.yaml, in the order of the show
  GET  /api/camera.jpg  camera_node's newest debug picture (boxes drawn); 404 if there is none
  GET  /api/camera/settings   camera_node's thresholds (nearby, at_machine, hysteresis)
  POST /api/camera/calibrate  {"level": "nearby" | "at_machine"}: sets that threshold from where
                              the person stands now, live and in camera.yaml
  POST /api/show      {"start": 0, "gap_sec": 1.0}  or  {"stop": true}: play them one after another

With --sim, the dashboard also stands in for clip_player: it serves /play_clip by playing
each clip in the open browser tabs (sound and video), and it answers each timed run
(actuator, motor, solenoid) with a DONE line when it would have ended, as the Teensy does.

SAFETY: this page can move real hardware. By default it only accepts connections from
the same computer. To use it on the Pi from a laptop, use an SSH tunnel (see README.md).
"""

import argparse
import datetime
import json
import mimetypes
import os
import queue
import random
import re
import statistics
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import quote, unquote, urlsplit

# Make ROS messages reject out-of-range numbers. Without this, a brightness of 300 in a
# uint8 field is silently sent as 44. Must be set before the message types are used.
os.environ['ROS_PYTHON_CHECK_FIELDS'] = '1'

import rclpy
import yaml
from rclpy.action import ActionClient, ActionServer, CancelResponse, GoalResponse
from rclpy.callback_groups import ReentrantCallbackGroup
from rclpy.executors import ExternalShutdownException, MultiThreadedExecutor
from rclpy.node import Node
from rclpy.qos import DurabilityPolicy, QoSProfile
from rcl_interfaces.msg import Log, Parameter, ParameterType, ParameterValue
from rcl_interfaces.srv import GetParameters, SetParameters
from rosidl_runtime_py.convert import message_to_ordereddict
from rosidl_runtime_py.set_message import set_message_fields
from sensor_msgs.msg import CompressedImage
from std_msgs.msg import Bool, Empty, Float32, String, UInt8, UInt32

from fun_interfaces.action import PlayClip
from fun_interfaces.msg import (AnalogReading, ButtonEvent, KeyEvent, LampCommand, LedCommand,
                                MatrixCommand, Presence, RunDone, ScreenText, ShipShore,
                                SoundEffect, SoundLoop, StripCommand, TimedRun)

PAGE = Path(__file__).with_name('index.html')
MACHINE_PAGE = Path(__file__).with_name('machine.html')
MEDIA_DIR = Path(__file__).resolve().parents[2] / 'clipped_footage'
MAX_BODY = 4096
CAMERA_WATCH_SEC = 5.0  # the camera picture is received this long after the page last asked
CALIBRATE_SEC = 3.0  # calibration uses the closeness readings of this many seconds
CALIBRATE_FACTOR = 0.9  # threshold = this x the closeness measured on the spot, so it counts there
CAMERA_THRESHOLDS = ('nearby', 'at_machine', 'hysteresis')

# ---------- the whole show's clips ----------
CLIPS_YAML = Path(__file__).resolve().parents[2] / 'src' / 'fun_hardware' / 'config' / 'clips.yaml'
CAMERA_YAML = CLIPS_YAML.with_name('camera.yaml')
MATRIX_RENDER = CLIPS_YAML.parents[1] / 'src' / 'matrix_render.cpp'  # the LED matrix's fonts  # camera_node's settings, next to clips.yaml
# Scenes in the order the show runs them, and the start of their clip IDs. Within a scene the
# clips keep their order in clips.yaml. Clip IDs that match no scene come last, under "Other".
SHOW_ORDER = [
    ('Press the Button', ('pb_',)),
    ('Startup Sequence', ('startup_',)),
    ('A Big Problem', ('bp_',)),
    ('AUGHHH', ('ah_',)),
    ('Dollar Eater', ('de_',)),
    ('Armed Button', ('ab_',)),
    ('The Punch', ('pu_',)),
    ('Sliders', ('sliders_', 'sfx_')),
]
IMAGE_EXTENSIONS = ('.png', '.jpg', '.jpeg', '.bmp', '.webp')
IMAGE_SEC = 3.0  # a picture stays up until something replaces it: show it this long, then go on
CLIP_TIMEOUT_SEC = 120.0  # a clip that has not ended by then is stopped, and the next one plays
CLIP_STATUS = {0: 'completed', 1: 'canceled / replaced', 2: 'failed'}

# ---------- --sim: the browser plays the clips ----------
AUDIO_EXTENSIONS = ('.mp3', '.m4a', '.wav', '.ogg', '.aac')
NO_TAB_CLIP_SEC = 2.0   # no page open to play it: a clip "lasts" this long, as in clip_player's sim
MAX_CLIP_SEC = 180.0    # a clip no page has finished by then ends anyway
MEDIA_TYPES = {'.mp4': 'video/mp4', '.mov': 'video/quicktime', '.m4a': 'audio/mp4',
               '.mp3': 'audio/mpeg', '.wav': 'audio/wav', '.png': 'image/png'}
# Timed runs, by topic: the DONE line the Teensy sends when one ends by itself, and its cap.
RUNS = {'/teensy/act_0': ('ACT 0', 10000), '/teensy/act_1': ('ACT 1', 10000),
        '/teensy/motor_0': ('MOTOR 0', 10000), '/teensy/solenoid': ('SOLENOID 0', 500)}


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


def load_clip_files(path):
    """clips.yaml: clip ID -> its files (paths under the media folder)."""
    with open(path, encoding='utf-8') as file:
        clips = yaml.safe_load(file)['clip_player']['ros__parameters']['clips']
    return {clip_id: files if isinstance(files, list) else [files] for clip_id, files in clips.items()}


def load_matrix_font(path):
    """The pixel fonts in matrix_render.cpp, so the page draws the matrix as matrix_node does:
    {"large": {"A": [" ### ", ...], ...}, "small": {...}}."""
    text = path.read_text(encoding='utf-8')
    fonts = {}
    for name, key in (('kLargeFont', 'large'), ('kSmallFont', 'small')):
        block = re.search(rf'{name}\[\] = \{{(.*?)\n\}};', text, re.S).group(1)
        glyphs = {}
        for char, rows in re.findall(r"\{'(\\.|[^'])', \{([^}]*)\}\}", block):
            glyphs[char[1] if char.startswith('\\') else char] = re.findall(r'"([^"]*)"', rows)
        fonts[key] = glyphs
    return fonts


def media_url(file):
    return '/media/' + quote(file)


def kind_of(file):
    name = file.lower()
    if name.endswith(IMAGE_EXTENSIONS):
        return 'image'
    return 'audio' if name.endswith(AUDIO_EXTENSIONS) else 'video'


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
        '/audio/sfx': SoundEffect,
        '/matrix/command': MatrixCommand,
    })
    return table


def json_safe(value):
    """Number arrays (e.g. MatrixCommand.pixels, a uint8[]) as plain lists, so json.dumps works."""
    if isinstance(value, dict):
        return type(value)((k, json_safe(v)) for k, v in value.items())
    if isinstance(value, (list, tuple)):
        return [json_safe(v) for v in value]
    if isinstance(value, (bytes, bytearray)):
        return list(value)
    if hasattr(value, 'tolist'):  # array.array, numpy arrays and numbers
        return value.tolist()
    return value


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
        self._players = set()   # clients that play the clips (the machine page, --sim)
        self._latest = {}   # topic -> last event, so a new tab sees the current values

    def add(self, player=False):
        client = queue.Queue(maxsize=1000)
        with self._lock:
            for event in self._latest.values():
                client.put_nowait({**event, 'replay': True})
            self._clients.append(client)
            if player:
                self._players.add(id(client))
        return client

    def remove(self, client):
        with self._lock:
            if client in self._clients:
                self._clients.remove(client)
            self._players.discard(id(client))

    def players(self):
        """How many open tabs play the clips."""
        with self._lock:
            return len(self._players)

    def send(self, event):
        event.setdefault('time', time.time())
        with self._lock:
            if event['type'] == 'msg':
                self._latest[event['topic']] = event
            elif event['type'] == 'log' and '===== Scene:' in event['text']:
                self._latest['scene'] = {**event, 'scene': True}   # a new tab sees the scene
            elif event['type'] == 'play':   # a new tab starts the clips playing now
                self._latest['play:' + event['slot']] = event
            elif event['type'] == 'ended':
                for key in ('play:current', 'play:backdrop'):
                    if self._latest.get(key, {}).get('goal') == event['goal']:
                        del self._latest[key]
            for client in self._clients:
                try:
                    client.put_nowait(event)
                except queue.Full:
                    pass   # a tab that stopped reading must not block ROS


class DashboardNode(Node):
    def __init__(self, hub, show, clip_files, media_dir, sim):
        super().__init__('test_dashboard')
        self.hub = hub
        self.show = show
        self.clip_files = clip_files
        self.media_dir = media_dir
        self.sim = sim
        self.run_timers = {}  # topic -> the timer that sends its DONE line (--sim)
        self.run_lock = threading.Lock()
        self.player = BrowserPlayer(self) if sim else None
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
        # Whether the brain wants detection now (only the scenes that use presence). Listen
        # only: a publisher here would not be transient local like the brain's.
        self.create_subscription(
            Bool, '/camera/detect', lambda m: self.on_message('/camera/detect', m),
            QoSProfile(depth=1, durability=DurabilityPolicy.TRANSIENT_LOCAL))
        # The brain's text on the HDMI screen (latched too), drawn over the page's screen.
        self.create_subscription(
            ScreenText, '/screen/text', lambda m: self.on_message('/screen/text', m),
            QoSProfile(depth=1, durability=DurabilityPolicy.TRANSIENT_LOCAL))
        # The ship/shore switch, latched by teensy_node. Listen only, like /camera/detect; the
        # page moves the simulated switch with a SHIPSHORE line on /teensy/sim_line.
        self.create_subscription(
            ShipShore, '/teensy/ship_shore', lambda m: self.on_message('/teensy/ship_shore', m),
            QoSProfile(depth=1, durability=DurabilityPolicy.TRANSIENT_LOCAL))
        self.closeness = []  # (time, closeness) of the last CALIBRATE_SEC, for calibration
        self.closeness_lock = threading.Lock()
        self.camera_get = self.create_client(GetParameters, '/camera/get_parameters')
        self.camera_set = self.create_client(SetParameters, '/camera/set_parameters')
        self.camera_jpeg = None  # the newest picture, kept only while a page watches
        self.camera_wanted_until = 0.0
        self.camera_sub = None
        self.create_timer(0.5, self.update_camera_subscription)

    def on_message(self, topic, msg):
        data = json_safe(message_to_ordereddict(msg))
        data.pop('stamp', None)
        self.hub.send({'type': 'msg', 'topic': topic, 'data': data})
        if self.sim and (topic in RUNS or topic == '/teensy/stop'):
            self.track_run(topic, data)

    # ---------- --sim: DONE lines for timed runs ----------

    def track_run(self, topic, data):
        """A new run replaces the one in progress; one that runs out sends DONE, like the Teensy."""
        with self.run_lock:
            topics = list(RUNS) if topic == '/teensy/stop' else [topic]
            for name in topics:
                timer = self.run_timers.pop(name, None)
                if timer:
                    timer.cancel()
            if topic not in RUNS:
                return
            line, cap = RUNS[topic]
            if topic == '/teensy/solenoid':
                speed, ms = 1, data['data']
            else:
                speed, ms = data['speed'], data['duration_ms']
            if speed == 0 or ms <= 0:
                return
            timer = threading.Timer(min(ms, cap) / 1000.0, self.run_done, args=(topic, line))
            timer.daemon = True
            self.run_timers[topic] = timer
            timer.start()

    def run_done(self, topic, line):
        with self.run_lock:
            if self.run_timers.get(topic) is None:
                return
            del self.run_timers[topic]
        self.pubs['/teensy/sim_line'].publish(String(data='DONE ' + line))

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
                f'no closeness readings in the last {CALIBRATE_SEC:g} s: is camera_node running, '
                'and is detection on (the show detects only in intro and press_button)?')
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


class Playing:
    """One /play_clip goal that the browser plays."""

    def __init__(self, number, clip_id, loop, file):
        self.number, self.clip_id, self.loop, self.file = number, clip_id, loop, file
        self.kind = kind_of(file) if file else None
        self.how = None   # completed, failed, replaced or canceled
        self.done = threading.Event()
        self._lock = threading.Lock()

    def finish(self, how):
        with self._lock:
            if self.how is None:
                self.how = how
                self.done.set()


class BrowserPlayer:
    """--sim: serves /play_clip like clip_player, but the open browser tabs play the clips.

    The same rules as clip_player: a new clip ends the one playing (a picture ends everything,
    an idle loop also ends the picture), a cancel stops it, a missing file fails it. A clip ends
    when a tab says it ended; with no tab open, after NO_TAB_CLIP_SEC.
    """

    def __init__(self, node):
        self.node = node
        self.lock = threading.Lock()
        self.number = 0
        self.slots = {'current': None, 'backdrop': None}
        self.last_take = {}
        self.server = ActionServer(
            node, PlayClip, '/play_clip', execute_callback=self.execute,
            goal_callback=lambda goal: GoalResponse.ACCEPT,
            cancel_callback=lambda goal: CancelResponse.ACCEPT,
            callback_group=ReentrantCallbackGroup())

    def pick(self, clip_id):
        """A file for the clip: a random take, never the same one twice in a row."""
        files = self.node.clip_files.get(clip_id)
        if not files:   # not listed: <clip_id>.mp4, .mp3 or .wav, as clip_player does
            files = [f'{clip_id}{ext}' for ext in ('.mp4', '.mp3', '.wav')
                     if (self.node.media_dir / f'{clip_id}{ext}').is_file()][:1]
        files = [f for f in files if (self.node.media_dir / f).is_file()]
        if not files:
            return None
        choices = [f for f in files if f != self.last_take.get(clip_id)] or files
        self.last_take[clip_id] = file = random.choice(choices)
        return file

    def finish(self, number, how):
        """A tab says the clip ended (completed or failed)."""
        with self.lock:
            for playing in self.slots.values():
                if playing is not None and playing.number == number:
                    playing.finish(how)

    def execute(self, handle):
        goal = handle.request
        file = self.pick(goal.clip_id)
        with self.lock:
            self.number += 1
            playing = Playing(self.number, goal.clip_id, goal.loop, file)
            replaced = [self.slots['current']]
            if playing.kind == 'image':
                replaced.append(self.slots['backdrop'])
                self.slots = {'current': None, 'backdrop': playing}
            else:
                if playing.kind == 'video' and goal.loop:
                    replaced.append(self.slots['backdrop'])
                    self.slots['backdrop'] = None
                self.slots['current'] = playing
        for old in replaced:
            if old is not None:
                old.finish('replaced')

        hub = self.node.hub
        if file is None:
            hub.send({'type': 'clip', 'text': f'{goal.clip_id}: no file for this clip, skipped'})
            playing.finish('failed')
        else:
            hub.send({'type': 'play', 'goal': playing.number, 'clip_id': goal.clip_id,
                      'file': media_url(file), 'kind': playing.kind, 'loop': goal.loop,
                      'slot': 'backdrop' if playing.kind == 'image' else 'current'})
        started = time.monotonic()
        while not playing.done.wait(0.05):
            elapsed = time.monotonic() - started
            if handle.is_cancel_requested:
                playing.finish('canceled')
            elif not goal.loop and (elapsed > MAX_CLIP_SEC
                                    or (hub.players() == 0 and elapsed > NO_TAB_CLIP_SEC)):
                playing.finish('completed')
        with self.lock:
            for slot, current in self.slots.items():
                if current is playing:
                    self.slots[slot] = None
        hub.send({'type': 'ended', 'goal': playing.number, 'clip_id': goal.clip_id,
                  'how': playing.how})

        try:
            if playing.how == 'canceled':
                handle.canceled()
            elif playing.how == 'completed':
                handle.succeed()
            else:
                handle.abort()
        except Exception:   # ROS is shutting down (Ctrl+C) while a clip plays: nothing to tell
            pass
        status = {'completed': PlayClip.Result.STATUS_COMPLETED,
                  'failed': PlayClip.Result.STATUS_FAILED}.get(playing.how,
                                                                PlayClip.Result.STATUS_CANCELED)
        return PlayClip.Result(status=status)


def save_camera_threshold(path, name, value, measured):
    """Writes `name: value` into camera.yaml, keeping its other lines and comments."""
    text = path.read_text()
    day = datetime.date.today().isoformat()
    line = f'    {name}: {value}  # set on the dashboard {day}: closeness there {measured:.2f}'
    text, count = re.subn(rf'^    {name}:.*$', line, text, count=1, flags=re.M)
    if count != 1:
        raise ValueError(f'no "{name}:" line in {path}')
    path.write_text(text)


def make_handler(node, hub, allowed_hosts, sim):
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

        def media(self, name):
            """A clip file, with byte ranges so the browser can stream and seek it."""
            root = node.media_dir.resolve()
            path = (root / unquote(name)).resolve()
            if root not in path.parents or not path.is_file():
                self.reply(404, {'error': 'no such file'})
                return
            size = path.stat().st_size
            start, end, code = 0, size - 1, 200
            match = re.fullmatch(r'bytes=(\d*)-(\d*)', self.headers.get('Range', ''))
            if match and match.group(1) + match.group(2):
                first, last = match.groups()
                if first:
                    start, end = int(first), min(int(last), size - 1) if last else size - 1
                else:
                    start = max(0, size - int(last))
                if start > end:
                    self.send_response(416)
                    self.send_header('Content-Range', f'bytes */{size}')
                    self.end_headers()
                    return
                code = 206
            kind = MEDIA_TYPES.get(path.suffix.lower()) or mimetypes.guess_type(path.name)[0]
            self.send_response(code)
            self.send_header('Content-Type', kind or 'application/octet-stream')
            self.send_header('Content-Length', str(end - start + 1))
            self.send_header('Accept-Ranges', 'bytes')
            if code == 206:
                self.send_header('Content-Range', f'bytes {start}-{end}/{size}')
            self.end_headers()
            try:
                with open(path, 'rb') as file:
                    file.seek(start)
                    left = end - start + 1
                    while left > 0:
                        chunk = file.read(min(65536, left))
                        if not chunk:
                            break
                        self.wfile.write(chunk)
                        left -= len(chunk)
            except OSError:
                pass   # the browser stopped reading (it often does, to seek)

        def do_GET(self):
            path = urlsplit(self.path).path
            if not self.host_ok():
                self.reply(403, {'error': 'host not allowed'})
            elif path in ('/', '/machine', '/classic'):
                page = MACHINE_PAGE if path == '/machine' or (path == '/' and sim) else PAGE
                self.reply(200, page.read_bytes(), 'text/html; charset=utf-8')
            elif path == '/api/clips':
                self.reply(200, {'sim': sim, 'clips': {
                    clip_id: [media_url(f) for f in files] for clip_id, files in node.clip_files.items()}})
            elif path == '/api/matrix_font':
                try:
                    self.reply(200, load_matrix_font(MATRIX_RENDER))
                except (OSError, AttributeError) as error:
                    self.reply(404, {'error': f'no matrix fonts: {error}'})
            elif path.startswith('/media/'):
                self.media(path[len('/media/'):])
            elif path == '/api/events':
                self.stream('player=1' in urlsplit(self.path).query)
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

        def stream(self, player=False):
            self.send_response(200)
            self.send_header('Content-Type', 'text/event-stream')
            self.send_header('Cache-Control', 'no-store')
            self.end_headers()
            client = hub.add(player)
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
                elif self.path == '/api/clip_done':
                    if node.player is None:
                        raise ValueError('the page plays clips only with --sim')
                    number, how = request.get('goal'), request.get('how')
                    if type(number) is not int or how not in ('completed', 'failed'):
                        raise ValueError('needs "goal" (a number) and "how" (completed or failed)')
                    node.player.finish(number, how)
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
    parser.add_argument('--media', type=Path, default=MEDIA_DIR,
                        help='folder with the clip files (default: clipped_footage in the repo)')
    parser.add_argument('--sim', action='store_true',
                        help='simulation: the page plays the clips (do not run clip_player too) and'
                             ' timed runs answer DONE. The page at / is the machine view')
    args = parser.parse_args()
    try:
        clip_files = load_clip_files(args.clips)
    except (OSError, KeyError, TypeError, yaml.YAMLError):
        clip_files = {}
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
    node = DashboardNode(hub, show, clip_files, args.media, args.sim)
    server = ThreadingHTTPServer((args.host, args.port), make_handler(node, hub, allowed, args.sim))
    server.daemon_threads = True
    threading.Thread(target=server.serve_forever, daemon=True).start()
    print(f'Dashboard: http://localhost:{args.port}   (Ctrl+C to quit)', flush=True)
    # Several threads, so that clips waiting for the page (--sim) do not hold up the rest.
    executor = MultiThreadedExecutor()
    executor.add_node(node)
    try:
        executor.spin()
    except (KeyboardInterrupt, ExternalShutdownException):
        pass
    finally:
        server.shutdown()
        rclpy.try_shutdown()


if __name__ == '__main__':
    main()
