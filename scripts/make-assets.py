"""Generates the UWP tile, icon, splash screen, and social preview art for
XB Homebrew Vault (UWP).

All inputs live inside this repository:
  - src/XBVault/Assets/Brand/xbvault-logo.png  (high-res glowing orb emblem)
  - src/XBVault/Assets/Fonts/Oxanium-Bold.ttf
  - src/XBVault/Assets/Fonts/Barlow-SemiBold.ttf

Run via:
  python scripts/make-assets.py
or through scripts/make-assets.ps1 -Force.
"""
from __future__ import annotations

import math
from pathlib import Path
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parent.parent
ASSETS_DIR = ROOT / "src" / "XBVault" / "Assets"
BRAND_LOGO = ASSETS_DIR / "Brand" / "xbvault-logo.png"
FONTS_DIR = ASSETS_DIR / "Fonts"
SOCIAL_OUT = ROOT / "docs" / "images" / "social-preview.png"

FONT_DISPLAY = FONTS_DIR / "Oxanium-Bold.ttf"
FONT_SUB = FONTS_DIR / "Barlow-SemiBold.ttf"

# Exact splash background color declared in Package.appxmanifest.in
SPLASH_BG_HEX = "#162916"


def load_orb() -> Image.Image:
    """Loads the brand orb emblem trimmed cleanly to a centered square."""
    im = Image.open(BRAND_LOGO).convert("RGBA")
    bbox = im.getbbox()
    if bbox:
        crop = im.crop(bbox)
        side = max(crop.width, crop.height)
        sq = Image.new("RGBA", (side, side), (0, 0, 0, 0))
        sq.paste(crop, ((side - crop.width) // 2, (side - crop.height) // 2), crop)
        return sq
    return im


def make_vortex_bg(
    w: int,
    h: int,
    glow_pos: tuple[float, float] = (0.5, 0.5),
    glow_radius: float = 0.52,
    vortex_center: tuple[float, float] = (0.28, 0.42),
) -> Image.Image:
    """Renders the deep Xbox green gradient + perspective wireframe vortex grid
    inspired by the desktop xb-homebrew-vault splash background."""
    # Render at 2x for crisp anti-aliased grid lines, then downsample with Lanczos.
    ss = 2
    W, H = w * ss, h * ss

    # 1) Base vertical + subtle radial forest-green gradient.
    base = Image.new("RGBA", (W, H), (18, 36, 19, 255))
    px = base.load()
    gx = W * glow_pos[0]
    gy = H * glow_pos[1]
    gr = min(W, H) * glow_radius * 1.45
    inv_gr = 1.0 / max(gr, 1.0)
    cx_edge = W * 0.5
    cy_edge = H * 0.5
    inv_diag = 1.0 / math.hypot(cx_edge, cy_edge)

    # Compute at 1/4 res for speed and upscale smoothly (banding-free gradient).
    gw, gh = max(64, w // 2), max(64, h // 2)
    grad = Image.new("RGBA", (gw, gh))
    gpx = grad.load()
    for y in range(gh):
        ny = y / max(gh - 1, 1)
        # Rich dark forest green top -> subtle mossy lift near bottom (matches desktop splash-bg)
        r0 = 16 + ny * 22 + (max(0.0, ny - 0.65) ** 2) * 140
        g0 = 34 + ny * 38 + (max(0.0, ny - 0.65) ** 2) * 200
        b0 = 18 + ny * 20 + (max(0.0, ny - 0.65) ** 2) * 110
        for x in range(gw):
            nx = x / max(gw - 1, 1)
            # Luminous emerald aura behind the orb
            dx = (nx - glow_pos[0]) * (w / min(w, h))
            dy = (ny - glow_pos[1]) * (h / min(w, h))
            dist = math.hypot(dx, dy) / max(glow_radius, 0.1)
            halo = math.exp(-dist * dist * 1.4)
            # Gentle dark corner vignette
            vx = (nx - 0.5) * 1.75
            vy = (ny - 0.5) * 1.75
            vig = max(0.58, 1.0 - 0.34 * (vx * vx + vy * vy))

            r = int(min(255, max(0, (r0 + halo * 38) * vig)))
            g = int(min(255, max(0, (g0 + halo * 78) * vig)))
            b = int(min(255, max(0, (b0 + halo * 22) * vig)))
            gpx[x, y] = (r, g, b, 255)

    base = grad.resize((W, H), Image.Resampling.BICUBIC)

    # 2) Perspective curved wireframe vortex/tunnel (matches xb-homebrew-vault splash-bg.png).
    grid = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    draw = ImageDraw.Draw(grid)

    vcx = W * vortex_center[0]
    vcy = H * vortex_center[1]
    scale = max(W, H) * 0.92

    def project(t: float, theta: float) -> tuple[float, float]:
        # t in [0..1]: 0 = outer rim, 1 = deep into the funnel
        # Radius contracts smoothly while the tunnel axis curves down-left -> center
        r = scale * (0.09 + 0.96 * ((1.0 - t) ** 1.55))
        drift_x = W * 0.14 * (t ** 1.35)
        drift_y = H * 0.16 * (t ** 1.5)
        x = vcx + drift_x + math.cos(theta) * r * 1.18
        y = vcy + drift_y + math.sin(theta) * r * 0.88
        return (x, y)

    line_w = max(1, round(min(W, H) / 360))
    # Concentric depth rings
    ring_count = 16
    seg_count = 72
    for ri in range(ring_count):
        t = ri / (ring_count - 1)
        alpha = int(54 * (1.0 - 0.62 * t))
        col = (145, 212, 118, alpha)
        pts = [project(t, (si / seg_count) * math.tau) for si in range(seg_count + 1)]
        draw.line(pts, fill=col, width=line_w)

    # Radial ribs curving into the vortex
    rib_count = 28
    steps = 28
    for bi in range(rib_count):
        theta = (bi / rib_count) * math.tau
        pts = [project(si / (steps - 1), theta + 0.22 * (si / (steps - 1)) ** 1.4) for si in range(steps)]
        draw.line(pts, fill=(138, 206, 112, 42), width=line_w)

    # Softly fade the wireframe where it gets super dense inside the vortex throat
    base = Image.alpha_composite(base, grid)

    # 3) Subtle crisp bottom lime highlight strip (very faint, gives Xbox blade energy)
    sheen = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    sdraw = ImageDraw.Draw(sheen)
    for dy in range(max(4, H // 20)):
        frac = 1.0 - dy / max(4, H // 20)
        a = int(26 * (frac ** 2))
        sdraw.line([(0, H - 1 - dy), (W, H - 1 - dy)], fill=(140, 220, 60, a))
    base = Image.alpha_composite(base, sheen)

    return base.resize((w, h), Image.Resampling.LANCZOS)


def measure_tracked(text: str, font: ImageFont.FreeTypeFont, tracking: float) -> tuple[float, float]:
    """Returns (width, height) of tracked text."""
    if not text:
        return (0.0, 0.0)
    total_w = 0.0
    max_h = 0.0
    for i, ch in enumerate(text):
        bbox = font.getbbox(ch)
        cw = font.getlength(ch)
        total_w += cw
        if i < len(text) - 1:
            total_w += tracking
        max_h = max(max_h, bbox[3] - bbox[1])
    return (total_w, max_h)


def draw_tracked_gradient_text(
    canvas: Image.Image,
    pos: tuple[float, float],
    text: str,
    font: ImageFont.FreeTypeFont,
    tracking: float,
    color_top: tuple[int, int, int],
    color_bot: tuple[int, int, int],
    shadow_offset: tuple[float, float] = (0, 4),
    shadow_blur: float = 8.0,
    shadow_alpha: int = 165,
) -> tuple[float, float]:
    """Draws tracked text with a crisp vertical gradient and soft drop shadow."""
    W, H = canvas.size
    mask = Image.new("L", (W, H), 0)
    mdraw = ImageDraw.Draw(mask)

    x, y = pos
    min_y = H
    max_y = 0
    cur_x = x
    for i, ch in enumerate(text):
        mdraw.text((cur_x, y), ch, font=font, fill=255)
        b = font.getbbox(ch)
        min_y = min(min_y, int(y + b[1]))
        max_y = max(max_y, int(y + b[3]))
        cur_x += font.getlength(ch) + (tracking if i < len(text) - 1 else 0)

    # Soft shadow
    if shadow_alpha > 0:
        sh = Image.new("L", (W, H), 0)
        sh.paste(mask, (int(round(shadow_offset[0])), int(round(shadow_offset[1]))))
        if shadow_blur > 0:
            sh = sh.filter(ImageFilter.GaussianBlur(radius=shadow_blur))
        sh = sh.point(lambda p: int(p * (shadow_alpha / 255.0)))
        sh_layer = Image.new("RGBA", (W, H), (0, 0, 0, 255))
        sh_layer.putalpha(sh)
        canvas.alpha_composite(sh_layer)

    # Gradient fill clipped to glyph mask
    span = max(1, max_y - min_y)
    grad = Image.new("RGBA", (1, H), (*color_top, 255))
    gpx = grad.load()
    for py in range(H):
        t = min(1.0, max(0.0, (py - min_y) / span))
        r = int(color_top[0] + (color_bot[0] - color_top[0]) * t)
        g = int(color_top[1] + (color_bot[1] - color_top[1]) * t)
        b = int(color_top[2] + (color_bot[2] - color_top[2]) * t)
        gpx[0, py] = (r, g, b, 255)
    fill_layer = grad.resize((W, H), Image.Resampling.NEAREST)
    fill_layer.putalpha(mask)
    canvas.alpha_composite(fill_layer)

    return (cur_x - x, max(0, max_y - min_y))


def paste_orb_with_glow(
    canvas: Image.Image,
    orb: Image.Image,
    center: tuple[float, float],
    diameter: int,
    glow_alpha: int = 95,
    shadow: bool = True,
) -> None:
    """Places the glowing orb centered at `center` with subtle emerald rim aura & drop shadow."""
    W, H = canvas.size
    resized = orb.resize((diameter, diameter), Image.Resampling.LANCZOS)
    ox = int(round(center[0] - diameter / 2))
    oy = int(round(center[1] - diameter / 2))

    # Subtle lime-emerald glow halo behind the sphere
    if glow_alpha > 0:
        halo = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        hdraw = ImageDraw.Draw(halo)
        hr = diameter * 0.54
        hdraw.ellipse(
            [center[0] - hr, center[1] - hr, center[0] + hr, center[1] + hr],
            fill=(115, 220, 48, glow_alpha),
        )
        halo = halo.filter(ImageFilter.GaussianBlur(radius=diameter * 0.16))
        canvas.alpha_composite(halo)

    # Soft grounded drop shadow
    if shadow:
        alpha = resized.getchannel("A")
        sh = Image.new("L", (W, H), 0)
        sh.paste(alpha, (ox, oy + max(2, diameter // 28)))
        sh = sh.filter(ImageFilter.GaussianBlur(radius=max(2, diameter // 16)))
        sh = sh.point(lambda p: int(p * 0.52))
        sh_layer = Image.new("RGBA", (W, H), (0, 0, 0, 255))
        sh_layer.putalpha(sh)
        canvas.alpha_composite(sh_layer)

    canvas.alpha_composite(resized, (ox, oy))


def draw_uwp_badge_row(
    canvas: Image.Image,
    x: float,
    y: float,
    scale: float,
    subtitle: str,
    pill_text: str = "UWP",
    transparent_bg: bool = False,
) -> float:
    """Draws a crisp 'UWP' pill badge followed by tracked subtitle text. Returns total width."""
    font_pill = ImageFont.truetype(str(FONT_DISPLAY), max(10, round(24 * scale)))
    font_sub = ImageFont.truetype(str(FONT_SUB), max(10, round(25 * scale)))

    pw, _ = measure_tracked(pill_text, font_pill, 2.0 * scale)
    pad_x = 14 * scale
    pill_w = pw + pad_x * 2
    pill_h = round(34 * scale)
    radius = round(8 * scale)

    # Pill background + crisp lime border
    overlay = Image.new("RGBA", canvas.size, (0, 0, 0, 0))
    odraw = ImageDraw.Draw(overlay)
    box = [x, y, x + pill_w, y + pill_h]
    fill = (16, 40, 18, 200) if not transparent_bg else (22, 54, 22, 225)
    odraw.rounded_rectangle(
        box,
        radius=radius,
        fill=fill,
        outline=(152, 224, 52, 240),
        width=max(1, round(2.2 * scale)),
    )
    canvas.alpha_composite(overlay)

    # Vertically center pill text
    pb = font_pill.getbbox(pill_text)
    pt_h = pb[3] - pb[1]
    pt_y = y + (pill_h - pt_h) * 0.5 - pb[1]
    draw_tracked_gradient_text(
        canvas,
        (x + pad_x, pt_y),
        pill_text,
        font_pill,
        2.0 * scale,
        (214, 255, 130),
        (146, 220, 48),
        shadow_offset=(0, max(1, round(1.5 * scale))),
        shadow_blur=max(1.0, 2.5 * scale),
        shadow_alpha=120,
    )

    total_w = pill_w
    if subtitle:
        sb = font_sub.getbbox(subtitle)
        st_h = sb[3] - sb[1]
        st_y = y + (pill_h - st_h) * 0.5 - sb[1]
        sw, _ = draw_tracked_gradient_text(
            canvas,
            (x + pill_w + 16 * scale, st_y),
            subtitle,
            font_sub,
            2.2 * scale,
            (234, 246, 228),
            (188, 214, 182),
            shadow_offset=(0, max(1, round(2 * scale))),
            shadow_blur=max(1.5, 4.0 * scale),
            shadow_alpha=155,
        )
        total_w += 16 * scale + sw
    return total_w


def measure_uwp_badge_row(scale: float, subtitle: str, pill_text: str = "UWP") -> float:
    font_pill = ImageFont.truetype(str(FONT_DISPLAY), max(10, round(24 * scale)))
    pw, _ = measure_tracked(pill_text, font_pill, 2.0 * scale)
    total_w = pw + 28 * scale
    if subtitle:
        font_sub = ImageFont.truetype(str(FONT_SUB), max(10, round(25 * scale)))
        sw, _ = measure_tracked(subtitle, font_sub, 2.2 * scale)
        total_w += 16 * scale + sw
    return total_w


def make_square_tile(orb: Image.Image, size: int, y_bias: float = -0.02, orb_ratio: float = 0.68) -> Image.Image:
    """Full-bleed square Xbox tile: vortex green background + glowing orb."""
    bg = make_vortex_bg(
        size,
        size,
        glow_pos=(0.5, 0.5 + y_bias),
        glow_radius=0.46,
        vortex_center=(0.24, 0.34),
    )
    diameter = int(round(size * orb_ratio))
    paste_orb_with_glow(bg, orb, (size * 0.5, size * (0.5 + y_bias)), diameter, glow_alpha=90, shadow=True)
    return bg


def make_wide_lockup(
    orb: Image.Image,
    w: int,
    h: int,
    transparent: bool,
    subtitle: str,
    author_line: str = "",
) -> Image.Image:
    """Horizontal hero lockup for Wide310x150Logo, SplashScreen, and Social Preview."""
    scale = h / 600.0
    if transparent:
        canvas = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    else:
        canvas = make_vortex_bg(
            w,
            h,
            glow_pos=(0.24, 0.50),
            glow_radius=0.48,
            vortex_center=(0.18, 0.36),
        )

    # Dimensions scaled from 1240x600 reference
    orb_d = int(round(305 * scale))
    font_top = ImageFont.truetype(str(FONT_DISPLAY), max(12, round(54 * scale)))
    font_main = ImageFont.truetype(str(FONT_DISPLAY), max(20, round(136 * scale)))

    top_text = "XB HOMEBREW"
    main_text = "VAULT"
    top_track = 6.5 * scale
    main_track = 11.0 * scale

    top_w, _ = measure_tracked(top_text, font_top, top_track)
    main_w, _ = measure_tracked(main_text, font_main, main_track)
    badge_w = measure_uwp_badge_row(scale, subtitle)
    text_block_w = max(top_w, main_w, badge_w)

    gap = 48 * scale
    total_w = orb_d + gap + text_block_w
    left_x = (w - total_w) * 0.5

    orb_cx = left_x + orb_d * 0.5
    orb_cy = h * 0.50
    paste_orb_with_glow(
        canvas,
        orb,
        (orb_cx, orb_cy),
        orb_d,
        glow_alpha=56 if transparent else 95,
        shadow=True,
    )

    tx = left_x + orb_d + gap
    # Measure exact optical heights to vertically center the 3-row stack with the orb
    tb = font_top.getbbox(top_text)
    mb = font_main.getbbox(main_text)
    top_h = tb[3] - tb[1]
    main_h = mb[3] - mb[1]
    badge_h = round(34 * scale)
    g1 = 10 * scale
    g2 = 24 * scale
    stack_h = top_h + g1 + main_h + g2 + badge_h
    sy = h * 0.50 - stack_h * 0.5

    draw_tracked_gradient_text(
        canvas,
        (tx, sy - tb[1]),
        top_text,
        font_top,
        top_track,
        (178, 240, 74),
        (124, 198, 38),
        shadow_offset=(0, max(1, round(3 * scale))),
        shadow_blur=max(2.0, 7.0 * scale),
        shadow_alpha=170,
    )

    main_y = sy + top_h + g1
    draw_tracked_gradient_text(
        canvas,
        (tx - 3 * scale, main_y - mb[1]),
        main_text,
        font_main,
        main_track,
        (255, 255, 255),
        (214, 226, 214),
        shadow_offset=(0, max(2, round(5 * scale))),
        shadow_blur=max(3.0, 10.0 * scale),
        shadow_alpha=185,
    )

    badge_y = main_y + main_h + g2
    draw_uwp_badge_row(canvas, tx, badge_y, scale, subtitle, transparent_bg=transparent)

    if author_line:
        font_au = ImageFont.truetype(str(FONT_SUB), max(10, round(20 * scale)))
        aw, _ = measure_tracked(author_line, font_au, 1.4 * scale)
        ab = font_au.getbbox(author_line)
        align_w = max(top_w, main_w)
        draw_tracked_gradient_text(
            canvas,
            (tx + align_w - aw, badge_y + badge_h + 16 * scale - ab[1]),
            author_line,
            font_au,
            1.4 * scale,
            (196, 218, 192),
            (156, 184, 152),
            shadow_offset=(0, max(1, round(1.5 * scale))),
            shadow_blur=max(1.0, 3.0 * scale),
            shadow_alpha=135,
        )

    return canvas


def make_unplated_icon(orb: Image.Image, size: int, margin_ratio: float = 0.06) -> Image.Image:
    """Transparent unplated app icon for StoreLogo / Square44x44Logo."""
    canvas = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    d = max(1, int(round(size * (1.0 - margin_ratio * 2))))
    resized = orb.resize((d, d), Image.Resampling.LANCZOS)
    off = (size - d) // 2
    canvas.alpha_composite(resized, (off, off))
    return canvas


def make_lockscreen_badge(size: int) -> Image.Image:
    """Monochrome white X-orb silhouette for UWP LockScreen badge (48x48)."""
    ss = 4
    S = size * ss
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    draw = ImageDraw.Draw(img)
    m = S * 0.08
    draw.ellipse([m, m, S - m, S - m], fill=(255, 255, 255, 255))

    # Cut out a bold curved X across the sphere (transparent cutout)
    cut = Image.new("L", (S, S), 0)
    cdraw = ImageDraw.Draw(cut)
    w = int(round(S * 0.13))
    cdraw.line([(S * 0.22, S * 0.20), (S * 0.78, S * 0.80)], fill=255, width=w)
    cdraw.line([(S * 0.78, S * 0.20), (S * 0.22, S * 0.80)], fill=255, width=w)
    alpha = ImageChops.subtract(img.getchannel("A"), cut)
    img.putalpha(alpha)
    return img.resize((size, size), Image.Resampling.LANCZOS)


def _perspective_coeffs(
    src: list[tuple[float, float]], dst: list[tuple[float, float]]
) -> list[float]:
    """Solves the 8-parameter perspective transform mapping dst -> src for Pillow."""
    # Gaussian elimination for 8x8 linear system (no numpy required).
    a: list[list[float]] = []
    b: list[float] = []
    for (sx, sy), (dx, dy) in zip(src, dst):
        a.append([dx, dy, 1.0, 0.0, 0.0, 0.0, -sx * dx, -sx * dy])
        b.append(sx)
        a.append([0.0, 0.0, 0.0, dx, dy, 1.0, -sy * dx, -sy * dy])
        b.append(sy)
    n = 8
    for i in range(n):
        piv = max(range(i, n), key=lambda r: abs(a[r][i]))
        a[i], a[piv] = a[piv], a[i]
        b[i], b[piv] = b[piv], b[i]
        div = a[i][i]
        for j in range(i, n):
            a[i][j] /= div
        b[i] /= div
        for r in range(n):
            if r != i:
                f = a[r][i]
                for j in range(i, n):
                    a[r][j] -= f * a[i][j]
                b[r] -= f * b[i]
    return b


def _make_framed_screen(
    path: Path, target_w: int, radius: int = 18, border_alpha: int = 165
) -> Image.Image:
    """Loads a UI screenshot, rounds its corners, and adds a sleek glass bezel."""
    im = Image.open(path).convert("RGBA")
    target_h = int(round(target_w * im.height / im.width))
    im = im.resize((target_w, target_h), Image.Resampling.LANCZOS)

    mask = Image.new("L", (target_w, target_h), 0)
    mdraw = ImageDraw.Draw(mask)
    mdraw.rounded_rectangle([0, 0, target_w - 1, target_h - 1], radius=radius, fill=255)
    framed = Image.new("RGBA", (target_w, target_h), (0, 0, 0, 0))
    framed.paste(im, (0, 0), mask)

    bezel = Image.new("RGBA", (target_w, target_h), (0, 0, 0, 0))
    bdraw = ImageDraw.Draw(bezel)
    bdraw.rounded_rectangle(
        [1, 1, target_w - 2, target_h - 2],
        radius=radius,
        outline=(210, 245, 195, border_alpha),
        width=2,
    )
    return Image.alpha_composite(framed, bezel)


def _paste_perspective_card(
    canvas: Image.Image,
    card: Image.Image,
    dst_quad: list[tuple[float, float]],
    shadow_alpha: float = 0.62,
    shadow_blur: float = 22.0,
    shadow_offset: tuple[int, int] = (0, 18),
    dim: float = 1.0,
) -> None:
    """Warps `card` onto `dst_quad` (TL, TR, BR, BL) at 2x supersampling with drop shadow."""
    W, H = canvas.size
    ss = 2
    cw, ch = card.size
    src_quad = [(0.0, 0.0), (float(cw), 0.0), (float(cw), float(ch)), (0.0, float(ch))]
    scaled_dst = [(x * ss, y * ss) for (x, y) in dst_quad]
    coeffs = _perspective_coeffs(src_quad, scaled_dst)
    warped_hi = card.transform(
        (W * ss, H * ss),
        Image.Transform.PERSPECTIVE,
        coeffs,
        resample=Image.Resampling.BICUBIC,
    )
    warped = warped_hi.resize((W, H), Image.Resampling.LANCZOS)
    if dim < 1.0:
        r, g, b, a = warped.split()
        r = r.point(lambda v: int(v * dim))
        g = g.point(lambda v: int(v * dim))
        b = b.point(lambda v: int(v * dim))
        warped = Image.merge("RGBA", (r, g, b, a))

    # Grounded shadow
    if shadow_alpha > 0:
        sh = Image.new("L", (W, H), 0)
        sh.paste(warped.getchannel("A"), shadow_offset)
        sh = sh.filter(ImageFilter.GaussianBlur(radius=shadow_blur))
        sh = sh.point(lambda p: int(p * shadow_alpha))
        sh_layer = Image.new("RGBA", (W, H), (0, 0, 0, 255))
        sh_layer.putalpha(sh)
        canvas.alpha_composite(sh_layer)

    canvas.alpha_composite(warped)


def _find_preview_shot(name: str) -> Path | None:
    for d in (ROOT / "out" / "preview", ROOT / "docs" / "images" / "preview"):
        p = d / name
        if p.exists():
            return p
    return None


def make_social_preview(orb: Image.Image) -> Image.Image:
    """Dedicated 1280x640 GitHub / social showcase banner combining the brand lockup
    on the left with angled floating screenshots of the real Xbox Blade UI on the right."""
    W, H = 1280, 640
    shot_front = _find_preview_shot("01-browse-featured.png")
    shot_back = _find_preview_shot("03-browse-emulators.png")
    if not shot_front:
        return make_wide_lockup(orb, W, H, transparent=False, subtitle="ON-CONSOLE XBOX DEV MODE STORE")

    canvas = make_vortex_bg(
        W,
        H,
        glow_pos=(0.76, 0.50),
        glow_radius=0.58,
        vortex_center=(0.18, 0.48),
    )

    # Secondary warm lime aura behind the left orb/logo
    aura = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    adraw = ImageDraw.Draw(aura)
    adraw.ellipse([20, 60, 420, 460], fill=(110, 215, 45, 48))
    aura = aura.filter(ImageFilter.GaussianBlur(radius=75))
    canvas.alpha_composite(aura)

    # ---- Right side: floating 3D-tilted Blade UI screenshots ----
    if shot_back:
        back_card = _make_framed_screen(shot_back, target_w=760, radius=18, border_alpha=120)
        _paste_perspective_card(
            canvas,
            back_card,
            dst_quad=[(655, 48), (1232, 82), (1232, 412), (655, 392)],
            shadow_alpha=0.50,
            shadow_blur=18.0,
            shadow_offset=(-4, 14),
            dim=0.78,
        )

    front_card = _make_framed_screen(shot_front, target_w=840, radius=20, border_alpha=185)
    _paste_perspective_card(
        canvas,
        front_card,
        dst_quad=[(592, 162), (1228, 198), (1228, 562), (592, 558)],
        shadow_alpha=0.72,
        shadow_blur=24.0,
        shadow_offset=(-8, 20),
        dim=1.0,
    )

    # ---- Left side: brand identity, UWP badge, tagline, feature pills ----
    lx = 64.0
    orb_d = 122
    orb_cy = 152.0
    paste_orb_with_glow(canvas, orb, (lx + orb_d * 0.5, orb_cy), orb_d, glow_alpha=88, shadow=True)

    # Title stacked cleanly to the right of the orb
    tx = lx + orb_d + 22.0
    font_top = ImageFont.truetype(str(FONT_DISPLAY), 29)
    font_main = ImageFont.truetype(str(FONT_DISPLAY), 74)
    tb = font_top.getbbox("XB HOMEBREW")
    mb = font_main.getbbox("VAULT")
    top_h = tb[3] - tb[1]
    main_h = mb[3] - mb[1]
    title_y = orb_cy - (top_h + 6 + main_h) * 0.5

    draw_tracked_gradient_text(
        canvas,
        (tx, title_y - tb[1]),
        "XB HOMEBREW",
        font_top,
        3.6,
        (178, 240, 74),
        (124, 198, 38),
        shadow_offset=(0, 3),
        shadow_blur=6.0,
        shadow_alpha=170,
    )
    draw_tracked_gradient_text(
        canvas,
        (tx - 2, title_y + top_h + 6 - mb[1]),
        "VAULT",
        font_main,
        6.5,
        (255, 255, 255),
        (216, 228, 216),
        shadow_offset=(0, 4),
        shadow_blur=9.0,
        shadow_alpha=185,
    )

    # Crisp accent divider rule
    rule = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    rdraw = ImageDraw.Draw(rule)
    for x in range(int(lx), 540):
        frac = 1.0 - (x - lx) / (540 - lx)
        a = int(150 * (frac ** 0.7))
        rdraw.line([(x, 248), (x, 250)], fill=(154, 226, 56, a))
    canvas.alpha_composite(rule)

    # UWP badge + platform label
    draw_uwp_badge_row(canvas, lx, 272.0, scale=0.96, subtitle="XBOX DEV MODE", transparent_bg=False)

    # Two-line headline description
    font_desc = ImageFont.truetype(str(FONT_SUB), 34)
    draw_tracked_gradient_text(
        canvas,
        (lx, 330.0),
        "On-console homebrew store",
        font_desc,
        0.5,
        (246, 252, 244),
        (214, 232, 210),
        shadow_offset=(0, 3),
        shadow_blur=6.0,
        shadow_alpha=165,
    )
    draw_tracked_gradient_text(
        canvas,
        (lx, 374.0),
        "for Xbox Series X|S",
        font_desc,
        0.5,
        (246, 252, 244),
        (214, 232, 210),
        shadow_offset=(0, 3),
        shadow_blur=6.0,
        shadow_alpha=165,
    )

    # Feature chips
    font_chip = ImageFont.truetype(str(FONT_DISPLAY), 16)
    chips = ["BLADE UI", "GAMEPAD-FIRST", "C++20 • D3D11"]
    cx = lx
    cy = 446.0
    chip_h = 34.0
    overlay = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    odraw = ImageDraw.Draw(overlay)
    for label in chips:
        cw, _ = measure_tracked(label, font_chip, 1.4)
        bw = cw + 24.0
        odraw.rounded_rectangle(
            [cx, cy, cx + bw, cy + chip_h],
            radius=8,
            fill=(14, 34, 16, 185),
            outline=(152, 212, 128, 120),
            width=1,
        )
        cx += bw + 10.0
    canvas.alpha_composite(overlay)

    cx = lx
    for label in chips:
        cw, _ = measure_tracked(label, font_chip, 1.4)
        bw = cw + 24.0
        cb = font_chip.getbbox(label)
        ch_h = cb[3] - cb[1]
        draw_tracked_gradient_text(
            canvas,
            (cx + 12.0, cy + (chip_h - ch_h) * 0.5 - cb[1]),
            label,
            font_chip,
            1.4,
            (220, 242, 212),
            (176, 206, 168),
            shadow_offset=(0, 1),
            shadow_blur=2.0,
            shadow_alpha=110,
        )
        cx += bw + 10.0

    # Bottom-left author & repo hint
    font_foot = ImageFont.truetype(str(FONT_SUB), 19)
    draw_tracked_gradient_text(
        canvas,
        (lx, 540.0),
        "Powered by Emulation Revival  •  by Marcelo Frau",
        font_foot,
        0.6,
        (178, 208, 174),
        (138, 172, 134),
        shadow_offset=(0, 2),
        shadow_blur=4.0,
        shadow_alpha=130,
    )

    return canvas


def save_png(img: Image.Image, path: Path, opaque: bool = False, max_bytes: int | None = None) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    out = img.convert("RGB") if opaque else img
    out.save(path, format="PNG", optimize=True, compress_level=9)
    if max_bytes and path.stat().st_size > max_bytes and opaque:
        # 7bpc truecolor (2M colors): visually lossless, no banding, stays below UWP APPX3207 (204,800 B).
        r, g, b = out.split()
        out7 = Image.merge("RGB", (r.point(lambda v: v & 0xFE), g.point(lambda v: v & 0xFE), b.point(lambda v: v & 0xFE)))
        out7.save(path, format="PNG", optimize=True, compress_level=9)
    if max_bytes and path.stat().st_size > max_bytes:
        q = out.quantize(
            colors=256,
            method=Image.Quantize.MAXCOVERAGE if opaque else Image.Quantize.FASTOCTREE,
            dither=Image.Dither.FLOYDSTEINBERG,
        )
        q.save(path, format="PNG", optimize=True, compress_level=9)
    print(f"wrote {path.relative_to(ROOT)} ({img.width}x{img.height}, {path.stat().st_size} B)")


def main() -> None:
    if not BRAND_LOGO.exists():
        raise FileNotFoundError(f"Missing brand logo: {BRAND_LOGO}")
    orb = load_orb()

    # 1) Unplated / Store icons (transparent background)
    save_png(make_unplated_icon(orb, 100, 0.06), ASSETS_DIR / "StoreLogo.scale-200.png", max_bytes=200_000)
    save_png(make_unplated_icon(orb, 50, 0.06), ASSETS_DIR / "StoreLogo.png", max_bytes=200_000)

    save_png(make_unplated_icon(orb, 88, 0.06), ASSETS_DIR / "Square44x44Logo.scale-200.png", max_bytes=200_000)
    save_png(make_unplated_icon(orb, 44, 0.06), ASSETS_DIR / "Square44x44Logo.png", max_bytes=200_000)
    save_png(
        make_unplated_icon(orb, 24, 0.04),
        ASSETS_DIR / "Square44x44Logo.targetsize-24_altform-unplated.png",
        max_bytes=200_000,
    )

    # 2) Square Xbox tiles (full-bleed green vortex + glowing orb)
    sq310_2x = make_square_tile(orb, 620, y_bias=-0.02, orb_ratio=0.66)
    save_png(sq310_2x, ASSETS_DIR / "Square310x310Logo.scale-200.png", opaque=True, max_bytes=200_000)
    save_png(
        sq310_2x.resize((310, 310), Image.Resampling.LANCZOS),
        ASSETS_DIR / "Square310x310Logo.png",
        opaque=True,
        max_bytes=200_000,
    )

    sq150_2x = make_square_tile(orb, 300, y_bias=-0.02, orb_ratio=0.68)
    save_png(sq150_2x, ASSETS_DIR / "Square150x150Logo.scale-200.png", opaque=True, max_bytes=200_000)
    save_png(
        sq150_2x.resize((150, 150), Image.Resampling.LANCZOS),
        ASSETS_DIR / "Square150x150Logo.png",
        opaque=True,
        max_bytes=200_000,
    )

    sq71_2x = make_square_tile(orb, 142, y_bias=0.0, orb_ratio=0.72)
    save_png(sq71_2x, ASSETS_DIR / "Square71x71Logo.scale-200.png", opaque=True, max_bytes=200_000)
    save_png(
        sq71_2x.resize((71, 71), Image.Resampling.LANCZOS),
        ASSETS_DIR / "Square71x71Logo.png",
        opaque=True,
        max_bytes=200_000,
    )

    # 3) Wide Xbox tile (full-bleed green vortex + lockup)
    wide_2x = make_wide_lockup(orb, 620, 300, transparent=False, subtitle="XBOX DEV MODE")
    save_png(wide_2x, ASSETS_DIR / "Wide310x150Logo.scale-200.png", opaque=True, max_bytes=200_000)
    save_png(
        wide_2x.resize((310, 150), Image.Resampling.LANCZOS),
        ASSETS_DIR / "Wide310x150Logo.png",
        opaque=True,
        max_bytes=200_000,
    )

    # 4) Splash screen (transparent lockup over #162916 in Package.appxmanifest.in)
    splash_2x = make_wide_lockup(
        orb,
        1240,
        600,
        transparent=True,
        subtitle="XBOX DEV MODE",
        author_line="by Marcelo Frau",
    )
    save_png(splash_2x, ASSETS_DIR / "SplashScreen.scale-200.png")
    save_png(splash_2x.resize((620, 300), Image.Resampling.LANCZOS), ASSETS_DIR / "SplashScreen.png")

    # 5) LockScreen badge
    save_png(make_lockscreen_badge(48), ASSETS_DIR / "LockScreenLogo.scale-200.png", max_bytes=200_000)

    # 6) GitHub / README social preview banner (1280x640, <= 1 MB for GitHub upload)
    social = make_social_preview(orb)
    save_png(social, SOCIAL_OUT, opaque=True, max_bytes=980_000)


if __name__ == "__main__":
    main()
