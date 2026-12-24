# Use the real board from a browser on this PC, through the USB cable, without
# joining its WiFi. Needs pyserial.
#   python tests/heart_app/usb_bridge.py COM9        then open http://localhost:8081
# Close the serial monitor first: only one program can use the port.
import sys, threading, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import serial

usb = serial.Serial()
usb.port, usb.baudrate, usb.timeout = sys.argv[1], 115200, 5
usb.dtr = usb.rts = False
usb.open()
one_at_a_time = threading.Lock()


def line():
    text = usb.readline()
    if not text.endswith(b"\n"):
        raise TimeoutError("the board did not answer")
    return text.decode("utf-8", "replace").strip()


def ask(path):
    """Sends one request. Returns (code, type, body)."""
    with one_at_a_time:
        usb.reset_input_buffer()
        usb.write(b"GET " + path.encode() + b"\n")
        while True:
            text = line()
            if text.startswith("@@"):
                break
            if text:
                print("board:", text, flush=True)             # its log goes on in between
        code, size, kind = text[2:].split(" ", 2)
        body = usb.read(int(size))
        if len(body) != int(size):
            raise TimeoutError("the answer was cut short")
        return int(code), kind, body


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def do_GET(self):
        try:
            code, kind, body = ask(self.path)
        except (TimeoutError, ValueError, serial.SerialException) as e:
            print(f"{self.path}: {e}", flush=True)
            code, kind, body = 504, "text/plain", str(e).encode()
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *_):
        pass


def show_log():
    """Prints what the board says while no request is running."""
    while True:
        if one_at_a_time.acquire(timeout=1):
            try:
                if usb.in_waiting:
                    print("board:", usb.readline().decode("utf-8", "replace").strip(), flush=True)
            finally:
                one_at_a_time.release()
        time.sleep(0.05)


if __name__ == "__main__":
    port = int(sys.argv[2]) if len(sys.argv) > 2 else 8081
    threading.Thread(target=show_log, daemon=True).start()
    print(f"Open http://localhost:{port}", flush=True)
    ThreadingHTTPServer(("127.0.0.1", port), Handler).serve_forever()
