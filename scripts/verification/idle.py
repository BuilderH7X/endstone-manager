import csv
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import time

root = Path(sys.argv[1])
active = sys.argv[2] == "active-server"
targets = []
processes = []
logs = []
keys = ("timer", "paint", "update_request", "updater_timer", "updater_paint", "clicked_start", "updates_visible", "updater_cpu_ns")
counter_format = struct.Struct(f"={len(keys)}Q")
clock_ticks = os.sysconf("SC_CLK_TCK")

def snapshot(process, file):
    proc = Path(f"/proc/{process.pid}")
    stat = (proc / "stat").read_text().rsplit(")", 1)[1].split()
    memory = dict.fromkeys(("Rss:", "Private_Clean:", "Private_Dirty:"), 0)
    accounted = size = 0
    for line in (proc / "smaps").read_text().splitlines():
        key, *values = line.split()
        if key in memory:
            memory[key] += int(values[0])
        elif key == "Size:":
            size = int(values[0])
        elif key == "VmFlags:" and "ac" in values and "sh" not in values:
            accounted += size
    data = dict(zip(keys, counter_format.unpack(file.read_bytes())))
    return (int(stat[11]) + int(stat[12])) / clock_ticks, memory["Rss:"], (
        memory["Private_Clean:"] + memory["Private_Dirty:"]
    ), accounted, data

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
        config = "[onboarding]\nseen=true\n[console]\ndisk=true\n[monitoring]\ninterval=250\n[companion]\ninterval=250\n"
        counter = home / "counters"
        env = dict(os.environ, DISPLAY=f":{71 + index}", HOME=str(home),
                   XDG_DATA_HOME=str(home / "data"), XDG_CONFIG_HOME=str(conf.parent),
                   XDG_CACHE_HOME=str(home / "cache"), XDG_RUNTIME_DIR=str(run),
                   QT_QPA_PLATFORM="xcb",
                   ENDSTONE_IDLE_COUNTERS=str(counter), LD_PRELOAD=str(root / "idle-probe.so"))
        env.pop("QT_PLUGIN_PATH", None)
        if active:
            server = home / "server"
            server.mkdir()
            port = 29000 + 2 * index
            (server / "eula.txt").write_text("eula=true\n")
            (server / "server.properties").write_text(
                f"server-ip=127.0.0.1\nserver-port={port}\nserver-portv6={port+1}\n"
                "online-mode=true\nallow-list=true\nenable-lan-visibility=false\ntransport=nethernet\n"
                "level-name=Idle verification\nlevel-seed=4310926\n")
            plugins = server / "plugins"
            plugins.mkdir()
            import hashlib
            bridge = (bundle / "companion" / "endstone_manager_bridge.so").read_bytes()
            (plugins / "endstone_manager_bridge.so").write_bytes(bridge)
            identity = "idle-disposable"
            config += f"installed\\{identity.encode().hex()}=@ByteArray({hashlib.sha256(bridge).hexdigest()})\n"
            item = dict(id=identity, name="Idle disposable", endstone="0.11.17", minecraft="1.26.70.3",
                        directory=str(server), executable=str(root / "endstone" / "bin" / "python"),
                        arguments=["-I", "-B", "-m", "endstone", "--server-folder", ".", "--no-interactive"],
                        startupSeconds=180, port=port, ipv6Port=port+1)
            (data / "servers.json").write_text(json.dumps(dict(schemaVersion=1, activeServer=identity, servers=[item])))
            env["ENDSTONE_IDLE_START"] = "1"
        else:
            (data / "servers.json").write_text(json.dumps(dict(schemaVersion=1, servers=[])))
        (conf / "EndstoneManager.conf").write_text(config)
        display = subprocess.Popen(["Xvfb", env["DISPLAY"], "-screen", "0", "1280x820x24", "-nolisten", "tcp"])
        processes.append(display)
        time.sleep(1)
        log = (root / "evidence" / f"{app}.log").open("w")
        logs.append(log)
        manager = subprocess.Popen([str(bundle / "launch.sh")], env=env, stdout=log, stderr=log)
        processes.append(manager)
        targets.append((app, manager, counter, port if active else None))
    cutoff = time.monotonic() + 235
    def port_open(port):
        return any(int(row.split()[1].rsplit(":", 1)[1], 16) == port
                   for table in ("udp", "udp6", "tcp", "tcp6")
                   for row in Path(f"/proc/net/{table}").read_text().splitlines()[1:])

    def server_output(name):
        return '\n'.join(log.read_text(errors="replace") for log in sorted(
            (root / f"{name}-profile" / "server" / ".endstone-manager-logs").rglob("manager-*.log")))

    while True:
        all_ready = True
        for name, process, counter, port in targets:
            if process.poll() is not None:
                raise RuntimeError(f"{name} exited during setup")
            if not counter.exists() or counter.stat().st_size != counter_format.size:
                all_ready = False
                continue
            _, _, _, _, counts = snapshot(process, counter)
            if not counts["updates_visible"]:
                all_ready = False
            if port is not None:
                output = server_output(name)
                all_ready &= (bool(counts["clicked_start"]) and port_open(port)
                              and "Version: 1.26.70.3" in output and "Server started." in output
                              and "[ManagerBridge] Enabling manager_bridge" in output)
        if all_ready:
            break
        if time.monotonic() > cutoff:
            for index, (name, process, counter, port) in enumerate(targets):
                print(name, snapshot(process, counter) if counter.exists() else "no probe", port and port_open(port))
                subprocess.run(["xdotool", "search", "--onlyvisible", "--name", ".+"],
                               env=dict(os.environ, DISPLAY=f":{71 + index}"), check=False)
                subprocess.run(["import", "-display", f":{71 + index}", "-window", "root",
                                str(root / "evidence" / f"{name}-readiness.png")], check=False)
            raise RuntimeError("Both Updates views and requested servers must be ready before measuring")
        time.sleep(1)
    time.sleep(40)
    start = time.monotonic()
    with (root / "evidence" / "idle.csv").open("w", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow(("app", "elapsed_s", "cpu_seconds", "rss_kib", "private_resident_kib", "accounted_private_kib", *keys))
        for sample in range(361):
            for name, process, counter, port in targets:
                if port is not None and not port_open(port):
                    raise RuntimeError(f"{name} lost its disposable server")
                cpu, rss, private, accounted, counts = snapshot(process, counter)
                writer.writerow((name, round(time.monotonic() - start, 3), cpu, rss, private, accounted, *counts.values()))
            stream.flush()
            if sample % 60 == 0:
                print(f"Idle sample {sample}/360")
            if sample < 360:
                time.sleep(max(0, start + (sample + 1) * 5 - time.monotonic()))
finally:
    cleanup()
    if active:
        for app in ("stable", "current"):
            directory = root / f"{app}-profile" / "server"
            if directory.exists():
                (root / "evidence" / f"{app}-server.log").write_text(server_output(app))
                properties = directory / "server.properties"
                if properties.exists():
                    (root / "evidence" / f"{app}-server.properties").write_text(properties.read_text())
