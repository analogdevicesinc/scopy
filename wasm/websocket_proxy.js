/*
 * Copyright (c) 2026 Analog Devices Inc.
 *
 * This file is part of Scopy
 * (see https://www.github.com/analogdevicesinc/scopy).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 *
 */

(function () {
  if (typeof SOCKFS === 'undefined' || !SOCKFS.websocket_sock_ops || typeof location === 'undefined') return;
  var proxy = new URLSearchParams(location.search).get('proxy');
  if (!proxy) return;
  proxy = proxy.replace(/\/+$/, '');

  var ops = SOCKFS.websocket_sock_ops;
  var origCreatePeer = ops.createPeer;
  ops.createPeer = function (sock, addr, port) {
    if (typeof addr !== 'string')
      return origCreatePeer.apply(this, arguments);

    var cfg = SOCKFS.websocketArgs || (Module['websocket'] = Module['websocket'] || {});
    var savedUrl = cfg['url'], savedProto = cfg['subprotocol'];
    cfg['url'] = proxy + '/' + addr + ':' + port;
    
    cfg['subprotocol'] = null;
    try {
      return origCreatePeer.apply(this, arguments);
    } finally {
      if (savedUrl === undefined) delete cfg['url']; else cfg['url'] = savedUrl;
      if (savedProto === undefined) delete cfg['subprotocol']; else cfg['subprotocol'] = savedProto;
    }
  };
})();
