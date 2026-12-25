"""產生同一個資料夾的 game.json（銀槍無雙：五位武將、三種敵兵）。改這支再執行：python3 examples/musou/build.py"""
import json, os
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "game.json")

def stroke_times(strokes, rate=1.0):
    """照引擎烘動作的算法，回傳每一下的 (開始判定, 揮完) 時間"""
    t = 0.0; out = []
    for j in strokes:
        w = j.get("windup", 0.14); s = j.get("swing", 0.11); h = j.get("hold", 0.07)
        t += w
        if "spin" in j: a, b = t, t + s
        else: a, b = t + s * (0.35 if "thrust" in j else 0.15), t + s + 0.02
        t += s + h
        out.append((round(a / rate, 3), round(b / rate, 3)))
    return out, t

CL = {}      # 動作集 → clips
MV = {}      # 原型 → moves
# 給 Kimodo 的英文描述（mooso forge 鍛造動作時用）。strokes 寫的招式引擎會自己照揮擊方向寫描述；
# 用關鍵姿勢（keys）寫的招式引擎看不出在做什麼，要在這裡寫：does 只寫動作（主詞由引擎照武器補上），prompt 是整句。
ARCH = "A person stands sideways, raises a bow with the left arm fully extended, draws the bowstring back to the cheek with the right hand and shoots an arrow "
PROMPT = {
    ("spear", "c1"): dict(prompt="A person reaches out with the left hand, grabs an opponent by the neck, lifts the opponent up and slams them down onto the ground."),
    ("dagger", "c4"): dict(does="crouches low hugging the body, then jumps up spinning around in the air and flings both arms wide open, and lands in a deep crouch."),
    ("bow", "n1"): dict(prompt=ARCH + "quickly."),
    ("bow", "n3"): dict(prompt=ARCH + "twice in quick succession."),
    ("bow", "n5"): dict(prompt="A person crouches slightly sideways holding a bow horizontally with the left arm extended, draws the string back with the right hand and releases."),
    ("bow", "n6"): dict(prompt="A person hops backwards while raising a bow, lands in a wide stance, draws the bowstring all the way back to the cheek, holds the aim, and shoots an arrow straight ahead."),
    ("bow", "c1"): dict(prompt="A person steps forward into a deep wide stance, draws a bow powerfully back to the cheek and shoots a heavy arrow straight ahead."),
    ("bow", "c3"): dict(prompt=ARCH + "again and again very rapidly while stepping forward."),
    ("bow", "c3b"): dict(prompt="A person in a low wide stance holds a bow horizontally with the left arm extended, draws the string back and releases, then quickly does it again."),
    ("bow", "c3c"): dict(prompt="A person stands tall, raises a bow, draws the string back fully and aims downward at the ground a few steps ahead, then shoots."),
    ("bow", "c4"): dict(prompt="A person aims a bow almost straight up at the sky, draws the string back fully, shoots, and then lowers the bow."),
    ("bow", "c5"): dict(prompt="A person swings a bow upward, leaps high backwards into the air and shoots arrows with the bow down at the ground while floating in the air, then lands softly in a crouch."),
    ("bow", "c6"): dict(prompt="A person leaps far backwards and, while in the air, draws a bow and shoots an arrow straight ahead, then lands in a low stance."),
    ("bow", "c6b"): dict(prompt="A person in a deep wide stance draws a bow all the way back to the cheek with great effort, holds it, and releases."),
    ("bow", "c6c"): dict(prompt="A person raises a bow, slowly draws the string back fully, holds the aim for a long moment, and releases with a strong recoil."),
}

def move(hero, name, title, note, strokes=None, keys=None, base=None, recover=0.3, rate=1.0, hits=None, cancel=None, feet=None, dur=None, **extra):
    c = {"name": name, "base": base or BASE[hero]}
    if (hero, name) in PROMPT: c["kimodo"] = PROMPT[(hero, name)]
    if strokes is not None:
        c["strokes"] = strokes; c["recover"] = recover
        if cancel is not None: c["cancel"] = cancel
    else:
        c["keys"] = keys
        c["events"] = [{"t": extra.pop("cancelAt"), "type": "cancel"}]
    if rate != 1.0: c["rate"] = rate
    if feet: c["feet"] = feet
    CL.setdefault(hero, []).append(c)
    m = {"title": title, "note": note}
    if hits is not None:
        times = stroke_times(strokes, rate)[0] if strokes is not None else []
        hs = []
        for h in hits:
            h = dict(h)
            if "at" in h:                       # 接在第 k 下揮完的瞬間（爆發）
                k = h.pop("at"); e = times[k][1]; h["t"] = [round(e - 0.03, 3), round(e + 0.05, 3)]
            hs.append(h)
        m["hits"] = hs
    m.update(extra)
    MV.setdefault(hero, {})[name] = m

def at(strokes, k, rate=1.0, frac=1.0):
    a, b = stroke_times(strokes, rate)[0][k]
    return round(a + (b - a) * frac, 3)

BASE = {"spear": "spear", "dagger": "dual", "bow": "bow", "iron": "greatsword", "knight": "shield"}
H = lambda dmg, knock=2.5, launch=0, **k: dict(damage=dmg, knock=knock, **({"launch": launch} if launch else {}), **k)
GB = ["guardBreak"]

# =================================================================== 銀槍
h = "spear"
move(h, "n1", "斜劈", "右上 → 左下", [dict(**{"from": [75, 60], "to": [-85, -40]}, lunge=0.2, windup=0.16, swing=0.12)], recover=0.34, hits=[H(16, 2.2)], armor=1)
move(h, "n2", "橫斬", "左 → 右", [dict(**{"from": [-100, 10], "to": [100, -10]}, lunge=0.18, windup=0.1, swing=0.14)], recover=0.34, hits=[H(16, 2.4)], armor=1)
move(h, "n3", "迴身橫掃", "橫掃一圈", [dict(spin=360, swing=0.34, lunge=0.2, windup=0.08)], recover=0.36, hits=[H(18, 4.2)], armor=1)
move(h, "n4", "力劈", "上 → 下", [dict(**{"from": [10, 150], "to": [0, -45]}, lunge=0.28, power=1.25, windup=0.24, swing=0.12)], recover=0.38, hits=[H(24, 1.4)], armor=1)
move(h, "n5", "伏身橫掃", "反向再掃一圈", [dict(spin=-360, swing=0.36, lunge=0.2, windup=0.1, crouch=0.14)], recover=0.34, hits=[H(18, 1.8)], armor=1)
move(h, "n6", "突刺", "向前突刺", [dict(thrust=[0, 0], lunge=0.6, windup=0.24, swing=0.14, power=1.25, hold=0.16)], recover=0.5, hits=[H(34, 10, 4)], armor=1)
move(h, "c1", "擒摔", "抓住一個敵兵摔落，無法防禦", keys=[
    {"t": 0}, {"t": 0.16, "set": {"offhand": 0, "armL.az": -30, "armL.el": -20, "armL.reach": 0.5, "twist": 30, "lean": 4}, "stop": True},
    {"t": 0.3, "set": {"armL.az": 0, "armL.el": 2, "armL.reach": 1.0, "twist": -26, "lean": 16, "rootFwd": 0.42, "armR.az": 70, "armR.el": -50, "wEl": 60}},
    {"t": 0.52, "set": {"armL.el": 78, "armL.reach": 0.85, "lean": -10, "twist": 0, "hipY": -0.02}, "stop": True},
    {"t": 0.66, "set": {"armL.el": 84, "lean": -14}},
    {"t": 0.8, "set": {"armL.el": -52, "armL.reach": 0.95, "lean": 38, "hipY": -0.2, "rootFwd": 0.5}},
    {"t": 0.98, "set": {"lean": 30, "hipY": -0.16}, "stop": True},
    {"t": 1.4, "pose": "spear"}], cancelAt=1.2,
    grab={"t": [0.2, 0.4], "slam": 0.8, "damage": 85, "near": 12, "radius": 2.2, "reach": 2.3}, armor=2)
