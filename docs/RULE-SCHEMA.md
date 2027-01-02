# Rule-pack JSON schema

A rule pack is a UTF-8 JSON file containing either a top-level array of rule objects or an object with a `rules` array. Both decode into `RulePackEntry` in `src/rules.blood`:

```blood
pub struct RulePackEntry {
    pub id: str,
    pub display: str,
    pub match_name: str,
    pub risk: str,
    pub paths: Vec<str>,
    pub registry_keys: Vec<str>,
}
```

## Fields

| Field | Type | Required | Description |
| --- | --- | --- | --- |
| `id` | string | yes | Stable identifier; used in finding evidence (`Rule <id>: <path>`). Must be non-empty after trim. |
| `display` | string | yes | Human-readable label shown as the finding `name`. |
| `match_name` | string | yes | Non-empty literal app name. Per-app scans compare names and tokens in both directions. |
| `risk` | string | yes | `"safe"` or `""` → `Safe`; `"moderate"` or `"medium"` → `Moderate`; anything else → `Aggressive`, which `safe_rule()` rejects. |
| `paths` | array of strings | yes | Literal filesystem paths to leftover files or directories; may be empty only if `registry_keys` is non-empty. |
| `registry_keys` | array of strings | yes | Registry keys to check; may be empty only if `paths` is non-empty. |

Unknown fields are not part of the schema and should be omitted.

## Token expansion

`expand_env()` in `src/rules.blood` replaces `%VAR%` tokens in `paths` and `registry_keys` using the process environment. Unknown variables stay literal during expansion and are then rejected by `safe_rule()`. Typical tokens:

| Token | Typical resolution |
| --- | --- |
| `%LOCALAPPDATA%` | Local application data |
| `%APPDATA%` | Roaming application data |
| `%PROGRAMDATA%` | Shared application data |
| `%TEMP%` | User temporary directory |

`load_rules()` expands tokens before calling `safe_rule()`. In JSON, backslashes are escaped: `"%APPDATA%\\Code\\Cache"` parses to `%APPDATA%\Code\Cache`.

## Runtime gates

`load_rules(dir)` reads every `*.json` file in `dir`; missing or malformed packs are skipped. Each entry must pass `safe_rule()`:

- non-empty `id` and `match_name`;
- at least one entry in `paths` or `registry_keys`;
- risk not `Aggressive` (so unknown risk strings are rejected);
- no empty path or registry key string;
- paths must expand to a drive-absolute literal (`C:\...`), with no wildcards (`*`/`?`), `..` traversal, UNC paths or unknown `%VAR%` tokens;
- registry keys must root at `HKCU\`, `HKLM\`, `HKCR\` or their long `HKEY_*` forms, with no wildcards/traversal, and must not be inside `Microsoft`, `SYSTEM`, `Classes`, `CLSID`, `Uninstall`, `RegisteredApplications`, `Run`, `RunOnce` or Bleep's own `Software\Bleep` subtree;
- no expanded path or registry key string matching a protected root.

[src/types.blood](../src/types.blood) derives protected roots from the runtime environment. Checks cover Windows, Common Files, Public, Microsoft data directories and profile subdirectories including Documents, Desktop, Pictures, Videos, Music, `.config`, `.local\share` and `scoop`. Matching is case-insensitive and includes descendants. Some checks also compare drive-relative suffixes.

Both `--default` and `--deep` check all prepared rule sites. Per-app scans restrict sites to matching rules. `expand_rules_sites()` verifies `paths` with `path_exists()` and `registry_keys` with `reg_key_exists()` (`HKLM\`, `HKCU\`, `HKCR\` and their long `HKEY_*\` forms), then records `file` or `registry` findings with the rule's risk. Built-in rules are always active (`builtin_rules()` in `src/rules.blood`); extra packs are loaded with `--rules DIR`.

## Risk semantics

| Risk | Meaning |
| --- | --- |
| `safe` | Regenerable caches, logs, crash dumps, temporary app files. |
| `moderate` | App-specific settings, backups, or profiles. |
| `aggressive` | Rejected on load by `safe_rule()`. |

Rules describe scan evidence. Risk labels do not authorize deletion. See [CONTRIBUTING.md](../CONTRIBUTING.md) for pack guidelines.

## Example: accepted pack (array form)

```json
[
  {
    "id": "example.vscode-cache",
    "display": "Visual Studio Code — regenerable caches",
    "match_name": "Visual Studio Code",
    "risk": "safe",
    "paths": [
      "%APPDATA%\\Code\\Cache",
      "%APPDATA%\\Code\\CachedData",
      "%APPDATA%\\Code\\GPUCache",
      "%APPDATA%\\Code\\Code Cache"
    ],
    "registry_keys": []
  }
]
```

## Example: accepted pack (wrapper form)

```json
{
  "rules": [
    {
      "id": "community.example.vlc-cache",
      "display": "VLC media player — thumbnail and HTTP cache",
      "match_name": "VLC media player",
      "risk": "safe",
      "paths": ["%APPDATA%\\vlc\\cache"],
      "registry_keys": []
    }
  ]
}
```

## Example: rejected by `safe_rule()`

Valid JSON, but dropped on load for its aggressive risk and protected path:

```json
[
  {
    "id": "bad.system-cache",
    "display": "Windows temp",
    "match_name": "Windows",
    "risk": "aggressive",
    "paths": ["%WINDIR%\\Temp"],
    "registry_keys": []
  }
]
```

## Validation checklist

1. Parse as JSON; top level is an array or `{"rules": [...]}`; every element is an object.
2. Confirm the six fields with types `string, string, string, "safe"|"moderate"|"medium", string[], string[]`.
3. Confirm unique `id` across loaded packs and lowercase kebab-case namespacing.
4. Expand each `paths` and `registry_keys` entry and compare against every protected root with exact-or-`\`-child matching.
5. Inspect findings with `.\build\bleep-cli.exe --mode deep --json --rules .\rules` using the directory containing your pack.
