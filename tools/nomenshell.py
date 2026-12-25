#!/usr/bin/env python3
"""本機的 Nomen Land 外框模擬器：上傳之前，先確認匯出的房間套件在「站方的沙盒」裡跑得起來。

    python3 tools/nomenshell.py <mooso export nomen 的輸出資料夾> [--port 8960]

然後用瀏覽器開它印出來的網址（或交給 tools/webtest.py）。它照 Nomen Land 的規則做了這些事：
  * 房間頁面放在另一個來源的 <iframe sandbox="allow-scripts allow-pointer-lock"> 裡，每個檔案都帶站方那一條 Content-Security-Policy。
  * 套件裡的 .wasm、server.js、dev/ 不會被送給頁面（站上也是這樣）。檔案大小與副檔名照站上的上限檢查。
  * server.js 在外框裡執行：全域的 room（sendTo／broadcast）和 db（D1 的樣子，背後是記憶體裡的 SQLite）。
  * 右上角畫出站方 ☰ 會佔的 52×52 px，方便看有沒有被自己的介面蓋到。
注意：/sdk/v1/nomen/room.js 與 site.js 是這支工具自己寫的替身（只做到頁面與 server.js 互傳訊息、reload），不是站方的檔案；
      它不能取代在站上的試播房實測，只是先把明顯的問題擋下來。外框頁面上的 window.__mooso 是房間頁面回報的狀態（網址要帶 ?report=1）。"""
import argparse
import http.server
import json
import os
import re
import sqlite3
import sys
import threading

ALLOWED = {"html", "js", "mjs", "css", "json", "txt", "glb", "png", "jpg", "jpeg", "webp", "ktx2", "mp3", "ogg", "wav", "m4a", "woff2"}
MIME = {"html": "text/html; charset=utf-8", "js": "text/javascript; charset=utf-8", "mjs": "text/javascript; charset=utf-8", "css": "text/css; charset=utf-8",
        "json": "application/json", "txt": "text/plain; charset=utf-8", "png": "image/png", "jpg": "image/jpeg", "jpeg": "image/jpeg", "webp": "image/webp",
        "mp3": "audio/mpeg", "ogg": "audio/ogg", "wav": "audio/wav", "m4a": "audio/mp4", "woff2": "font/woff2", "glb": "model/gltf-binary", "ktx2": "image/ktx2"}

