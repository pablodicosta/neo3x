# SPDX-License-Identifier: GPL-2.0-or-later
"""A web server on this computer, for programs that use WINSOCK.DLL."""
import contextlib
import http.server
import threading
import time

PIECE = 3000


def head(contents):
    """What comes before a file"""
    return f"HTTP/1.0 200 OK\r\nServer: test\r\nDate: now\r\nContent-Length: {len(contents)}\r\n\r\n".encode()


@contextlib.contextmanager
def serve(files, pause=0.0):
    """Serves {"/path": bytes} while the block runs, and gives the port. pause: seconds between two pieces of a file"""
    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            contents = files.get(self.path)
            if contents is None:
                self.send_error(404)
                return
            self.wfile.write(head(contents))
            for at in range(0, len(contents), PIECE):
                self.wfile.write(contents[at:at + PIECE])
                time.sleep(pause)

        def log_message(self, *arguments):
            pass

    with http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
        thread = threading.Thread(target=server.serve_forever)
        thread.start()
        try:
            yield server.server_address[1]
        finally:
            server.shutdown()
            thread.join()
