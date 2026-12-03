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
import http.server
import os
import webbrowser

HERE = os.path.dirname(os.path.abspath(__file__))


class Handler(http.server.SimpleHTTPRequestHandler):
    def end_headers(self):
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        self.send_header("Cross-Origin-Resource-Policy", "cross-origin")
        super().end_headers()


def default_dir():
    # the unpacked build archive has the page next to this script; in the repository it is in ../build
    if os.path.exists(os.path.join(HERE, "scopy.html")):
        return HERE
    return os.path.join(HERE, "..", "build")


parser = argparse.ArgumentParser(description="Serves the web build with the headers the threaded wasm needs.")
parser.add_argument("--dir", default=default_dir(), help="Folder to serve (default: the one with scopy.html).")
parser.add_argument("--port", type=int, default=8096, help="Port (default 8096).")
parser.add_argument("--bind", default="127.0.0.1", help="Address (default 127.0.0.1, this machine only).")
parser.add_argument("--proxy-port", type=int, default=30435, help="Port of proxy.py, for the page's URL (default 30435).")
parser.add_argument("--no-browser", action="store_true", help="Do not open the page in the browser.")
args = parser.parse_args()

os.chdir(args.dir)
url = f"http://localhost:{args.port}/scopy.html?proxy=ws://localhost:{args.proxy_port}"
server = http.server.ThreadingHTTPServer((args.bind, args.port), Handler)
print(f"Serving {os.getcwd()} at {url} (Ctrl+C to stop)")
if not args.no_browser:
    webbrowser.open(url)
try:
    server.serve_forever()
except KeyboardInterrupt:
    pass
