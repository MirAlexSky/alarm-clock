# SPDX-License-Identifier: GPL-2.0-or-later
"""Run with xvfb-run -a /usr/bin/python3 test_notifications.py APP SCHEMA_DIR.

Requires PyGObject, gsettings and xwininfo. Each test uses a private D-Bus
session and a temporary GSettings keyfile profile.
"""

import os
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory
import time
import unittest

from gi.repository import Gio, GLib


APP = "io.github.alarm-clock-applet"
APP_PATH = "/io/github/alarm_clock_applet"
SETTINGS = "io.github.miralexsky.AlarmClock"
STATUS = "io.github.alarm_clock_applet.TimerStatus"
SERVICE = "org.freedesktop.Notifications"
SERVICE_PATH = "/org/freedesktop/Notifications"
DBUS = "org.freedesktop.DBus"
DBUS_PATH = "/org/freedesktop/DBus"
NOTIFICATION = Gio.DBusNodeInfo.new_for_xml(f"""
<node><interface name="{SERVICE}">
  <method name="GetCapabilities"><arg type="as" direction="out"/></method>
  <method name="Notify">
    <arg type="s" direction="in"/><arg type="u" direction="in"/>
    <arg type="s" direction="in"/><arg type="s" direction="in"/>
    <arg type="s" direction="in"/><arg type="as" direction="in"/>
    <arg type="a{{sv}}" direction="in"/><arg type="i" direction="in"/>
    <arg type="u" direction="out"/>
  </method>
</interface></node>
""")


def connect(bus):
    flags = Gio.DBusConnectionFlags
    return Gio.DBusConnection.new_for_address_sync(
        bus.get_bus_address(), flags.AUTHENTICATION_CLIENT | flags.MESSAGE_BUS_CONNECTION, None, None
    )


def call(connection, name, path, interface, method, parameters=None):
    return connection.call_sync(
        name, path, interface, method, parameters, None, Gio.DBusCallFlags.NONE, 1000, None
    ).unpack()


class NotificationServer:
    def __init__(self, bus, capabilities_delay, reply_delay):
        self.connection = connect(bus)
        self.capabilities_delay = capabilities_delay
        self.reply_delay = reply_delay
        self.capabilities_requests = []
        self.requests = []
        self.replies = []
        self.sources = set()
        self.registration = self.connection.register_object(
            SERVICE_PATH, NOTIFICATION.interfaces[0], self.handle_method, None, None
        )
        assert call(self.connection, DBUS, DBUS_PATH, DBUS, "RequestName",
                    GLib.Variant("(su)", (SERVICE, 4)))[0] == 1

    def reply(self, invocation, value, delay, on_reply=None):
        if delay == 0:
            invocation.return_value(value)
            if on_reply:
                on_reply()
            return

        def finish():
            self.sources.remove(source)
            invocation.return_value(value)
            if on_reply:
                on_reply()
            return GLib.SOURCE_REMOVE

        source = GLib.timeout_add(delay, finish)
        self.sources.add(source)

    def handle_method(self, connection, sender, path, interface, method, parameters, invocation):
        if method == "GetCapabilities":
            self.capabilities_requests.append(time.monotonic())
            self.reply(invocation, GLib.Variant("(as)", (["actions"],)), self.capabilities_delay)
        elif method == "Notify":
            self.requests.append((time.monotonic(), parameters.unpack()))
            notice_id = len(self.requests)
            self.reply(invocation, GLib.Variant("(u)", (notice_id,)), self.reply_delay,
                       lambda: self.replies.append(notice_id))

    def open_notice(self, notice_id):
        self.connection.emit_signal(None, SERVICE_PATH, SERVICE, "ActionInvoked",
                                    GLib.Variant("(us)", (notice_id, "open")))

    def release_name(self):
        call(self.connection, DBUS, DBUS_PATH, DBUS, "ReleaseName", GLib.Variant("(s)", (SERVICE,)))

    def close(self):
        for source in self.sources:
            GLib.source_remove(source)
        self.connection.unregister_object(self.registration)
        self.connection.close_sync(None)