ROOM_JS = r"""// 本機替身（不是站方的 nomen/room）：只做到頁面和 server.js 互傳訊息
const listeners = {};
function emit(ev, arg) { for (const fn of listeners[ev] || []) { try { fn(arg); } catch (e) { console.error(e); } } }
let me = null, port = null;
const ready = new Promise((resolve, reject) => {
  const fail = (code) => { const e = new Error(code); e.code = code; reject(e); };
  if (window.parent === window) { fail('NOT_EMBEDDED'); return; }
  const ch = new MessageChannel();
  port = ch.port1;
  port.onmessage = (ev) => {
    const m = ev.data || {};
    if (m.t === 'welcome') { me = m.me; resolve(); }
    else if (m.t === 'message') emit('message', { from: null, player: null, data: m.data });
    else if (m.t === 'server') emit('server', { state: m.state });
    else if (m.t === 'updated') emit('updated', {});
  };
  window.parent.postMessage({ shell: 'room-hello' }, '*', [ch.port2]);
  setTimeout(() => { if (!me) fail('NOT_EMBEDDED'); }, 2000);
});
export const room = {
  get me() { return me; }, players: new Map(), max: 16,
  ready() { return ready; },
  on(ev, fn) { (listeners[ev] = listeners[ev] || []).push(fn); return () => { listeners[ev] = listeners[ev].filter((f) => f !== fn); }; },
  setPose() {},
  send(data) { const s = JSON.stringify(data); if (s.length > 4096) { console.warn('message too large'); return; } if (port && me) port.postMessage({ t: 'send', data: JSON.parse(s) }); },
  leave() { window.parent.postMessage({ shell: 'leave' }, '*'); },
  pageOf() { return 'index.html'; },
};
"""
SITE_JS = r"""// 本機替身（不是站方的 nomen/site）
export const site = {
  current: 'index.html',
  async pages() { return [{ file: 'index.html', title: '' }]; },
  async go() { return false; },
  async reload() { if (window.parent === window) return false; window.parent.postMessage({ shell: 'reload' }, '*'); return true; },
  context: { async get() { return undefined; }, async set() {}, async delete() {}, async all() { return {}; } },
};
"""
OUTER = r"""<!doctype html><html lang="zh-Hant"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<title>Nomen 外框模擬器</title>
<style>html,body{margin:0;height:100%;overflow:hidden;background:#000}iframe{position:fixed;inset:0;width:100%;height:100%;border:0}
#menu{position:fixed;top:4px;right:4px;width:44px;height:44px;border:0;background:rgba(0,0,0,.25);color:#fff;font:22px sans-serif;border-radius:8px;z-index:5}
#corner{position:fixed;top:0;right:0;width:52px;height:52px;outline:1px dashed rgba(255,80,80,.9);pointer-events:none;z-index:4}</style>
<iframe id="f" sandbox="allow-scripts allow-pointer-lock" allow=""></iframe><div id="corner"></div><button id="menu" title="選單">☰</button>
<script type="module">
const U = new URLSearchParams(location.search);
const me = { id: 'p-local', name: U.get('name') || '測試員', color: '#ff8800', operator: false };
if (U.get('test')) me.test = true;
const shell = window.__shell = { sent: [], out: [], faults: [], logs: [], reloads: 0, status: null, hasServer: @HAS_SERVER@ };
let port = null, cb = null;
// 資料庫：D1 的樣子。只能在回呼裡用；每個回呼最多 50 個查詢
async function sql(list) {
  if (!cb) throw new Error('db: only inside a callback');
  cb.q += list.length;
  if (cb.q > 50) throw new Error('db: too many queries');
  const r = await fetch('/__sql', { method: 'POST', body: JSON.stringify(list) });
  if (!r.ok) throw new Error('db: ' + await r.text());
  return r.json();
}
const wrap = (r) => ({ results: r.rows, success: true, meta: { changes: r.changes, last_row_id: r.last, duration: 0 } });
class Stmt {
  constructor(s, a = []) { this.s = s; this.a = a; }
  bind(...a) { for (const x of a) if (x === undefined || (typeof x === 'object' && x !== null && !(x instanceof ArrayBuffer) && !ArrayBuffer.isView(x))) throw new Error('db: cannot bind ' + typeof x); return new Stmt(this.s, a.map((x) => typeof x === 'boolean' ? (x ? 1 : 0) : x)); }
  async all() { return wrap((await sql([[this.s, this.a]]))[0]); }
  async first(col) { const row = (await sql([[this.s, this.a]]))[0].rows[0] ?? null; return col === undefined || !row ? row : row[col]; }
  async run() { const r = wrap((await sql([[this.s, this.a]]))[0]); return { success: true, meta: r.meta }; }
}
globalThis.db = { prepare: (s) => new Stmt(s), batch: async (l) => (await sql(l.map((x) => [x.s, x.a]))).map(wrap) };
globalThis.room = {
  sendTo(id, m) { const s = JSON.stringify(m); if (s.length > 12288) throw new Error('message over 12 KiB'); cb.out.push([id, JSON.parse(s)]); },
  broadcast(m) { this.sendTo(me.id, m); },
  createMatch() { throw new Error('這個模擬器沒有 match'); },
};
const realLog = console.log;
let S = {};
if (shell.hasServer) { try { S = await import('/__server.js'); } catch (e) { shell.faults.push({ callback: 'load', message: String(e) }); console.error('server.js', e); } }
// 回呼一次跑一個；丟出例外就什麼都不送；超過 500 毫秒算超時
let line = Promise.resolve();
function call(name, ...args) {
  line = line.then(async () => {
    if (typeof S[name] !== 'function') return;
    const c = cb = { q: 0, out: [] }, t0 = performance.now();
    console.log = (...a) => { shell.logs.push({ callback: name, text: a.map(String).join(' ').slice(0, 1024) }); };
    let bad = null;
    try { await S[name](...args); } catch (e) { bad = e; }
    console.log = realLog; cb = null;
    const ms = performance.now() - t0;
    if (!bad && ms > 500) bad = new Error('BUDGET: ' + ms.toFixed(0) + ' ms');
    if (bad) { shell.faults.push({ callback: name, message: String(bad && bad.message || bad) }); console.error('server.js ' + name + ': ' + bad); return; }
    for (const [id, m] of c.out) { shell.out.push(m); if (id === me.id && port) port.postMessage({ t: 'message', data: m }); }
  });
  return line;
}
call('onStart');
addEventListener('message', (e) => {
  const d = e.data;
  if (!d || typeof d !== 'object') return;
  if (d.mooso === 'status') {
    shell.status = d;
    // 讓 tools/webtest.py 可以像直接開頁面一樣讀
    window.__mooso = { frames: d.frames, fps: d.fps, tier: d.tier, scale: d.scale, renderer: d.renderer, error: d.error, gl: { getError: () => d.glError }, canvas: { width: d.width, height: d.height },
      hud: d.hud, stats: d.stats, net: d.net ? { stats: d.net } : null, info: { title: d.title }, result: d.result, note: d.note };
    return;
  }
  if (d.shell === 'reload') { shell.reloads++; const f = document.getElementById('f'); f.src = f.src; port = null; return; }
  if (d.shell === 'leave') { document.getElementById('f').remove(); return; }
  if (d.shell !== 'room-hello' || !e.ports[0]) return;
  port = e.ports[0];
  port.onmessage = (v) => { const m = v.data || {}; if (m.t !== 'send') return; shell.sent.push(m.data); if (shell.hasServer) call('onMessage', me, m.data); };
  setTimeout(() => { port.postMessage({ t: 'welcome', me }); call('onPlayerJoin', me); }, 60);
});
document.getElementById('menu').onclick = () => { shell.menu = (shell.menu || 0) + 1; };
document.getElementById('f').src = "@SRC@";          // 外框都準備好了才載入房間頁面，房間的第一句話才不會漏接
</script></html>"""