S = [dict(thrust=[0, 2], lunge=1.05, windup=0.46, swing=0.2, power=1.4, hold=0.2)]
move(h, "c2", "破陣突刺", "蓄勢後大步突刺", S, recover=0.55, hits=[H(40, 12, 3.6)], armor=2)
S = [dict(**{"from": [80, 75], "to": [-80, -60]}, windup=0.1, swing=0.2, hold=0.03, lunge=0.12), dict(**{"from": [-80, 75], "to": [80, -60]}, windup=0.05, swing=0.2, hold=0.03, lunge=0.12), dict(**{"from": [80, 75], "to": [-80, -60]}, windup=0.05, swing=0.2, hold=0.05, lunge=0.12)]
move(h, "c3", "斜旋槍", "斜向左右旋轉槍", S, recover=0.38, cancel=0.95, hits=[H(13, 0.5)] * 3, next="c3b", armor=2)
S = [dict(**{"from": [-100, 8], "to": [100, -6]}, windup=0.08, swing=0.2, hold=0.03, lunge=0.14), dict(**{"from": [100, 8], "to": [-100, -6]}, windup=0.05, swing=0.2, hold=0.03, lunge=0.14), dict(**{"from": [-100, 8], "to": [100, -6]}, windup=0.05, swing=0.2, hold=0.05, lunge=0.14)]
move(h, "c3b", "左右連掃", "左右連續橫掃", S, recover=0.36, cancel=0.95, hits=[H(17, 1.6), H(17, 1.6), H(17, 2.4)], next="c3c", armor=2)
S = [dict(**{"from": [0, 125], "to": [0, -75]}, windup=0.4, swing=0.1, power=1.5, hold=0.3)]
move(h, "c3c", "震地破防", "槍頓地，震波破防", S, recover=0.5, hits=[H(10, 1), dict(at=0, burst=8.4, fwd=0.7, damage=38, knock=2.6, launch=7, flags=GB)], armor=2)
S = [dict(spin=360, swing=0.24, windup=0.14, hold=0.0, weapon=[-60, 55]), dict(spin=360, swing=0.24, windup=0.02, hold=0.04, weapon=[-60, 55]), dict(**{"from": [0, 160], "to": [0, -70]}, windup=0.22, swing=0.1, power=1.6, hold=0.3)]
move(h, "c4", "震地・吹飛", "頭上掄圈後砸地，大範圍吹飛", S, recover=0.48, hits=[H(10, 1.6, flags=["pull"]), H(10, 1.6, flags=["pull"]), H(12, 2), dict(at=2, burst=7.8, fwd=1.1, damage=46, knock=13, launch=7.5)], armor=2)
S = [dict(**{"from": [30, -75], "to": [0, 115]}, windup=0.08, swing=0.2, power=1.3, lunge=0.15, hold=0.2), dict(**{"from": [0, 165], "to": [0, -70]}, hop=0.6, lunge=0.5, windup=0.32, swing=0.28, power=1.6, hold=0.3)]
move(h, "c5", "昇龍・天墜", "挑空後跳起砍落", S, recover=0.5, hits=[H(20, 1.3, 10.4), H(34, 2, flags=["knockdown"], reach=3.6), dict(at=1, burst=3.9, fwd=1.9, damage=26, knock=6, launch=5.5)], armor=2)
S = [dict(thrust=[0, 0], lunge=-1.15, hop=0.2, windup=0.12, swing=0.16, hold=0.25)]
move(h, "c6", "後躍突刺波", "後跳，同時向前放出突刺衝擊波", S, recover=0.6, cancel=1.0, hits=[H(14, 4)], next="c6b", safe=[0.07, 0.48], shots=[{"t": at(S, 0), "projectile": "lance"}], armor=2)
S = [dict(thrust=[0, 3], windup=0.07, swing=0.06, hold=0.02, lunge=0.1), dict(thrust=[8, -6], windup=0.05, swing=0.06, hold=0.02, lunge=0.1), dict(thrust=[-8, 6], windup=0.05, swing=0.06, hold=0.02, lunge=0.1), dict(thrust=[0, 0], windup=0.08, swing=0.07, hold=0.12, lunge=0.3, power=1.3)]
move(h, "c6b", "連環突刺波", "連刺四槍，每一槍都放出突刺衝擊波", S, recover=0.5, cancel=0.95, hits=[H(13, 2)] * 3 + [H(13, 6)], next="c6c", armor=2,
     shots=[{"t": at(S, 0), "projectile": "jab", "side": 0.1}, {"t": at(S, 1), "projectile": "jab", "side": -0.12}, {"t": at(S, 2), "projectile": "jab", "side": 0.12}, {"t": at(S, 3), "projectile": "lance_burst"}])
S = [dict(thrust=[0, 0], lunge=1.2, windup=0.58, swing=0.22, power=1.6, hold=0.45)]
move(h, "c6c", "長虹突刺波", "大步突刺，放出長距離衝擊波，破防", S, recover=0.6, hits=[H(16, 6, flags=GB)], shots=[{"t": at(S, 0), "projectile": "lance_big"}], armor=2)

# =================================================================== 夜刃
h = "dagger"
B = "both"
move(h, "n1", "夜斬", "右匕，右上 → 左下", [dict(**{"from": [70, 50], "to": [-70, -30]}, lunge=0.18, windup=0.1, swing=0.09)], recover=0.3, hits=[H(11, 1.7)], armor=1)
move(h, "n2", "反斬", "左匕，左 → 右", [dict(hand="L", **{"from": [-70, 15], "to": [70, -10]}, lunge=0.18, windup=0.08, swing=0.09)], recover=0.3, hits=[H(11, 1.7)], armor=1)
move(h, "n3", "交叉斬", "雙匕往兩側割開", [dict(hand=B, **{"from": [-25, 35], "to": [85, -15]}, lunge=0.22, windup=0.13, swing=0.09)], recover=0.32, hits=[H(15, 2.4)], armor=1)
move(h, "n4", "旋身斬", "壓低身體，旋斬一圈", [dict(spin=360, swing=0.3, lunge=0.25, windup=0.08, crouch=0.13)], recover=0.34, hits=[H(21, 3.2)], armor=1)
move(h, "n5", "躍劈", "躍起，雙匕劈落", [dict(hand=B, **{"from": [20, 150], "to": [10, -62]}, hop=0.26, lunge=0.45, windup=0.16, swing=0.2, power=1.3)], recover=0.36, hits=[H(21, 1.2)], armor=1)
move(h, "n6", "雙牙", "雙匕併攏往前衝刺", [dict(hand=B, thrust=[0, 0], lunge=0.5, windup=0.22, swing=0.14, power=1.2, hold=0.14)], recover=0.42, hits=[H(30, 9, 4.5)], dash=[[0.26, 0.42, 1.1]], armor=1)
S = [dict(thrust=[0, 0], windup=0.22, swing=0.08, hold=0.14, lunge=0.1), dict(hand=B, **{"from": [-20, 30], "to": [90, -10]}, windup=0.1, swing=0.1, hold=0.2, lunge=0.1, power=1.3)]
move(h, "c1", "影襲", "閃到敵兵背後刺入再割開，背後防不住", S, recover=0.45, hits=[H(34, 0.2), H(44, 7.5, 5.5)], warp={"t": 0.13, "reach": 7, "cone": 70, "gap": 0.92, "far": 3}, safe=[0.05, 0.37], armor=2)
S = [dict(hand=B, **{"from": [30, -72], "to": [10, 112]}, hop=0.6, lunge=0.2, windup=0.14, swing=0.3, power=1.3, hold=0.2)]
move(h, "c2", "升燕", "從地面挑上去，人也跟著躍起", S, recover=0.45, hits=[H(26, 1.1, 11)], armor=2)
S = [dict(hand="R" if i % 2 == 0 else "L", thrust=[(-6 if i % 2 else 6), (4 if i % 3 else -4)], windup=0.05, swing=0.045, hold=0.01, lunge=0.07) for i in range(6)]
move(h, "c3", "連刺", "左右手輪流快刺六下", S, recover=0.45, cancel=0.95, hits=[H(9, 0.7)] * 5 + [H(12, 1.4)], next="c3b", armor=2)
S = [dict(spin=360, swing=0.17, windup=0.08, hold=0.0, lunge=0.5), dict(spin=360, swing=0.17, windup=0.0, hold=0.0, lunge=0.5), dict(spin=360, swing=0.17, windup=0.0, hold=0.0, lunge=0.5), dict(spin=360, swing=0.17, windup=0.0, hold=0.04, lunge=0.5)]
move(h, "c3b", "旋刃", "張開雙臂，像陀螺往前轉", S, recover=0.5, cancel=0.95, hits=[H(11, 1.1)] * 3 + [H(11, 2.2)], next="c3c", armor=2)
S = [dict(hand=B, **{"from": [-10, 75], "to": [75, -45]}, windup=0.42, swing=0.1, power=1.5, hold=0.35, lunge=0.2)]
move(h, "c3c", "十字破", "斜十字劈開，十字波破防", S, recover=0.5, hits=[H(22, 5, flags=GB)], shots=[{"t": at(S, 0, frac=0.6), "projectile": "xwave"}, {"t": at(S, 0, frac=0.6), "projectile": "xwave_b"}], armor=2)
move(h, "c4", "千刃", "躍起旋轉，往四面八方撒飛刀，落地震開", keys=[
    {"t": 0}, {"t": 0.26, "set": {"hipY": -0.16, "lean": 16, "twist": 30}, "stop": True},
    {"t": 0.45, "set": {"hipY": 0, "lean": 0, "rootYaw": 180, "armR.az": 90, "armR.el": 0, "armR.reach": 0.95, "armL.az": -90, "armL.el": 0, "armL.reach": 0.95, "wAz": 90, "wEl": 0, "w2Az": -90, "w2El": 0, "legL.y": 0.12, "legR.y": 0.08}},
    {"t": 0.62, "set": {"rootYaw": 540}}, {"t": 0.8, "set": {"rootYaw": 720}},
    {"t": 0.9, "set": {"hipY": -0.22, "lean": 26, "legL.y": 0, "legR.y": 0, "armR.el": -50, "armL.el": -50}, "stop": True},
    {"t": 1.25, "set": {"hipY": -0.2}}, {"t": 1.7, "pose": "dual", "set": {"rootYaw": 720}}], cancelAt=1.55, feet="free",
    hop=[0.3, 0.86, 0.7], safe=[0.32, 0.88],
    hits=[dict(t=[0.86, 0.92], burst=6.8, fwd=0, damage=40, knock=13, launch=7.5)],
    shots=[{"t": 0.43 + 0.075 * i, "projectile": "knife", "n": 9, "fan": 360, "az": 16 * i} for i in range(5)], armor=2)
