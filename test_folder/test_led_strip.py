#!/usr/bin/env python3
"""Run after sourcing the built ROS workspace. Uses the hardware-free scene launch."""

import re
import signal
import subprocess
import tempfile
import time
import unittest
from pathlib import Path

import rclpy
from fun_interfaces.msg import AnalogReading
from std_msgs.msg import String


SERIAL = '[SIM] would send to Teensy: '
GREEN = SERIAL + 'STRIP 0 255 0'
CHASE = SERIAL + 'STRIP CHASE 255 160 40'
WHITE = SERIAL + 'STRIP 255 255 255'


class LedStripTest(unittest.TestCase):
    def setUp(self):
        rclpy.init()
        self.addCleanup(rclpy.shutdown)
        self.node = rclpy.create_node('led_strip_test')
        self.addCleanup(self.node.destroy_node)
        self.serial = self.node.create_publisher(String, '/teensy/sim_line', 10)
        self.proximity = self.node.create_publisher(AnalogReading, '/teensy/prox_0', 10)

    def launch(self, scene):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.log_path = Path(directory.name) / 'launch.log'
        with self.log_path.open('w') as output:
            self.process = subprocess.Popen(
                ['ros2', 'launch', 'fun_bringup', 'scenes.launch.xml', 'use_sim:=true',
                 f'start_scene:={scene}', 'sim_clip_sec:=0.2'],
                stdout=output, stderr=subprocess.STDOUT,
            )
        self.addCleanup(self.stop_launch)
        self.wait_for(f'Scene: {scene}')
        deadline = time.monotonic() + 10.0
        while time.monotonic() < deadline:
            if self.serial.get_subscription_count() and self.proximity.get_subscription_count():
                return
            rclpy.spin_once(self.node, timeout_sec=0.05)
        self.fail('Simulation subscriptions were not discovered')

    def stop_launch(self):
        if self.process.poll() is None:
            self.process.send_signal(signal.SIGINT)
            try:
                self.process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait()

    def log(self):
        return self.log_path.read_text(encoding='utf-8')

    def wait_for(self, marker):
        deadline = time.monotonic() + 10.0
        while time.monotonic() < deadline and self.process.poll() is None:
            log = self.log()
            if marker in log:
                return log
            rclpy.spin_once(self.node, timeout_sec=0.05)
        self.fail(f'Expected {marker!r} in launch output:\n{self.log()}')

    def assert_no_command(self, command, seconds=0.35):
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            self.assertNotIn(command, self.log())
            rclpy.spin_once(self.node, timeout_sec=0.025)

    def send(self, *lines):
        for line in lines:
            self.serial.publish(String(data=line))

    def test_big_red_button_runs_and_finishes_startup_chase(self):
        self.launch('intro')
        self.wait_for(SERIAL + 'STRIP 0 0 0')
        self.proximity.publish(AnalogReading(value=400))
        self.wait_for('Scene: press_the_button')
        self.send('BTN 0 1', 'BTN 4 0')
        self.assert_no_command(CHASE)
        self.send('BTN 4 1')
        self.wait_for(CHASE)
        self.assert_no_command(WHITE, seconds=1.0)
        log = self.wait_for(WHITE)
        self.assertLess(log.index(CHASE), log.index(WHITE))
        self.assertEqual(log.count(CHASE), 1)

    def test_dollar_eater_yes_turns_whole_strip_green(self):
        self.launch('dollar_eater')
        self.send('BTN 0 0', 'BTN 7 1')
        self.assert_no_command(GREEN)
        self.send('BTN 0 1')
        self.wait_for(GREEN)

    def test_dollar_eater_no_does_not_turn_strip_green(self):
        self.launch('dollar_eater')
        self.send('BTN 1 1')
        self.assert_no_command(GREEN)

    def test_only_solved_sliders_turn_whole_strip_green(self):
        self.launch('sliders')
        self.send('SLIDER 0 0', 'SLIDER 1 0', 'SLIDER 2 0')
        log = self.wait_for('Sliders: slider 2 is at 0, target')
        targets = dict(re.findall(r'Sliders: slider (\d) is at 0, target (\d+)', log))
        self.assertEqual(set(targets), {'0', '1', '2'})
        self.send(f'SLIDER 0 {targets["0"]}', f'SLIDER 1 {targets["1"]}')
        self.assert_no_command(GREEN, seconds=0.75)
        self.send(f'SLIDER 2 {targets["2"]}')
        self.assert_no_command(GREEN)
        self.wait_for(GREEN)


if __name__ == '__main__':
    unittest.main(verbosity=2)
