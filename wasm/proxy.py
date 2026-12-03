#!/usr/bin/env python3
#
# Copyright (c) 2026 Analog Devices Inc.
#
# This file is part of Scopy
# (see https://www.github.com/analogdevicesinc/scopy).
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#

import argparse
import asyncio
import ipaddress
import logging
from urllib.parse import urlsplit

from websockets.asyncio.server import serve

IIOD_PORT = 30431

PRIVATE_NETWORKS = [ipaddress.ip_network(n) for n in ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16", "169.254.0.0/16")]

log = logging.getLogger("proxy")


def parse_target(path):
    """Path is "/<ipv4>:<port>"; the port defaults to iiod's. Returns (host, port), or None if not allowed."""
    target = path[1:]
    host, colon, port = target.rpartition(":")
    if not colon:
        host, port = target, IIOD_PORT
    try:
        port = int(port)
        addr = ipaddress.IPv4Address(host)
    except ValueError:
        return None
    if port != IIOD_PORT or not any(addr in network for network in PRIVATE_NETWORKS):
        return None
    return str(addr), port


def select_subprotocol(connection, subprotocols):
    return "binary" if "binary" in subprotocols else None


async def bridge(ws):
    path = urlsplit(ws.request.path).path
    target = parse_target(path)
    if target is None:
        log.warning("rejected target %s", path)
        await ws.close(1008, "target not allowed")
        return

    host, port = target
    tag = f"[{host}:{port}]"
    log.info("%s page connected from %s", tag, ws.request.headers.get("Origin"))
    try:
        reader, writer = await asyncio.open_connection(host, port)
    except OSError as e:
        log.info("%s TCP error: %s", tag, e)
        await ws.close(1011, str(e))
        return
    log.info("%s TCP connected", tag)

    async def page_to_board():
        async for message in ws:
            if isinstance(message, bytes):
                writer.write(message)
                await writer.drain()

    async def board_to_page():
        while data := await reader.read(65536):
            await ws.send(data)

    page = asyncio.create_task(page_to_board())
    board = asyncio.create_task(board_to_page())
    try:
        await asyncio.wait({page, board}, return_when=asyncio.FIRST_COMPLETED)
    finally:
        log.info("%s %s closed the connection", tag, "page" if page.done() else "board")
        for task in (page, board):
            task.cancel()
        await asyncio.gather(page, board, return_exceptions=True)
        writer.close()


async def main():
    parser = argparse.ArgumentParser(description="WebSocket to TCP proxy for reaching iiod from a browser.")
    parser.add_argument("--port", type=int, default=30435, help="Local WebSocket port (default 30435).")
    parser.add_argument("--allow-origin", action="append", default=[], metavar="ORIGIN",
                        help="Page origin allowed to connect (repeatable). Default: http://localhost:8096.")
    args = parser.parse_args()
    origins = args.allow_origin or ["http://localhost:8096"]

    async with serve(bridge, "127.0.0.1", args.port, origins=origins, select_subprotocol=select_subprotocol,
                     max_size=None, compression=None):
        log.info("proxy listening on ws://127.0.0.1:%d | allowed origins: %s", args.port, ", ".join(origins))
        await asyncio.get_running_loop().create_future()


if __name__ == "__main__":
    logging.basicConfig(level=logging.INFO, format="%(message)s")
    logging.getLogger("websockets").setLevel(logging.WARNING)
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        pass
