"""A home with two speakers, for `main.blood`: a Chromecast, found over multicast DNS and spoken to in Google's messages
over TLS 1.2 with a certificate of its own making, and a DLNA speaker. Both fetch the sound they are told of.
    home.py CERTIFICATE KEY REPORT      runs until REPORT.stop is there, and writes what was heard to REPORT"""
import json, os, re, socket, ssl, struct, sys, threading, time, urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

cert, key, report = sys.argv[1:]
heard = {"Attic": {"bytes": 0, "loud": 0, "told": []}, "Den": {"bytes": 0, "loud": 0, "told": []}}

def address():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.connect(("192.168.255.254", 9))
    return s.getsockname()[0]
me = address()

def fetch(who, url):
    try:
        with urllib.request.build_opener(urllib.request.ProxyHandler({})).open(url, timeout=10) as r:
            head = r.read(44)
            heard[who]["wav"] = head[:4] == b"RIFF" and head[8:16] == b"WAVEfmt " and r.headers["Content-Type"] == "audio/wav"
            while b := r.read(4096):
                heard[who]["bytes"] += len(b)
                heard[who]["loud"] = max(heard[who]["loud"], *map(abs, struct.unpack("<%dh" % (len(b) // 2), b[:len(b) // 2 * 2])))
    except Exception as e:
        heard[who]["trouble"] = repr(e)

# ---- the Chromecast
def number(n):
    out = b""
    while n > 127: out += bytes([n & 127 | 128]); n >>= 7
    return out + bytes([n])
def message(source, about, body):
    text = json.dumps(body).encode()
    b = b"\x08\x00" + b"".join(bytes([f << 3 | 2]) + number(len(x)) + x for f, x in ((2, source.encode()), (3, b"*"), (4, about.encode()))) + b"\x28\x00\x32" + number(len(text)) + text
    return struct.pack(">I", len(b)) + b
def opened(b):
    at, out = 0, {}
    def num():
        nonlocal at
        n = s = 0
        while True:
            c = b[at]; at += 1; n |= (c & 127) << s; s += 7
            if c < 128: return n
    while at < len(b):
        k = num()
        if k & 7 == 0: num()
        else: n = num(); out[k >> 3] = b[at:at + n].decode(); at += n
    return out
def exactly(c, n):
    b = b""
    while len(b) < n:
        some = c.recv(n - len(b))
        if not some: raise EOFError
        b += some
    return b
def attic(c):
    n, told, running, level = "urn:x-cast:com.google.cast.", heard["Attic"]["told"], False, 0.3
    heard["Attic"]["tls"] = c.version()
    while True:
        said = opened(exactly(c, struct.unpack(">I", exactly(c, 4))[0]))
        body = json.loads(said[6]); kind = body["type"]
        if kind != "PING": told.append(kind)
        status = lambda: c.sendall(message("receiver-0", n + "receiver", {"type": "RECEIVER_STATUS", "requestId": body.get("requestId", 0), "status": {
            "applications": [{"appId": "CC1AD845", "sessionId": "s-1", "transportId": "web-1"}] if running else [], "volume": {"level": level, "muted": False, "controlType": "attenuation"}}}))
        if kind == "PING": c.sendall(message(said[3], n + "tp.heartbeat", {"type": "PONG"}))
        # Longer than one TLS record, as real ones may be.
        elif kind == "LAUNCH": running = True; c.sendall(message("receiver-0", n + "receiver", {"type": "NOTHING", "filler": "x" * 40000})); status()
        elif kind == "SET_VOLUME": level = body["volume"].get("level", level); status()
        elif kind == "STOP": running = False; status()
        elif kind == "LOAD":
            threading.Thread(target=fetch, args=("Attic", body["media"]["contentId"]), daemon=True).start()
            c.sendall(message("web-1", n + "media", {"type": "MEDIA_STATUS", "requestId": body["requestId"], "status": [{"mediaSessionId": 1, "playerState": "PLAYING"}]}))
def attic_door(s):
    tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    tls.load_cert_chain(cert, key)
    tls.maximum_version = ssl.TLSVersion.TLSv1_2
    while True:
        c, _ = s.accept()
        def serve(c=c):
            try: attic(tls.wrap_socket(c, server_side=True))
            except EOFError: heard["Attic"]["bye"] = True
            except Exception as e: heard["Attic"]["trouble"] = repr(e)
        threading.Thread(target=serve, daemon=True).start()

def multicast(group, port):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    if hasattr(socket, "SO_REUSEPORT"): s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEPORT, 1)
    s.bind(("", port))
    s.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP, socket.inet_aton(group) + socket.inet_aton(me))
    return s
def names(port):
    s = multicast("224.0.0.251", 5353)
    label = lambda *a: b"".join(bytes([len(x)]) + x.encode() for x in a) + b"\0"
    service, host = label("_googlecast", "_tcp", "local"), label("attic", "local")
    one = label("Chromecast-1", "_googlecast", "_tcp", "local")
    record = lambda name, kind, data: name + struct.pack(">HHIH", kind, 1, 120, len(data)) + data
    while True:
        try: b, who = s.recvfrom(9000)
        except OSError as e: print("mDNS:", e, flush=True); continue
        # What everybody else on the network asks goes by, too.
        if service[:-1].lower() in b.lower(): print("mDNS from", who, len(b), "bytes", b[:4].hex(), flush=True)
        if b[2] & 128 or service[:-1].lower() not in b.lower() or who[1] == 5353: continue
        s.sendto(b[:2] + struct.pack(">HHHHH", 0x8400, 0, 1, 0, 3) + record(service, 12, one) + record(one, 33, struct.pack(">HHH", 0, 0, port) + host)
                 + record(one, 16, b"\x08fn=Attic") + record(host, 1, socket.inet_aton(me)), who)

# ---- the DLNA speaker
class Den(BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def answer(self, text):
        self.send_response(200); self.send_header("Content-Type", "text/xml"); self.send_header("Content-Length", str(len(text))); self.end_headers(); self.wfile.write(text.encode())
    def do_GET(self):
        part = lambda x: "<service><serviceType>urn:schemas-upnp-org:service:%s:1</serviceType><controlURL>/%s</controlURL></service>" % (x, x)
        self.answer('<?xml version="1.0"?><root xmlns="urn:schemas-upnp-org:device-1-0"><device><friendlyName>Den</friendlyName><serviceList>%s%s</serviceList></device></root>' % (part("AVTransport"), part("RenderingControl")))
    def do_POST(self):
        body = self.rfile.read(int(self.headers["Content-Length"])).decode()
        what = self.headers["SOAPACTION"].strip('"').split("#")[1]
        heard["Den"]["told"].append(what)
        if what == "SetAVTransportURI": Den.url = re.search("<CurrentURI>(.*?)</CurrentURI>", body)[1]
        if what == "Play": threading.Thread(target=fetch, args=("Den", Den.url), daemon=True).start()
        self.answer("<s:Envelope/>")
def search(port):
    s = multicast("239.255.255.250", 1900)
    while True:
        b, who = s.recvfrom(9000)
        if b.startswith(b"M-SEARCH") and b"MediaRenderer" in b:
            s.sendto(("HTTP/1.1 200 OK\r\nST: urn:schemas-upnp-org:device:MediaRenderer:1\r\nLOCATION: http://%s:%d/den.xml\r\n\r\n" % (me, port)).encode(), who)

door = socket.create_server((me, 0))
web = ThreadingHTTPServer((me, 0), Den)
for f, a in ((attic_door, door), (names, door.getsockname()[1]), (search, web.server_port)): threading.Thread(target=f, args=(a,), daemon=True).start()
threading.Thread(target=web.serve_forever, daemon=True).start()
print("at home on", me, flush=True)
# Whether the stand-in can be found at all: it asks for itself, as the app will.
def ask():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.settimeout(1.5)
    s.sendto(b"\0\0\0\0\0\1\0\0\0\0\0\0\x0b_googlecast\x04_tcp\x05local\0\0\x0c\x80\1", ("224.0.0.251", 5353))
    try: print("the Chromecast answers", len(s.recvfrom(9000)[0]), "bytes from", s.getsockname(), flush=True); return True
    except OSError as e: print("the Chromecast doesn't answer:", e, flush=True)
time.sleep(.5)
# On Windows a socket now and then hears nothing on this port, which the system has too. Another one does.
for _ in range(5):
    if ask(): break
    threading.Thread(target=names, args=(door.getsockname()[1],), daemon=True).start()
    time.sleep(.2)
open(report + ".ready", "w").close()
for _ in range(1200):
    if os.path.exists(report + ".stop"): break
    time.sleep(.1)
with open(report, "w") as f: json.dump(heard, f, indent=1)
print(json.dumps(heard))
a, d = heard["Attic"], heard["Den"]
# Eight seconds and two of it at once, and something in it that isn't silence.
ok = a.get("tls") == "TLSv1.2" and a.get("wav") and a["bytes"] > 8 * 192000 and a["loud"] > 1000 and {"LAUNCH", "LOAD", "SET_VOLUME", "STOP"} <= set(a["told"]) and "trouble" not in a
ok = ok and d.get("wav") and d["bytes"] > 2 * 192000 and d["loud"] > 1000 and d["told"] == ["SetAVTransportURI", "Play", "SetVolume", "Stop"] and "trouble" not in d
print("casting works" if ok else "CASTING DOESN'T WORK")
sys.exit(0 if ok else 1)
