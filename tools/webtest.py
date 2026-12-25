#!/usr/bin/env python3
"""在無頭 Chrome 裡打開匯出的遊戲，確認它真的跑得起來。不需要額外套件（只要機器上有 Chrome／Chromium）。

    python3 tools/webtest.py http://localhost:8080/ [--seconds 10] [--out shot.png] [--size 1280x720]
                             [--mobile] [--clients 2] [--no-bot [--start]] [--software] [--gpu "顯示卡名稱的一部分"] [--json]
    python3 tools/webtest.py --nomen '<get_space 給的 live_test_url>' [--seconds 60] [--out shot.png]

--nomen：網址是 Nomen Land 的測試連結（私人連結，十分鐘有效，不要存檔也不要貼到別處）。會按「進入」、找到房間的框架、
         用真的滑鼠點「點一下開始」，再交給自動操作玩到分出勝負或 --seconds 秒到；回報多一行房間的狀況。

預設會加上 ?bot=1（自動操作），跑 --seconds 秒之後回報：有沒有畫出來、每秒幾格、擊破數、OpenGL 錯誤、主控台的錯誤。
--no-bot：不自動操作，停在標題畫面。再加 --start：停 --seconds 秒之後用真的滑鼠（--mobile 時用手指）按「開始」，
          確認這一局是從頭開始的（滿血、時間從零）——標題畫面後面的場景是活的，不能讓玩家還沒開始就被打。
--clients N：同時開 N 個瀏覽器連同一個網址（測多人）。--software：沒有顯示卡時用軟體繪圖（很慢，只能確認會動）。
有問題時結束碼是 1。"""
import argparse
import json
import os
import signal
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from chrome import Page, _run_exit  # noqa: E402

PROBE = """(function () {
  var m = window.__mooso;
  if (!m) return null;
  var h = m.hud, s = m.stats;
  return { frames: m.frames, fps: Math.round(m.fps), tier: m.tier, scale: m.scale, renderer: m.renderer, error: m.error || null,
           glError: m.gl.getError(), width: m.canvas.width, height: m.canvas.height,
           state: h ? h[8] | 0 : -1, kills: h ? h[1] | 0 : -1, hp: h ? Math.round(h[0] * 100) : -1, alive: h ? h[4] | 0 : -1, time: h ? Math.round(h[9] * 10) / 10 : -1,
           entities: s ? s[3] | 0 : -1, triangles: s ? s[6] | 0 : -1, nodes: s ? s[9] | 0 : -1, pending: s ? s[10] | 0 : -1,
           camX: s ? Math.round(s[11] * 10) / 10 : 0, camZ: s ? Math.round(s[13] * 10) / 10 : 0,
           net: m.net ? m.net.stats : null, title: m.info && m.info.title };
})()"""


FRAME_PROBE = """(function () {
  var b = [].slice.call(document.querySelectorAll('button')).filter(function (e) { var r = e.getBoundingClientRect(); return r.width > 0 && r.height > 0; })
    .map(function (e) { var r = e.getBoundingClientRect(); return { text: (e.textContent || '').trim(), x: r.left + r.width / 2, y: r.top + r.height / 2, corner: r.right > innerWidth - 52 && r.top < 52 }; });
  return { origin: String(window.origin), view: [innerWidth, innerHeight], dpr: devicePixelRatio, buttons: b,
           covered: !!(window.__mooso && __mooso.hudUi && __mooso.hudUi.covered()), locked: !!document.pointerLockElement };
})()"""


def enter_nomen(pg, timeout):
    """站方的測試頁：按「進入」，等房間的框架出現。回傳（框架的 session，框架在外層頁面裡的位置）"""
    t0, seen = time.time(), set()
    while time.time() - t0 < timeout:
        b = pg.js("(function(){var b=[].slice.call(document.querySelectorAll('button,a')).filter(function(e){return (e.textContent||'').trim()==='進入'})[0];"
                  "if(!b)return null;var r=b.getBoundingClientRect();return [r.left+r.width/2,r.top+r.height/2]})()")
        if b:
            pg.mouse(b[0], b[1], "left")
            time.sleep(1)
        for s, info in list(pg.kids):
            if info.get("type") != "iframe":
                continue
            if s not in seen:
                seen.add(s)
                for m in ("Runtime.enable", "Log.enable"):
                    try:
                        pg.cmd(m, _s=s)
                    except RuntimeError:
                        pass
            try:
                if pg.js("!!(window.Mooso || window.__mooso || window.__moosoError)", s):
                    fr = pg.js("(function(){var best=null;[].forEach.call(document.querySelectorAll('iframe'),function(f){var r=f.getBoundingClientRect();"
                               "if(!best||r.width*r.height>best.w*best.h)best={x:r.left,y:r.top,w:r.width,h:r.height,sandbox:f.getAttribute('sandbox')}});return best})()")
                    return s, fr
            except RuntimeError:
                pass
        time.sleep(0.2)
    return None, None