S = [dict(hand=B, **{"from": [30, -72], "to": [10, 112]}, windup=0.07, swing=0.16, power=1.2, hold=0.05), dict(spin=360, hop=0.75, swing=0.26, windup=0.04, hold=0.0, lunge=0.3), dict(hand=B, **{"from": [20, 150], "to": [10, -70]}, windup=0.06, swing=0.16, hold=0.3, power=1.5, lunge=0.3)]
move(h, "c5", "月墜", "挑空後追上去旋斬，再俯衝砸地", S, recover=0.55, hits=[H(18, 0.8, 11.4), H(24, 0.6, reach=3.2), H(30, 2, flags=["knockdown"], reach=3.4), dict(at=2, burst=4.2, fwd=0.6, damage=28, knock=7, launch=5.5)], safe=[0.26, 0.85], armor=2)
S = [dict(hand=B, **{"from": [85, 15], "to": [-60, -10]}, windup=0.2, swing=0.16, hold=0.16, lunge=0.2)]
move(h, "c6", "瞬斬", "一閃衝過去，沿路斬", S, recover=0.5, cancel=0.9, hits=[dict(H(25, 1.6), path=1.35)], dash=[[0.2, 0.36, 3.0]], safe=[0.14, 0.42], next="c6b", armor=2)
S = [dict(hand=B, **{"from": [-85, 15], "to": [60, -10]}, windup=0.17, swing=0.16, hold=0.16, lunge=0.2)]
move(h, "c6b", "返斬", "轉身再一閃衝回來", S, recover=0.5, cancel=0.9, hits=[dict(H(25, 1.6), path=1.35)], dash=[[0.17, 0.33, 3.0]], safe=[0.07, 0.4], next="c6c", back=True, armor=2)
S = [dict(hand=B, **{"from": [85, 20], "to": [-70, -15]}, windup=0.46, swing=0.22, hold=0.55, lunge=0.2, power=1.4)]
move(h, "c6c", "影葬", "衝最長的一段，收刀後沿路爆開斬擊，破防", S, recover=0.6, hits=[dict(H(14, 0.5), path=1.5), dict(t=[1.08, 1.14], path=2.1, damage=66, knock=8, launch=8, flags=GB)], dash=[[0.46, 0.69, 7.4]], safe=[0.12, 1.14], back=True, armor=2)

# =================================================================== 鳳弓
h = "bow"
DRAW = {"offDist": 0.40}
def shoot(times, end, extra=None, pre=0.16, start=None):
    """拉弓、放箭的關鍵姿勢：times 是放箭的時間"""
    ks = [{"t": 0, **({"set": start} if start else {})}]
    for i, t in enumerate(times):
        ks.append({"t": round(max(t - pre, ks[-1]["t"] + 0.04), 3), "pose": "bow_draw", "set": {**DRAW, **(extra or {})}, "stop": True})
        ks.append({"t": round(t + 0.01, 3), "set": {"offDist": 0.4}})
        ks.append({"t": round(t + 0.06, 3), "set": {"offDist": 0.08, "armL.reach": 1.0}})
    ks.append({"t": end, "pose": "bow"})
    return ks
AR = lambda t, p="arrow", **k: {"t": t, "projectile": p, **k}
SW = dict(reach=2.3)
move(h, "n1", "平射", "快速一箭", keys=shoot([0.25], 0.8), cancelAt=0.5, shots=[AR(0.25)], armor=1)
move(h, "n2", "弓掃", "弓臂往左橫掃", [dict(hand="L", **{"from": [70, 25], "to": [-95, -10]}, lunge=0.18, windup=0.1, swing=0.16)], recover=0.36, hits=[dict(H(16, 2.6), **SW)], armor=1)
move(h, "n3", "連珠", "連射兩箭", keys=shoot([0.24, 0.52], 0.95), cancelAt=0.72, shots=[AR(0.24), AR(0.52)], armor=1)
move(h, "n4", "迴身弓掃", "轉一圈，弓臂掃過四周", [dict(spin=360, swing=0.34, lunge=0.2, windup=0.1)], recover=0.4, hits=[dict(H(18, 4.4), **SW)], armor=1)
move(h, "n5", "三矢", "橫弓，三箭齊發", keys=shoot([0.35], 1.0, {"w2Roll": 80}), cancelAt=0.72, shots=[AR(0.35, "arrow3", n=3, fan=26)], armor=1)
move(h, "n6", "退步貫射", "往後輕躍，拉滿一箭貫穿", keys=shoot([0.63], 1.2, pre=0.3), cancelAt=1.05, shots=[AR(0.63, "pierce")], dash=[[0.1, 0.34, -1.5]], hop=[0.12, 0.33, 0.28], safe=[0.09, 0.33], armor=1)
move(h, "c1", "破甲箭", "踏步拉滿，一箭貫穿，破防", keys=shoot([0.59], 1.45, pre=0.36), cancelAt=1.15, shots=[AR(0.59, "breaker")], dash=[[0.05, 0.3, 0.5]], armor=2)
S = [dict(hand="L", **{"from": [-40, -72], "to": [-10, 112]}, windup=0.12, swing=0.2, power=1.3, hold=0.36, lunge=0.15)]
move(h, "c2", "挑月", "弓臂往上挑，再朝半空補一箭", S, recover=0.5, hits=[dict(H(18, 0.8, 11.2), reach=2.5)], shots=[AR(0.7, "sky", pitch=46)], armor=2)
move(h, "c3", "追風連珠", "一步一箭，連射三箭", keys=shoot([0.21, 0.5, 0.78], 1.4), cancelAt=0.98, shots=[AR(0.21, "swift"), AR(0.5, "swift"), AR(0.78, "swift")], dash=[[0.05, 0.2, 0.5], [0.32, 0.48, 0.5], [0.6, 0.76, 0.5]], next="c3b", armor=2)
move(h, "c3b", "散花", "橫弓齊射兩輪", keys=shoot([0.33, 0.7], 1.3, {"w2Roll": 80}), cancelAt=0.94, shots=[AR(0.33, "fan", n=5, fan=56), AR(0.7, "fan", n=5, fan=56)], next="c3c", armor=2)
move(h, "c3c", "爆雷箭", "射進身前的地面炸開，破防", keys=shoot([0.62], 1.55, {"armL.el": -14, "lean": 14}, pre=0.4), cancelAt=1.4, shots=[AR(0.62, "thunder", pitch=-13)], armor=2)
move(h, "c4", "箭雨", "朝天一箭，周圍落下箭雨，最後吹飛", keys=shoot([0.68], 2.3, {"armL.el": 62, "lean": -16, "lookPitch": 40}, pre=0.44), cancelAt=2.1, shots=[AR(0.68, "skyward", n=3, fan=24, pitch=66), AR(1.04, "rain", fwd=2.2)], armor=2)
move(h, "c5", "凌空射月", "挑空後往後躍起，在空中往下齊射兩輪", keys=[
    {"t": 0}, {"t": 0.06, "set": {"w2Az": -40, "w2El": -70, "armL.az": -30, "armL.el": -60, "armL.reach": 0.8, "twist": 20}},
    {"t": 0.2, "set": {"w2Az": -10, "w2El": 110, "armL.az": -10, "armL.el": 80, "armL.reach": 0.95, "twist": -10, "lean": -10}},
    {"t": 0.4, "pose": "bow_draw", "set": {**DRAW, "armL.el": -34, "lean": 18, "lookPitch": -30, "legL.y": 0.1, "legR.y": 0.14}, "stop": True},
    {"t": 0.48, "set": {"offDist": 0.4}}, {"t": 0.53, "set": {"offDist": 0.08}},
    {"t": 0.78, "set": {"offDist": 0.4}, "stop": True}, {"t": 0.87, "set": {"offDist": 0.4}}, {"t": 0.92, "set": {"offDist": 0.08}},
    {"t": 1.16, "pose": "bow", "set": {"hipY": -0.16, "lean": 18}}, {"t": 1.7, "pose": "bow"}], cancelAt=1.6, feet="free",
    hits=[dict(t=[0.04, 0.2], damage=18, knock=1.2, launch=10.6, reach=2.5, arc=150)],
    shots=[AR(0.47, "fan", n=5, fan=60, pitch=-30), AR(0.86, "fan", n=5, fan=60, pitch=-33), AR(0.86, "skyblast", pitch=-33)],
    dash=[[0.14, 1.05, -2.6]], hop=[0.14, 1.11, 1.25], safe=[0.14, 1.16], armor=2)