class Notifications(unittest.TestCase):
    def setUp(self):
        self.directory = TemporaryDirectory(prefix="alarm-notifications-")
        self.addCleanup(self.directory.cleanup)
        base = Path(self.directory.name)
        # Preserve the Xvfb display while Gio creates a private session.
        self.env = os.environ.copy()
        self.bus = Gio.TestDBus.new(Gio.TestDBusFlags.NONE)
        self.bus.up()
        self.addCleanup(self.bus.down)
        self.connection = connect(self.bus)
        self.addCleanup(self.connection.close_sync, None)
        self.env.update(
            DBUS_SESSION_BUS_ADDRESS=self.bus.get_bus_address(),
            GSETTINGS_BACKEND="keyfile",
            GSETTINGS_SCHEMA_DIR=str(SCHEMA_DIR),
            XDG_CONFIG_HOME=str(base / "config"),
            XDG_DATA_HOME=str(base / "data"),
            XDG_STATE_HOME=str(base / "state"),
            XDG_CACHE_HOME=str(base / "cache"),
            XDG_RUNTIME_DIR=str(base / "run"),
            GDK_BACKEND="x11",
            NO_AT_BRIDGE="1",
            LC_ALL="C.UTF-8",
            LANGUAGE="C",
            G_DEBUG="fatal-criticals",
            G_MESSAGES_DEBUG="alarm-clock-applet",
        )
        (base / "run").mkdir(mode=0o700)
        self.log = base / "app.log"

    def server(self, capabilities_delay=0, reply_delay=0):
        server = NotificationServer(self.bus, capabilities_delay, reply_delay)
        self.addCleanup(server.close)
        return server

    def start(self, *timers):
        now = time.time_ns() // 1000
        boot = time.clock_gettime_ns(time.CLOCK_BOOTTIME) // 1000
        boot_id = Path("/proc/sys/kernel/random/boot_id").read_text().strip()
        runs = []
        for index, (name, seconds) in enumerate(timers, 1):
            remaining = seconds * 1_000_000
            runs.append({
                "id": GLib.Variant("u", index),
                "timer-id": GLib.Variant("u", index),
                "name": GLib.Variant("s", name),
                "boot-id": GLib.Variant("s", boot_id),
                "generation": GLib.Variant("s", f"notification-test-{index}"),
                "state": GLib.Variant("(uxxxxxx)", (
                    1, now // 1_000_000, max(1, seconds), remaining, boot + remaining, now, 0,
                )),
            })
        subprocess.run(
            ["gsettings", "set", SETTINGS, "timer-runs", GLib.Variant("aa{sv}", runs).print_(True)],
            env=self.env, check=True, timeout=2,
        )
        with self.log.open("w") as log:
            self.process = subprocess.Popen([APP_BINARY, "--hidden"], env=self.env,
                                            stdout=log, stderr=subprocess.STDOUT)
        self.addCleanup(self.stop_app)
        self.wait_until(self.status_ready, 2, "application startup")

    def status_ready(self):
        try:
            self.active()
        except GLib.Error as error:
            return_code = Gio.DBusError.get_remote_error(error)
            if return_code in (f"{DBUS}.Error.ServiceUnknown", f"{DBUS}.Error.UnknownMethod"):
                return False
            raise
        return True

    def stop_app(self):
        if self.process.poll() is None:
            try:
                self.activate("quit")
                self.process.wait(timeout=2)
            except (GLib.Error, subprocess.TimeoutExpired):
                self.process.kill()
                self.process.wait(timeout=2)

    def wait_until(self, condition, timeout, label):
        context = GLib.MainContext.default()
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            while context.iteration(False):
                pass
            if condition():
                return
            time.sleep(0.02)
        self.fail(f"Timed out waiting for {label}.\n{self.log.read_text()}")

    def activate(self, action):
        call(self.connection, APP, APP_PATH, "org.gtk.Actions", "Activate",
             GLib.Variant("(sava{sv})", (action, [], {})))

    def active(self):
        return call(self.connection, APP, APP_PATH, STATUS, "GetActiveTimers")[0]

    def tray(self):
        _, rows = call(self.connection, APP, APP_PATH, STATUS, "GetTrayTimers")
        return rows

    def window_mapped(self):
        tree = subprocess.run(["xwininfo", "-root", "-tree"], env=self.env,
                              capture_output=True, text=True, check=True, timeout=1).stdout
        windows = re.findall(r'^\s*(0x[0-9a-f]+) .*\("alarm-clock-applet" "[^"]+"\)\s+(\d+)x',
                             tree, re.MULTILINE)
        for window_id, width in windows:
            if int(width) > 100:
                info = subprocess.run(["xwininfo", "-id", window_id], env=self.env,
                                      capture_output=True, text=True, timeout=1).stdout
                return "Map State: IsViewable" in info
        return False

    def test_slow_notify_keeps_status_window_and_next_deadline_responsive(self):
        server = self.server(reply_delay=4000)
        self.start(("First", 1), ("Second", 3))
        self.wait_until(lambda: len(server.requests) == 1, 2, "first Notify")
        self.assertEqual([row["name"] for row in self.active()], ["Second"])
        self.wait_until(lambda: len(server.requests) == 2, 3, "second Notify")
        self.assertLess(server.requests[1][0] - server.requests[0][0], 2.5)
        self.assertEqual(server.replies, [])
        self.assertEqual(self.active(), [])
        self.assertEqual([row[3] for row in self.tray()], ["Time is up", "Time is up"])
        self.activate("show_alarms_list")
        self.wait_until(self.window_mapped, 1, "main window during delayed Notify")
        self.assertEqual(server.replies, [])
        self.wait_until(lambda: len(server.replies) == 2, 5, "both notification replies")
        self.assertEqual([request[1][3] for request in server.requests],
                         ["Time is up · First", "Time is up · Second"])

    def test_capabilities_timeout_falls_back_to_one_notice_without_actions(self):
        server = self.server(capabilities_delay=2200)
        self.start(("Fallback", 1))
        self.wait_until(lambda: len(server.requests) == 1, 4, "Notify after capability timeout")
        received, request = server.requests[0]
        self.assertEqual(request[5], [])
        self.assertGreaterEqual(received - server.capabilities_requests[0], 0.9)
        self.assertLess(received - server.capabilities_requests[0], 1.8)
        self.assertEqual([row[2] for row in self.tray()], ["Fallback"])

    def test_missing_service_preserves_local_event(self):
        self.start(("Offline", 1))
        self.wait_until(lambda: self.tray()[0][3] == "Time is up", 3, "event in tray")
        self.assertEqual(self.active(), [])
        self.assertFalse(self.window_mapped())
        self.activate("show_alarms_list")
        self.wait_until(self.window_mapped, 1, "event window without a notification service")

    def test_open_action_opens_window_with_current_event(self):
        server = self.server()
        self.start(("Open target", 0))
        self.wait_until(lambda: server.replies == [1], 3, "actionable notification")
        request = server.requests[0][1]
        self.assertEqual(request[0], "Alarm Clock")
        self.assertTrue(request[2].endswith(f"/96x96/apps/{APP}.png"))
        self.assertEqual(request[5], ["open", "Open"])
        self.assertFalse(self.window_mapped())
        server.open_notice(1)
        self.wait_until(self.window_mapped, 1, "notification action")

    def test_open_action_survives_acknowledgment(self):
        server = self.server()
        self.start(("Acknowledged", 1))
        self.wait_until(lambda: server.replies == [1], 3, "actionable notification")
        self.activate("stop_all")
        self.assertEqual(self.tray(), [])
        server.open_notice(1)
        self.wait_until(self.window_mapped, 1, "notification action after acknowledgment")

    def test_replacement_server_cannot_open_old_notification(self):
        former = self.server()
        self.start(("Former owner", 1), ("Current owner", 3))
        self.wait_until(lambda: former.replies == [1], 2, "old server reply")
        former.release_name()
        current = self.server()
        former.open_notice(1)
        current.open_notice(1)
        self.wait_until(lambda: current.replies == [1], 3, "new server reply")
        self.assertFalse(self.window_mapped())
        current.open_notice(1)
        self.wait_until(self.window_mapped, 1, "notification action from replacement server")

    def test_notify_timeout_keeps_event_without_retrying(self):
        server = self.server(reply_delay=6500)
        self.start(("Late reply", 1))
        self.wait_until(lambda: len(server.requests) == 1, 3, "Notify")
        self.wait_until(lambda: "Notification delivery failed" in self.log.read_text(), 6,
                        "Notify timeout")
        self.assertEqual(server.replies, [])
        self.assertEqual([row[2] for row in self.tray()], ["Late reply"])
        self.wait_until(lambda: server.replies == [1], 3, "late server reply")
        self.assertEqual(len(server.requests), 1)

    def test_quit_while_notify_is_pending(self):
        server = self.server(reply_delay=10000)
        self.start(("Pending", 1))
        self.wait_until(lambda: len(server.requests) == 1, 3, "pending Notify")
        self.activate("quit")
        self.assertEqual(self.process.wait(timeout=2), 0)
        self.assertEqual(server.replies, [])


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    APP_BINARY, SCHEMA_DIR = (Path(argument).resolve() for argument in sys.argv[1:])
    unittest.main(argv=sys.argv[:1], verbosity=2)
