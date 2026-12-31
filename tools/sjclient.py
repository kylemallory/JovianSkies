#!/usr/bin/env python3
"""Jovian Skies client SDK: run headless servers and pilots, and fly them through the ship bus. Python 3, standard library.

A pilot is the game itself, run headless (no window, GPU or sound): everything a player can do is a console command, so a
bot or a test flies with exactly the commands and flight computer a player has. State comes from bus topics
(docs/ship-bus.md): ship.state, ship.systems, radar.contacts, resupply, nav, events.

    from sjclient import Fleet
    with Fleet() as f:                       # temp settings, private ports, no LAN announce; everything stopped on exit
        f.server()                           # a dedicated server (flies no ship)
        a, b = f.pilot("Alpha"), f.pilot("Bravo")
        a.cmd("resupply extend")
        f.server_cmd("net.teleport Bravo coupling Alpha 0.6")
        a.wait(lambda: a.state("resupply")["link"] == "linked", 15)

Run it to get a fleet to fly against: tools/sjclient.py [pilot ...] [--port N] starts a server and pilots until Ctrl-C.

Pilot.cmd() runs console commands; Pilot.state(topic) is the newest message of a topic (subscribed on first use);
Pilot.wait(pred, timeout) polls until pred() is true. Bus.connect() talks to any running game (the one you play, say).
"""
import json
import os
import shutil
import socket
import subprocess
import tempfile
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_BINARY = os.path.join(ROOT, "build", "jovian-skies")


class BusError(RuntimeError):
    pass


class Bus:
    """One connection to a game's ship bus: commands, and topic subscriptions kept up to date in the background."""

    def __init__(self, path=None, tcp=None, timeout=10):
        if tcp:
            self.sock = socket.create_connection(("127.0.0.1", tcp), timeout=timeout)
        else:
            path = path or os.path.join(os.environ.get("XDG_RUNTIME_DIR", "/tmp"), "jovian-skies", "bus.sock")
            self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            self.sock.settimeout(timeout)
            self.sock.connect(path)
        self.sock.settimeout(None)
        self._lock = threading.Lock()
        self._replies = {}
        self._cv = threading.Condition()
        self._next = 0
        self.latest = {}          # topic -> newest message's data
        self.events = []          # pushed messages from the events topic (toasts, voice), oldest first
        self.hello = None
        self._closed = False
        self._reader = threading.Thread(target=self._read, daemon=True)
        self._reader.start()
        with self._cv:
            self._cv.wait_for(lambda: self.hello is not None or self._closed, timeout)

    def _read(self):
        buf = b""
        try:
            while True:
                chunk = self.sock.recv(65536)
                if not chunk:
                    break
                buf += chunk
                while b"\n" in buf:
                    line, buf = buf.split(b"\n", 1)
                    if not line.strip():
                        continue
                    msg = json.loads(line)
                    with self._cv:
                        if self.hello is None:
                            self.hello = msg
                        elif "topic" in msg:
                            if msg["topic"] == "events":
                                self.events.append(msg.get("data"))
                            self.latest[msg["topic"]] = msg.get("data")
                            self.latest[msg["topic"] + "@t"] = msg.get("t")
                        elif "id" in msg:
                            self._replies[msg["id"]] = msg
                        self._cv.notify_all()
        except OSError:
            pass
        with self._cv:
            self._closed = True
            self._cv.notify_all()

    def request(self, timeout=10, **req):
        with self._lock:
            self._next += 1
            rid = req["id"] = self._next
            self.sock.sendall((json.dumps(req) + "\n").encode())
        with self._cv:
            if not self._cv.wait_for(lambda: rid in self._replies or self._closed, timeout):
                raise BusError(f"no reply to {req}")
            if rid not in self._replies:
                raise BusError("the game closed the bus")
            return self._replies.pop(rid)

    def cmd(self, commands):
        """Run console commands (";" separates several). Returns their output; raises BusError if one failed."""
        r = self.request(cmd=commands)
        if not r.get("ok"):
            raise BusError(r.get("error") or r.get("output") or f"failed: {commands}")
        return r.get("output") or ""

    def try_cmd(self, commands):
        """Like cmd(), but returns (ok, output) instead of raising."""
        r = self.request(cmd=commands)
        return bool(r.get("ok")), r.get("output") or r.get("error") or ""

    def subscribe(self, *topics, hz=None):
        req = {"subscribe": list(topics)}
        if hz:
            req["hz"] = hz
        r = self.request(**req)
        if not r.get("ok"):
            raise BusError(r.get("error"))

    def close(self):
        try:
            self.sock.close()
        except OSError:
            pass