def main():
    ap = argparse.ArgumentParser(description="本機的 Nomen Land 外框模擬器")
    ap.add_argument("folder")
    ap.add_argument("--port", type=int, default=8960, help="外框的埠；房間檔案用下一個埠")
    a = ap.parse_args()
    root = os.path.abspath(a.folder)
    if not os.path.isfile(os.path.join(root, "index.html")):
        sys.exit("找不到 %s/index.html" % root)
    # 先照站上的上限檢查一次（build/living-room 的 Limits）
    total, count, problems, dev_n, dev_bytes, src_n, src_bytes = 0, 0, [], 0, 0, 0, 0
    for d, _, files in os.walk(root):
        for f in files:
            p = os.path.join(d, f); rel = os.path.relpath(p, root).replace(os.sep, "/"); n = os.path.getsize(p)
            ext = f.rsplit(".", 1)[-1].lower() if "." in f else ""
            if rel.startswith("dev/src/"):                      # 原始檔：什麼副檔名都可以，另外計算
                src_n += 1; src_bytes += n
                if n > 20 << 20: problems.append("%s 超過 20 MiB" % rel)
                continue
            if not re.fullmatch(r"[A-Za-z0-9._/-]+", rel) or len(rel) > 120 or rel.count("/") > 3 or any(seg.startswith(".") for seg in rel.split("/")):
                problems.append("路徑不合規定：%s（只能用英數與 . _ - /，最多 120 字、4 層，每一段不能用點開頭）" % rel)
            if rel.startswith("dev/"):                          # 開發文件：md、txt、json
                dev_n += 1; dev_bytes += n
                if ext not in ("md", "txt", "json"): problems.append("dev/ 底下只能放 md、txt、json：%s" % rel)
                if n > 256 * 1024: problems.append("%s 超過 256 KiB" % rel)
                continue
            total += n; count += 1
            if rel in ("match.wasm", "match.json", "match.ts"):
                if rel == "match.wasm" and n > 256 * 1024: problems.append("match.wasm 超過 256 KiB")
            elif ext not in ALLOWED: problems.append("不允許的副檔名：%s" % rel)
            if n > 50 << 20: problems.append("%s 超過 50 MiB" % rel)
            if rel == "index.html" and n > 2 << 20: problems.append("index.html 超過 2 MiB")
            if rel == "server.js" and n > 256 * 1024: problems.append("server.js 超過 256 KiB")
    if total > 200 << 20: problems.append("套件超過 200 MiB（%.1f MiB）" % (total / 1048576))
    if count > 2000: problems.append("檔案超過 2000 個（%d）" % count)
    if dev_n > 50 or dev_bytes > 2 << 20: problems.append("dev/ 的文件超過 50 個或 2 MiB")
    if src_n > 1000 or src_bytes > 100 << 20: problems.append("dev/src/ 超過 1000 個檔案或 100 MiB")
    html = open(os.path.join(root, "index.html"), encoding="utf-8", errors="replace").read()
    if re.search(r"<base\b|<meta[^>]+http-equiv", html, re.I): problems.append("index.html 不能有 <base> 或 <meta http-equiv>")
    if re.search(r'"nomen/"\s*:', html): problems.append("import map 不能把 \"nomen/\" 當成前綴（IMPORT_MAP_PREFIX）")
    site = "http://localhost:%d" % a.port
    rooms = "http://127.0.0.1:%d" % (a.port + 1)
    csp = ("sandbox allow-scripts allow-pointer-lock; default-src 'none'; script-src 'unsafe-inline' 'unsafe-eval' 'wasm-unsafe-eval' {R}; style-src 'unsafe-inline' {R}; "
           "img-src {R} data: blob:; media-src {R} blob:; font-src {R}; connect-src {R} blob: data:; worker-src blob:; frame-ancestors {S}; base-uri 'none'; form-action 'none'; webrtc 'block'").format(R=rooms, S=site)
    db = sqlite3.connect(":memory:", check_same_thread=False, isolation_level=None)
    lock = threading.Lock()
    has_server = os.path.isfile(os.path.join(root, "server.js"))

    class Rooms(http.server.BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"
        def log_message(self, *args): pass
        def do_GET(self):
            path = self.path.split("?")[0]; body = None; ext = path.rsplit(".", 1)[-1].lower()
            if path == "/sdk/v1/nomen/room.js": body = ROOM_JS.encode()
            elif path == "/sdk/v1/nomen/site.js": body = SITE_JS.encode()
            elif path.startswith("/r/lr-test/1/"):
                rel = path[len("/r/lr-test/1/"):] or "index.html"
                full = os.path.normpath(os.path.join(root, rel))
                # 站上不會把這些送給頁面
                if full.startswith(root + os.sep) and os.path.isfile(full) and ext != "wasm" and rel != "server.js" and not rel.startswith("dev/"):
                    body = open(full, "rb").read()
            if body is None:
                self.send_response(404); self.send_header("Content-Length", "0"); self.send_header("Content-Security-Policy", csp); self.end_headers(); return
            self.send_response(200)
            for k, v in (("Content-Type", MIME.get(ext, "application/octet-stream")), ("Content-Length", str(len(body))), ("Access-Control-Allow-Origin", "*"),
                         ("Cross-Origin-Resource-Policy", "cross-origin"), ("Content-Security-Policy", csp), ("Cache-Control", "no-store")):
                self.send_header(k, v)
            self.end_headers()
            try: self.wfile.write(body)
            except (BrokenPipeError, ConnectionResetError): pass

    class Site(http.server.BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"
        def log_message(self, *args): pass
        def out(self, body, ctype="text/html; charset=utf-8", code=200):
            self.send_response(code); self.send_header("Content-Type", ctype); self.send_header("Content-Length", str(len(body))); self.send_header("Cache-Control", "no-store"); self.end_headers(); self.wfile.write(body)
        def do_GET(self):
            path = self.path.split("?")[0]
            if path == "/__server.js":
                self.out(open(os.path.join(root, "server.js"), "rb").read() if has_server else b"", "text/javascript; charset=utf-8"); return
            if path == "/__rows":
                with lock:
                    rows = {}
                    for (name,) in db.execute("SELECT name FROM sqlite_master WHERE type='table'").fetchall():
                        c = db.execute("SELECT * FROM " + name); rows[name] = [dict(zip([d[0] for d in c.description], r)) for r in c.fetchall()]
                self.out(json.dumps(rows, ensure_ascii=False).encode(), "application/json"); return
            if path != "/": self.out(b"not found", "text/plain", 404); return
            q = self.path.split("?", 1)[1] if "?" in self.path else ""
            inner = "&".join(x for x in q.split("&") if x and not x.startswith(("name=", "test=")))
            src = rooms + "/r/lr-test/1/index.html?report=1" + ("&" + inner if inner else "")
            self.out(OUTER.replace("@SRC@", src).replace("@HAS_SERVER@", "true" if has_server else "false").encode())
        def do_POST(self):
            if self.path != "/__sql": self.out(b"not found", "text/plain", 404); return
            stmts = json.loads(self.rfile.read(int(self.headers.get("Content-Length", "0"))))
            try:
                with lock:
                    res = []; many = len(stmts) > 1
                    if many: db.execute("BEGIN")
                    try:
                        for q, args in stmts:
                            if re.match(r"\s*(BEGIN|COMMIT|SAVEPOINT|ROLLBACK|ATTACH|VACUUM)\b", q, re.I): raise ValueError("statement not allowed")
                            c = db.execute(q, args)
                            rows = [dict(sorted(zip([d[0] for d in c.description], r))) for r in c.fetchall()] if c.description else []
                            res.append({"rows": rows, "changes": max(c.rowcount, 0), "last": c.lastrowid or 0})
                    except Exception:
                        if many: db.execute("ROLLBACK")
                        raise
                    if many: db.execute("COMMIT")
                self.out(json.dumps(res).encode(), "application/json")
            except Exception as e:  # noqa: BLE001
                self.out(str(e).encode(), "text/plain; charset=utf-8", 500)

    s1 = http.server.ThreadingHTTPServer(("127.0.0.1", a.port + 1), Rooms)
    s2 = http.server.ThreadingHTTPServer(("127.0.0.1", a.port), Site)
    threading.Thread(target=s1.serve_forever, daemon=True).start()
    print("套件：%d 個檔案、%.2f MiB%s" % (count, total / 1048576, "" if not problems else "　※ 站上會拒絕："))
    for p in problems: print("  - " + p)
    print("外框：%s/?bot=1　（房間檔案在 %s，資料庫內容看 %s/__rows）" % (site, rooms, site), flush=True)
    try: s2.serve_forever()
    except KeyboardInterrupt: pass


if __name__ == "__main__":
    main()
