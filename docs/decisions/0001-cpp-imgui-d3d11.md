# ADR 0001: C++20 + C++/WinRT + Dear ImGui on D3D11

- Status: accepted (2026-12-30)
- Decided by: maintainer (C++ and ImGui requested), engine details by the agent

## Context

The desktop store is .NET/Avalonia, and the lab's earlier plan suggested
C#/XAML for an on-console version (`xbox-uwp-lab/docs/xb-vault-uwp-plan.md`).
The maintainer wants C++ and Dear ImGui for speed and full control of the look
(a custom blade dashboard that XAML templates would fight).

## Decision

- **C++20 + C++/WinRT** from the Windows SDK projection (no NuGet, no C++/CX).
  The probe harness uses C++/CX; new code uses C++/WinRT for coroutines and
  standard C++.
- **CoreApplication + IFrameworkView** directly, no SDL: one fewer dependency,
  and we need only gamepad input, which `Windows.Gaming.Input` provides.
- **D3D11** with `imgui_impl_dx11`: the proven path for 2D/UI apps on Xbox
  (`xbox-uwp-lab/docs/vulkan-dozen.md:206`), and the harness already proves the
  CoreWindow swap chain (`harness/xbox-probe/src/main.cpp:64-94`).
- **Custom-drawn shell** on `ImDrawList`; ImGui widgets only where they help.
- Vendored libraries: Dear ImGui 1.93.1, nlohmann/json 3.12.0, miniz 3.1.0; WIC
  for images.

## Consequences

- Fast startup, a small package, and pixel control over the UI.
- We own focus and navigation logic (no XAML XY-focus).
- Open risks to verify on hardware: runtime `D3DCompile` availability and WebP
  in WIC ([roadmap M1](../roadmap.md)).
- Text input (search, URLs) needs our own on-screen keyboard bridge (M2/M3).