class Pilot:
    """A running game (headless pilot or server) and its bus."""

    def __init__(self, name, proc, bus_path, log_path):
        self.name, self.proc, self.bus_path, self.log_path = name, proc, bus_path, log_path
        self.bus = None
        self._subs = set()

    def connect(self, timeout=20):
        end = time.time() + timeout
        while True:
            if self.proc.poll() is not None:
                raise BusError(f"{self.name} exited (code {self.proc.returncode}); see {self.log_path}")
            try:
                self.bus = Bus(self.bus_path)
                return self
            except OSError:
                if time.time() > end:
                    raise BusError(f"{self.name}: no bus at {self.bus_path}")
                time.sleep(0.2)

    def cmd(self, commands):
        return self.bus.cmd(commands)

    def try_cmd(self, commands):
        return self.bus.try_cmd(commands)

    def state(self, topic="ship.state", hz=None, timeout=5):
        """The newest message of a topic; the first call subscribes and waits for one."""
        if topic not in self._subs:
            self._subs.add(topic)
            self.bus.subscribe(topic, hz=hz or {"ship.state": 30, "radar.contacts": 30, "resupply": 30}.get(topic))
            self.wait(lambda: topic in self.bus.latest, timeout, f"a {topic} message")
        return self.bus.latest[topic]

    def wait(self, pred, timeout=10, what="the condition"):
        """Poll pred() until it is true; raise TimeoutError after timeout seconds."""
        end = time.time() + timeout
        while True:
            try:
                if pred():
                    return True
            except (KeyError, TypeError, IndexError):
                pass
            if self.proc.poll() is not None:
                raise BusError(f"{self.name} exited while waiting for {what}; see {self.log_path}")
            if time.time() > end:
                raise TimeoutError(f"{self.name}: timed out after {timeout} s waiting for {what}")
            time.sleep(0.05)

    def contact(self, name):
        """This pilot's radar contact with the given name (None if not in range)."""
        for c in self.state("radar.contacts")["contacts"]:
            if c["name"] == name:
                return c
        return None

    def log(self):
        with open(self.log_path) as f:
            return f.read()

    def stop(self):
        if self.bus:
            self.bus.close()
        if self.proc.poll() is None:
            self.proc.terminate()
            try:
                self.proc.wait(10)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.wait()


class Fleet:
    """Starts a server and pilots on this machine, each with its own temporary settings and bus, on private ports that
    aren't announced on the LAN (so a game someone is playing never joins them). Stops them all on exit."""

    def __init__(self, binary=None, port=47950, workdir=None, keep=False, extra_env=None):
        self.binary = binary or os.environ.get("SJ_BINARY", DEFAULT_BINARY)
        self.port = port
        self.dir = workdir or tempfile.mkdtemp(prefix="sjfleet-", dir=os.environ.get("SJ_FLEET_DIR"))
        self.keep = keep
        self.env = dict(os.environ, **(extra_env or {}))
        self.pilots = []
        self.host = None
        self._n = 0

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.stop()

    def _launch(self, name, args, port):
        self._n += 1
        home = os.path.join(self.dir, f"{self._n}-{name}")
        for d in ("cfg", "data"):
            os.makedirs(os.path.join(home, d), exist_ok=True)
        bus_path = os.path.join(self.dir, f"{self._n}.sock")   # short: Unix socket paths must stay under ~100 characters
        log_path = os.path.join(home, "game.log")
        env = dict(self.env, XDG_CONFIG_HOME=os.path.join(home, "cfg"), XDG_DATA_HOME=os.path.join(home, "data"))
        cmd = [self.binary, "--pilot", name, "--bus", bus_path, "--no-announce", "--no-autojoin", "--port", str(port)] + args
        with open(log_path, "w") as log:
            proc = subprocess.Popen(cmd, env=env, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT)
        p = Pilot(name, proc, bus_path, log_path)
        return p.connect()

    def server(self, name="Server", drones=False):
        """A dedicated server on the fleet's port (no drones unless asked)."""
        args = ["--server"] + ([] if drones else ["--no-drones"])
        self.host = self._launch(name, args, self.port)
        self.host.wait(lambda: f"port {self.port}" in self.host.log(), 10, "the server to bind its port")
        return self.host

    def pilot(self, name, drones=False, join=True):
        """A headless pilot that joins the fleet's server. Ship-flying commands from the bus are allowed."""
        args = ["--headless"] + ([] if drones else ["--no-drones"])
        if join:
            args += ["--connect", f"127.0.0.1:{self.port}"]
        p = self._launch(name, args, self.port + 1 + self._n * 3)   # its own port, for the moment before it joins
        p.cmd("set bus.flight_input always")
        if join:
            p.wait(lambda: "net: Connected to" in p.log(), 15, "joining the server")
        self.pilots.append(p)
        return p

    def server_cmd(self, commands):
        return self.host.cmd(commands)

    def stop(self):
        for p in self.pilots + ([self.host] if self.host else []):
            p.stop()
        if not self.keep:
            shutil.rmtree(self.dir, ignore_errors=True)


def main():
    """A fleet to fly against: a dedicated server and headless pilots on this machine, until Ctrl-C."""
    import argparse
    import signal
    p = argparse.ArgumentParser(description="Start a local dedicated server and headless pilots; Ctrl-C stops them.")
    p.add_argument("pilots", nargs="*", default=["Wing"], help="headless pilots to start (default: Wing)")
    p.add_argument("--port", type=int, default=47850, help="the server's UDP port (default 47850)")
    p.add_argument("--binary", default=None, help="the game binary (default build/jovian-skies)")
    p.add_argument("--drones", action="store_true", help="with drones and waves")
    a = p.parse_args()
    f = Fleet(binary=a.binary, port=a.port, keep=True)
    signal.signal(signal.SIGTERM, lambda *_: (_ for _ in ()).throw(KeyboardInterrupt))
    try:
        f.server(drones=a.drones)
        for name in a.pilots:
            f.pilot(name, drones=a.drones)
        print(f"server on 127.0.0.1:{a.port} (not announced on the LAN); pilots: {', '.join(a.pilots) or 'none'}")
        print(f"join it:   ./build/jovian-skies --connect 127.0.0.1:{a.port}")
        print(f"buses:     server {f.host.bus_path}" + "".join(f"\n           {x.name} {x.bus_path}" for x in f.pilots))
        print(f"logs:      {f.dir}")
        print("Ctrl-C stops them.", flush=True)
        while all(x.proc.poll() is None for x in f.pilots + [f.host]):
            time.sleep(1)
        print("a game exited; stopping the rest")
    except KeyboardInterrupt:
        pass
    finally:
        f.stop()


if __name__ == "__main__":
    main()
