#include "props.h"

#include <string.h>

namespace mo {

namespace {
typedef std::vector<Vec3> Ring;
// 菱形截面的刀身：ys 是沿刀身的位置，w 是半寬（沿 Z），th 是半厚（沿 X）
void blade(Mesher& m, const std::vector<Vec3>& yWT, f32 curve = 0) {
    std::vector<Ring> rs;
    for (auto& s : yWT) {
        f32 y = s.x, w = mmax(s.y, 0.0004f), t = mmax(s.z, 0.0003f), cz = curve * y * y;
        rs.push_back({{0, y, cz - w}, {-t, y, cz}, {0, y, cz + w}, {t, y, cz}});
    }
    m.rings(rs, true, true, 30);
}
Rgb8 C(const Json& j, const char* k, u32 d) { return j.color(k, hexrgb(d)); }

void spear(Mesher& m, const Json& j, PropInfo& in) {
    f32 L = j.f("length", 2.5f), back = L * 0.36f, tipL = j.f("blade", 0.34f);
    m.col(C(j, "shaft", 0x5a3a22)).mat(K_WOOD, 0.6f);
    m.push().move(0, -back, 0).cyl(0.017f, L - tipL, 10, 0.004f).pop();
    m.col(C(j, "metal", 0xc9d1da)).mat(K_STEEL, 0.28f, 1);
    f32 y0 = L - back - tipL;
    m.push().move(0, y0 - 0.05f, 0).cyl(0.024f, 0.07f, 10, 0.006f, 0.019f).pop();
    blade(m, {{y0, 0.012f, 0.010f}, {y0 + tipL * 0.22f, 0.042f, 0.012f}, {y0 + tipL * 0.55f, 0.030f, 0.009f}, {y0 + tipL, 0.001f, 0.001f}});
    m.push().move(0, -back - 0.02f, 0).cone(0.022f, 0.0f, 8).ball(0.024f, 0.03f, 0.024f, 8, 6).pop();
    if (j.boolean("tassel", true)) {
        m.col(C(j, "tassel", 0xb3261e)).mat(K_SILK, 0.7f);
        m.push().move(0, y0 - 0.06f, 0).rx(PI).lathe({{0.02f, 0}, {0.05f, 0.05f}, {0.045f, 0.16f}, {0.012f, 0.2f}, {0, 0.2f}}, {10}).pop();
    }
    in.reach = L - back; in.twoHanded = true; in.offhand = 0.55f;
}
void sword(Mesher& m, const Json& j, PropInfo& in, f32 dl, f32 dw, bool two) {
    f32 L = j.f("length", dl), w = j.f("width", dw) * 0.5f, curve = j.f("curve", 0), grip = two ? 0.30f : 0.13f;
    std::string guard = j.str("guard", "cross");
    m.col(C(j, "metal", 0xcfd6de)).mat(K_STEEL, j.f("rough", 0.25f), 1);
    blade(m, {{0.045f, w * 0.85f, 0.006f}, {L * 0.3f, w, 0.0055f}, {L * 0.78f, w * 0.9f, 0.0045f}, {L * 0.93f, w * 0.55f, 0.003f}, {L, 0.001f, 0.001f}}, curve);
    m.col(C(j, "guard", 0xc8a24a)).mat(K_GOLD, 0.35f, 1);
    if (guard == "cross") m.push().move(0, 0.035f, 0).box(0.03f, 0.022f, w * 2 + (two ? 0.16f : 0.11f), 0.008f).pop();
    else if (guard == "round") m.push().move(0, 0.028f, 0).cyl(w + 0.03f, 0.012f, 16, 0.004f).pop();
    m.push().move(0, -grip - 0.01f, 0).ball(0.022f, 0.022f, 0.022f, 10, 8).pop();
    m.col(C(j, "grip", 0x2b1d14)).mat(K_LEATHER, 0.75f);
    m.push().move(0, -grip, 0).cyl(0.016f, grip + 0.03f, 10, 0.003f).pop();
    in.reach = L; in.twoHanded = two; in.offhand = two ? -0.16f : 0;
}
void dagger(Mesher& m, const Json& j, PropInfo& in) {
    f32 L = j.f("length", 0.32f);
    bool rev = j.boolean("reverse", false);
    m.push();
    if (rev) m.rx(PI);
    m.col(C(j, "metal", 0xb8c0c9)).mat(K_STEEL, 0.22f, 1);
    blade(m, {{0.03f, 0.022f, 0.005f}, {L * 0.5f, 0.02f, 0.0045f}, {L, 0.001f, 0.001f}});
    m.col(C(j, "guard", 0x30343a)).mat(K_STEEL, 0.5f, 1);
    m.push().move(0, 0.024f, 0).box(0.02f, 0.012f, 0.07f, 0.004f).pop();
    m.col(C(j, "grip", 0x1a1a1e)).mat(K_LEATHER, 0.8f);
    m.push().move(0, -0.1f, 0).cyl(0.014f, 0.12f, 8, 0.003f).pop();
    m.pop();
    in.reach = L;
}
void bow(Mesher& m, const Json& j, PropInfo& in) {
    f32 L = j.f("length", 1.35f), bend = j.f("bend", 0.2f);
    m.col(C(j, "wood", 0x6e4526)).mat(K_WOOD, 0.5f);
    std::vector<Vec3> pts;
    for (int i = 0; i <= 14; i++) { f32 t = i / 14.0f * 2 - 1; pts.push_back({0, t * L * 0.5f, bend * (t * t) - 0.02f * (1 - t * t)}); }
    m.tube(pts, [](f32 t) { f32 u = mabs(t * 2 - 1); return 0.018f - 0.010f * u * u; }, {8, 2});
    m.col(C(j, "grip", 0x7a2a22)).mat(K_LEATHER, 0.8f);
    m.push().move(0, -0.07f, -0.02f).cyl(0.021f, 0.14f, 10, 0.004f).pop();
    m.col(C(j, "string", 0xe8e2d0)).mat(K_SILK, 0.6f);
    m.tube({{0, -L * 0.5f, bend}, {0, L * 0.5f, bend}}, 0.0035f, {5, 0, 1});
    in.reach = L * 0.5f; in.muzzle = {0, 0, -0.3f};
}
void shield(Mesher& m, const Json& j, PropInfo& in) {
    f32 r = j.f("radius", 0.36f);
    m.push().move(0, 0, -0.045f).rx(-PI / 2);
    m.col(C(j, "color", 0x7b8a99)).mat(K_STEEL, 0.4f, 1);
    m.lathe({{0, 0.035f}, {r * 0.25f, 0.03f}, {r * 0.8f, 0.012f}, {r, 0.0f}, {r, -0.012f}, {r * 0.8f, -0.004f}, {0, 0.012f}}, {28});
    m.col(C(j, "trim", 0xc8a24a)).mat(K_GOLD, 0.35f, 1);
    m.push().move(0, 0.008f, 0).torus(r * 0.97f, 0.016f, 28, 6).pop();
    m.push().move(0, 0.03f, 0).ball(r * 0.22f, 0.04f, r * 0.22f, 14, 8).pop();
    if (j.boolean("fold", false)) for (int i = 0; i < 6; i++) m.push().ry(i * TAU / 6).move(r * 0.55f, 0.022f, 0).box(r * 0.62f, 0.006f, 0.012f, 0.002f).pop();
    m.pop();
    in.reach = r; in.box = {{-r, -r, -0.08f}, {r, r, 0.02f}};
}
void axe(Mesher& m, const Json& j, PropInfo& in) {
    f32 L = j.f("length", 0.85f);
    m.col(C(j, "shaft", 0x5a3a22)).mat(K_WOOD, 0.6f);
    m.push().move(0, -0.18f, 0).cyl(0.018f, L + 0.18f, 10, 0.004f).pop();
    m.col(C(j, "metal", 0xaab3bd)).mat(K_STEEL, 0.3f, 1);
    m.push().move(0, L - 0.1f, -0.02f).rz(PI / 2);
    m.extrude({{-0.1f, 0.0f}, {-0.13f, -0.16f}, {0, -0.21f}, {0.13f, -0.16f}, {0.1f, 0.0f}, {0.04f, 0.04f}, {-0.04f, 0.04f}}, 0.016f, 0.006f);
    m.pop();
    in.reach = L; in.twoHanded = L > 1.1f; in.offhand = in.twoHanded ? -0.3f : 0;
}
void staff(Mesher& m, const Json& j, PropInfo& in) {
    f32 L = j.f("length", 1.8f);
    m.col(C(j, "shaft", 0x4a3423)).mat(K_WOOD, 0.6f);
    m.push().move(0, -L * 0.4f, 0).cyl(0.02f, L, 10, 0.005f).pop();
    if (j.has("orb")) { m.glow((u32)0, 4); m.c = j["orb"].color(); m.push().move(0, L * 0.6f + 0.05f, 0).ball(0.06f).pop(); }
    in.reach = L * 0.6f; in.twoHanded = true; in.offhand = -0.4f;
}
void gun(Mesher& m, const Json& j, PropInfo& in, const std::string& type) {
    Rgb8 body = C(j, "color", 0x2a2d31), acc = C(j, "accent", 0x4b4f55);
    bool rifle = type == "rifle", smg = type == "smg", shot = type == "shotgun";
    f32 len = j.f("length", rifle ? 0.86f : shot ? 0.95f : smg ? 0.5f : 0.2f);
    m.col(body).mat(K_STEEL, 0.55f, 0.5f);          // 烤漆的槍身：不是鏡面金屬，暗處才看得出形狀
    f32 bh = rifle || shot ? 0.06f : 0.045f, bodyL = rifle ? 0.42f : shot ? 0.4f : smg ? 0.3f : 0.17f;
    m.push().move(0, 0.045f, -bodyL * 0.5f + 0.05f).box(0.034f, bh, bodyL, 0.008f).pop();
    f32 barrelL = len - bodyL + 0.04f;
    m.push().move(0, 0.052f, -bodyL + 0.05f).rx(-PI / 2).cyl(shot ? 0.014f : 0.009f, barrelL, 10, 0.002f).pop();
    if (rifle || shot) m.push().move(0, 0.03f, -bodyL + 0.02f - barrelL * 0.35f).box(0.036f, 0.036f, barrelL * 0.6f, 0.01f).pop();
    m.col(acc).mat(K_LEATHER, 0.8f);
    m.push().move(0, -0.035f, 0.012f).rx(0.25f).box(0.028f, 0.1f, 0.036f, 0.008f).pop();
    if (rifle || smg) m.push().move(0, -0.045f, -0.14f).rx(-0.12f).box(0.024f, smg ? 0.16f : 0.12f, 0.045f, 0.006f).pop();
    if (rifle || shot || smg) { m.col(shot ? hexrgb(0x5a3a22) : body).mat(shot ? K_WOOD : K_STEEL, 0.6f, shot ? 0 : 0.8f); m.push().move(0, 0.03f, 0.2f).rx(0.06f).box(0.03f, 0.07f, 0.26f, 0.01f).pop(); }
    if (rifle) { m.col(acc).mat(K_STEEL, 0.4f, 1); m.push().move(0, 0.095f, -0.1f).rx(-PI / 2).cyl(0.013f, 0.14f, 10, 0.003f).pop(); }
    if (j.has("light")) { m.glow((u32)0, 5); m.c = j["light"].color(); m.push().move(0, 0.03f, -len + 0.06f).box(0.018f, 0.018f, 0.02f, 0.004f).pop(); }
    in.reach = len; in.muzzle = {0, 0.052f, -len + 0.01f}; in.twoHanded = rifle || shot || smg; in.offhand = 0;
}

// ---------- 場景 ----------
void rock(Mesher& m, const Json& j, PropInfo& in) {
    f32 s = j.f("size", 1.0f);
    u32 seed = (u32)j.i("seed", 1);
    Rng r(seed);
    Vec3 rad(s * r.range(0.7f, 1.1f), s * r.range(0.45f, 0.8f), s * r.range(0.7f, 1.1f));
    Vec3 cut[5];
    f32 cd[5];
    for (int i = 0; i < 5; i++) { cut[i] = norm(Vec3(r.range(-1, 1), r.range(-0.2f, 1), r.range(-1, 1))); cd[i] = r.range(0.55f, 0.85f); }
    m.col(C(j, "color", 0x7d7a72)).mat(K_STONE, 0.9f);
    Vec3 c0(0, rad.y * 0.55f, 0);
    f32 mn = mmin(rad.x, mmin(rad.y, rad.z));
    m.sdf([&](Vec3 p) {
        f32 d = sd::ell(p, c0, rad);
        for (int i = 0; i < 5; i++) d = sd::sub(d, -(dot(p - c0, cut[i]) - cd[i] * mn), 0.08f * s);
        return mmax(d, -p.y - 0.05f);
    }, Vec3(-rad.x * 1.1f, -0.1f, -rad.z * 1.1f), Vec3(rad.x * 1.1f, rad.y * 1.7f, rad.z * 1.1f), mmax(s * (j.i("lod", 0) ? 0.3f : 0.16f), 0.03f));
    in.box = {{-rad.x * 0.8f, 0, -rad.z * 0.8f}, {rad.x * 0.8f, rad.y * 1.3f, rad.z * 0.8f}};
    in.albedo = m.c;
}
void tree(Mesher& m, const Json& j, PropInfo& in, bool pine) {
    f32 h = j.f("height", pine ? 7.0f : 5.5f);
    u32 seed = (u32)j.i("seed", 1);
    Rng r(seed);
    Rgb8 leaf = C(j, "leaf", pine ? 0x2f4a2c : 0x4d7a35), bark = C(j, "bark", 0x4b3a2a);
    f32 tr = h * 0.035f + 0.05f;
    int lod = j.i("lod", 0);
    m.col(bark).mat(K_BARK, 0.9f);
    Vec3 top(r.range(-0.3f, 0.3f), h * (pine ? 0.95f : 0.62f), r.range(-0.3f, 0.3f));
    m.tube({{0, -0.2f, 0}, {top.x * 0.2f, h * 0.25f, top.z * 0.2f}, {top.x * 0.7f, h * 0.45f, top.z * 0.7f}, top}, [&](f32 t) { return tr * (1.25f - t * (pine ? 1.1f : 0.75f)); }, {lod ? 5 : 9, lod ? 1 : 4, 0});
    if (pine) {
        int tiers = 5;
        for (int i = 0; i < tiers; i++) {
            f32 t = (f32)i / (tiers - 1), y = h * (0.28f + 0.6f * t), rad = h * 0.24f * (1 - t * 0.78f);
            m.col(mixrgb(leaf, hexrgb(0x1f3320), r.f() * 0.4f)).mat(K_LEAF, 0.85f, 0, 0.5f);
            m.push().move(top.x * t * 0.8f, y, top.z * t * 0.8f).ry(r.f() * 3).lathe({{0, h * 0.2f}, {rad * 0.5f, h * 0.07f}, {rad, 0}, {rad * 0.75f, -0.02f}, {0, 0.03f}}, {lod ? 6 : 9, 80}).pop();
        }
    } else {
        int blobs = 5 + (int)(r.f() * 3);
        for (int i = 0; i < blobs; i++) {
            Vec3 c = top + Vec3(r.range(-1, 1), r.range(-0.25f, 0.9f), r.range(-1, 1)) * (h * 0.17f);
            f32 rad = h * r.range(0.14f, 0.21f);
            m.col(mixrgb(leaf, hexrgb(0x86a044), r.f() * 0.5f)).mat(K_LEAF, 0.85f, 0, 0.6f);
            int v0 = (int)m.out.v.size();
            m.push().move(c).ry(r.f() * 6).ball(rad, rad * 0.78f, rad, lod ? 6 : 9, lod ? 4 : 6).pop();
            for (size_t k = v0; k < m.out.v.size(); k++) {   // 樹冠底部暗一點，外緣隨風擺動多一點
                Vtx& x = m.out.v[k];
                f32 up = msat((x.p.y - (c.y - rad * 0.8f)) / (rad * 1.6f));
                x.ao = (u8)(255 * (0.45f + 0.55f * up));
                Vec3 q = x.p + norm(x.p - c) * (rad * 0.16f * ((hash3((u32)(x.p.x * 40), (u32)(x.p.y * 40), (u32)(x.p.z * 40)) & 255) / 255.0f - 0.5f));
                x.p = q;
            }
        }
    }
    in.box = {{-tr, 0, -tr}, {tr, h * 0.5f, tr}};
    in.albedo = leaf;
}
void bush(Mesher& m, const Json& j, PropInfo& in) {
    f32 s = j.f("size", 0.8f);
    Rng r((u32)j.i("seed", 1));
    Rgb8 leaf = C(j, "leaf", 0x4a6e36);
    for (int i = 0; i < 4; i++) {
        m.col(mixrgb(leaf, hexrgb(0x7d9440), r.f() * 0.5f)).mat(K_LEAF, 0.85f, 0, 0.7f);
        f32 rad = s * r.range(0.3f, 0.5f);
        m.push().move(r.range(-0.3f, 0.3f) * s, rad * 0.7f, r.range(-0.3f, 0.3f) * s).ball(rad, rad * 0.8f, rad, j.i("lod", 0) ? 5 : 8, j.i("lod", 0) ? 3 : 5).pop();
    }
    in.solid = false; in.box = {{-s * 0.5f, 0, -s * 0.5f}, {s * 0.5f, s * 0.6f, s * 0.5f}}; in.albedo = leaf;
}
void grass(Mesher& m, const Json& j, PropInfo& in) {
    f32 s = j.f("size", 0.45f);
    Rng r((u32)j.i("seed", 1));
    Rgb8 a = C(j, "color", 0x6f8a3c), b = C(j, "tip", 0xa8b25a);
    int n = j.i("blades", 9);
    for (int i = 0; i < n; i++) {
        f32 ang = r.f() * TAU, rr = r.f() * s * 0.5f, hh = s * r.range(0.6f, 1.2f), w = s * 0.07f;
        Vec3 base(mcos(ang) * rr, 0, msin(ang) * rr), lean(r.range(-0.3f, 0.3f), 1, r.range(-0.3f, 0.3f));
        Vec3 side = norm(cross(lean, Vec3(mcos(ang * 3), 0, msin(ang * 3)))) * w, tip = base + norm(lean) * hh;
        Vec3 nn = norm(cross(side, tip - base));
        m.mat(K_GRASS, 0.8f, 0, 0);
        u32 v0 = m.v(base - side, nn, 0.5f, a), v1 = m.v(base + side, nn, 0.5f, a);
        m.mat(K_GRASS, 0.8f, 0, 1);
        u32 v2 = m.v(tip, nn, 1, b);
        m.tri(v0, v1, v2);
    }
    m.out.twoSided = true;
    in.solid = false; in.albedo = a; in.box = {{-s * 0.5f, 0, -s * 0.5f}, {s * 0.5f, s, s * 0.5f}};
}
void crate(Mesher& m, const Json& j, PropInfo& in) {
    f32 s = j.f("size", 1.0f);
    bool metal = j.str("material", "wood") == "metal";
    m.col(C(j, "color", metal ? 0x5d6b62 : 0x8a6a42)).mat(metal ? K_STEEL : K_WOOD, metal ? 0.55f : 0.8f, metal ? 0.7f : 0);
    m.push().move(0, s * 0.5f, 0).box(s * 0.94f, s * 0.94f, s * 0.94f, s * 0.02f).pop();
    m.col(C(j, "trim", metal ? 0x3c4640 : 0x6b4f30)).mat(metal ? K_RUST : K_WOOD, 0.7f, metal ? 0.8f : 0);
    for (int a = 0; a < 3; a++) for (int u = -1; u <= 1; u += 2) for (int v = -1; v <= 1; v += 2) {
        Vec3 c(0, s * 0.5f, 0), sz(s * 0.07f, s * 0.07f, s * 0.07f);
        int b1 = (a + 1) % 3, b2 = (a + 2) % 3;
        c[b1] += u * s * 0.465f; c[b2] += v * s * 0.465f; sz[a] = s;
        m.push().move(c).box(sz.x, sz.y, sz.z, s * 0.012f).pop();
    }
    in.box = {{-s * 0.5f, 0, -s * 0.5f}, {s * 0.5f, s, s * 0.5f}}; in.albedo = m.c;
}
void barrel(Mesher& m, const Json& j, PropInfo& in) {
    f32 r = j.f("radius", 0.32f), h = j.f("height", 0.9f);
    bool metal = j.str("material", "wood") == "metal";
    m.col(C(j, "color", metal ? 0x3f5f7a : 0x7a5633)).mat(metal ? K_STEEL : K_WOOD, 0.6f, metal ? 0.8f : 0);
    m.lathe({{0, 0}, {r * 0.86f, 0}, {r, h * 0.3f}, {r, h * 0.7f}, {r * 0.86f, h}, {r * 0.8f, h}, {r * 0.8f, h - 0.03f}, {0, h - 0.03f}}, {18});
    m.col(C(j, "trim", 0x34373b)).mat(K_STEEL, 0.5f, 1);
    for (f32 y : {h * 0.2f, h * 0.8f}) m.push().move(0, y, 0).torus(r * 0.965f, 0.014f, 18, 5).pop();
    in.box = {{-r, 0, -r}, {r, h, r}}; in.albedo = m.c;
}
void tent(Mesher& m, const Json& j, PropInfo& in) {
    f32 r = j.f("radius", 2.2f), h = j.f("height", 2.8f);
    m.col(C(j, "color", 0xc9b891)).mat(K_CLOTH, 0.9f);
    m.lathe({{r, 0}, {r * 0.96f, h * 0.42f}, {r * 0.1f, h}, {0, h}}, {12, 70, 0, TAU, [](f32, f32 t) { return 1 + 0.03f * msin(t * 12 * TAU); }});
    m.col(C(j, "trim", 0x8c2f25)).mat(K_CLOTH, 0.85f);
    m.push().move(0, h * 0.42f, 0).torus(r * 0.965f, 0.035f, 24, 5).pop();
    m.col(hexrgb(0x5a3a22)).mat(K_WOOD, 0.7f);
    m.push().move(0, h - 0.05f, 0).cyl(0.035f, 0.5f, 8).pop();
    in.box = {{-r * 0.9f, 0, -r * 0.9f}, {r * 0.9f, h * 0.6f, r * 0.9f}}; in.albedo = hexrgb(0xc9b891);
}
void banner(Mesher& m, const Json& j, PropInfo& in) {
    f32 h = j.f("height", 4.2f);
    m.col(hexrgb(0x4a3423)).mat(K_WOOD, 0.7f);
    m.cyl(0.04f, h, 8);
    m.col(C(j, "color", 0xa3261d)).mat(K_SILK, 0.7f, 0, 0);
    m.surf([&](f32 u, f32 v) { return Vec3(0.05f + u * 1.0f, h - 0.15f - v * 1.7f, 0.06f * msin(u * 5 + v * 3) * u); }, 6, 8);
    for (auto& x : m.out.v) if (x.kind == K_SILK) { x.kind = K_LEAF; x.param = (u8)(msat((x.p.x - 0.05f) * 0.9f) * 255); x.rough = 190; }
    m.out.twoSided = true;
    in.box = {{-0.06f, 0, -0.06f}, {0.06f, h, 0.06f}}; in.albedo = C(j, "color", 0xa3261d);
}
void torch(Mesher& m, const Json& j, PropInfo& in) {
    f32 h = j.f("height", 1.6f);
    m.col(hexrgb(0x3a3d42)).mat(K_RUST, 0.6f, 1);
    m.lathe({{0, 0}, {0.16f, 0}, {0.05f, 0.08f}, {0.03f, h * 0.8f}, {0.16f, h - 0.1f}, {0.19f, h}, {0.14f, h}, {0.12f, h - 0.06f}, {0, h - 0.06f}}, {10});
    m.glow((u32)0, j.f("power", 7));
    m.c = C(j, "light", 0xff8a3c);
    m.push().move(0, h + 0.07f, 0).ball(0.1f, 0.14f, 0.1f, 8, 6).pop();
    in.box = {{-0.15f, 0, -0.15f}, {0.15f, h, 0.15f}}; in.albedo = hexrgb(0x3a3d42); in.emissive = 3;
}
void fence(Mesher& m, const Json& j, PropInfo& in) {
    f32 L = j.f("length", 3.0f), h = j.f("height", 1.1f);
    m.col(C(j, "color", 0x6b5236)).mat(K_WOOD, 0.85f);
    for (f32 x = -L * 0.5f + 0.1f; x <= L * 0.5f; x += (L - 0.2f) / 2) m.push().move(x, 0, 0).cyl(0.06f, h, 7, 0.01f, 0.045f).pop();
    for (f32 y : {h * 0.45f, h * 0.82f}) m.push().move(0, y, 0).rz(0.02f).box(L, 0.08f, 0.03f, 0.008f).pop();
    in.box = {{-L * 0.5f, 0, -0.08f}, {L * 0.5f, h, 0.08f}}; in.albedo = m.c;
}
void wallBlock(Mesher& m, const Json& j, PropInfo& in) {
    f32 L = j.f("length", 4.0f), h = j.f("height", 3.0f), t = j.f("thick", 0.6f);
    u8 kind = (u8)mmax(kindByName(j.str("material", "stone").c_str()), 0);
    m.col(C(j, "color", 0x8b8478)).mat(kind, 0.85f, 0, j.f("tile", 0.5f));
    m.slab({-L * 0.5f, 0, -t * 0.5f}, {L * 0.5f, h, t * 0.5f}, 0.03f);
    if (j.boolean("crenel", false)) for (f32 x = -L * 0.5f + 0.4f; x < L * 0.5f; x += 0.9f) m.slab({x - 0.25f, h, -t * 0.5f}, {x + 0.25f, h + 0.5f, -t * 0.5f + 0.25f}, 0.02f);
    in.box = {{-L * 0.5f, 0, -t * 0.5f}, {L * 0.5f, h, t * 0.5f}}; in.albedo = m.c;
}
void pillar(Mesher& m, const Json& j, PropInfo& in) {
    f32 r = j.f("radius", 0.35f), h = j.f("height", 4.0f);
    u8 kind = (u8)mmax(kindByName(j.str("material", "stone").c_str()), 0);
    m.col(C(j, "color", 0xa39c8e)).mat(kind, 0.8f);
    m.lathe({{0, 0}, {r * 1.3f, 0}, {r * 1.3f, 0.15f}, {r, 0.25f}, {r * 0.92f, h - 0.3f}, {r * 1.25f, h - 0.15f}, {r * 1.25f, h}, {0, h}}, {j.i("sides", 12), 40});
    in.box = {{-r, 0, -r}, {r, h, r}}; in.albedo = m.c;
}
void lamp(Mesher& m, const Json& j, PropInfo& in) {
    std::string style = j.str("style", "post");
    Rgb8 lc = C(j, "light", 0xfff1d0);
    if (style == "ceiling") {
        f32 L = j.f("length", 1.2f);
        m.col(hexrgb(0x55595e)).mat(K_STEEL, 0.5f, 0.9f);
        m.push().move(0, -0.04f, 0).box(L + 0.08f, 0.06f, 0.22f, 0.01f).pop();
        m.glow((u32)0, j.f("power", 8)); m.c = lc;
        m.push().move(0, -0.08f, 0).box(L, 0.03f, 0.14f, 0.008f).pop();
        in.box = {{-L * 0.5f, -0.1f, -0.1f}, {L * 0.5f, 0, 0.1f}}; in.solid = false;
    } else {
        f32 h = j.f("height", 3.2f);
        m.col(hexrgb(0x2f3236)).mat(K_STEEL, 0.5f, 1);
        m.lathe({{0, 0}, {0.14f, 0}, {0.06f, 0.2f}, {0.04f, h - 0.3f}, {0.07f, h - 0.25f}, {0, h - 0.25f}}, {8});
        m.push().move(0, h, 0).cone(0.2f, 0.12f, 8).pop();
        m.glow((u32)0, j.f("power", 8)); m.c = lc;
        m.push().move(0, h - 0.12f, 0).ball(0.1f, 0.12f, 0.1f, 8, 6).pop();
        in.box = {{-0.1f, 0, -0.1f}, {0.1f, h, 0.1f}};
    }
    in.albedo = hexrgb(0x55595e); in.emissive = 4;
}
void machine(Mesher& m, const Json& j, PropInfo& in) {
    f32 w = j.f("width", 1.2f), h = j.f("height", 1.8f), d = j.f("depth", 0.7f);
    Rng r((u32)j.i("seed", 1));
    m.col(C(j, "color", 0x59636b)).mat(K_STEEL, 0.55f, 0.7f);
    m.slab({-w * 0.5f, 0, -d * 0.5f}, {w * 0.5f, h, d * 0.5f}, 0.03f);
    m.col(hexrgb(0x30363b)).mat(K_STEEL, 0.4f, 0.9f);
    m.slab({-w * 0.42f, h * 0.45f, -d * 0.5f - 0.02f}, {w * 0.42f, h * 0.9f, -d * 0.5f}, 0.01f);
    for (int i = 0; i < 5; i++) {
        m.glow((u32)0, r.range(3, 7)); m.c = r.chance(0.5f) ? C(j, "light", 0x38e0a0) : hexrgb(0xff5a3a);
        m.slab({-w * 0.36f + i * w * 0.16f, h * 0.55f, -d * 0.5f - 0.03f}, {-w * 0.36f + i * w * 0.16f + 0.05f, h * 0.55f + 0.035f + r.f() * 0.2f, -d * 0.5f - 0.02f});
    }
    in.box = {{-w * 0.5f, 0, -d * 0.5f}, {w * 0.5f, h, d * 0.5f}}; in.albedo = hexrgb(0x59636b); in.emissive = 0.5f;
}
void pipe(Mesher& m, const Json& j, PropInfo& in) {
    f32 L = j.f("length", 4.0f), r = j.f("radius", 0.12f);
    m.col(C(j, "color", 0x8a6f52)).mat(K_RUST, 0.5f, 1);
    m.push().move(-L * 0.5f, 0, 0).rz(-PI / 2).cyl(r, L, 12, 0).pop();
    for (f32 x = -L * 0.5f + 0.3f; x < L * 0.5f; x += 1.2f) m.push().move(x, 0, 0).rz(-PI / 2).cyl(r * 1.3f, 0.07f, 12, 0.01f).pop();
    in.solid = false; in.box = {{-L * 0.5f, -r, -r}, {L * 0.5f, r, r}}; in.albedo = m.c;
}
void door(Mesher& m, const Json& j, PropInfo& in) {
    f32 w = j.f("width", 1.4f), h = j.f("height", 2.3f);
    m.col(C(j, "color", 0x6f7a82)).mat(K_STEEL, 0.5f, 0.8f);
    m.slab({-w * 0.5f, 0, -0.05f}, {w * 0.5f, h, 0.05f}, 0.02f);
    m.col(hexrgb(0x3a4046)).mat(K_STEEL, 0.4f, 1);
    m.slab({-w * 0.5f + 0.12f, h * 0.55f, -0.065f}, {w * 0.5f - 0.12f, h - 0.15f, 0.065f}, 0.01f);
    m.glow(0xff3b30, 5);
    m.slab({w * 0.5f - 0.1f, h * 0.45f, -0.07f}, {w * 0.5f - 0.05f, h * 0.5f, 0.07f});
    in.box = {{-w * 0.5f, 0, -0.06f}, {w * 0.5f, h, 0.06f}}; in.albedo = hexrgb(0x6f7a82);
}
void tower(Mesher& m, const Json& j, PropInfo& in) {
    f32 h = j.f("height", 7.0f), w = j.f("width", 2.6f);
    m.col(C(j, "color", 0x6b5236)).mat(K_WOOD, 0.85f);
    for (int sx = -1; sx <= 1; sx += 2) for (int sz = -1; sz <= 1; sz += 2) m.tube({{sx * w * 0.62f, 0, sz * w * 0.62f}, {sx * w * 0.45f, h, sz * w * 0.45f}}, 0.1f, {7, 0, 1});
    m.slab({-w * 0.6f, h, -w * 0.6f}, {w * 0.6f, h + 0.14f, w * 0.6f}, 0.02f);
    for (int s = 0; s < 4; s++) m.push().ry(s * PI / 2).slab({-w * 0.6f, h + 0.14f, w * 0.55f}, {w * 0.6f, h + 1.0f, w * 0.6f}, 0.01f).pop();
    m.col(C(j, "roof", 0x7a2f25)).mat(K_CLOTH, 0.9f);
    m.push().move(0, h + 2.2f, 0).ry(PI / 4).lathe({{w * 1.0f, 0}, {w * 0.5f, 0.6f}, {0, 1.2f}}, {4, 20}).pop();
    for (int sx = -1; sx <= 1; sx += 2) for (int sz = -1; sz <= 1; sz += 2) { m.col(hexrgb(0x6b5236)).mat(K_WOOD, 0.85f); m.push().move(sx * w * 0.55f, h + 0.14f, sz * w * 0.55f).cyl(0.06f, 2.1f, 6).pop(); }
    in.box = {{-w * 0.6f, 0, -w * 0.6f}, {w * 0.6f, h + 1, w * 0.6f}}; in.albedo = hexrgb(0x6b5236);
}
}  // namespace

const char* propTypes() {
    return "spear,sword,greatsword,katana,dagger,bow,shield,axe,staff,rifle,pistol,smg,shotgun,arrow,"
           "rock,tree,pine,bush,grass,crate,barrel,tent,banner,torch,fence,wall,pillar,lamp,machine,pipe,door,tower";
}

bool buildProp(const Json& j, Mesh& out, PropInfo* info, std::string* err) {
    Mesher m;
    PropInfo in;
    std::string t = j.str("type", "");
    if (t == "spear") spear(m, j, in);
    else if (t == "sword") sword(m, j, in, 0.92f, 0.055f, false);
    else if (t == "greatsword") sword(m, j, in, 1.55f, 0.13f, true);
    else if (t == "katana") { Json k = j; if (!j.has("curve")) k.set("curve", Json(0.035)); if (!j.has("guard")) k.set("guard", Json("round")); sword(m, k, in, 0.95f, 0.034f, true); }
    else if (t == "dagger") dagger(m, j, in);
    else if (t == "bow") bow(m, j, in);
    else if (t == "shield") shield(m, j, in);
    else if (t == "axe") axe(m, j, in);
    else if (t == "staff") staff(m, j, in);
    else if (t == "rifle" || t == "pistol" || t == "smg" || t == "shotgun") gun(m, j, in, t);
    else if (t == "arrow") {
        m.col(hexrgb(0x6e5a3a)).mat(K_WOOD, 0.6f);
        m.push().rx(-PI / 2).cyl(0.007f, 0.75f, 6, 0).pop();
        m.col(hexrgb(0xc9d1da)).mat(K_STEEL, 0.3f, 1);
        m.push().move(0, 0, -0.75f).rx(-PI / 2).cone(0.016f, 0.06f, 6).pop();
        m.col(C(j, "feather", 0xe8e2d0)).mat(K_SILK, 0.8f);
        for (int i = 0; i < 3; i++) m.push().rz(i * TAU / 3).move(0, 0.014f, -0.06f).box(0.002f, 0.024f, 0.1f, 0).pop();
        in.reach = 0.8f;
    }
    else if (t == "rock") rock(m, j, in);
    else if (t == "tree") tree(m, j, in, false);
    else if (t == "pine") tree(m, j, in, true);
    else if (t == "bush") bush(m, j, in);
    else if (t == "grass") grass(m, j, in);
    else if (t == "crate") crate(m, j, in);
    else if (t == "barrel") barrel(m, j, in);
    else if (t == "tent") tent(m, j, in);
    else if (t == "banner") banner(m, j, in);
    else if (t == "torch") torch(m, j, in);
    else if (t == "fence") fence(m, j, in);
    else if (t == "wall") wallBlock(m, j, in);
    else if (t == "pillar") pillar(m, j, in);
    else if (t == "lamp") lamp(m, j, in);
    else if (t == "machine") machine(m, j, in);
    else if (t == "pipe") pipe(m, j, in);
    else if (t == "door") door(m, j, in);
    else if (t == "tower") tower(m, j, in);
    else {
        if (err) *err = "沒有「" + t + "」這種道具。可用的：" + propTypes();
        return false;
    }
    if (!in.box.valid()) in.box = m.out.bounds();
    f32 sc = j.f("scale", 1.0f);
    if (sc != 1.0f) { for (auto& v : m.out.v) v.p = v.p * sc; in.reach *= sc; in.box.lo = in.box.lo * sc; in.box.hi = in.box.hi * sc; in.muzzle = in.muzzle * sc; in.offhand *= sc; }
    out = std::move(m.out);
    if (info) *info = in;
    return true;
}

}  // namespace mo
