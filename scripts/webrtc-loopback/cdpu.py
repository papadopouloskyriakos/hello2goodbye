# SPDX-License-Identifier: Apache-2.0
# Chrome DevTools client (stdlib only): evaluate JS in the page whose URL contains a substring.
# Usage: cdpu.py <port> <url-substring> <js>
import base64, json, os, socket, struct, sys, urllib.request
port, sub, expr = int(sys.argv[1]), sys.argv[2], sys.argv[3]
pages = json.load(urllib.request.urlopen("http://127.0.0.1:%d/json" % port, timeout=10))
cand = [p for p in pages if p.get("type") == "page" and sub in p.get("url", "")]
if not cand:
    sys.exit("no page with %r; pages: %s" % (sub, [p.get("url", "")[:60] for p in pages]))
path = "/" + cand[0]["webSocketDebuggerUrl"].split("/", 3)[3]
s = socket.create_connection(("127.0.0.1", port), timeout=60)
key = base64.b64encode(os.urandom(16)).decode()
s.sendall(("GET %s HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
           "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n" % (path, port, key)).encode())
buf = b""
while b"\r\n\r\n" not in buf:
    buf += s.recv(4096)
buf = buf.split(b"\r\n\r\n", 1)[1]
msg = json.dumps({"id": 1, "method": "Runtime.evaluate", "params": {
    "expression": expr, "returnByValue": True, "awaitPromise": True, "userGesture": True}}).encode()
mask = os.urandom(4)
if len(msg) < 126:
    hdr = bytes([0x81, 0x80 | len(msg)])
elif len(msg) < 65536:
    hdr = bytes([0x81, 0x80 | 126]) + struct.pack(">H", len(msg))
else:
    hdr = bytes([0x81, 0x80 | 127]) + struct.pack(">Q", len(msg))
s.sendall(hdr + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(msg)))
def recv_exact(n):
    global buf
    while len(buf) < n:
        chunk = s.recv(65536)
        if not chunk:
            sys.exit("connection closed")
        buf += chunk
    out, buf = buf[:n], buf[n:]
    return out
while True:
    b0, b1 = recv_exact(2)
    n = b1 & 0x7f
    if n == 126:
        n = struct.unpack(">H", recv_exact(2))[0]
    elif n == 127:
        n = struct.unpack(">Q", recv_exact(8))[0]
    data = json.loads(recv_exact(n))
    if data.get("id") == 1:
        r = data.get("result", {})
        if "exceptionDetails" in r:
            print("EXCEPTION", json.dumps(r["exceptionDetails"])[:400])
        else:
            v = r.get("result", {}).get("value")
            print(v if isinstance(v, str) else json.dumps(v))
        break