move(h, "c6", "後躍射", "往後躍開，半空中射出一道疾風", keys=shoot([0.3], 1.3, pre=0.2), cancelAt=0.74, shots=[AR(0.3, "gale")], dash=[[0.08, 0.5, -2.2]], hop=[0.12, 0.51, 0.45], safe=[0.06, 0.53], next="c6b", armor=2)
move(h, "c6b", "旋風箭", "沉身蓄滿，射出捲人的旋風", keys=shoot([0.68], 1.6, {"hipY": -0.1, "lean": 8}, pre=0.45), cancelAt=1.3, shots=[AR(0.68, "whirl")], next="c6c", armor=2)
move(h, "c6c", "鳳凰箭", "開滿弓，放出飛 30 公尺的鳳凰，破防", keys=shoot([1.05], 2.3, {"lean": -6}, pre=0.8), cancelAt=2.1, shots=[AR(1.05, "phoenix")], safe=[0.73, 1.55], armor=2)

# =================================================================== 玄劍
h = "iron"
move(h, "n1", "橫斷", "從肩上甩下來，右 → 左", [dict(**{"from": [85, 70], "to": [-95, -20]}, lunge=0.2, windup=0.17, swing=0.17, power=1.2)], recover=0.5, hits=[H(24, 3.2)], armor=1)
move(h, "n2", "回斬", "左 → 右，往上帶", [dict(**{"from": [-95, -15], "to": [95, 30]}, lunge=0.2, windup=0.12, swing=0.18, power=1.2)], recover=0.5, hits=[H(24, 3.2)], armor=1)
move(h, "n3", "力劈", "舉過頭，直劈到地", [dict(**{"from": [0, 165], "to": [0, -68]}, lunge=0.25, windup=0.22, swing=0.12, power=1.5, hold=0.2)], recover=0.6, hits=[H(36, 1.4)], armor=1)
move(h, "n4", "迴旋斬", "拖著劍轉一整圈", [dict(spin=360, swing=0.42, lunge=0.25, windup=0.14)], recover=0.55, hits=[H(40, 4.2)], armor=1)
move(h, "n5", "掘地挑", "劍尖刮地，左下 → 右上", [dict(**{"from": [-60, -72], "to": [50, 95]}, lunge=0.2, windup=0.17, swing=0.19, power=1.3)], recover=0.5, hits=[H(30, 1.2, 6.5)], armor=1)
S = [dict(**{"from": [0, 165], "to": [0, -70]}, hop=0.27, lunge=0.5, windup=0.22, swing=0.28, power=1.6, hold=0.4)]
move(h, "n6", "崩山", "躍起，人和劍一起砸下去", S, recover=0.7, hits=[H(26, 1, flags=["knockdown"]), dict(at=0, burst=3.8, fwd=1.8, damage=42, knock=9, launch=6)], armor=1)
S = [dict(**{"from": [70, 35], "to": [-50, 25]}, windup=0.36, swing=0.26, hold=0.2, lunge=0.3, power=1.3)]
move(h, "c1", "撼山衝", "橫劍當盾，肩膀撞進去，破防", S, recover=0.6, hits=[dict(H(20, 4, flags=GB), path=1.15), dict(at=0, burst=2.5, fwd=1.4, damage=58, knock=13, launch=6, flags=GB)], dash=[[0.36, 0.61, 1.6]], armor=2)
S = [dict(**{"from": [-100, -62], "to": [70, 100]}, windup=0.2, swing=0.2, power=1.5, hold=0.3, lunge=0.2)]
move(h, "c2", "挑山", "貼地掃過來，把整排人挑上天", S, recover=0.6, hits=[dict(H(46, 1, 12.2), arc=220)], armor=2)
S = [dict(**{"from": [80, 70], "to": [-80, -50]}, windup=0.1, swing=0.13, hold=0.02, lunge=0.3), dict(**{"from": [-80, 70], "to": [80, -50]}, windup=0.1, swing=0.13, hold=0.02, lunge=0.3), dict(**{"from": [80, 70], "to": [-80, -50]}, windup=0.1, swing=0.13, hold=0.1, lunge=0.3, power=1.3)]
move(h, "c3", "連環斬", "左右斜劈三刀，一步一刀", S, recover=0.5, cancel=0.95, hits=[H(21, 1.6), H(21, 1.6), H(28, 2.4)], next="c3b", armor=2)
S = [dict(spin=360, swing=0.34, windup=0.15, hold=0.0, lunge=0.6), dict(spin=360, swing=0.36, windup=0.0, hold=0.1, lunge=0.6)]
move(h, "c3b", "旋風", "橫著劍往前轉兩圈", S, recover=0.6, cancel=0.95, hits=[H(30, 1.3), H(37, 3)], next="c3c", armor=2)
S = [dict(**{"from": [0, 170], "to": [0, -70]}, windup=0.6, swing=0.12, power=1.7, hold=0.6, lunge=0.3)]
move(h, "c3c", "裂地", "蓄力劈開地面，石筍一路竄出去，破防", S, recover=0.8, hits=[H(60, 3, flags=["knockdown", "guardBreak"]), dict(at=0, burst=3.3, fwd=1.6, damage=24, knock=7, launch=5, flags=GB)], shots=[{"t": at(S, 0), "projectile": "quake", "fwd": 1.2}], armor=2)
S = [dict(**{"from": [0, 150], "to": [0, -85]}, hop=0.23, windup=0.72, swing=0.2, power=1.7, hold=0.7)]
move(h, "c4", "震嶽", "倒轉劍尖插進地面，石筍往四面八方炸開", S, recover=0.9, hits=[H(10, 1), dict(at=0, burst=8.4, fwd=0.4, damage=74, knock=15, launch=8.6)], shots=[{"t": at(S, 0), "projectile": "stones", "n": 7, "fan": 360, "fwd": 2.6}], safe=[0.71, 1.11], armor=2)
S = [dict(**{"from": [-60, -72], "to": [40, 105]}, windup=0.09, swing=0.19, power=1.3, hold=0.06), dict(spin=360, hop=0.56, swing=0.33, windup=0.04, hold=0.0, lunge=0.3), dict(**{"from": [0, 165], "to": [0, -72]}, windup=0.08, swing=0.14, hold=0.5, power=1.7, lunge=0.3)]
move(h, "c5", "天墜", "挑空後躍起橫旋一圈，再從天上砸下來", S, recover=0.9, hits=[H(30, 0.8, 11.6), H(36, 0.7, reach=4.2), H(44, 1.5, flags=["knockdown"], reach=4.2), dict(at=2, burst=5.6, fwd=1.7, damage=46, knock=9, launch=6.5)], safe=[0.27, 1.0], armor=2)
S = [dict(**{"from": [110, 12], "to": [-100, 0]}, windup=0.42, swing=0.17, power=1.4, hold=0.3, lunge=0.2)]
move(h, "c6", "斷流", "扭身蓄力，橫斬甩出一道劍氣", S, recover=0.6, cancel=0.95, hits=[H(36, 4)], shots=[{"t": at(S, 0, frac=0.5), "projectile": "blade"}], next="c6b", armor=2)
S = [dict(**{"from": [80, 75], "to": [-80, -55]}, windup=0.15, swing=0.12, hold=0.06, lunge=0.2), dict(**{"from": [-80, 75], "to": [80, -55]}, windup=0.1, swing=0.13, hold=0.3, lunge=0.2, power=1.3)]
move(h, "c6b", "交岳", "兩刀斜劈，兩道劍氣前後追上去", S, recover=0.6, cancel=0.95, hits=[H(28, 3), H(34, 4)], shots=[{"t": at(S, 0, frac=0.5), "projectile": "slash_r"}, {"t": at(S, 1, frac=0.5), "projectile": "slash_l"}], next="c6c", armor=2)
S = [dict(**{"from": [0, 172], "to": [0, -70]}, windup=1.1, swing=0.13, power=1.8, hold=1.0, lunge=0.3)]
move(h, "c6c", "開天", "舉劍蓄滿力，光刃劈到底，裂地破防", S, recover=0.9, hits=[dict(H(88, 4, 5, flags=GB), reach=6.2, arc=50), dict(at=0, burst=4.8, fwd=2.2, damage=40, knock=10, launch=7, flags=GB)], shots=[{"t": at(S, 0), "projectile": "quake_big", "fwd": 1.5}], armor=2)

