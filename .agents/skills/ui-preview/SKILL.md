---
name: ui-preview
description: >-
  Render the xb-homebrew-vault-uwp TV UI to PNG screenshots with the desktop
  preview host (tools/ui-preview) and inspect them. Use after any change under
  src/XBVault/Ui/, when asked for screenshots, or before reporting UI work.
---

# UI preview

`tools/ui-preview` runs the real `src/XBVault/Ui` code (Shell, Views, BladeArt,
Draw) off-screen at 1920x1080. It uses the live Emulation Revival catalog (the
last copy is cached at `out/preview/catalog.json`), fake installed apps (two
installed, one with an update) and fake jobs (done, failed, installing,
downloading), and drives the UI with scripted gamepad actions.

## Run

```powershell
pwsh -NoProfile -File scripts/preview.ps1    # builds UiPreview + writes out/preview/*.png
```

Scenes (`tools/ui-preview/main.cpp`, `scenes`):

| File | Script |
| --- | --- |
| `01-browse-featured.png` | start state |
| `02-browse-featured-row.png` | Down, Right |
| `03-browse-emulators.png` | RT until the Emulators tab |
| `04-details.png` | Emulators, Right, A |
| `05-installed.png` | RB, Down |
| `06-downloads.png` | RB, RB |
| `07-settings.png` | RB x3 |
| `08-about.png` | RB x4 |

Check the scene scripts when blade order changes: LB/RB are clamped (no wrap).

## Inspect

Open the PNGs with the Read tool, then check them against `docs/ui-design.md`
and `docs/images/`. When the maintainer approves a look, copy the shots to
`docs/images/preview/` (the README links them).

## Add a scene

Append `{"NN-name.png", {A::NextBlade, A::Down, ...}}` to `scenes`. Each action
fires on its own frame and the UI then settles for 45 frames. To show a new
state (for example an error), extend `MakeSnapshot`.
