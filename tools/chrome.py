"""無頭 Chrome（Chrome DevTools Protocol），不需要額外套件。
給 tools/webtest.py 用：開頁面、按鍵、滑鼠、觸控、截圖、讀主控台。

顯示卡：gpu=True 時走 ANGLE 的 Vulkan 後端，並用 ANGLE_PREFERRED_DEVICE 指定哪一張（預設看環境變數 MOOSO_GPU）；
        gpu=False 用軟體繪圖（SwiftShader），任何機器都能跑但很慢。"""
import atexit
import base64
import json
import os
import shutil
import signal
import socket
import struct
import subprocess
import tempfile
import time
import urllib.request

VK = {"Space": (" ", 32), "ShiftLeft": ("Shift", 16), "Escape": ("Escape", 27), "Enter": ("Enter", 13),
      "ArrowUp": ("ArrowUp", 38), "ArrowDown": ("ArrowDown", 40), "ArrowLeft": ("ArrowLeft", 37), "ArrowRight": ("ArrowRight", 39)}


def find_chrome():
    for name in ("google-chrome", "google-chrome-stable", "chromium", "chromium-browser"):
        p = shutil.which(name)
        if p:
            return p
    raise SystemExit("找不到 Chrome／Chromium")


def full_gpu_name(name):
    """ANGLE 要顯示卡的完整名稱才比得到；給一部分（例如 "3060"）時，用 nvidia-smi 補成完整的（查不到就原樣用）。"""
    try:
        out = subprocess.run(["nvidia-smi", "--query-gpu=name", "--format=csv,noheader"], capture_output=True, text=True, timeout=5).stdout
    except Exception:  # noqa: BLE001
        return name
    names = [x.strip() for x in out.splitlines() if x.strip()]
    if name in names:
        return name
    for n in names:
        if name.lower() in n.lower():
            return n
    return name


def _run_exit():
    """照正常結束的流程收尾（關瀏覽器、刪暫存資料夾），回傳 False 讓呼叫的人接著結束行程。"""
    try:
        atexit._run_exitfuncs()
    except Exception:  # noqa: BLE001
        pass
    return False


