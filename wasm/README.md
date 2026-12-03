# Web runtime files

Run the commands from the folder that contains `serve.py` (`wasm/` in the repository, the unpacked folder in the
build archive).

## Serve the page

Enough for USB devices. It opens the page in the default browser (use Chrome or Edge for USB devices).

Linux / macOS:

    python3 serve.py

Windows:

    py serve.py

Options:
- `--port` (default 8096)
- `--dir` (default: the folder with `scopy.html`)
- `--bind` (default 127.0.0.1)
- `--no-browser`: do not open the page
- `--proxy-port` (default 30435): the proxy port written in the page's URL

## ip: devices

They also need the WebSocket proxy. One-time setup:

Linux / macOS:

    python3 -m venv .venv
    .venv/bin/pip install -r requirements.txt

Windows:

    py -m venv .venv
    .venv\Scripts\pip install -r requirements.txt

Start the proxy in a second terminal:

Linux / macOS:

    .venv/bin/python proxy.py

Windows:

    .venv\Scripts\python proxy.py

`serve.py` opens the page with `?proxy=ws://localhost:30435` already. To open it by hand:

    http://localhost:8096/scopy.html?proxy=ws://localhost:30435

Proxy options:
- `--port` (default 30435)
- `--allow-origin` (repeatable, default http://localhost:8096): the page's origin; needed only if `serve.py` runs on
  another `--port`, then use `--allow-origin http://localhost:<that port>`

Only private IPv4 addresses (10/8, 172.16/12, 192.168/16, 169.254/16) on port 30431 are allowed.