# =================================================================== 星盾
h = "knight"
move(h, "n1", "斜斬", "右上 → 左下", [dict(**{"from": [70, 55], "to": [-80, -35]}, lunge=0.18, windup=0.1, swing=0.1)], recover=0.34, hits=[H(15, 1.9)], armor=1)
move(h, "n2", "反手斬", "左 → 右橫掃", [dict(**{"from": [-90, 5], "to": [90, -5]}, lunge=0.18, windup=0.08, swing=0.11)], recover=0.34, hits=[H(15, 1.9)], armor=1)
move(h, "n3", "盾擊", "展開圓盾往前撞", [dict(hand="L", thrust=[-8, 2], lunge=0.4, windup=0.13, swing=0.1, power=1.2)], recover=0.36, hits=[dict(H(19, 4.4), reach=2.0, arc=90)], armor=1)
move(h, "n4", "旋身斬", "張開雙臂轉一圈", [dict(spin=360, swing=0.32, lunge=0.2, windup=0.08)], recover=0.4, hits=[H(28, 3.2)], armor=1)
move(h, "n5", "上劈", "左下 → 右上", [dict(**{"from": [-60, -60], "to": [50, 85]}, lunge=0.2, windup=0.11, swing=0.13, power=1.2)], recover=0.36, hits=[H(22, 1.4)], armor=1)
move(h, "n6", "流星刺", "整個人往前送的突刺", [dict(thrust=[0, 0], lunge=0.5, windup=0.26, swing=0.12, power=1.3, hold=0.2)], recover=0.5, hits=[H(36, 9.5, 4.8)], dash=[[0.28, 0.4, 0.7]], armor=1)
S = [dict(hand="L", thrust=[-6, 0], lunge=0.3, windup=0.26, swing=0.22, power=1.3, hold=0.0), dict(hand="L", **{"from": [-25, -62], "to": [-10, 95]}, windup=0.02, swing=0.16, power=1.4, hold=0.25)]
move(h, "c1", "破陣", "展開盾撞進人群，再往上頂飛，破防", S, recover=0.5, hits=[dict(H(14, 4, flags=GB), path=1.1), dict(H(50, 4.5, 9.6, flags=GB), reach=2.4, arc=140)], dash=[[0.26, 0.5, 1.2]], armor=2)
S = [dict(**{"from": [40, -72], "to": [0, 112]}, hop=0.48, lunge=0.2, windup=0.12, swing=0.3, power=1.3, hold=0.2)]
move(h, "c2", "昇星斬", "貼地撈起，連人帶劍躍上去", S, recover=0.45, hits=[H(32, 1, 11.8)], armor=2)
S = [dict(thrust=[(-5 if i % 2 else 5), (22 if i % 2 == 0 else -22)], windup=0.06, swing=0.045, hold=0.0, lunge=0.08) for i in range(4)] + [dict(thrust=[0, 0], windup=0.1, swing=0.08, hold=0.12, lunge=0.25, power=1.3)]
move(h, "c3", "連星刺", "高低高低快刺，最後一下刺出一顆星", S, recover=0.48, cancel=0.95, hits=[H(13, 0.7)] * 4 + [H(24, 2.4)], next="c3b", armor=2)
S = [dict(spin=360, swing=0.32, windup=0.1, hold=0.0, lunge=0.5), dict(spin=360, swing=0.34, windup=0.0, hold=0.08, lunge=0.5)]
move(h, "c3b", "旋盾舞", "盾緣和劍一起轉兩圈，往前掃", S, recover=0.6, cancel=0.95, hits=[H(26, 1.2), H(31, 2.8)], next="c3c", armor=2)
S = [dict(**{"from": [0, 150], "to": [0, -85]}, windup=0.6, swing=0.12, power=1.6, hold=0.6)]
move(h, "c3c", "聖十字", "劍插進地面，十字形的光柱炸開，破防", S, recover=0.8, hits=[H(10, 1), dict(at=0, burst=3.4, fwd=0.6, damage=56, knock=9, launch=7, flags=GB)], shots=[{"t": at(S, 0), "projectile": "pillar", "n": 4, "fan": 360, "az": 45, "fwd": 1.6}], armor=2)
S = [dict(hand="L", **{"from": [-110, 10], "to": [50, 0]}, windup=0.3, swing=0.14, power=1.3, hold=0.9)]
move(h, "c4", "飛盾", "甩出圓盾繞場飛，接住的瞬間震開四周", S, recover=0.85, hits=[H(12, 2), dict(t=[1.38, 1.46], burst=7.4, fwd=0, damage=56, knock=14, launch=7.6)], shots=[{"t": 0.41, "projectile": "disc_orbit", "az": -90}], safe=[0.36, 1.5], armor=2)
S = [dict(hand="L", **{"from": [-25, -70], "to": [-10, 105]}, windup=0.08, swing=0.19, power=1.3, hold=0.1), dict(hand="L", **{"from": [-10, 150], "to": [-10, -65]}, hop=0.65, windup=0.26, swing=0.2, hold=0.45, power=1.6, lunge=0.4)]
move(h, "c5", "星墜", "用盾頂上天，追上去再壓著砸到地面", S, recover=0.8, hits=[dict(H(28, 0.8, 11.6), reach=2.4, arc=140), dict(H(38, 1.5, flags=["knockdown"]), reach=3.4, arc=160), dict(at=1, burst=5, fwd=0.9, damage=44, knock=9, launch=6.2)], safe=[0.24, 0.97], armor=2)
S = [dict(**{"from": [0, 150], "to": [0, -55]}, windup=0.2, swing=0.1, hold=0.05, lunge=0.15), dict(**{"from": [-95, 5], "to": [95, 0]}, windup=0.1, swing=0.12, hold=0.25, lunge=0.15, power=1.3)]
move(h, "c6", "雙輝", "直劈、橫斬，兩道劍氣接連放出去", S, recover=0.55, cancel=0.95, hits=[H(24, 2), H(26, 3.4)], shots=[{"t": at(S, 0, frac=0.6), "projectile": "ray_v"}, {"t": at(S, 1, frac=0.6), "projectile": "ray_h"}], next="c6b", armor=2)
S = [dict(hand="L", thrust=[-8, 0], lunge=0.3, windup=0.22, swing=0.1, power=1.3, hold=0.65)]
move(h, "c6b", "迴星盾", "盾直直飛出去，再自己飛回手上", S, recover=0.55, cancel=0.95, hits=[dict(H(20, 3), reach=2.0, arc=90)], shots=[{"t": at(S, 0), "projectile": "disc_back"}], next="c6c", armor=2)
S = [dict(**{"from": [0, 170], "to": [0, -60]}, windup=0.75, swing=0.12, power=1.7, hold=0.2, lunge=0.2), dict(**{"from": [-100, 5], "to": [100, 0]}, windup=0.12, swing=0.14, power=1.7, hold=0.9, lunge=0.2)]
move(h, "c6c", "十字審判", "光劍直劈再橫掃，十字劍氣破防", S, recover=0.85, hits=[dict(H(62, 2.2, flags=GB), reach=5.6, arc=50), dict(H(66, 11, 7, flags=GB), reach=5.6)],
     shots=[{"t": at(S, 0), "projectile": "pillar_line", "fwd": 1.2}, {"t": at(S, 1, frac=0.7), "projectile": "judge_v"}, {"t": at(S, 1, frac=0.7), "projectile": "judge_h"}], armor=2)

