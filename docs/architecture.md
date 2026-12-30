# Architecture

## Layers

```mermaid
flowchart TB
    subgraph UI["UI thread (ASTA, CoreWindow)"]
        APP["App/App.cpp<br/>IFrameworkView, 60 Hz loop"]
        IN["Input/Gamepad<br/>Windows.Gaming.Input -> Actions"]
        SHELL["Ui/Shell + Views<br/>blades, bars, overlays"]
        GFX["Gfx/D3D11Context<br/>swap chain 1920x1080"]
    end
    subgraph SVC["Services"]
        STORE["Services/Store<br/>immutable StoreSnapshot"]
        RES["Services/Resolver<br/>links -> files"]
    end
    subgraph WK["Worker threads (MTA, blocking allowed)"]
        CTRL["control worker<br/>catalog, installed list, launch, uninstall"]
        JOBS["jobs worker<br/>resolve -> download -> unzip -> install"]
        TEX["texture worker<br/>image cache + WIC decode"]
    end
    subgraph PLAT["Platform (only place with WinRT/Win32)"]
        HTTP["Http<br/>Windows.Web.Http"]
        PKG["PackageService<br/>PackageManager / AppListEntry"]
        ZIP["Zip (miniz)"]
        FS["Paths / Log"]
    end
    CORE["Core (pure C++)<br/>Catalog, Version, AssetClassifier, Installed matching"]

    APP --> IN --> SHELL
    APP --> GFX
    SHELL -- "Snapshot()" --> STORE
    SHELL -- "Install(), Launch()..." --> STORE
    STORE --> CTRL
    STORE --> JOBS
    SHELL --> TEX
    CTRL --> HTTP
    CTRL --> PKG
    JOBS --> RES --> HTTP
    JOBS --> ZIP
    JOBS --> PKG
    TEX --> HTTP
    STORE --> CORE
    RES --> CORE
```

## Threading rules

- The **UI thread never blocks.** C++/WinRT asserts on `.get()` in an ASTA, and
  a stalled UI thread is what kills tile-launched apps. Every blocking call
  (`Http`, `PackageService`, `Zip`) runs on a worker.
- **Snapshots, not locks, for the UI.** `Store::Publish` copies the current
  `StoreSnapshot`, mutates the copy and swaps a `shared_ptr`. The UI grabs one
  pointer per frame. Progress updates are throttled to 10 Hz.
- `control` and `jobs` are separate queues so a long install never blocks a
  catalog refresh or a launch. Installs run one at a time, and
  `ClearStagingCache` runs on `jobs` so it can never delete files in use.
- D3D11 textures are created on the texture worker (`ID3D11Device` is
  free-threaded). The immediate context is only used on the UI thread.

## Startup

```mermaid
sequenceDiagram
    participant OS as Xbox shell
    participant App as App (UI thread)
    participant Store
    participant W as workers
    OS->>App: Initialize / SetWindow / Load
    App->>App: Run(): CoreWindow.Activate(), DisplayRequest.RequestActive()
    App->>App: log, D3D11 + swap chain, ImGui + fonts
    App->>Store: Start()
    Store->>W: load catalog cache, list installed
    App->>App: render loop (first frame right away)
    W-->>Store: Publish(catalog from cache)
    W-->>Store: Publish(installed + matches)
    W-->>Store: Publish(fresh catalog, if the 6 h TTL expired)
```

## Install pipeline

See [package-install.md](package-install.md) for errors and edge cases.

```mermaid
flowchart LR
    Q["Install(itemId)"] --> SP{"free space >= 1 GiB?"}
    SP -- no --> F["Failed: disk full hint"]
    SP -- yes --> R["Resolve<br/>direct link or GitHub release API"]
    R --> D["Download to<br/>TempState\\staging\\&lt;job&gt;\\"]
    D --> Z{"zip?"}
    Z -- yes --> U["Extract .msix/.appx + x64/neutral deps"]
    Z -- no --> S
    U --> S["Pick main + deps<br/>(AssetClassifier scoring)"]
    S --> I["AddPackageAsync(file:///..., deps,<br/>ForceApplicationShutdown)"]
    I --> C["Delete staging, refresh installed"]
```

## Data on disk

| Where | What |
| --- | --- |
| `LocalState\logs\xbvault.log` | unbuffered log, truncated per launch |
| `LocalCache\catalog.json` + `catalog.fetched` | last good catalog + unix time (6 h TTL, stale copy used offline) |
| `LocalCache\images\<fnv64>` | downloaded catalog art |
| `TempState\staging\<job>\` | downloads in flight, always deleted after the job |
| `LocalSettings` | (reserved for future settings) |
