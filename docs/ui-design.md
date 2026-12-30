# UI design

The app is a 10-foot, gamepad-only UI rendered at a fixed **1920x1080** back
buffer (CoreWindow reports 1080p on Xbox even on a 4K TV, see
[platform-rules.md](platform-rules.md)). Everything is custom-drawn with
`ImDrawList` in `src/XBVault/Ui/`. ImGui windows and widgets are only used for
future text input or debug overlays.

Current look: [`docs/images/preview/`](images/preview/), rendered by
`scripts/preview.ps1`.

## Inputs to the design

| Source | What we took |
| --- | --- |
| `docs/images/concept1-3.jpeg` (maintainer's concept art) | Store content: highlight card, rows of tiles, category tabs on LT/RT, blades on LB/RB, a hint bar with A/B/X/Y |
| **blades-dashboard.vercel.app** (maintainer's chosen blade reference) | Blade geometry, metal gradients, overlap, z-order, active-page styling, header/footer styling, face-button look, transition timings. Details below. |
| Maintainer feedback (2026-12-30) | English only. Blades named **Browse, Installed, Downloads, Settings, About**. **Fixed full-width title bar on top and button bar at the bottom, blades between them.** |

## Layout

```mermaid
flowchart TB
    TB["Top bar (fixed, full width, 112 px)<br/>vault dial · XB Homebrew Vault / &lt;blade&gt; · free space · gamepad"]
    subgraph MID["Blade area (between the bars)"]
        direction LR
        L["Left rails<br/>blades before the active one<br/>(silver, 90 px each)"]
        A["Active rail<br/>(tinted)"]
        P["Page<br/>(active blade's content)"]
        R["Right rails<br/>blades after the active one<br/>(silver, mirrored)"]
        L --- A --- P --- R
    end
    BB["Bottom bar (fixed, full width, 124 px)<br/>A/B/X/Y hints · LB [dial] RB · blade dots"]
    TB --- MID --- BB
```

- Blades: `Browse`, `Installed`, `Downloads`, `Settings`, `About`. LB/RB move by
  one and **stop at the ends**, like the reference (`setPage` plus clamp).
- Browse tabs (LT/RT): **Featured** (highlight + recently updated row), **All**,
  then one tab per catalog category in feed order.
- TV title-safe inset: 96 x 54 px at 1080p (48 x 27 effective px, Microsoft Learn
  "Designing for Xbox and TV"). Backgrounds bleed to the edges, text never does.

## Reference: blades-dashboard.vercel.app

Inspected on 2026-12-30 from the rendered DOM (headless Edge `--dump-dom`), the
emotion/MUI inline CSS, and the app chunk `_next/static/immutable/chunks/1rzq8pvk9-d7b.js`.
**Its license is unknown.** We ported geometry and colors, not code. Before a
public 1.0, ask the author or redraw the paths (tracked in [roadmap.md](roadmap.md)).

**Blade SVG** (`viewBox="0 0 100 720"`, `preserveAspectRatio="none"`), ported in
`Ui/BladeArt.cpp`:

| # | Path `d` | Fill / stroke |
| --- | --- | --- |
| 1 | `M0 0 H73 C84 56 97 106 92 182 L80 419 C78 463 97 506 96 544 C95 594 78 655 81 720 H0 Z` | metal gradient; stroke `#464e52` 2 |
| 2 | `M60 0 C64 32 75 66 73 84 Q74 95 58 95 H41 Q27 95 27 110 L29 434 C30 484 74 505 74 546 C73 606 58 662 59 720 H81 …(path 1 edge reversed)… Z` | tint gradient; stroke `#777e85` (active: palette dark) |
| 3 | `M55 0 C59 33 70 67 68 83 Q69 90 56 90 H39 Q22 90 22 110 L24 432 C26 483 68 507 69 546 C68 605 53 663 54 720` | stroke `#ffffffb5` 2 |
| 4 | `M30 442 C30 494 71 510 73 548 C72 607 57 667 58 720 L78 720 C75 647 95 580 92 546 C89 499 55 489 30 442` | fill `#ffffff75` |

- Metal gradient (x1=0, x2=1): `#747a7c 0`, `#dce0e1 .2`, `#fafbfc .55`, `#d1d3d6 .78`, `#70767a 1`.
- Inactive tint: `#8a9195 0`, `#d1d5d7 .5`, `#9fa5aa 1`. Active tint: `dark 0`, `mid .5`, `color 1`.
- Rail: `--rail: min(4.8vw, 90px)`. The SVG is `calc(100% + 17px)` wide, so it
  overlaps the next blade. `filter: drop-shadow(5px 0 4px #00000075)`. Right-side
  blades use `transform: scaleX(-1)`.
- Z-order: outer left rail `z-index 3`, inner left rail `4`, active slot `2`.
  The right side mirrors this.
- Label: `writing-mode: vertical-rl`, `left: 41%` and `top: 18%` (mirrored:
  `30%` and `22%`), `font-size: clamp(17px, 2.35vw, 39px)`, `letter-spacing: .035em`,
  `text-shadow: 0 1px 1px #ffffffa0`, color `#343737` (active: palette ink).
- Container: `linear-gradient(90deg, #656e70, #dfe3e2 3%, #a3adae 97%, #4c5558)`,
  `padding: 0 1.2%`, inner vignette `inset 0 0 18px 3px #00000045`, page background `#111510`.
- Active page: `radial-gradient(ellipse at 48% 69%, light 0%, transparent 68%), linear-gradient(110deg, color, mid 17%, mid 82%, color)`,
  `inset 10px 0 16px -12px #000, inset -8px 0 13px -10px #000`, text color = ink.
- Header: `linear-gradient(105deg, dark b8, color 38%, color c9)`, radius
  `0 0 28px 28px / 0 0 22px 22px`, title `#f7f8ee` with `1px 2px 2px #0000009c`.
- Footer: `linear-gradient(110deg, color aa, mid 99 50%, color cc)`, radius
  `35px 35px 0 0 / 21px 21px 0 0`, `border-top: 1px solid #ffffff50`.
- Selection (focused item): `linear-gradient(100deg, #ffffff90, #ffffff35 60%, #ffffff08)`
  plus `inset 0 1px 1px #ffffffd9, 0 0 0 1px #ffffff70, 0 2px 5px #00000040`.
- Face buttons: `radial-gradient(circle at 36% 23%, light, dark 80%)`, with
  A = `#dcf7a0`/`#4c991f`, B = `#ffb1a0`/`#b93824`, X = `#b4e9ff`/`#2369b9`,
  Y = `#fff4b3`/`#cda424`, and glyph color `#20321e`.
- Blade palettes `{color, light, mid, dark, ink}` from the JS blade table:
  games = `#438924 #c1eb8d #85c64f #23551a #213914`,
  marketplace = `#c16a25 #ffd08a #e99744 #884213 #40250c`. Main colors of the
  others: xbox live `#cb841e`, media `#2869bd`, system `#6751b1`.
- Motion: blade slide `flex-basis 420ms cubic-bezier(.22,.68,.2,1)`; page enters
  with `panel-enter 380ms ease-out` (opacity 0 to 1, translateX 24 px to 0).
  **Not ported yet** (roadmap M1).

## Our palette (`Ui/Theme.h`, `kPal`)

| Blade | color | light | mid | dark | ink | Origin |
| --- | --- | --- | --- | --- | --- | --- |
| Browse | `#438924` | `#c1eb8d` | `#85c64f` | `#23551a` | `#213914` | reference "games" |
| Installed | `#c16a25` | `#ffd08a` | `#e99744` | `#884213` | `#40250c` | reference "marketplace" |
| Downloads | `#2869bd` | `#a9d2ff` | `#5b97dd` | `#153e78` | `#0c2240` | reference "media" color, rest derived |
| Settings | `#6751b1` | `#d6caff` | `#937ed8` | `#3b2b75` | `#1e1540` | reference "system" color, rest derived |
| About | `#cb841e` | `#ffdc91` | `#e8a848` | `#87520f` | `#3f2706` | reference "xbox live" color, rest derived |

## Typography (all SIL OFL 1.1, `Assets/Fonts/`)

| Role | Font | Where |
| --- | --- | --- |
| Display | Oxanium Regular / Bold | top bar title, headings, tabs, buttons, badges |
| Body | Barlow Medium / SemiBold | blade labels (38 px), descriptions, hints, lists |
| Mono | Share Tech Mono | versions, sizes, dates, repo names (data that should read like a readout) |

ImGui 1.92+ builds glyphs on demand at any size, so there are no baked sizes.

## Style and motion (maintainer, 2026-12-30)

- **Only the blades follow the blades-dashboard reference.** Everything else is
  modern and flat: square full-width bars, flat face-button discs (a faint top
  highlight, no glow), flat key-cap chips, and a flat focus highlight (light fill
  plus a 3 px white outline). The page uses a soft vertical gradient in the
  blade palette.
- **Top bar** (116 px) follows the desktop app: its title gradient `#447F3E -> #9ACA3C`
  (`BladesTheme.axaml:58-61`), the sidebar brand "XB HOMEBREW" letter-spaced over
  a big "VAULT" (`MainWindow.axaml:295-311`), then the section title in caps with
  a subtitle, free space and gamepad state. Text is `#1A1A1A`.
- **Bottom bar** is 62 px, flat `#0D1117` with a 2 px line in the blade color.
  It sits partly outside the 54 px TV title-safe band; acceptable on modern TVs,
  revisit if overscan bites.
- **Motion** (`Ui/Anim.*`):
  - blades slide with `cubic-bezier(.22,.68,.2,1)` over 420 ms, and the palette crossfades;
  - pages enter with a fade and a 48 px slide over 380 ms (blade, tab or sub-page change);
  - one focus highlight glides to the focused item;
  - tiles lift 6 px and grow 4 % when focused;
  - the tab pill glides; art fades in when loaded;
  - glyph buttons pulse when their pad button is pressed;
  - the toast slides in; progress bars ease; the update badge breathes.
- **About** is a small demo scene (Winamp-style): a shaded water mesh with ripples
  (A drops one) that displace the logo and wordmark, a spectrum visualizer,
  rolling credits (app, catalog, libraries, fonts, catalog porters) and stat
  cards that cascade in with counting numbers.

## Gamepad rules

Maintainer rules (2026-12-30). Every new screen must follow them.

1. **Gamepad first, always.** Every on-screen action is a glyph button
   (`blade::ActionButton`) bound to its own gamepad button: A/B/X/Y, Menu, View,
   LT/RT. **Buttons never take focus.** D-pad focus moves only between content
   items (tiles, list rows) and inside forms (the URL keyboard, the Settings
   option list).
2. **No redundant hints.** If an action is drawn on screen with its glyph, it
   must not appear again in the bottom bar. The bottom bar only carries
   navigation and actions that have no on-screen button (for example "B Back"
   on a sub-page, or "A Details" for a tile, which has no button of its own).
   `LB/RB` is the fixed centre group, and LT/RT are already on the tab strip.
3. **No modals or popups** unless strictly necessary. Item details, Install from
   URL (keyboard) and Install from USB are **pages inside the current blade**
   (B goes back, LB/RB leaves them). Uninstall is confirmed inline: the first Y
   arms it ("Uninstall this app?" in red on the Y button), a second Y within
   4 s confirms, and B or moving away disarms it.

## Input map

| Button | Action |
| --- | --- |
| LB / RB | previous / next blade (clamped) |
| LT / RT | previous / next Browse tab |
| D-pad / left stick | move focus (350 ms initial repeat, 90 ms repeat, 0.18 deadzone; from x-files-uwp `GamepadInputService.cs:529-531`) |
| A | primary action (Install / Update / Launch), select in forms |
| B | back from a sub-page, backspace in the keyboard (the system back is suppressed) |
| X | GitHub page (Browse) · Update (Installed row) · Launch (details) · Cancel (Downloads) · Rescan (USB) · Shift (keyboard) |
| Y | Uninstall, press twice (details, Installed) · Clear finished (Downloads) · "https://" (keyboard) |
| Menu | Details (Installed) · GitHub page (details) · Done (keyboard) |
| View | Update all (Installed) · Cancel (keyboard) |

The shell consumes semantic `input::Actions`. ImGui's gamepad nav is fed in
parallel for stock widgets: `NavEnableGamepad` is always on and
`ConfigNavCursorVisibleAlways = true` (Ymir D22/D23/D33, see platform rules).

## Branding

- App icon in the title bar and the bottom bar centre: the **same icon as the
  desktop app** (`xb-homebrew-vault/XBVault/Assets/Views/MainWindow/mainwindow-app.png`,
  copied to `Assets/Brand/xbvault-logo.png`, maintainer decision 2026-12-30). The
  vault dial (`draw::VaultDial`) is the fallback while it loads.
- Note: that icon is the Xbox sphere, a Microsoft trademark. Revisit before a
  public 1.0 together with the tile art (roadmap M4).
- Glyph letters use Barlow SemiBold, centred by their ink bounds (`draw::CenteredText`),
  because Oxanium's line metrics put letters off-centre.
- Between the bars and the blades there are 44 px black-to-transparent fades, so
  the blades read as sitting inside the frame.
