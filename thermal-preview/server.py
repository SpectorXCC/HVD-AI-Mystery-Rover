import argparse
import json
import math
import signal
import subprocess
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlsplit


APP_DIR = Path(__file__).resolve().parent
WIDTH, HEIGHT = 32, 24
INTERVAL = 2.0
READ_TIMEOUT = 3.0
STALE_AFTER = 5.0


def parse_pixels(output):
    pixels = []
    for line in output.splitlines():
        if not line.startswith("PIX "):
            continue
        label, offset, *values = line.split()
        if int(offset) != len(pixels) or len(values) != 8:
            raise ValueError("Unexpected pixel block")
        pixels.extend(map(float, values))
    if len(pixels) != WIDTH * HEIGHT or not all(map(math.isfinite, pixels)):
        raise ValueError("Incomplete or invalid thermal frame")
    return pixels


class Sampler(threading.Thread):
    def __init__(self, reader):
        super().__init__(name="mlx90640-sampler")
        self.reader = reader
        self.stop = threading.Event()
        self.lock = threading.Lock()
        self.frame = None
        self.sampled_at = None
        self.failed = False

    def snapshot(self):
        with self.lock:
            if self.frame is None:
                return {"frame": None, "stale": False, "read_failed": self.failed}
            age = time.monotonic() - self.sampled_at
            return {
                "frame": {**self.frame, "age_ms": round(age * 1000)},
                "stale": self.failed or age >= STALE_AFTER,
                "read_failed": self.failed,
            }

    def run(self):
        next_sample = time.monotonic()
        last_error = None
        sequence = 0
        while not self.stop.wait(max(0, next_sample - time.monotonic())):
            try:
                result = subprocess.run(
                    [self.reader], capture_output=True, encoding="utf-8",
                    errors="replace", timeout=READ_TIMEOUT, check=True,
                )
                pixels = parse_pixels(result.stdout)
            except (OSError, subprocess.SubprocessError, ValueError) as error:
                with self.lock:
                    self.failed = True
                reason = getattr(error, "stderr", None)
                message = reason.splitlines()[0] if reason else str(error)
                if message != last_error:
                    print(f"Capture failed: {message}", flush=True)
                    last_error = message
            else:
                sequence += 1
                with self.lock:
                    self.frame = {
                        "sequence": sequence, "width": WIDTH, "height": HEIGHT,
                        "pixels": pixels, "min_c": min(pixels), "max_c": max(pixels),
                    }
                    self.sampled_at = time.monotonic()
                    self.failed = False
                if last_error is not None:
                    print("Capture recovered", flush=True)
                    last_error = None

            next_sample += INTERVAL
            now = time.monotonic()
            if next_sample < now:
                missed = math.ceil((now - next_sample) / INTERVAL)
                next_sample += missed * INTERVAL


class PreviewHandler(BaseHTTPRequestHandler):
    def do_GET(self):
        path = urlsplit(self.path).path
        if path == "/api/frame":
            body = json.dumps(self.server.sampler.snapshot(), allow_nan=False).encode()
            content_type = "application/json; charset=utf-8"
        elif path == "/":
            body = self.server.page
            content_type = "text/html; charset=utf-8"
        else:
            self.send_error(404)
            return

        try:
            self.send_response(200)
            self.send_header("Content-Type", content_type)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(body)
        except (BrokenPipeError, ConnectionResetError):
            pass  # A tab may disconnect while the response is being sent.

    def log_message(self, format, *args):
        pass


def main():
    parser = argparse.ArgumentParser(description="MLX90640 live thermal preview")
    parser.add_argument("--bind", default="192.168.114.1")
    parser.add_argument("--port", type=int, default=8080)
    parser.add_argument("--reader", type=Path, default=APP_DIR / "mlx_read")
    args = parser.parse_args()
    reader = args.reader.resolve()
    if not reader.is_file():
        parser.error(f"Capture program missing: {reader}. Build it as shown in README.md.")

    def stop_server(_signal, _frame):
        raise KeyboardInterrupt

    server_address = (args.bind, args.port)
    sampler = Sampler(str(reader))
    with ThreadingHTTPServer(server_address, PreviewHandler) as server:
        server.sampler = sampler
        server.page = (APP_DIR / "index.html").read_bytes()
        signal.signal(signal.SIGTERM, stop_server)
        sampler.start()
        try:
            print(f"Thermal preview at http://{args.bind}:{server.server_port}", flush=True)
            server.serve_forever()
        except KeyboardInterrupt:
            pass
        finally:
            sampler.stop.set()
            sampler.join()


if __name__ == "__main__":
    main()