class Page:
    def __init__(self, w=1280, h=720, gpu=True, mobile=False, dpr=None, gpu_name=None, vsync=False, extra=()):
        # vsync=True：照螢幕的更新頻率畫（一秒 60 格），量卡頓要用這個；False：能畫多快畫多快，量 fps 上限
        self.dir = tempfile.mkdtemp(prefix="mooso-chrome-")
        gl = ["--use-angle=vulkan", "--ignore-gpu-blocklist"] if gpu else ["--use-angle=swiftshader", "--enable-unsafe-swiftshader"]
        env = dict(os.environ)
        name = gpu_name or os.environ.get("MOOSO_GPU") or os.environ.get("ANGLE_PREFERRED_DEVICE")
        if gpu and name:
            env["ANGLE_PREFERRED_DEVICE"] = full_gpu_name(name)
        self.p = subprocess.Popen(
            [find_chrome(), "--headless=new", "--no-first-run", "--no-default-browser-check", "--password-store=basic",
             "--autoplay-policy=no-user-gesture-required", "--hide-scrollbars", "--mute-audio"] + ([] if vsync else ["--disable-gpu-vsync", "--disable-frame-rate-limit"]) + [
             "--remote-debugging-port=0", "--user-data-dir=" + self.dir, "--window-size=%d,%d" % (w, h)] + gl + list(extra) + ["about:blank"],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=env)
        atexit.register(self.drop)
        # 被 timeout／kill 中止時也要收掉瀏覽器和它的暫存資料夾（一個一百多 MB，留在 /tmp 會把配額吃光）
        try:
            if signal.getsignal(signal.SIGTERM) in (signal.SIG_DFL, None):
                signal.signal(signal.SIGTERM, lambda *_: os._exit(143) if not _run_exit() else None)
        except ValueError:      # 不在主執行緒：沒辦法裝，照舊
            pass
        target = None
        for _ in range(150):
            try:
                self.port = int(open(self.dir + "/DevToolsActivePort").readline())
                target = [x for x in json.load(urllib.request.urlopen("http://127.0.0.1:%d/json" % self.port)) if x["type"] == "page"][0]
                break
            except Exception:
                time.sleep(0.1)
        if not target:
            raise SystemExit("Chrome 沒有啟動")
        url = target["webSocketDebuggerUrl"]
        host, path = url[5:].split("/", 1)
        hn, port = host.split(":")
        self.s = socket.create_connection((hn, int(port)), timeout=120)
        key = base64.b64encode(os.urandom(16)).decode()
        self.s.sendall(("GET /%s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n" % (path, host, key)).encode())
        self.buf = b""
        while b"\r\n\r\n" not in self.buf:
            self.buf += self.s.recv(4096)
        self.buf = self.buf.split(b"\r\n\r\n", 1)[1]
        self.n = 0
        self.log = []
        self.kids = []          # 自動附加上來的子目標（跨來源的 iframe）：(sessionId, targetInfo)；先呼叫 attach_frames()
        for m in ("Runtime.enable", "Page.enable", "Log.enable"):
            self.cmd(m)
        self.cmd("Emulation.setDeviceMetricsOverride", width=w, height=h, deviceScaleFactor=dpr or (2 if mobile else 1), mobile=mobile)
        if mobile:
            self.cmd("Emulation.setTouchEmulationEnabled", enabled=True, maxTouchPoints=5)
            self.cmd("Emulation.setUserAgentOverride", userAgent="Mozilla/5.0 (Linux; Android 14; Pixel 8) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Mobile Safari/537.36", platform="Linux armv81")

    def _send(self, text):
        d = text.encode()
        m = os.urandom(4)
        n = len(d)
        head = bytes([0x81]) + (bytes([0x80 | n]) if n < 126 else bytes([0xFE]) + struct.pack(">H", n) if n < 65536 else bytes([0xFF]) + struct.pack(">Q", n))
        self.s.sendall(head + m + bytes(b ^ m[i % 4] for i, b in enumerate(d)))

    def _need(self, n):
        while len(self.buf) < n:
            b = self.s.recv(1 << 20)
            if not b:
                raise EOFError
            self.buf += b
        r, self.buf = self.buf[:n], self.buf[n:]
        return r

    def _recv(self):
        out = b""
        while True:
            a, b = self._need(2)
            n = b & 127
            if n == 126:
                n, = struct.unpack(">H", self._need(2))
            elif n == 127:
                n, = struct.unpack(">Q", self._need(8))
            d = self._need(n)
            if a & 15 in (0, 1, 2):
                out += d
            if a & 0x80 and a & 15 in (0, 1, 2):
                return json.loads(out)

    def cmd(self, method, _s=None, **kw):
        """_s：子框架的 session（attach_frames 之後 self.kids 裡的第一個欄位）；不給就是最外層的頁面"""
        self.n += 1
        msg = dict(id=self.n, method=method, params=kw)
        if _s:
            msg["sessionId"] = _s
        self._send(json.dumps(msg))
        while True:
            m = self._recv()
            k = m.get("method")
            if k == "Target.attachedToTarget":
                self.kids.append((m["params"]["sessionId"], m["params"]["targetInfo"]))
            elif k == "Runtime.consoleAPICalled":
                self.log.append(" ".join(str(a.get("value", a.get("description", ""))) for a in m["params"]["args"]))
            elif k == "Runtime.exceptionThrown":
                d = m["params"]["exceptionDetails"]
                self.log.append("EXC " + str(d.get("exception", {}).get("description", d.get("text", "")))[:800])
            elif k == "Log.entryAdded":
                e = m["params"]["entry"]
                self.log.append("LOG " + e["text"][:300] + ((" ← " + e["url"].split("#")[0][-90:]) if e.get("url") else ""))
            if m.get("id") == self.n:
                if "error" in m:
                    raise RuntimeError(m["error"])
                return m["result"]

    def attach_frames(self):
        """之後載入的跨來源 iframe 會自動附加上來（self.kids），可以用 js(expr, s) 在它裡面執行。要在 go() 之前呼叫"""
        self.cmd("Target.setAutoAttach", autoAttach=True, waitForDebuggerOnStart=False, flatten=True)

    def js(self, expr, s=None):
        r = self.cmd("Runtime.evaluate", _s=s, expression=expr, awaitPromise=True, returnByValue=True)
        if "exceptionDetails" in r:
            d = r["exceptionDetails"]
            raise RuntimeError(d.get("exception", {}).get("description", d.get("text", "")))
        return r["result"].get("value")

    def go(self, url):
        self.cmd("Page.navigate", url=url)

    def wait(self, expr, timeout=60, step=0.1, s=None):
        """等到 expr 是真的；逾時回 False"""
        t = time.time()
        while time.time() - t < timeout:
            try:
                if self.js(expr, s):
                    return True
            except RuntimeError:
                pass
            time.sleep(step)
        return False

    def key(self, code, down=None):
        k, n = VK.get(code) or (code[3:].lower(), ord(code[3]))
        for d in ((True, False) if down is None else (down,)):
            self.cmd("Input.dispatchKeyEvent", type="keyDown" if d else "keyUp", code=code, key=k, windowsVirtualKeyCode=n)

    def mouse(self, x, y, button=None, down=None, dx=0, dy=0):
        if button is None:
            self.cmd("Input.dispatchMouseEvent", type="mouseMoved", x=x, y=y, movementX=dx, movementY=dy)
            return
        for d in ((True, False) if down is None else (down,)):
            self.cmd("Input.dispatchMouseEvent", type="mousePressed" if d else "mouseReleased", x=x, y=y, button=button,
                     buttons=(1 if button == "left" else 2) if d else 0, clickCount=1)

    def touch(self, kind, *pts):
        self.cmd("Input.dispatchTouchEvent", type="touch" + kind, touchPoints=[dict(x=x, y=y, id=i) for i, x, y in pts])

    def shot(self, path):
        open(path, "wb").write(base64.b64decode(self.cmd("Page.captureScreenshot", format="png")["data"]))

    def drop(self):
        try:
            self.p.kill()
            self.p.wait()
        except Exception:
            pass
        for _ in range(12):         # 瀏覽器的子行程收掉之前還會寫檔：多試幾次到資料夾真的不見
            time.sleep(0.2)
            shutil.rmtree(self.dir, ignore_errors=True)
            if not os.path.exists(self.dir):
                break

    def close(self):
        atexit.unregister(self.drop)
        try:
            self.cmd("Browser.close")
        except Exception:
            pass
        try:
            self.p.wait(5)
        except Exception:
            self.p.kill()
        shutil.rmtree(self.dir, ignore_errors=True)
