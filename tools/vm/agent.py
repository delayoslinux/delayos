import http.server as h, os, subprocess, urllib.parse
class H(h.SimpleHTTPRequestHandler):
    def do_PUT(s):
        p = urllib.parse.unquote(s.path)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        open(p, 'wb').write(s.rfile.read(int(s.headers['Content-Length'])))
        s.send_response(201); s.end_headers()
    def do_POST(s):
        cmd = s.rfile.read(int(s.headers['Content-Length'])).decode()
        r = subprocess.run(['bash', '-lc', cmd], capture_output=True, timeout=1800)
        out = r.stdout + r.stderr + ('\n[rc=%d]\n' % r.returncode).encode()
        s.send_response(200); s.send_header('Content-Length', str(len(out))); s.end_headers(); s.wfile.write(out)
    def log_message(s, *a): pass
os.chdir('/')
h.ThreadingHTTPServer(('', 8000), H).serve_forever()
