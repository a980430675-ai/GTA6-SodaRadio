import json
import socket
import sys

ev = sys.argv[1] if len(sys.argv) > 1 else "enter_vehicle"
port = int(sys.argv[2]) if len(sys.argv) > 2 else 27654
payload = json.dumps({"event": ev, "has_radio": 1, "station": 1}).encode("utf-8")
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.sendto(payload, ("127.0.0.1", port))
print(f"Sent to 127.0.0.1:{port} -> {payload.decode()}")
