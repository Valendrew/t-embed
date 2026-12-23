"""Spotify authorization for USB provisioning (PKCE)."""
import base64
import hashlib
import json
import os
import re
import secrets
import time
import urllib.error
import urllib.parse
import urllib.request
import webbrowser
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path

STATE = Path.home() / ".config/t-embed-spotify-remote"
PORT = 8888
REDIRECT = f"http://127.0.0.1:{PORT}/callback"
SCOPES = "user-read-playback-state user-modify-playback-state"
TOKEN_URL = "https://accounts.spotify.com/api/token"


class CheckError(Exception):
    pass


def save_login(data, destination):
    STATE.mkdir(parents=True, exist_ok=True, mode=0o700)
    tmp = destination.with_suffix(".tmp")
    tmp.unlink(missing_ok=True)
    fd = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    with os.fdopen(fd, "w") as f:
        json.dump(data, f)
    tmp.replace(destination)


def send(req):
    """Return (status, parsed body or None, headers). Never retries."""
    try:
        with urllib.request.urlopen(req, timeout=10) as r:
            status, body, headers = r.status, r.read(), r.headers
    except urllib.error.HTTPError as e:
        status, body, headers = e.code, e.read(), e.headers
    except OSError as e:
        raise CheckError(f"can't reach Spotify ({type(e).__name__}); result unknown")
    try:
        return status, json.loads(body), headers
    except ValueError:
        return status, None, headers


def exchange(client_id, **form):
    form["client_id"] = client_id
    req = urllib.request.Request(TOKEN_URL, urllib.parse.urlencode(form).encode())
    status, body, _ = send(req)
    if status != 200 or not body:
        reason = (body or {}).get("error", "unknown error")
        raise CheckError(f"login refused: HTTP {status}, {reason}")
    old = form.get("refresh_token")
    return {"client_id": client_id, "access_token": body["access_token"],
                "refresh_token": body.get("refresh_token", old),
                "expires": time.time() + body["expires_in"], "scope": body.get("scope", "")}


def authorize(client_id, scopes):
    if not re.fullmatch(r"[0-9a-f]{32}", client_id):
        raise CheckError("that isn't a Client ID (32 characters, 0-9 and a-f)")
    verifier = secrets.token_urlsafe(64)
    state = secrets.token_urlsafe(16)
    challenge = base64.urlsafe_b64encode(
        hashlib.sha256(verifier.encode()).digest()).rstrip(b"=").decode()
    got = {}

    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            url = urllib.parse.urlsplit(self.path)
            q = dict(urllib.parse.parse_qsl(url.query))
            ok = url.path == "/callback" and secrets.compare_digest(
                q.get("state", "").encode(), state.encode())
            if ok:
                got.update(q)
            self.send_response(200 if ok else 404)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.end_headers()
            if ok:
                self.wfile.write(b"<script>history.replaceState(null,'','/')</script>"
                                 b"You can close this tab and return to the terminal.")

        def log_message(self, *args):
            pass  # the request line contains the login code

    try:
        server = HTTPServer(("127.0.0.1", PORT), Handler)
    except OSError:
        raise CheckError(f"port {PORT} is already in use on this PC")
    url = "https://accounts.spotify.com/authorize?" + urllib.parse.urlencode({
        "client_id": client_id, "response_type": "code", "redirect_uri": REDIRECT,
        "scope": scopes, "state": state, "code_challenge_method": "S256",
        "code_challenge": challenge})
    print("Opening Spotify in your browser.", flush=True)
    if not webbrowser.open(url):
        server.server_close()
        raise CheckError("unable to open the browser")
    deadline = time.monotonic() + 300
    server.timeout = 1
    with server:
        while not got and time.monotonic() < deadline:
            server.handle_request()
    if "code" not in got:
        raise CheckError("login " + ("was declined" if got else "timed out"))
    return exchange(client_id, grant_type="authorization_code", code=got["code"],
               redirect_uri=REDIRECT, code_verifier=verifier)
