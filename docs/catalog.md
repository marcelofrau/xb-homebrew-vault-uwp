# Catalog, resolvers and update detection

Paths in `xb-homebrew-vault/...` refer to the desktop app (sibling repo,
read-only), commit `acbbea4` (v2.3.0).

## Feed

- URL: `https://emulationrevival.github.io/api/catalog.json`
  (`XBVault/Configuration/AppUrls.cs:12-13`). The same feed as the desktop app.
- Desktop caching: 6 h TTL, stale cache used when offline
  (`XBVault/Services/CatalogApiService.cs:24`, `:82-112`). Ours does the same in
  `Services/Store.cpp` (`DoLoadCatalog`).
- Live feed on 2026-12-30: `schemaVersion 1`, `itemCount 145`, `site "Emulation Revival"`.
  Categories seen: `Ports`, `GZDoom Mods`, `Emulators`, `Frontends`, `Apps`,
  `Utilities`, `Experimental Apps`, `Media Apps`. They are read dynamically.
  Never hard-code them.

### Item fields (parsed in `Core/Catalog.cpp`)

`id`, `appId`, `title`, `description`, `category`, `categorySlug`, `version`,
`releaseTag`, `releaseDate`, `firstReleaseDate`, `compatibility`,
`isExperimental`, `isGzdoomMod`, `imageUrl` (`.webp`), `imageAlt`, `pageUrl`,
`previewUrl`, `downloadUrl`, `sourceCodeUrl`, `setupGuideUrl`, `tutorialUrl`,
`releaseNotesUrl`, `requirements[]`, `features[]`,
`contributors{developers|porters|maintainers|mod_authors|prebuilt_by: [{name, github, donations[{type,url}]}]}`,
`downloads[{label, url, assetId}]`. Model on desktop: `XBVault/Models/CatalogApi.cs:14-228`.

There are **no stars, banners or screenshots** in the feed. Stars would need
the GitHub API (roadmap M2).

## Resolvers

Port target: `XBVault/Services/UrlResolverService.cs`. Status in `Services/Resolver.cpp`. Failures return `ok=false` instead of the desktop's "fall back to the original URL"; OneDrive reads the final URL (Windows.Web.Http follows redirects) instead of the first `Location`:

| Kind | Desktop algorithm | Ours |
| --- | --- | --- |
| Direct file | extension in `.appx .appxbundle .msix .msixbundle .zip .xvc .eappx .eappxbundle .emsix .emsixbundle` (`:31-42`) | done |
| GitHub release | parse `github.com/{o}/{r}[/releases[/latest\|/tag/{t}]]`; `GET api.github.com/repos/{o}/{r}/releases/latest` (or `/tags/{t}`), headers `User-Agent`, `Accept: application/vnd.github+json` (`:88-282`) | done |
| GitHub fallbacks | 404: `/releases?per_page=1`; 403/429: scrape `github.com/{o}/{r}/releases/expanded_assets/{tag}` (`:181-239`), also for tagged releases | done |
| GoFile | id from `/d/{id}`; `GET api.gofile.io/servers` -> `data.servers[0].name`; `GET https://{server}.gofile.io/contents/{id}` -> first child's `link` (`:401-449`) | done |
| Google Drive | `/file/d/{id}` or `?id=` -> `drive.google.com/uc?export=download&id={id}` (`:455-486`) | done |
| OneDrive | append `download=1`, browser UA, follow `Location` (`:492-527`) | done |
| Generic | browser UA; non-HTML -> final URL + `Content-Disposition`; HTML -> first `href` containing `download` (`:533-576`) | done |

## Asset selection

Ported verbatim in `Core/AssetClassifier.cpp` from `UrlResolverService.cs:320-395`
(scores) and `:582-598` (regexes):

- Base score: bundle 100, `.msix/.appx/.xvc` 95, `.zip` 60.
- +40 for `xbox|uwp`. +60 for a zip with xbox/uwp when the release also ships
  loose dependency files. +15 for `x64|amd64|x86_64` (else +10 for `neutral`).
- -150 for dependency names (VCLibs, UI.Xaml, .NET, WindowsAppRuntime, DirectX,
  WebView2, `deps`). -200 for other OSes (linux, android, switch, ...).
  -100 for non-package zips (symbols, src, bios, ...). -40 for arm/x86 without x64.
- Best score below 0 means no installable asset.

**Keep in sync with desktop:** when a rule changes there, change it here and add
a case to the `Core/` unit tests (M5).

## Installed-to-catalog matching

- Desktop order (`XBVault/Services/VersionCheckerService.cs:65-89`): exact name,
  then identity alias, then legacy overrides, then heuristics. Overrides file:
  `XBVault/Assets/package-overrides.json`, remote copy
  `raw.githubusercontent.com/marcelofrau/xb-homebrew-vault/main/XBVault/Assets/package-overrides.json`
  (`AppUrls.cs:21-22`), with sections `packageFamilyNameOverrides`,
  `packageNameOverrides`, `packageIdentityAliases`, `versionOverrides`.
- Ours today (`Core/Installed.cpp`): normalized identity name against `appId`/`id`,
  then display name against `title`, then the identity name with
  `uwp|xbox|port` suffixes stripped. With an `Overrides`
  (`Core/Overrides.h`, parsed from the same JSON by `ParseOverrides`) `MatchCatalogItem`
  follows the desktop order first (exact name, identity alias, family-name/name
  override) and `StateFor` maps the catalog version through `versionOverrides`
  (`VersionCheckerService.cs:226-241`). Overrides are now parsed; `Services/Store`
  loads them and passes them in. Without one, only the heuristics run.
- Update available = installed version < catalog `version`, both parsed as 4-part
  versions with missing parts = 0. Unparseable strings never trigger an update
  (`XBVault/Helpers/VersionComparison.cs:15-31`, ours `Core/Version.cpp`).
- Homebrew filter: not a framework, not a resource package, not Store- or System-signed.