# =================================================================== 敵兵的動作
for kind in ("foe_shield", "foe_sword"):
    base = "shield" if kind == "foe_shield" else "sword"
    CL[kind] = [
        {"name": "slash", "base": base, "strokes": [dict(**{"from": [70, 65], "to": [-75, -35]}, lunge=0.25, windup=0.5, swing=0.13)], "recover": 0.6},
        {"name": "swing", "base": base, "strokes": [dict(**{"from": [-100, 10], "to": [100, -5]}, lunge=0.22, windup=0.5, swing=0.15)], "recover": 0.6},
        {"name": "stab", "base": base, "strokes": [dict(thrust=[0, 0], lunge=0.4, windup=0.52, swing=0.12, power=1.2)], "recover": 0.7},
        {"name": "leap", "base": base, "feet": "free", "strokes": [dict(**{"from": [0, 155], "to": [0, -60]}, hop=0.5, lunge=2.5, windup=0.36, swing=0.42, power=1.4, hold=0.15)], "recover": 0.75},
    ]
FOE_MOVES = {"slash": dict(damage=6, knock=4.2), "swing": dict(damage=5, knock=3.8, arc=130), "stab": dict(damage=6, knock=5, reach=2.9), "leap": dict(damage=10, knock=6, flags=["heavy"])}

# =================================================================== 飛行物
P = lambda name, **k: {"name": name, **k}
RED, CYAN, VIO, GRN, BLU, GOLD = "#ff7a4a", "#8ff2ff", "#c59bff", "#b8f08a", "#8cc8ff", "#ffd27a"
PROJ = [
    # 銀槍
    P("lance", speed=25, life=0.52, radius=0.8, damage=22, knock=4.5, pierce=99, look="lance", size=1.15, color=RED, flags=["heavy"]),
    P("jab", speed=25, life=0.54, radius=0.8, damage=17, knock=3.2, pierce=99, look="lance", size=1.0, color=RED),
    P("lance_burst", speed=27, life=0.6, radius=1.05, damage=30, knock=9, launch=5, pierce=99, look="lance", size=1.5, color=RED),
    P("lance_big", speed=33, life=0.92, radius=1.75, damage=74, knock=15, launch=7.5, pierce=99, look="lance", size=3.0, color=RED, flags=GB),
    # 夜刃
    P("xwave", speed=19, life=0.62, radius=1.7, damage=48, knock=11, launch=7, pierce=99, look="crescent", tilt=50, size=1.0, color=CYAN, flags=GB, tall=0.6),
    P("xwave_b", speed=19, life=0.62, radius=1.7, damage=0, pierce=99, look="crescent", tilt=-50, size=1.0, color=CYAN),
    P("knife", speed=21, life=0.46, radius=0.35, damage=13, knock=3.2, pierce=0, look="knife", color=CYAN, height=1.0),
    # 鳳弓
    P("arrow", speed=44, life=0.55, radius=0.3, damage=19, knock=2.6, pierce=1, look="arrow", color=VIO),
    P("arrow3", speed=42, life=0.5, radius=0.3, damage=19, knock=3.6, pierce=2, look="arrow", color=VIO),
    P("swift", speed=46, life=0.55, radius=0.35, damage=19, knock=3, pierce=3, look="arrow", size=1.1, color=VIO),
    P("fan", speed=40, life=0.48, radius=0.3, damage=15, knock=3.2, pierce=2, look="arrow", color=VIO, tall=1.0),
    P("pierce", speed=48, life=0.56, radius=0.55, damage=38, knock=11, launch=4.5, pierce=99, look="arrow", size=1.5, color=GOLD),
    P("breaker", speed=50, life=0.58, radius=0.75, damage=68, knock=12, launch=4.5, pierce=99, look="arrow", size=1.9, color=GOLD, flags=GB),
    P("sky", speed=42, life=0.5, radius=0.8, damage=40, knock=7, launch=6.5, pierce=4, look="arrow", size=1.4, color=GOLD, tall=1.0),
    P("thunder", speed=38, life=0.6, radius=0.4, damage=19, knock=2.6, pierce=99, look="arrow", size=1.5, color=GOLD, blast=dict(radius=5.6, damage=46, knock=3.2, launch=7.8, flags=GB)),
    P("skyward", speed=46, life=0.55, radius=0.2, damage=0, look="arrow", size=1.5, color=GOLD),
    P("rain", speed=0, life=1.0, radius=8.2, interval=0.2, damage=11, knock=0.4, look="rain", color=VIO, blast=dict(radius=8.2, damage=40, knock=11, launch=7.5)),
    P("skyblast", speed=40, life=0.55, radius=0.2, damage=0, look="arrow", color=GOLD, blast=dict(radius=4.4, damage=34, knock=8, launch=6)),
    P("gale", speed=30, life=0.5, radius=0.85, damage=28, knock=5, pierce=99, look="gale", size=1.2, color=VIO),
    P("whirl", speed=25, life=0.78, radius=1.5, damage=46, knock=9, launch=7, pierce=99, look="gale", size=1.5, color=VIO),
    P("phoenix", speed=22, life=1.4, radius=2.5, damage=88, knock=15, launch=8.5, pierce=99, look="phoenix", size=1.6, color="#ffb054", flags=GB, tall=1.0, height=1.3),
    # 玄劍
    P("quake", speed=19, life=0.64, radius=1.15, damage=48, knock=4, launch=9, pierce=99, ground=True, look="spikes", size=1.2, flags=GB, tall=1.4),
    P("stones", speed=22, life=0.3, radius=1.0, damage=0, pierce=99, ground=True, look="spikes", size=0.95),
    P("blade", speed=19, life=0.62, radius=2.1, damage=44, knock=8.5, launch=4.8, pierce=99, look="crescent", tilt=0, size=1.0, color=GRN, height=1.02, tall=1.1),
    P("slash_r", speed=20, life=0.6, radius=1.6, damage=34, knock=6, pierce=99, look="crescent", tilt=42, size=1.2, color=GRN, tall=1.5),
    P("slash_l", speed=20, life=0.62, radius=1.6, damage=44, knock=9, launch=5.5, pierce=99, look="crescent", tilt=-42, size=1.25, color=GRN, tall=1.5),
    P("quake_big", speed=24, life=0.72, radius=1.5, damage=74, knock=5, launch=10.5, pierce=99, ground=True, look="spikes", size=1.7, flags=GB, tall=2.4),
    # 星盾
    P("pillar", speed=17, life=0.42, radius=0.85, damage=40, knock=5, launch=8.5, pierce=99, ground=True, look="pillars", size=0.95, color=BLU, flags=GB, tall=1.8),
    P("pillar_line", speed=22, life=0.4, radius=0.9, damage=30, knock=2, pierce=99, ground=True, look="pillars", size=1.05, color=BLU, flags=GB, tall=2.0),
    P("disc_orbit", path="orbit", turns=1.75, far=5.6, life=0.9, radius=1.0, damage=15, knock=3.4, rehit=0.22, look="disc", size=1.0, color=BLU, height=1.1),
    P("disc_back", path="boomerang", far=8.4, life=0.55, radius=1.05, damage=26, knock=3.6, rehit=0.26, look="disc", size=1.0, color=BLU, height=1.1),
    P("ray_v", speed=21, life=0.58, radius=0.95, damage=30, knock=4, pierce=99, look="crescent", tilt=90, size=1.7, color=BLU, height=1.25, tall=1.7),
    P("ray_h", speed=21, life=0.6, radius=1.9, damage=36, knock=8.5, launch=4.8, pierce=99, look="crescent", tilt=0, size=1.0, color=BLU, height=1.1, tall=1.1),
    P("judge_v", speed=21, life=0.78, radius=2.0, damage=70, knock=11, launch=8, pierce=99, look="crescent", tilt=90, size=1.5, color=BLU, height=1.5, tall=2.4, flags=GB),
    P("judge_h", speed=21, life=0.78, radius=2.0, damage=0, pierce=99, look="crescent", tilt=0, size=1.5, color=BLU, height=1.5),
]

