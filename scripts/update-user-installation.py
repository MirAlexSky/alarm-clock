#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later

from ast import literal_eval
import ctypes
import errno
import fcntl
import gettext
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time


APP_ID = "io.github.alarm-clock-applet"
APP_PATH = "/io/github/alarm_clock_applet"
TRAY_ID = "alarm-clock-tray@alarm-clock-applet.github.io"
TRAY_ROOT = Path("gnome-shell/extensions")
SCHEMAS = Path("share/glib-2.0/schemas")
BINARY = Path("bin/alarm-clock-applet")
SOURCE = Path(__file__).resolve().parent.parent
INSTALL_PREFIX = Path.home() / ".local" / "opt" / "alarm-clock-applet"

gettext.bindtextdomain("alarm-clock-applet", str(INSTALL_PREFIX / "share" / "locale"))
gettext.textdomain("alarm-clock-applet")
_ = gettext.gettext


def output(*command):
    return subprocess.check_output(command, stderr=subprocess.PIPE, text=True, timeout=5).strip()


def app_call(method, *args):
    return output("gdbus", "call", "--session", "--timeout", "3", "--dest", APP_ID,
                  "--object-path", APP_PATH, "--method", method, *args)


def app_pid():
    command = ("gdbus", "call", "--session", "--timeout", "3", "--dest", "org.freedesktop.DBus",
               "--object-path", "/org/freedesktop/DBus", "--method",
               "org.freedesktop.DBus.GetConnectionUnixProcessID", APP_ID)
    try:
        reply = output(*command)
    except subprocess.CalledProcessError as error:
        if "GDBus.Error:org.freedesktop.DBus.Error.NameHasNoOwner:" in error.stderr:
            return None
        raise
    match = re.fullmatch(r"\(uint32 (\d+),\)", reply)
    if not match:
        raise RuntimeError(_("Could not identify the Alarm Clock process: {reply}").format(reply=reply))
    return int(match[1])


def assert_installed_process(pid, prefix):
    if not Path(f"/proc/{pid}/exe").samefile(prefix / BINARY):
        raise RuntimeError(_("Alarm Clock is running from another installation directory."))


def stop_app(prefix):
    pid = app_pid()
    if pid is None:
        return
    assert_installed_process(pid, prefix)
    app_call("org.gtk.Actions.Activate", "quit", "[]", "{}")
    for _attempt in range(50):
        if app_pid() is None:
            return
        time.sleep(0.1)
    raise RuntimeError(_("Alarm Clock did not exit after the quit command."))


def start_app(prefix, log, verify=True):
    env = dict(os.environ, GSETTINGS_SCHEMA_DIR=str(prefix / SCHEMAS))
    env["XDG_DATA_DIRS"] = f"{prefix / 'share'}:{env.get('XDG_DATA_DIRS') or '/usr/local/share:/usr/share'}"
    with log.open("ab") as stream:
        child = subprocess.Popen([prefix / BINARY, "--hidden"], cwd=prefix / "bin", env=env,
                                 stdin=subprocess.DEVNULL, stdout=stream, stderr=stream,
                                 start_new_session=True)
    if not verify:
        return
    for _attempt in range(50):
        if child.poll() is not None:
            break
        if app_pid() == child.pid:
            try:
                app_call("io.github.alarm_clock_applet.TimerStatus.GetTrayTimers")
            except subprocess.CalledProcessError as error:
                if "GDBus.Error:org.freedesktop.DBus.Error.UnknownMethod:" not in error.stderr:
                    raise
            else:
                return
        time.sleep(0.1)
    raise RuntimeError(_("The new build did not start. Log: {log}").format(log=log))


def exchange(left, right):
    rename = ctypes.CDLL(None, use_errno=True).renameat2
    rename.argtypes = [ctypes.c_int, ctypes.c_char_p, ctypes.c_int, ctypes.c_char_p, ctypes.c_uint]
    rename.restype = ctypes.c_int
    at_fdcwd = -100
    rename_exchange = 2
    if rename(at_fdcwd, os.fsencode(left), at_fdcwd, os.fsencode(right), rename_exchange):
        error = ctypes.get_errno()
        raise OSError(error, os.strerror(error), str(right))


def build_package(work, prefix):
    build = work / "build"
    build.mkdir()
    subprocess.run(["cmake", SOURCE, "-DCMAKE_BUILD_TYPE=Release", "-DBUILD_TESTING=ON",
                    "-DENABLE_GCONF_MIGRATION=OFF", f"-DCMAKE_INSTALL_PREFIX={prefix}"],
                   cwd=build, check=True)
    subprocess.run(["cmake", "--build", build, "--", "-j4"], check=True)
    subprocess.run(["ctest", "--output-on-failure"], cwd=build, check=True)
    stage = work / "stage"
    subprocess.run(["cmake", "--build", build, "--target", "install"], check=True,
                   env=dict(os.environ, DESTDIR=str(stage)))
    package = stage / prefix.relative_to(prefix.anchor)
    if not (package / SCHEMAS / "gschemas.compiled").is_file():
        raise RuntimeError(_("The package does not contain compiled GSettings schemas."))
    return package


def extension_files(directory):
    return {file.relative_to(directory): file.read_bytes()
            for file in directory.rglob("*") if file.is_file()}


