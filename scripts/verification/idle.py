import csv
import json
import os
from pathlib import Path
import socket
import struct
import subprocess
import sys
import time

root = Path(sys.argv[1])
active = sys.argv[2] == "active-server"
targets = []
processes = []
logs = []
keys = ("timer", "paint", "update_request", "updater_timer", "updater_paint", "clicked_start", "updates_visible")
clock_ticks = os.sysconf("SC_CLK_TCK")

def snapshot(process, file):
    stat = Path(f"/proc/{process.pid}/stat").read_text().rsplit(")", 1)[1].split()
    smaps = dict(line.split(":", 1) for line in Path(f"/proc/{process.pid}/smaps_rollup").read_text().splitlines()[1:])
    status = dict(line.split(":", 1) for line in Path(f"/proc/{process.pid}/status").read_text().splitlines())
    kb = lambda row: int(row.split()[0])
    data = dict(zip(keys, struct.unpack("=7Q", file.read_bytes())))
    return (int(stat[11]) + int(stat[12])) / clock_ticks, kb(smaps["Rss"]), (
        kb(smaps["Private_Clean"]) + kb(smaps["Private_Dirty"])
    ), kb(status["VmData"]), data

def cleanup():
    for process in reversed(processes):
        if process.poll() is None:
            process.terminate()
    for process in reversed(processes):
        try:
            process.wait(timeout=15)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()
    for stream in logs:
        stream.close()

try:
    for index, app in enumerate(("stable", "current")):
        bundle = root / app
        home = root / f"{app}-profile"
        data = home / "data" / "EndstoneManager" / "EndstoneManager"
        conf = home / "config" / "EndstoneManager"
        conf.mkdir(parents=True)
        data.mkdir(parents=True)
        run = home / "run"
        run.mkdir(mode=0o700)
        (conf / "EndstoneManager.conf").write_text(
            "[companion]\ninterval=250\n[monitoring]\ninterval=250\n")
        counter = home / "counters"
        env = dict(os.environ, DISPLAY=f":{71 + index}", HOME=str(home),
                   XDG_DATA_HOME=str(home / "data"), XDG_CONFIG_HOME=str(conf.parent),
                   XDG_CACHE_HOME=str(home / "cache"), XDG_RUNTIME_DIR=str(run),
                   QT_QPA_PLATFORM="xcb", ENDSTONE_SKIP_STARTUP_UPDATES="1",
                   ENDSTONE_IDLE_COUNTERS=str(counter), LD_PRELOAD=str(root / "idle-probe.so"))
        env.pop("QT_PLUGIN_PATH", None)
        if active:
            server = home / "server"
            server.mkdir()
            port = 29000 + 2 * index
            (server / "eula.txt").write_text("eula=true\n")
            (server / "server.properties").write_text(
                f"server-ip=127.0.0.1\nserver-port={port}\nserver-portv6={port+1}\n"
                "online-mode=true\nallow-list=true\nenable-lan-visibility=false\n")
            plugins = server / "plugins"
            plugins.mkdir()
            import hashlib
            bridge = (bundle / "companion" / "endstone_manager_bridge.so").read_bytes()
            (plugins / "endstone_manager_bridge.so").write_bytes(bridge)
            identity = "idle-disposable"
            with (conf / "EndstoneManager.conf").open("a") as config:
                config.write(f"\n[companion]\ninstalled\\{identity.encode().hex()}=@ByteArray({hashlib.sha256(bridge).hexdigest()})\n")
            item = dict(id=identity, name="Idle disposable", endstone="0.11.17", minecraft="1.26.70.3",
                        directory=str(server), executable=str(root / "endstone" / "bin" / "python"),
                        arguments=["-m", "endstone", "--server-folder", str(server), "--no-interactive"],
                        startupSeconds=180, port=port, ipv6Port=port+1)
            (data / "servers.json").write_text(json.dumps(dict(schemaVersion=1, activeServer=identity, servers=[item])))
            env["ENDSTONE_IDLE_START"] = "1"
        display = subprocess.Popen(["Xvfb", env["DISPLAY"], "-screen", "0", "1280x820x24", "-nolisten", "tcp"])
        processes.append(display)
        time.sleep(1)
        log = (root / "evidence" / f"{app}.log").open("w")
        logs.append(log)
        manager = subprocess.Popen([str(bundle / "launch.sh")], env=env, stdout=log, stderr=log)
        processes.append(manager)
        targets.append((app, manager, counter, port if active else None))
    cutoff = time.monotonic() + 190
    while True:
        all_ready = True
        for name, process, counter, port in targets:
            if process.poll() is not None:
                raise RuntimeError(f"{name} exited during setup")
            if not counter.exists() or counter.stat().st_size != 56:
                all_ready = False
                continue
            _, _, _, _, counts = snapshot(process, counter)
            if not counts["updates_visible"]:
                all_ready = False
            if port is not None:
                with socket.socket() as probe:
                    probe.settimeout(.2)
                    all_ready &= bool(counts["clicked_start"]) and probe.connect_ex(("127.0.0.1", port)) == 0
        if all_ready:
            break
        if time.monotonic() > cutoff:
            raise RuntimeError("Both Updates views and requested servers must be ready before measuring")
        time.sleep(1)
    time.sleep(40)
    start = time.monotonic()
    with (root / "evidence" / "idle.csv").open("w", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow(("app", "elapsed_s", "cpu_seconds", "rss_kib", "private_resident_kib", "vm_data_kib", *keys))
        for sample in range(361):
            for name, process, counter, _ in targets:
                cpu, rss, private, vm_data, counts = snapshot(process, counter)
                writer.writerow((name, round(time.monotonic() - start, 3), cpu, rss, private, vm_data, *counts.values()))
            stream.flush()
            if sample % 60 == 0:
                print(f"Idle sample {sample}/360")
            if sample < 360:
                time.sleep(max(0, start + (sample + 1) * 5 - time.monotonic()))
finally:
    cleanup()