# =================================================================== 人物
CH = {
 "spear": {"detail": 2, "body": {"height": 1.78, "build": 0.6, "shoulders": 1.08}, "skin": "#d9a27c", "hair": {"style": "topknot", "color": "#17110f"}, "face": {"eye": "#1d1512", "brow": "#1c1310", "lips": "#8c4a3c"},
   "outfit": [{"type": "robe", "color": "#efe6d6", "trim": "#b7202a", "length": 0.78, "sleeve": "long"}, {"type": "pants", "color": "#2c2f3a"}, {"type": "boots", "color": "#4a2c20", "height": 0.55},
              {"type": "cuirass", "color": "#c9d2da", "trim": "#e2ab3c", "length": 0.75}, {"type": "pauldrons", "color": "#c9d2da", "trim": "#e2ab3c"}, {"type": "bracers", "material": "steel", "color": "#c9d2da", "trim": "#e2ab3c"},
              {"type": "tassets", "color": "#a9b4be", "trim": "#e2ab3c"}, {"type": "greaves", "color": "#a9b4be"}, {"type": "sash", "color": "#b7202a"},
              {"type": "helmet", "color": "#c9d2da", "open": True, "crest": "#d8242f"}, {"type": "cape", "color": "#8f1a22", "lining": "#3a1416", "length": 0.5}],
   "weapons": [{"type": "spear", "length": 2.5}]},
 "dagger": {"detail": 2, "body": {"height": 1.53, "build": 0.42, "shoulders": 0.96, "head": 1.05}, "skin": "#c99470", "hair": {"style": "short", "color": "#15110f"}, "face": {"eye": "#15110f", "brow": "#15110f"},
   "outfit": [{"type": "bodysuit", "color": "#2b3452"}, {"type": "vest", "color": "#1b2033", "trim": "#5d6894", "length": 0.5}, {"type": "wraps", "on": "legs", "color": "#5d6894"}, {"type": "boots", "color": "#171b28", "height": 0.45},
              {"type": "gloves", "color": "#171b28"}, {"type": "bracers", "material": "leather", "color": "#3c4568", "trim": "#a7b2d0"}, {"type": "pauldrons", "color": "#56618c", "size": 0.6},
              {"type": "belt", "color": "#171b28"}, {"type": "sash", "color": "#6a50dc"}, {"type": "hood", "color": "#1b2033", "mask": True}, {"type": "scarf", "color": "#6a50dc"}],
   "weapons": [{"type": "dagger", "length": 0.36}, {"type": "dagger", "length": 0.36, "hand": "L", "reverse": True}]},
 "bow": {"detail": 2, "body": {"height": 1.66, "build": 0.32, "female": 1.0, "shoulders": 0.94}, "skin": "#eec3a2", "hair": {"style": "bun", "color": "#1d1310"}, "face": {"eye": "#2a1712", "brow": "#33201a", "lips": "#c02f45"},
   "outfit": [{"type": "robe", "color": "#f7f0e6", "trim": "#e2ab3c", "length": 0.92, "sleeve": "long", "sleeveFlare": 0.03, "material": "silk"}, {"type": "pants", "color": "#efe6f3"}, {"type": "shoes", "color": "#6a3a2a"},
              {"type": "vest", "color": "#9a7cc9", "trim": "#e2ab3c", "length": 0.42, "material": "silk"}, {"type": "sash", "color": "#c43a6e"}, {"type": "collar", "color": "#7a5bb0", "trim": "#e2ab3c"},
              {"type": "headband", "color": "#e2ab3c", "material": "gold"}, {"type": "quiver", "color": "#6a3a2a"}],
   "weapons": [{"type": "bow", "length": 1.45, "hand": "L"}]},
 "iron": {"detail": 2, "body": {"height": 1.95, "build": 0.95, "shoulders": 1.2, "arms": 1.04}, "skin": "#bf8a63", "hair": {"style": "short", "color": "#2f251f"}, "face": {"eye": "#2b1c12", "brow": "#2b211b", "lips": "#84503f"},
   "outfit": [{"type": "tunic", "color": "#7b8a74", "trim": "#55624e", "sleeve": "short", "length": 0.35}, {"type": "pants", "color": "#4c5044"}, {"type": "wraps", "on": "legs", "color": "#a39b7f"}, {"type": "boots", "color": "#33231a", "height": 0.4},
              {"type": "vest", "color": "#69482f", "trim": "#c09a63", "length": 0.6}, {"type": "pauldrons", "material": "leather", "color": "#69482f", "trim": "#c09a63", "side": "L", "size": 1.15},
              {"type": "bracers", "material": "leather", "color": "#4e3420", "trim": "#c09a63"}, {"type": "tassets", "material": "leather", "color": "#69482f", "side": "L"}, {"type": "greaves", "material": "leather", "color": "#4e3420", "side": "L"},
              {"type": "belt", "color": "#33231a"}, {"type": "headband", "color": "#8c8469"}],
   "weapons": [{"type": "greatsword", "length": 1.8, "width": 0.17, "metal": "#3a4047", "rough": 0.55}]},
 "knight": {"detail": 2, "body": {"height": 1.77, "build": 0.3, "female": 1.0, "legs": 1.08, "shoulders": 0.95}, "skin": "#efc5a5", "hair": {"style": "ponytail", "color": "#d9ae5a"}, "face": {"eye": "#2f7fc4", "brow": "#a67a3a", "lips": "#c4554f"},
   "outfit": [{"type": "shorts", "color": "#1f3f7c", "length": 0.18}, {"type": "chainmail", "color": "#a9b4bf", "sleeve": "none", "skirt": 0.22}, {"type": "sash", "color": "#2b56a4"},
              {"type": "collar", "material": "steel", "color": "#c3ccd6", "trim": "#d6a94c"}, {"type": "bracers", "material": "steel", "color": "#c3ccd6", "trim": "#d6a94c"},
              {"type": "boots", "color": "#5b3a26", "height": 0.85}, {"type": "greaves", "color": "#c3ccd6", "trim": "#d6a94c"}, {"type": "belt", "color": "#3f281a"}],
   "weapons": [{"type": "sword", "length": 0.98, "guard": "cross", "metal": "#dfe6ee"}, {"type": "shield", "hand": "L", "radius": 0.36, "fold": True, "color": "#2b56a4", "trim": "#d6a94c"}]},
 "soldier": {"detail": 0, "body": {"height": 1.72, "build": 0.5}, "skin": "#c98f68", "hair": {"style": "short", "color": "#1d1512"},
   "outfit": [{"type": "tunic", "color": "#3f5f73", "sleeve": "short", "length": 0.3}, {"type": "pants", "color": "#39424c"}, {"type": "boots", "color": "#2a2522"}, {"type": "vest", "color": "#5b4130"}, {"type": "headband", "color": "#b98b3a"}, {"type": "belt"}],
   "weapons": [{"type": "sword", "length": 0.86}, {"type": "shield", "hand": "L", "radius": 0.26, "color": "#6b5136"}]},
 "raider": {"detail": 0, "body": {"height": 1.75, "build": 0.55}, "skin": "#b97f5a", "hair": {"style": "topknot", "color": "#1d1512"},
   "outfit": [{"type": "tunic", "color": "#54693f", "sleeve": "short", "length": 0.3}, {"type": "pants", "color": "#454236"}, {"type": "boots", "color": "#2a2522"}, {"type": "vest", "color": "#6a4a2c"}, {"type": "belt"}],
   "weapons": [{"type": "sword", "length": 0.9}]},
 "guard": {"detail": 0, "body": {"height": 1.8, "build": 0.75, "shoulders": 1.1}, "skin": "#c68a62", "hair": {"style": "short", "color": "#1d1512"},
   "outfit": [{"type": "tunic", "color": "#34495e", "sleeve": "long", "length": 0.35}, {"type": "pants", "color": "#2f3640"}, {"type": "boots", "color": "#24262b"}, {"type": "cuirass", "color": "#5a626b", "material": "steel"}, {"type": "helmet", "color": "#4d565f", "material": "steel"}, {"type": "belt"}],
   "weapons": [{"type": "sword", "length": 0.9}, {"type": "shield", "hand": "L", "radius": 0.5, "color": "#2f4454", "trim": "#8d979f"}]},
}

