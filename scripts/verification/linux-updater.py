import ctypes
import hashlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tarfile
import threading
import time

root = Path(sys.argv[1])
fixture = root / "fixture"
evidence = root / "evidence"
fixture.mkdir(exist_ok=True)
evidence.mkdir(exist_ok=True)
source = root / "current"
package = fixture / "EndstoneManager-1.3.2-Linux-x86_64.tar.gz"
shutil.copyfile("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", fixture / "Custom.ttf")
with tarfile.open(package, "w:gz") as archive:
    archive.add(root / "next" / "EndstoneManager", arcname="EndstoneManager")
    archive.add(source / "launch.sh", arcname="launch.sh")
    (fixture / "last-file").write_text("new application file")
    archive.add(fixture / "last-file", arcname="last-file")
digest = hashlib.sha256(package.read_bytes()).hexdigest()
(fixture / "SHA256SUMS").write_text(f"{digest}  {package.name}\n")
official = "https://github.com/BuilderH7X/endstone-manager/releases/download/v1.3.2/"
(fixture / "release.json").write_text(json.dumps([dict(
    tag_name="v1.3.2", name="Controlled newer-version fixture", draft=False, prerelease=False,
    body="Isolated update verification package.", assets=[
        dict(name="SHA256SUMS", browser_download_url=official + "SHA256SUMS"),
        dict(name=package.name, browser_download_url=official + package.name,
             digest="sha256:" + digest, size=package.stat().st_size)
    ])]))

requests = []
class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path not in ("/SHA256SUMS", "/" + package.name):
            self.send_error(404)
            return
        payload = fixture / self.path[1:]
        length = payload.stat().st_size
        self.send_response(200)
        self.send_header("Content-Length", str(length))
        self.end_headers()
        delivered = 0
        try:
            with payload.open("rb") as stream:
                while chunk := stream.read(65536):
                    self.wfile.write(chunk)
                    delivered += len(chunk)
                    if payload == package:
                        time.sleep(.065)
        except (BrokenPipeError, ConnectionResetError):
            pass
        requests.append((self.path, delivered))

server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
threading.Thread(target=server.serve_forever, daemon=True).start()
transport = f"http://127.0.0.1:{server.server_port}"

linux = ctypes.CDLL(None, use_errno=True)
move_from, move_to, create = 0x40, 0x80, 0x100
event_header = struct.Struct("iIII")

def executable_changes(watch):
    raw = os.read(watch, 65536)
    events = []
    cursor = 0
    while cursor < len(raw):
        _, mask, _, length = event_header.unpack_from(raw, cursor)
        cursor += event_header.size
        if raw[cursor:cursor + length].rstrip(b"\0") == b"EndstoneManager":
            events.append(mask)
        cursor += length
    return events

