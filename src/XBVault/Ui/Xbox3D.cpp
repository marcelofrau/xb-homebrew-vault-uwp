#include "pch.h"
#include "Ui/Xbox3D.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace xbv::ui {

namespace {

struct V3 {
    float x, y, z;
};
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 Cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V3 Normalize(V3 a) {
    const float l = std::sqrt(Dot(a, a));
    return l > 1e-6f ? a * (1.0f / l) : a;
}

enum class Mat {
    Body,        // matte obsidian-graphite tower
    Chamfer,     // slightly lighter beveled corners catching specular highlights
    Stand,       // dark rubberized circular stand
    TopDish,     // recessed concave crown
    VentHole,    // deep dark vent aperture
    VentGlow,    // iconic Xbox Series X inner green glow
    PowerLed,    // glowing white Xbox jewel button
    Slot,        // recessed disc slot / USB / ports
    RearGrille,  // rear lower vent grille
};

struct Face {
    std::array<V3, 4> p;
    V3 n;
    Mat mat;
    int layer = 0;  // 0 = main body/stand, 1 = surface detail overlays (always sorted cleanly over parent face)
};

void PushQuad(std::vector<Face>& out, std::array<V3, 4> p, V3 outwardHint, Mat mat, int layer = 0) {
    V3 n = Normalize(Cross(p[1] - p[0], p[3] - p[0]));
    if (Dot(n, outwardHint) < 0.0f) {
        n = n * -1.0f;
        std::swap(p[1], p[3]);
    }
    out.push_back({p, n, mat, layer});
}

void PushPolygonDisc(std::vector<Face>& out, V3 center, V3 axisU, V3 axisV, V3 normal, float r, int segs, Mat mat,
                     int layer) {
    for (int i = 0; i < segs; ++i) {
        const float a0 = static_cast<float>(i) * (6.2831853f / segs);
        const float a1 = static_cast<float>(i + 1) * (6.2831853f / segs);
        const V3 p0 = center + axisU * (std::cos(a0) * r) + axisV * (std::sin(a0) * r);
        const V3 p1 = center + axisU * (std::cos(a1) * r) + axisV * (std::sin(a1) * r);
        const V3 mid = center + (p0 - center) * 0.5f;
        PushQuad(out, {center, mid, p1, p0}, normal, mat, layer);
    }
}

const std::vector<Face>& SeriesXMesh() {
    static const std::vector<Face> mesh = [] {
        std::vector<Face> f;
        // Authentic Xbox Series X proportions (1 : 1 : 2 tower) with subtle vertical chamfers.
        constexpr float W = 0.54f;   // half-width X
        constexpr float D = 0.54f;   // half-depth Z
        constexpr float H = 1.08f;   // half-height Y
        constexpr float C = 0.048f;  // corner chamfer

        // 8-point chamfered octagon perimeter in XZ (CCW from top view).
        const std::array<std::pair<float, float>, 8> ring = {{
            {-W + C, -D}, {W - C, -D}, {W, -D + C}, {W, D - C},
            {W - C, D}, {-W + C, D}, {-W, D - C}, {-W, -D + C},
        }};

        // 1) Tower side walls + beveled corner chamfers (subdivided into 4 vertical bands for smooth shading).
        constexpr int kYSegs = 4;
        for (int i = 0; i < 8; ++i) {
            const auto [x0, z0] = ring[i];
            const auto [x1, z1] = ring[(i + 1) % 8];
            const bool isChamfer = (i % 2) == 1;
            const V3 midOut = Normalize({(x0 + x1) * 0.5f, 0.0f, (z0 + z1) * 0.5f});
            for (int sy = 0; sy < kYSegs; ++sy) {
                const float ya = -H + (2.0f * H) * static_cast<float>(sy) / kYSegs;
                const float yb = -H + (2.0f * H) * static_cast<float>(sy + 1) / kYSegs;
                PushQuad(f, {V3{x0, ya, z0}, V3{x1, ya, z1}, V3{x1, yb, z1}, V3{x0, yb, z0}}, midOut,
                         isChamfer ? Mat::Chamfer : Mat::Body, 0);
            }
        }

        // 2) Bottom cap + circular matte pedestal stand.
        const V3 down{0, -1, 0};
        for (int i = 0; i < 8; ++i) {
            const auto [x0, z0] = ring[i];
            const auto [x1, z1] = ring[(i + 1) % 8];
            PushQuad(f, {V3{0, -H, 0}, V3{x0, -H, z0}, V3{x1, -H, z1}, V3{0, -H, 0}}, down, Mat::Stand, 0);
        }
        constexpr int kStandSegs = 16;
        constexpr float kStandR = 0.44f;
        constexpr float kStandH = 0.065f;
        for (int i = 0; i < kStandSegs; ++i) {
            const float a0 = static_cast<float>(i) * (6.2831853f / kStandSegs);
            const float a1 = static_cast<float>(i + 1) * (6.2831853f / kStandSegs);
            const float c0 = std::cos(a0) * kStandR, s0 = std::sin(a0) * kStandR;
            const float c1 = std::cos(a1) * kStandR, s1 = std::sin(a1) * kStandR;
            const V3 out = Normalize({(c0 + c1) * 0.5f, 0.0f, (s0 + s1) * 0.5f});
            PushQuad(f, {V3{c0, -H - kStandH, s0}, V3{c1, -H - kStandH, s1}, V3{c1, -H, s1}, V3{c0, -H, s0}}, out,
                     Mat::Stand, 0);
            PushQuad(f, {V3{0, -H - kStandH, 0}, V3{c1, -H - kStandH, s1}, V3{c0, -H - kStandH, s0}, V3{0, -H - kStandH, 0}},
                     down, Mat::Stand, 0);
        }

        // 3) Concave recessed top crown + iconic glowing Xbox green circular vent array!
        constexpr float kRim = 0.80f;
        constexpr float kDishY = H - 0.055f;
        const V3 up{0, 1, 0};
        for (int i = 0; i < 8; ++i) {
            const auto [x0, z0] = ring[i];
            const auto [x1, z1] = ring[(i + 1) % 8];
            const V3 o0{x0, H, z0}, o1{x1, H, z1};
            const V3 i0{x0 * kRim, kDishY, z0 * kRim}, i1{x1 * kRim, kDishY, z1 * kRim};
            PushQuad(f, {o0, o1, i1, i0}, up, Mat::TopDish, 0);
            // Center floor of the dish
            PushQuad(f, {V3{0, kDishY - 0.015f, 0}, i0, i1, V3{0, kDishY - 0.015f, 0}}, up, Mat::TopDish, 0);
        }

        // Vent holes: concentric rings of low-poly green-glowing circular vents on the concave top.
        const V3 ux{1, 0, 0}, uz{0, 0, 1};
        auto addVent = [&](float vx, float vz, float r, bool glowing) {
            const float dist2 = vx * vx + vz * vz;
            const float vy = kDishY - 0.014f + dist2 * 0.045f;
            PushPolygonDisc(f, {vx, vy + 0.002f, vz}, ux, uz, up, r, 6, Mat::VentHole, 1);
            if (glowing) {
                PushPolygonDisc(f, {vx, vy + 0.004f, vz}, ux, uz, up, r * 0.66f, 6, Mat::VentGlow, 2);
            }
        };
        addVent(0.0f, 0.0f, 0.048f, true);
        for (int i = 0; i < 6; ++i) {
            const float a = static_cast<float>(i) * (6.2831853f / 6.0f);
            addVent(std::cos(a) * 0.135f, std::sin(a) * 0.135f, 0.046f, true);
        }
        for (int i = 0; i < 12; ++i) {
            const float a = static_cast<float>(i) * (6.2831853f / 12.0f) + 0.26f;
            addVent(std::cos(a) * 0.265f, std::sin(a) * 0.265f, 0.044f, true);
        }
        for (int i = 0; i < 16; ++i) {
            const float a = static_cast<float>(i) * (6.2831853f / 16.0f);
            addVent(std::cos(a) * 0.375f, std::sin(a) * 0.375f, 0.036f, false);
        }

        // 4) Front face details (z = -D): glowing Xbox power button, Blu-ray disc slot, USB-A & pairing button.
        const V3 frontN{0, 0, -1};
        const float fz = -D - 0.003f;
        // Glowing white Xbox power jewel (top-left of front face)
        PushPolygonDisc(f, {-0.33f, 0.78f, fz}, {1, 0, 0}, {0, 1, 0}, frontN, 0.068f, 10, Mat::PowerLed, 1);
        // Vertical Blu-ray disc slot (bottom-left)
        PushQuad(f, {V3{-0.405f, -0.82f, fz}, V3{-0.372f, -0.82f, fz}, V3{-0.372f, -0.18f, fz}, V3{-0.405f, -0.18f, fz}},
                 frontN, Mat::Slot, 1);
        // Tiny eject button above disc slot
        PushPolygonDisc(f, {-0.388f, -0.10f, fz}, {1, 0, 0}, {0, 1, 0}, frontN, 0.017f, 6, Mat::Chamfer, 1);
        // Front USB-A port & pairing button (bottom-right)
        PushQuad(f, {V3{0.34f, -0.82f, fz}, V3{0.385f, -0.82f, fz}, V3{0.385f, -0.68f, fz}, V3{0.34f, -0.68f, fz}},
                 frontN, Mat::Slot, 1);
        PushPolygonDisc(f, {0.362f, -0.61f, fz}, {1, 0, 0}, {0, 1, 0}, frontN, 0.018f, 6, Mat::Chamfer, 1);

        // 5) Rear face details (z = +D): I/O recess & lower ventilation slots.
        const V3 backN{0, 0, 1};
        const float bz = D + 0.003f;
        // Rear port column (power, HDMI, storage expansion, Ethernet, USB)
        PushQuad(f, {V3{0.18f, -0.88f, bz}, V3{0.40f, -0.88f, bz}, V3{0.40f, -0.22f, bz}, V3{0.18f, -0.22f, bz}}, backN,
                 Mat::Slot, 1);
        // Lower rear vent grille
        for (int row = 0; row < 4; ++row) {
            const float y = -0.84f + static_cast<float>(row) * 0.085f;
            PushQuad(f, {V3{-0.38f, y, bz}, V3{0.06f, y, bz}, V3{0.06f, y + 0.042f, bz}, V3{-0.38f, y + 0.042f, bz}},
                     backN, Mat::RearGrille, 1);
        }

        return f;
    }();
    return mesh;
}

ImU32 ShadeFace(Mat mat, V3 normal, V3 viewDir, ImU32 accentGlow) {
    const V3 keyLight = Normalize({-0.55f, 0.72f, -0.85f});
    const V3 rimLight = Normalize({0.68f, 0.25f, 0.65f});
    const float ndl = (std::max)(0.0f, Dot(normal, keyLight));
    const float rim = (std::max)(0.0f, Dot(normal, rimLight));
    const float fresnel = std::pow(1.0f - (std::max)(0.0f, Dot(normal, viewDir)), 2.2f);

    const float ar = static_cast<float>((accentGlow >> IM_COL32_R_SHIFT) & 0xFF) / 255.0f;
    const float ag = static_cast<float>((accentGlow >> IM_COL32_G_SHIFT) & 0xFF) / 255.0f;
    const float ab = static_cast<float>((accentGlow >> IM_COL32_B_SHIFT) & 0xFF) / 255.0f;

    float r = 0, g = 0, b = 0;
    switch (mat) {
        case Mat::Body: {
            const float k = 0.13f + 0.24f * ndl + 0.06f * fresnel;
            r = k * 0.90f + rim * 0.07f * ar;
            g = k * 0.96f + rim * 0.09f * ag;
            b = k * 1.02f + rim * 0.09f * ab;
            break;
        }
        case Mat::Chamfer: {
            const float k = 0.19f + 0.34f * ndl + 0.10f * fresnel;
            r = k * 0.92f + rim * 0.12f * ar;
            g = k * 1.00f + rim * 0.15f * ag;
            b = k * 1.06f + rim * 0.14f * ab;
            break;
        }
        case Mat::Stand: {
            const float k = 0.08f + 0.14f * ndl;
            r = k * 0.92f;
            g = k * 0.96f;
            b = k * 1.00f;
            break;
        }
        case Mat::TopDish: {
            const float k = 0.10f + 0.18f * ndl;
            r = k * 0.85f + 0.03f;
            g = k * 1.02f + 0.07f;
            b = k * 0.92f + 0.03f;
            break;
        }
        case Mat::VentHole:
            r = 0.03f;
            g = 0.06f;
            b = 0.04f;
            break;
        case Mat::VentGlow: {
            const float pulse = 0.82f + 0.18f * ndl;
            r = 0.38f * pulse;
            g = 0.94f * pulse;
            b = 0.24f * pulse;
            break;
        }
        case Mat::PowerLed:
            r = 0.96f;
            g = 1.00f;
            b = 0.95f;
            break;
        case Mat::Slot:
            r = 0.04f;
            g = 0.05f;
            b = 0.06f;
            break;
        case Mat::RearGrille:
            r = 0.06f + 0.05f * ndl;
            g = 0.07f + 0.05f * ndl;
            b = 0.08f + 0.05f * ndl;
            break;
    }
    auto toByte = [](float v) { return static_cast<int>((std::clamp)(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return IM_COL32(toByte(r), toByte(g), toByte(b), 255);
}

}  // namespace

void DrawXboxSeriesX3D(ImDrawList* dl, ImVec2 center, float size, double time, ImU32 accentGlow) {
    // Gentle continuous showcase turntable starting angled toward the iconic front
    // face (glowing white Xbox jewel + disc slot) with forward pitch showing the
    // concave glowing green top vent grid.
    const float yaw = static_cast<float>(time * 0.55) + 4.35f;
    const float pitch = 0.34f + 0.04f * std::sin(static_cast<float>(time) * 0.85f);
    const float bobY = std::sin(static_cast<float>(time) * 1.4f) * (size * 0.018f);

    // Subtle floating floor shadow & emerald/teal ambient glow beneath the console.
    const ImVec2 floorC(center.x, center.y + size * 0.44f);
    for (int i = 0; i < 6; ++i) {
        const float frac = static_cast<float>(i + 1) / 6.0f;
        const int al = static_cast<int>(26.0f * (1.0f - frac) * (1.0f - frac) + 3.0f);
        const ImU32 glowCol = (accentGlow & ~IM_COL32_A_MASK) | (static_cast<ImU32>(al) << IM_COL32_A_SHIFT);
        dl->AddEllipseFilled(floorC, ImVec2(size * 0.36f * frac, size * 0.11f * frac), glowCol, 0.0f, 36);
    }
    dl->AddEllipseFilled(floorC, ImVec2(size * 0.24f, size * 0.072f), IM_COL32(0, 0, 0, 120), 0.0f, 36);

    const float cy = std::cos(yaw), sy = std::sin(yaw);
    const float cp = std::cos(pitch), sp = std::sin(pitch);
    auto toView = [&](V3 v) -> V3 {
        const float x = v.x * cy - v.z * sy;
        const float z = v.x * sy + v.z * cy;
        return {x, v.y * cp + z * sp, z * cp - v.y * sp};
    };

    constexpr float kCamDist = 5.4f;
    const float scale = size * 0.38f;
    const ImVec2 drawCenter(center.x, center.y + bobY);

    struct Projected {
        ImVec2 p[4];
        float depth;
        ImU32 col;
        int layer;
        Mat mat;
    };

    std::vector<Projected> vis;
    const auto& mesh = SeriesXMesh();
    vis.reserve(mesh.size());

    ImVec2 powerLedScreen{};
    bool powerLedVisible = false;

    for (const Face& face : mesh) {
        V3 vp[4];
        V3 fc{0, 0, 0};
        for (int i = 0; i < 4; ++i) {
            vp[i] = toView(face.p[i]);
            fc = fc + vp[i] * 0.25f;
        }
        const V3 vn = toView(face.n);
        const V3 toCam = V3{0, 0, -kCamDist} - fc;
        if (Dot(vn, toCam) <= 0.0f) continue;

        Projected pr;
        for (int i = 0; i < 4; ++i) {
            const float persp = kCamDist / (kCamDist + vp[i].z);
            pr.p[i] = ImVec2(drawCenter.x + vp[i].x * scale * persp, drawCenter.y - vp[i].y * scale * persp);
        }
        pr.depth = Dot(toCam, toCam);
        pr.col = ShadeFace(face.mat, vn, Normalize(toCam), accentGlow);
        pr.layer = face.layer;
        pr.mat = face.mat;
        if (face.mat == Mat::PowerLed) {
            powerLedScreen = ImVec2((pr.p[0].x + pr.p[2].x) * 0.5f, (pr.p[0].y + pr.p[2].y) * 0.5f);
            powerLedVisible = true;
        }
        vis.push_back(pr);
    }

    std::sort(vis.begin(), vis.end(), [](const Projected& a, const Projected& b) {
        if (a.layer != b.layer) return a.layer < b.layer;
        return a.depth > b.depth;
    });

    // Subtle green halo radiating from the top vents.
    const V3 topC = toView({0.0f, 1.06f, 0.0f});
    const float topPersp = kCamDist / (kCamDist + topC.z);
    const ImVec2 topScreen(drawCenter.x + topC.x * scale * topPersp, drawCenter.y - topC.y * scale * topPersp);
    dl->AddCircleFilled(topScreen, size * 0.22f, IM_COL32(0x5A, 0xE6, 0x38, 18), 32);

    // Hard-edged quads via PrimQuadUV (no AA seam artifacts between adjacent facets).
    if (!vis.empty()) {
        const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
        dl->PrimReserve(static_cast<int>(vis.size()) * 6, static_cast<int>(vis.size()) * 4);
        for (const Projected& pr : vis) {
            const auto base = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
            dl->PrimWriteVtx(pr.p[0], uv, pr.col);
            dl->PrimWriteVtx(pr.p[1], uv, pr.col);
            dl->PrimWriteVtx(pr.p[2], uv, pr.col);
            dl->PrimWriteVtx(pr.p[3], uv, pr.col);
            dl->PrimWriteIdx(base);
            dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1));
            dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2));
            dl->PrimWriteIdx(base);
            dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2));
            dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 3));
        }
    }

    // Soft glowing bloom around the Xbox power jewel when facing the camera.
    if (powerLedVisible) {
        dl->AddCircleFilled(powerLedScreen, size * 0.048f, IM_COL32(255, 255, 255, 36), 20);
        dl->AddCircleFilled(powerLedScreen, size * 0.026f, IM_COL32(235, 255, 235, 80), 16);
    }
}

}  // namespace xbv::ui
