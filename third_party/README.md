# third_party

Vendored as-is. Update by replacing the files, then update this table.

| Library | Version | Commit | License | Files |
| --- | --- | --- | --- | --- |
| [Dear ImGui](https://github.com/ocornut/imgui) | v1.93.1 | `1ddd7ee13d12cf2663ca175141e38398fab39711` | MIT (`imgui/LICENSE.txt`) | core + `backends/imgui_impl_dx11.*` |
| [nlohmann/json](https://github.com/nlohmann/json) | v3.12.0 | `55f93686c01528224f448c19128836e7df245f72` | MIT (`nlohmann/LICENSE.MIT`) | `single_include/nlohmann/json.hpp` |
| [miniz](https://github.com/richgel999/miniz) | 3.1.0 | `174573d60290f447c13a2b1b3405de2b96e27d6c` | MIT (`miniz/LICENSE`) | split sources; `miniz_export.h` is hand-written (replaces the CMake-generated one) |
| [spdlog](https://github.com/gabime/spdlog) | v1.15.3 | `6fa36017cfd5731d617e1a934f0e5ea9c4445b13` | MIT (`spdlog/LICENSE`) | header-only (`include/spdlog/`); uses C++20 `<format>` (`SPDLOG_USE_STD_FORMAT`, bundled `fmt` omitted) |

Fonts live in `src/XBVault/Assets/Fonts/` (SIL OFL 1.1, licenses in `licenses/`):
Oxanium (copied from x-files-uwp, OFL from google/fonts `ofl/oxanium`), Barlow
and Share Tech Mono (google/fonts `ofl/barlow`, `ofl/sharetechmono`).

ImGui 1.93 notes: `ImDrawFlags_RoundCorners*` became `ImDrawFlags_Round*`, and
`AddRect`/`AddPolyline` take `thickness` before `flags`. The project defines
`IMGUI_DISABLE_OBSOLETE_FUNCTIONS`.