def case(rollback):
    name = "rollback" if rollback else "success"
    home = root / name
    target = home / "installation"
    proof = evidence / name
    proof.mkdir()
    shutil.copytree(source, target, symlinks=True)
    if rollback:
        (target / "last-file").symlink_to(home / "keep")
        (home / "keep").write_text("do not overwrite")
    conf = home / "config" / "EndstoneManager"
    conf.mkdir(parents=True)
    settings = conf / "EndstoneManager.conf"
    settings.write_text("[appearance]\nlight=true\n[verification]\nmarker=preserve\n")
    data = home / "data" / "EndstoneManager" / "EndstoneManager"
    data.mkdir(parents=True)
    world = home / "server"
    world.mkdir()
    world_file = world / "world-preservation-marker"
    world_file.write_text("isolated server directory")
    registry = data / "servers.json"
    registry.write_text(json.dumps(dict(schemaVersion=1, activeServer="preserve",
        servers=[dict(id="preserve", name="Preserved Fixture", directory=str(world))])))
    original = hashlib.sha256((target / "EndstoneManager").read_bytes()).hexdigest()
    env = dict(os.environ, HOME=str(home), XDG_CONFIG_HOME=str(conf.parent),
               XDG_DATA_HOME=str(home / "data"), XDG_CACHE_HOME=str(home / "cache"),
               QT_QPA_PLATFORM="xcb")
    env.pop("ENDSTONE_SKIP_STARTUP_UPDATES", None)
    env.pop("QT_PLUGIN_PATH", None)
    request_index = len(requests)
    watch = linux.inotify_init1(os.O_NONBLOCK | os.O_CLOEXEC)
    if watch < 0:
        raise OSError(ctypes.get_errno(), "Unable to monitor portable replacement")
    if linux.inotify_add_watch(watch, os.fsencode(target), move_from | move_to | create) < 0:
        os.close(watch)
        raise OSError(ctypes.get_errno(), "Unable to monitor the test installation")
    with (proof / "application.log").open("w") as log:
        parent = subprocess.Popen([str(target / "launch.sh"), "--stage3-test", "--portable-live-driver",
                                   str(fixture), str(proof), transport], env=env, stdout=log, stderr=log)
        replacement = None
        try:
            if parent.wait(timeout=200):
                raise RuntimeError(f"{name}: Manager did not shut down normally")
            expected = original if rollback else hashlib.sha256((root / "next" / "EndstoneManager").read_bytes()).hexdigest()
            for _ in range(100):
                for proc in Path("/proc").glob("[0-9]*/exe"):
                    try:
                        if proc.resolve(strict=True) == target / "EndstoneManager":
                            replacement = int(proc.parent.name)
                    except OSError:
                        pass
                if replacement:
                    break
                time.sleep(.1)
            assert replacement and replacement != parent.pid, f"{name}: real Manager relaunch missing"
            assert hashlib.sha256((target / "EndstoneManager").read_bytes()).hexdigest() == expected
            for _ in range(100):
                histories = list((home / "data").rglob("update-history.json"))
                if any(("RolledBack" if rollback else "Succeeded") in p.read_text() for p in histories):
                    break
                time.sleep(.1)
            else:
                raise RuntimeError(f"{name}: restarted Manager did not confirm the helper’s version or rollback result")
            assert "marker=preserve" in settings.read_text() and 'light=true' in settings.read_text()
            assert "Preserved Fixture" in registry.read_text()
            assert world_file.read_text() == "isolated server directory"
            font_hash = hashlib.sha256((fixture / "Custom.ttf").read_bytes()).hexdigest()
            fonts_dir = data / "user-fonts"
            matches = [entry for entry in json.loads((fonts_dir / "registry.json").read_text())
                       if entry["sha256"] == font_hash]
            assert len(matches) == 1 and hashlib.sha256((fonts_dir / matches[0]["fileName"]).read_bytes()).hexdigest() == font_hash
            changes = executable_changes(watch)
            assert changes[:2] == [move_from, create], f"{name}: no original executable replacement was recorded"
            if rollback:
                assert (target / "last-file").is_symlink() and (home / "keep").read_text() == "do not overwrite"
                assert changes[-1] == move_to, "Rollback did not move the original executable back into place"
            else:
                assert (target / "last-file").read_text() == "new application file"
            transfers = [n for path, n in requests[request_index:] if path == "/" + package.name]
            assert len(transfers) >= 2 and 0 < transfers[0] < package.stat().st_size and package.stat().st_size in transfers[1:]
            subprocess.run(["import", "-window", "root", str(proof / "relaunched.png")], check=True)
            print(json.dumps(dict(case=name, original_pid=parent.pid, restarted_pid=replacement,
                                  installed_version="1.3.1" if rollback else "1.3.2",
                                  wire_bytes=transfers, verified_sha256=digest, executable_events=changes)), flush=True)
        finally:
            os.close(watch)
            if parent.poll() is None:
                parent.terminate()
                parent.wait(timeout=10)
            if replacement:
                os.kill(replacement, 15)

try:
    case(False)
    case(True)
finally:
    server.shutdown()