def enable_new_extension(metadata):
    desktops = os.environ.get("XDG_CURRENT_DESKTOP", "").split(":")
    if "GNOME" not in desktops or not shutil.which("gnome-shell"):
        return
    try:
        version = output("gnome-shell", "--version").split()[-1].split(".")[0]
        if version not in metadata["shell-version"]:
            return
        settings = ("gsettings", "get", "org.gnome.shell")
        enabled = literal_eval(re.sub(r"^@as ", "", output(*settings, "enabled-extensions")))
        disabled = literal_eval(re.sub(r"^@as ", "", output(*settings, "disabled-extensions")))
        if TRAY_ID in enabled or TRAY_ID in disabled:
            return
        if output(*settings, "disable-user-extensions") == "true":
            return
        subprocess.run(["gsettings", "set", "org.gnome.shell", "enabled-extensions",
                        json.dumps([*enabled, TRAY_ID])], check=True, timeout=5)
        enabled = literal_eval(re.sub(r"^@as ", "", output(*settings, "enabled-extensions")))
        if TRAY_ID not in enabled:
            raise RuntimeError(_("GNOME did not save the extension setting."))
    except (OSError, subprocess.SubprocessError, ValueError, SyntaxError, RuntimeError) as error:
        if isinstance(error, subprocess.CalledProcessError) and error.stderr:
            print(error.stderr.strip(), file=sys.stderr)
        print(_("The extension is installed. Enable it in the Extensions app. {error}").format(error=error),
              file=sys.stderr)


def deploy(package, prefix, data_home):
    bundle = package / "share" / TRAY_ROOT / TRAY_ID
    bundle_files = extension_files(bundle)
    required = {Path("metadata.json"), Path("extension.js"), Path("stylesheet.css")}
    if not required.issubset(bundle_files):
        raise RuntimeError(_("The package does not contain the Alarm Clock extension bundle."))
    metadata = json.loads(bundle_files[Path("metadata.json")])
    if metadata.get("uuid") != TRAY_ID:
        raise RuntimeError(_("The packaged extension does not have the expected ID."))
    extension = data_home / TRAY_ROOT / TRAY_ID
    existed = os.path.lexists(extension)
    update_extension = extension.is_symlink() or bundle_files != extension_files(extension)

    backup = Path(tempfile.mkdtemp(prefix=".alarm-clock-applet-backup.", dir=prefix.parent))
    candidate = backup / "previous"
    shutil.copytree(package, candidate)
    candidate.chmod(prefix.stat().st_mode & 0o777)
    log = backup / "background-launch.log"

    pid = app_pid()
    if pid is not None:
        assert_installed_process(pid, prefix)

    if update_extension:
        extension.parent.mkdir(parents=True, exist_ok=True)
        tray_backup = Path(tempfile.mkdtemp(prefix=".alarm-clock-tray-backup.", dir=extension.parent.parent))
        tray_candidate = tray_backup / "previous"
        shutil.copytree(bundle, tray_candidate)

    exchanged = False
    try:
        if pid is not None:
            stop_app(prefix)
        exchange(candidate, prefix)
        exchanged = True
        if pid is not None:
            start_app(prefix, log)

        if update_extension and existed:
            exchange(tray_candidate, extension)
        elif update_extension:
            tray_candidate.rename(extension)
    except BaseException:
        if exchanged:
            try:
                stop_app(prefix)
            finally:
                exchange(candidate, prefix)
        if pid is not None and app_pid() is None:
            start_app(prefix, log, verify=False)
        raise

    print(_("Alarm Clock was updated. Previous build: {candidate}").format(candidate=candidate))
    if update_extension:
        if not existed:
            tray_backup.rmdir()
            enable_new_extension(metadata)
        else:
            print(_("Previous copy of the extension: {tray_candidate}").format(tray_candidate=tray_candidate))
        print(_("The extension is installed in {extension}. GNOME will load these files at the next login.")
              .format(extension=extension))
    else:
        print(_("The installed extension already matches the package: {extension}").format(extension=extension))


def main():
    home = Path.home()
    prefix = INSTALL_PREFIX
    data_home = Path(os.environ.get("XDG_DATA_HOME") or home / ".local" / "share")
    if not data_home.is_absolute():
        data_home = home / ".local" / "share"
    if os.geteuid() == 0 or prefix.is_symlink() or not (prefix / BINARY).is_file():
        raise RuntimeError(_("Run the updater as the owner of the existing installation at {prefix}.")
                           .format(prefix=prefix))

    with (prefix.parent / ".alarm-clock-applet-update.lock").open("a") as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError as error:
            if error.errno != errno.EAGAIN:
                raise
            raise RuntimeError(_("An Alarm Clock update is already in progress.")) from error
        with tempfile.TemporaryDirectory(prefix="alarm-clock-update.") as work:
            deploy(build_package(Path(work), prefix), prefix, data_home)


if __name__ == "__main__":
    try:
        main()
    except (OSError, subprocess.SubprocessError, RuntimeError, ValueError, KeyboardInterrupt) as error:
        if isinstance(error, subprocess.CalledProcessError) and error.stderr:
            print(error.stderr.strip(), file=sys.stderr)
        sys.exit(_("The Alarm Clock update was interrupted. {error}").format(error=error))