def run_nomen(a, r, pg):
    """在 Nomen Land 的房間裡玩一場（--nomen）"""
    pg.attach_frames()
    pg.go(a.url)
    F, fr = enter_nomen(pg, a.timeout)
    if not F:
        r["loadError"] = "找不到房間的框架（連結過期了？一個房間同時只能有 2 個測試訪客）：" + str(pg.js("document.body ? document.body.innerText.slice(0, 200) : ''"))
        return None
    r["frame"] = fr
    ready = pg.wait("window.__mooso && window.__mooso.frames > 5 || window.__moosoError", a.timeout, s=F)
    r["loadError"] = pg.js("window.__moosoError || ''", F)
    if not ready or r["loadError"]:
        r["loadError"] = r["loadError"] or "等了 %d 秒頁面還沒開始畫" % a.timeout
        return F
    # 等「點一下開始」出現，用真的滑鼠點它（這一下也會鎖定滑鼠）
    pg.wait("(function(){var b=[].slice.call(document.querySelectorAll('button'));return b.some(function(e){return /開始/.test(e.textContent||'')&&e.getBoundingClientRect().width>0})})()", 60, s=F)
    info = pg.js(FRAME_PROBE, F)
    start = [b for b in info["buttons"] if "開始" in b["text"]]
    r["room"] = {"origin": info["origin"], "view": info["view"], "dpr": info["dpr"], "sandbox": fr.get("sandbox"),
                 "cornerButtons": len([b for b in info["buttons"] if b["corner"]]), "startShown": bool(start)}
    if a.out:
        pg.shot(a.out.replace(".png", "_title.png"))
    if start:
        if a.mobile:
            pg.touch("Start", (1, fr["x"] + start[0]["x"], fr["y"] + start[0]["y"]))
            time.sleep(0.05)
            pg.touch("End")
        else:
            pg.mouse(fr["x"] + start[0]["x"], fr["y"] + start[0]["y"], "left")
        time.sleep(0.6)
    after = pg.js(FRAME_PROBE, F)
    r["room"]["started"] = not after["covered"]
    r["room"]["pointerLock"] = after["locked"]
    try:
        r["room"]["inRoom"] = pg.js("import('nomen/room').then(function(m){return Promise.race([m.room.ready().then(function(){return 'ok'},function(e){return String(e&&e.code||e)}),new Promise(function(f){setTimeout(function(){f('逾時')},8000)})])},function(e){return '載入失敗：'+e})", F)
    except RuntimeError as e:
        r["room"]["inRoom"] = "錯誤：%s" % (e,)
    if not a.no_bot:
        pg.js("__mooso.setBot(true)", F)
    t0 = time.time()
    while time.time() - t0 < a.seconds:
        if not a.no_bot and pg.js("(__mooso.hud[8]|0)===1||(__mooso.hud[8]|0)===2", F):
            break
        time.sleep(0.5)
    time.sleep(1.5)
    r["room"]["result"] = pg.js("__mooso.result", F)
    r["room"]["board"] = pg.js("(function(){var e=document.body.innerText||'';var i=e.indexOf('排行榜');return i<0?'':e.slice(i,i+200)})()", F)
    return F