HERO = [
 ("spear", "銀槍", "長槍・大開大闔", "攻擊範圍最大。C6 三段連放突刺衝擊波。", "spear", dict(run=5.6, sprint=10.2, aimReach=4.6), "#ffb48a"),
 ("dagger", "夜刃", "雙匕首・神出鬼沒", "出手最快、距離最短。C1 會閃到敵兵背後。", "dual", dict(run=6.4, sprint=11.4, aimReach=4.8), CYAN),
 ("bow", "鳳弓", "長弓・百步穿楊", "打得最遠，近身用弓臂掃。C6 放出鳳凰。", "bow", dict(run=5.3, sprint=9.8, aimReach=17), VIO),
 ("iron", "玄劍", "玄鐵巨劍・力能開山", "出手慢、範圍大、傷害最高。C1 撞得開盾。", "greatsword", dict(run=5.0, sprint=9.4, aimReach=5.2), GRN),
 ("knight", "星盾", "十字劍與折疊盾・攻守一體", "攻守平均。盾丟出去會自己飛回手上。", "shield", dict(run=5.8, sprint=10.4, aimReach=5.0), BLU),
]
ARCH = []
for hid, label, role, tip, style, k, trail in HERO:
    ARCH.append({"name": hid, "label": label, "role": role, "tip": tip, "character": hid, "style": style, "motions": hid, "hero": True, "hp": 100, "regen": 7, "regenDelay": 4, "jump": 8.2, "trail": trail, **k,
                 "light": ["n1", "n2", "n3", "n4", "n5", "n6"], "heavy": ["c1", "c2", "c3", "c4", "c5", "c6"], "dash": "", "jumpAttack": "n4", "moves": MV[hid]})
FOES = [
 ("soldier", "shield", "foe_shield", dict(hp=70, guardChance=0.32, leapChance=0.25, scare=0.16, fleeBelow=0.3), ["slash", "swing", "slash", "stab"]),
 ("raider", "sword", "foe_sword", dict(hp=62, guardChance=0.22, leapChance=0.4, scare=0.16, fleeBelow=0.35), ["stab", "slash", "swing"]),
 ("guard", "shield", "foe_shield", dict(hp=140, guardChance=1.0, guardNear=4.4, mass=1.3), ["swing", "stab", "slash"]),
]
for name, style, ms, k, ai in FOES:
    ARCH.append({"name": name, "character": name, "style": style, "motions": ms, "run": 4.2, "walk": 1.5, "attackEvery": 5.0, "shoutChance": 0.05, "sight": 80, **k, "ai": ai, **({"leap": "leap"} if "leapChance" in k else {}), "moves": FOE_MOVES})

PACK = {
 "title": "銀槍無雙", "mode": "action", "seed": 11, "engage": 2, "bounds": 29,
 "world": {"seed": 21, "extent": 1024, "chunk": 64, "levels": 4,
   "terrain": {"amplitude": 22, "scale": 380, "ridged": 0.3, "octaves": 5},
   "zones": [{"name": "field", "ground": "#c9b283", "ground2": "#a48f5c", "rock": "#8d7558", "groundKind": "ground", "amplitude": 0.8, "roughness": 0.7,
              "env": {"sunAngle": [128, 24], "sun": 6.4, "sunColor": "#ffd3a0", "zenith": "#7f8da3", "horizon": "#e8d0a4", "fog": 0.0045, "fogColor": "#d9bd90", "cloud": 0.35, "mountains": 1.0, "mountainColor": "#77788f"},   # 黃昏前的斜陽：影子長、顏色暖
              "scatter": [{"prop": {"type": "rock", "color": "#a58a66"}, "density": 0.0016, "scale": [0.6, 2.2]}, {"prop": {"type": "bush", "leaf": "#8a8a4a"}, "density": 0.002, "clump": 60, "scale": [0.5, 0.9]},
                          # 戰場裡也長的（onFlat）：一叢一叢的枯草、踢得到也不會擋路的碎石
                          {"prop": {"type": "grass", "size": 0.34, "blades": 7, "color": "#6f7436", "tip": "#cdbf6e"}, "density": 0.45, "clump": 11, "scale": [0.6, 1.5], "onFlat": True, "variants": 3},
                          {"prop": {"type": "grass", "size": 0.26, "blades": 5, "color": "#7a7a3c", "tip": "#d6c77a"}, "density": 0.26, "scale": [0.6, 1.3], "onFlat": True, "variants": 2},
                          {"prop": {"type": "rock", "size": 0.22, "color": "#b9a888", "solid": False}, "density": 0.035, "scale": [0.4, 1.3], "onFlat": True, "class": 0}]}],
   "flatten": [{"at": [0, 0], "radius": 46, "blend": 30}],
   # 自己組的物件（models/ 底下一個檔一個，用 mooso prop 單獨看）：名字可以當成道具的種類來擺
   "models": {n: "models/%s.json" % n for n in ["well", "market_stall", "stone_lantern", "campfire", "cart", "pots", "signpost", "gate", "brazier", "drum"]},
   "structures": [{"type": "arena", "at": [0, 0], "half": 33, "gate": 10, "gateProp": "gate"},      # 戰場：一圈木牆，四邊各一座寨門（敵兵從門口那一側出現）
                  # 四個角落的火盆、南北門兩旁的戰鼓、牆外的營帳
                  *[{"prop": "brazier", "at": [sx * 29.5, sz * 29.5], "light": "#ff9a4a", "lightPower": 10, "lightRange": 13, "lightY": 2.0} for sx in (-1, 1) for sz in (-1, 1)],
                  *[{"prop": "drum", "at": [sx * 9.5, sz * 31.0], "yaw": 0} for sx in (-1, 1) for sz in (-1, 1)],
                  *[{"prop": {"type": "tent", "color": "#e6dcc4", "trim": "#a8322a"}, "at": [x, z], "yaw": yaw} for x, z, yaw in
                    [(-43, -17, 20), (-45, 4, 80), (-42, 21, 140), (43, -19, -30), (46, 2, 100), (42, 20, 200), (-18, -44, 60), (17, -45, 10), (-20, 44, 170), (19, 45, 120)]],
                  {"type": "camp", "at": [0, -70], "radius": 16},
                  {"prop": "well", "at": [0, -70]},
                  {"prop": "campfire", "at": [4.5, -65.5], "light": "#ff9a4a", "lightPower": 9, "lightRange": 11, "lightY": 0.6},
                  {"prop": "campfire", "at": [-5, -75], "yaw": 40, "light": "#ff9a4a", "lightPower": 9, "lightRange": 11, "lightY": 0.6},
                  {"prop": "market_stall", "at": [-6.5, -63], "yaw": 35},
                  {"prop": "cart", "at": [7, -60], "yaw": -25},
                  {"prop": "pots", "at": [3.5, -76.5], "yaw": 100},
                  {"prop": "stone_lantern", "at": [3.6, -52.2], "light": "#ffc27a", "lightPower": 7, "lightRange": 9, "lightY": 1.5},
                  {"prop": "stone_lantern", "at": [-3.6, -52.2], "light": "#ffc27a", "lightPower": 7, "lightRange": 9, "lightY": 1.5},
                  {"prop": "signpost", "at": [5.5, -46], "yaw": 15}],
   "spawn": [0, 0]},
 "characters": CH,
 "motions": {k: {"clips": v} for k, v in CL.items()},
 "projectiles": PROJ,
 "archetypes": ARCH,
 "spawns": [
   {"archetype": "soldier", "at": [0, -27], "radius": 4, "count": 100000, "interval": 0.5, "maxAlive": 24},
   {"archetype": "raider", "at": [27, 0], "radius": 4, "count": 100000, "interval": 0.7, "maxAlive": 22},
   {"archetype": "soldier", "at": [-27, 0], "radius": 4, "count": 100000, "interval": 0.9, "maxAlive": 20},
   {"archetype": "guard", "at": [0, 27], "radius": 4, "count": 100000, "interval": 1.6, "maxAlive": 18}],
 "objective": {"type": "endless"},
 "player": {"archetype": "spear", "at": [0, 0], "yaw": 0, "revive": True, "choices": ["spear", "dagger", "bow", "iron", "knight"]},
 "camera": {"distance": 6.3, "height": 0.67, "fov": 46, "pitch": 19, "follow": 9, "lead": 0.5, "rushFov": 7},
 "controls": {"jumpSprint": True, "keys": {"ShiftLeft": "guard", "ShiftRight": "guard", "KeyJ": "light", "KeyK": "heavy"}},
}

# 排版：大段落一行一項，不要每個數字一行
def fmt(v, ind=0, depth=0):
    sp = " " * ind
    flat = json.dumps(v, ensure_ascii=False)
    if not isinstance(v, (dict, list)) or len(flat) < 150 or depth >= 4: return flat
    if isinstance(v, dict):
        return "{\n" + ",\n".join(sp + "  " + json.dumps(k, ensure_ascii=False) + ": " + fmt(x, ind + 2, depth + 1) for k, x in v.items()) + "\n" + sp + "}"
    return "[\n" + ",\n".join(sp + "  " + fmt(x, ind + 2, depth + 1) for x in v) + "\n" + sp + "]"
open(OUT, "w").write(fmt(PACK) + "\n")
print("寫好了", OUT, len(fmt(PACK)), "bytes;", sum(len(v) for v in MV.values()), "hero moves")
