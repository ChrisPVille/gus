#!/usr/bin/env python3
"""relay.py -- a line between clients and gusd that can be slow or broken: LISTEN TO CTL.

CTL is a file with one word, looked at ten times a second: "open", "cut" (every link ends
and no new one comes), "hold" (nothing gets through, and nobody is told), or a number of bytes per second for what the server sends.
"""
import os, select, socket, sys, time

listen, to, ctl = sys.argv[1:4]
server = socket.socket(socket.AF_UNIX)
server.bind(listen)
server.listen(8)
pairs = []                      # [client, gusd, what is to go to the client]
was = time.monotonic()


def drop(p):
    p[0].close()
    p[1].close()
    pairs.remove(p)


while True:
    with open(ctl) as f:
        how = f.read().strip()
    now = time.monotonic()
    share = int(int(how) * (now - was)) if how.isdigit() else 1 << 30
    was = now
    if how == "cut":
        for p in pairs[:]:
            drop(p)
    for p in pairs[:]:
        n = min(share, len(p[2]))
        if n:
            try:
                p[0].sendall(p[2][:n])
                p[2] = p[2][n:]
            except OSError:
                drop(p)
    poll = select.poll()
    poll.register(server, select.POLLIN)
    for p in pairs if how != "hold" else []:
        poll.register(p[0], select.POLLIN)
        if len(p[2]) < 65536:
            poll.register(p[1], select.POLLIN)
    ready = [fd for fd, _ in poll.poll(100)]
    if server.fileno() in ready:
        c, _ = server.accept()
        if how == "cut":
            c.close()
        else:
            g = socket.socket(socket.AF_UNIX)
            try:
                g.connect(to)
                pairs.append([c, g, b""])
            except OSError:
                c.close()
                g.close()
    for p in pairs[:]:
        try:
            if p[0].fileno() in ready and how != "hold":
                data = p[0].recv(65536)
                if not data:
                    drop(p)
                    continue
                p[1].sendall(data)
            if p[1].fileno() in ready:
                data = p[1].recv(65536)
                if not data:
                    drop(p)
                    continue
                p[2] += data
                if not how.isdigit():
                    p[0].sendall(p[2])
                    p[2] = b""
        except OSError:
            drop(p)
