# Adding a new UI language

Languages are loaded automatically at startup from `Assets/Lang/*.json`. No C++ changes are required.

## Steps

1. Copy `en.json` to `<code>.json` (for example `nl.json` or `pl.json`).
2. Update `"code"` (BCP-47 tag) and `"name"` (native display name shown in **Settings -> Appearance -> Language**).
3. Translate the values inside `"strings"`. Any omitted key automatically falls back to English.
4. Rebuild — `XBVault.vcxproj` packages `Assets\Lang\*.json` automatically.
