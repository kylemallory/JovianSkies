#!/usr/bin/env python3
"""Reference client for the Jovian Skies ship bus (docs/ship-bus.md). Python 3, standard library only.

  tools/jsbus.py "hangar.open carme; video.preset low"     run console commands, print their output
  tools/jsbus.py --describe video.msaa                     a variable as JSON
  tools/jsbus.py --topics                                  what can be subscribed to
  tools/jsbus.py --sub ship.state --hz 5 --count 10        stream a topic (Ctrl+C to stop)
  tools/jsbus.py --sub events --sub radar.contacts         several at once

Connects to $XDG_RUNTIME_DIR/jovian-skies/bus.sock unless given --socket PATH or --tcp PORT.
"""
import argparse
import json
import os
import socket
import sys


def connect(args):
    if args.tcp:
        return socket.create_connection(("127.0.0.1", args.tcp))
    path = args.socket or os.path.join(os.environ.get("XDG_RUNTIME_DIR", "/tmp"), "jovian-skies", "bus.sock")
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.connect(path)
    return s


def lines(sock):
    buf = b""
    while True:
        chunk = sock.recv(65536)
        if not chunk:
            return
        buf += chunk
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            if line.strip():
                yield json.loads(line)


def request(sock, stream, **req):
    req["id"] = request.next_id = getattr(request, "next_id", 0) + 1
    sock.sendall((json.dumps(req) + "\n").encode())
    for msg in stream:
        if msg.get("id") == req["id"]:
            return msg


def main():
    p = argparse.ArgumentParser(description="Jovian Skies ship bus client")
    p.add_argument("commands", nargs="?", help="console commands to run")
    p.add_argument("--socket", help="socket path")
    p.add_argument("--tcp", type=int, help="localhost TCP port (bus.tcp_port)")
    p.add_argument("--describe", help="describe a variable or command")
    p.add_argument("--topics", action="store_true", help="list topics")
    p.add_argument("--sub", action="append", default=[], help="subscribe to a topic (repeatable)")
    p.add_argument("--hz", type=float, help="rate for sampled topics")
    p.add_argument("--count", type=int, default=0, help="stop after this many topic messages")
    args = p.parse_args()

    sock = connect(args)
    stream = lines(sock)
    hello = next(stream)
    if args.commands:
        r = request(sock, stream, cmd=args.commands)
        out = r.get("output") or r.get("error") or ""
        if out:
            print(out)
        if not r.get("ok"):
            return 1
    if args.describe:
        print(json.dumps(request(sock, stream, describe=args.describe).get("result"), indent=2))
    if args.topics:
        for t in request(sock, stream, topics=True)["result"]:
            rate = f"{t['hz']:g} Hz (max {t['maxHz']:g})" if t["kind"] == "sampled" else "event"
            print(f"{t['name']:16} {rate:22} {t['description']}")
    if args.sub:
        req = {"subscribe": args.sub}
        if args.hz:
            req["hz"] = args.hz
        r = request(sock, stream, **req)
        if not r.get("ok"):
            print(r.get("error"), file=sys.stderr)
            return 1
        n = 0
        try:
            for msg in stream:
                if "topic" in msg:
                    print(json.dumps(msg), flush=True)
                    n += 1
                    if args.count and n >= args.count:
                        break
        except KeyboardInterrupt:
            pass
    if not (args.commands or args.describe or args.topics or args.sub):
        print(json.dumps(hello, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