def run(i, a, results):
    w, h = (int(x) for x in a.size.split("x"))
    url = a.url
    if a.fly:
        url += ("&" if "?" in url else "?") + "fly=%g" % a.fly
    elif not a.no_bot:
        url += ("&" if "?" in url else "?") + "bot=1"
    if a.query:
        url += ("&" if "?" in url else "?") + a.query
    r = {"client": i, "url": url, "ok": False}
    # 房間在另一個行程的框架裡：模擬的 2 倍像素比和「主要指標是手指」不會傳進去，所以改用 1 倍，並用啟動參數告訴整個瀏覽器
    in_frame_phone = a.nomen and a.mobile
    pg = Page(w, h, gpu=not a.software, mobile=a.mobile, dpr=1 if in_frame_phone else 2 if a.mobile else None, gpu_name=a.gpu, vsync=bool(a.fly) or a.vsync,
              extra=("--blink-settings=primaryPointerType=2,availablePointerTypes=2,primaryHoverType=1,availableHoverTypes=1",) if in_frame_phone else ())
    try:
        if a.nomen:
            r["url"] = "（Nomen Land 測試連結）"
            F = run_nomen(a, r, pg)
            if F and not r.get("loadError"):
                r.update(pg.js(PROBE, F) or {})
                r["ok"] = bool(r.get("frames", 0) > 10 and not r.get("error") and not r.get("glError") and r["room"]["started"] and r["room"]["cornerButtons"] == 0)
            if a.out:
                pg.shot(a.out)
                r["shot"] = a.out
            results[i] = r
            return
        pg.go(url)
        ready = pg.wait("window.__mooso && window.__mooso.frames > 5 || window.__moosoError", a.timeout)
        r["loadError"] = pg.js("window.__moosoError || ''")
        if ready and not r["loadError"]:
            if a.fly:      # 每一格隔多久：看串流有沒有讓畫面卡住（等開場的載入結束才開始量）
                pg.wait("window.__mooso && window.__mooso.hud && window.__mooso.hud[8] !== 3 && window.__mooso.stats && window.__mooso.stats[16] > 30", 60)
                # busy＝這一格從開始到遊戲的程式跑完花多久（遊戲自己的成本）；不看「離上一格多久」，因為無頭 Chrome 不等螢幕更新，間隔本來就不規則
                pg.js("(function(){var n=0,worst=0,slow=0,sum=0,last=0,gapWorst=0,gapSlow=0;function f(t){var busy=performance.now()-t,gap=t-last;last=t;if(n>2){if(busy>worst)worst=busy;sum+=busy;if(busy>16.7)slow++;if(gap>gapWorst)gapWorst=gap;if(gap>34)gapSlow++;}n++;window.__ft={frames:n,worst:worst,slow:slow,avg:sum/Math.max(1,n-2),gapWorst:gapWorst,gapSlow:gapSlow};requestAnimationFrame(f);}requestAnimationFrame(f);})(); 1")
            time.sleep(a.seconds)
            if a.start:
                before = pg.js(PROBE) or {}
                btn = [b for b in pg.js(FRAME_PROBE)["buttons"] if "開始" in b["text"]]
                if btn:
                    if a.mobile:
                        pg.touch("Start", (1, btn[0]["x"], btn[0]["y"]))
                        time.sleep(0.05)
                        pg.touch("End")
                    else:
                        pg.mouse(btn[0]["x"], btn[0]["y"], "left")
                    time.sleep(1.0)
                after = pg.js(PROBE) or {}
                r["start"] = {"shown": bool(btn), "started": not pg.js(FRAME_PROBE)["covered"], "hpTitle": before.get("hp"), "timeTitle": before.get("time"),
                              "hp": after.get("hp"), "time": after.get("time")}
            r.update(pg.js(PROBE) or {})
            if a.fly:
                r["fly"] = pg.js("(function(){var s=__mooso.stats;return {speed:%g,dist:s[16],holes:s[17],maxPending:s[18],ft:window.__ft||null};})()" % a.fly)
            r["ok"] = bool(r.get("frames", 0) > 10 and not r.get("error") and not r.get("glError"))
            if a.start:
                st = r["start"]
                r["ok"] = r["ok"] and st["shown"] and st["started"] and st["hp"] == 100 and 0 <= st["time"] < 3
        elif not ready:
            r["loadError"] = r["loadError"] or "等了 %d 秒頁面還沒開始畫" % a.timeout
        if a.out:
            out = a.out if a.clients == 1 else a.out.replace(".png", "_%d.png" % i)
            pg.shot(out)
            r["shot"] = out
    except Exception as e:  # noqa: BLE001
        r["loadError"] = "測試本身出錯：%r" % (e,)
    finally:
        seen, logs = set(), []
        for line in pg.log:
            k = line[:120]
            if k in seen or "favicon" in line:
                continue
            seen.add(k)
            logs.append(line[:300])
        r["console"] = logs
        pg.close()
    results[i] = r


def main():
    # 被 timeout／kill 中止時也收掉瀏覽器和它在 /tmp 的暫存資料夾（瀏覽器是在別的執行緒開的，訊號要在主執行緒接）
    signal.signal(signal.SIGTERM, lambda *_: (_run_exit(), os._exit(143)))
    ap = argparse.ArgumentParser(description="在無頭 Chrome 裡測試匯出的 mooso 遊戲")
    ap.add_argument("url")
    ap.add_argument("--seconds", type=float, default=10)
    ap.add_argument("--timeout", type=float, default=90)
    ap.add_argument("--out", default="")
    ap.add_argument("--size", default="1280x720")
    ap.add_argument("--mobile", action="store_true")
    ap.add_argument("--clients", type=int, default=1)
    ap.add_argument("--no-bot", action="store_true")
    ap.add_argument("--start", action="store_true", help="和 --no-bot 一起用：在標題畫面停 --seconds 秒之後按「開始」，確認是全新的一局")
    ap.add_argument("--fly", type=float, default=0, help="飛越測試：鏡頭用每秒幾公尺直線飛過世界，量串流會不會破洞、會不會卡")
    ap.add_argument("--software", action="store_true")
    ap.add_argument("--vsync", action="store_true", help="照螢幕更新頻率畫（60 格），不衝最高 fps；--fly 會自動開")
    ap.add_argument("--gpu", default=None)
    ap.add_argument("--query", default="", help="多加在網址後面的參數，例如 q=3&debug=1")
    ap.add_argument("--nomen", action="store_true", help="網址是 Nomen Land 的 live_test_url：按「進入」、在房間的框架裡玩一場")
    ap.add_argument("--json", action="store_true")
    a = ap.parse_args()
    if a.nomen:
        a.clients = 1
    results = [None] * a.clients
    threads = [threading.Thread(target=run, args=(i, a, results)) for i in range(a.clients)]
    for t in threads:
        t.start()
        time.sleep(0.3)
    for t in threads:
        t.join()
    ok = all(r and r["ok"] for r in results)
    if a.json:
        print(json.dumps({"ok": ok, "clients": results}, ensure_ascii=False, indent=1))
    else:
        for r in results:
            if r.get("start"):
                st = r["start"]
                print("    標題畫面停了 %g 秒（血 %s%%、時間 %s 秒）→ 按「開始」：%s，血 %s%%、時間 %s 秒%s" % (
                    a.seconds, st["hpTitle"], st["timeTitle"], "有開始" if st["started"] else "開始鈕沒出現" if not st["shown"] else "按了沒開始", st["hp"], st["time"],
                    "" if st["hp"] == 100 and st["time"] is not None and 0 <= st["time"] < 3 else "　← 不是全新的一局"))
            if not r["ok"]:
                print("第 %d 個瀏覽器：失敗　%s" % (r["client"] + 1, r.get("loadError") or r.get("error") or ("OpenGL 錯誤 %s" % r.get("glError")) if not r.get("start") or r.get("loadError") or r.get("error") or r.get("glError") else "按「開始」之後不是全新的一局"))
            else:
                state = {0: "進行中", 1: "勝利", 2: "失敗", 3: "載入中"}.get(r["state"], "?")
                print("第 %d 個瀏覽器：正常　%d fps（%dx%d，畫質 %d）　%s　擊破 %d　血 %d%%　角色 %d　三角形 %d　世界節點 %d　位置 (%.0f, %.0f)" % (
                    r["client"] + 1, r["fps"], r["width"], r["height"], r["tier"], state, r["kills"], r["hp"], r["entities"], r["triangles"], r["nodes"], r["camX"], r["camZ"]))
                if r.get("fly"):
                    f = r["fly"]; ft = f.get("ft") or {}
                    print("    飛越：每秒 %g m 飛了 %.1f 公里；腳下沒有地面的格數 %d；同時最多等 %d 個節點" % (f["speed"], f["dist"] / 1000, f["holes"], f["maxPending"]))
                    print("    畫面：鎖 60 格共 %d 格；遊戲每格自己花 %.1f ms（最慢 %.1f ms，超過 16.7 ms 的有 %d 格）；掉格（隔超過 34 ms 才畫下一格）%d 次，最久 %.0f ms" % (
                        ft.get("frames", 0), ft.get("avg", 0), ft.get("worst", 0), ft.get("slow", 0), ft.get("gapSlow", 0), ft.get("gapWorst", 0)))
                if r.get("room"):
                    m = r["room"]
                    print("    房間：來源 %s、畫面 %dx%d（像素比 %s）、sandbox「%s」；開始鈕%s、%s；右上角 52×52 裡自己的按鈕 %d 個；在房間裡：%s；滑鼠鎖定：%s" % (
                        m["origin"], m["view"][0], m["view"][1], m["dpr"], m.get("sandbox"), "有出現" if m["startShown"] else "沒出現", "按下去有開始" if m["started"] else "按了沒開始",
                        m["cornerButtons"], m.get("inRoom"), "有" if m.get("pointerLock") else "沒有"))
                    print("    結果：%s　排行榜：%s" % (json.dumps(m.get("result"), ensure_ascii=False), (m.get("board") or "（空的或沒顯示）").replace("\n", "／")))
                if r.get("net"):
                    print("    連線：收到 %d 份快照、%d 位元組，場上 %d 人" % (r["net"]["snapshots"], r["net"]["bytes"], r["net"]["players"]))
                print("    顯示卡：%s" % r["renderer"])
            if r.get("shot"):
                print("    截圖：%s" % r["shot"])
            for line in r["console"]:
                print("    主控台：%s" % line)
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
