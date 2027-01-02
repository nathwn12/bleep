# Contributing to bleep

Rule packs are the main way to help. Keep rules small, literal, and conservative.

## Submitting a rule pack

1. Add or edit a JSON array in `rules/`, or propose a new pack `rules/<name>.json`.
2. Every object must have the six fields in `RulePackEntry` (`src/rules.blood`): `id`, `display`, `match_name`, `risk`, `paths`, `registry_keys`. See [docs/RULE-SCHEMA.md](docs/RULE-SCHEMA.md).
3. Validate JSON syntax and the path-safety rules below.
4. Open a PR with the app name, evidence that each path belongs to it, the risk level, and attribution for any external rule source.

Packs in `rules/` are examples; the runtime loads built-in rules from `src/rules.blood` (`builtin_rules()`) and extra `*.json` files from a directory passed via `--rules DIR`.

## PR checklist

- [ ] Valid JSON: either a top-level array of rule objects or `{"rules": [...]}`; every object has exactly the six schema fields with correct types.
- [ ] `id` is lowercase kebab-case with a pack namespace (`builtin.<slug>` or `community.<app-or-author>.<slug>`), unique across loaded packs.
- [ ] `match_name` is a non-empty literal app name; no wildcards, no empty string.
- [ ] `risk` is `safe` or `moderate`. `aggressive` (and any unrecognized risk string) is rejected on load by `safe_rule()`.
- [ ] `paths` or `registry_keys` is non-empty; no empty entries.
- [ ] No expanded `paths` entry matches a protected root in `src/types.blood`.
- [ ] Paths expand to a drive-absolute path (`C:\...`) using declared environment variables (`%LOCALAPPDATA%`, `%APPDATA%`, `%PROGRAMDATA%`, `%TEMP%`, ...) or a literal path, with at least one app-owned subdirectory below the base.
- [ ] `registry_keys` use `HKCU\...`, `HKLM\...`, or `HKCR\...` (or long `HKEY_*` forms) app-specific subtrees; `Microsoft`, `SYSTEM`, `Classes`, `CLSID`, `Uninstall`, `RegisteredApplications`, `Run`, and `RunOnce` subtrees are rejected.
- [ ] `display` states what is matched and what may be lost.
- [ ] No wildcards, `..` traversal, UNC paths, or bare drive roots.
- [ ] Attribution and license compatibility noted in the PR description.

## Path-safety rules

`is_protected()` in `src/types.blood` is enforced in code, and `safe_rule()` in `src/rules.blood` checks every path and registry key after `%VAR%` expansion. Unknown environment tokens, wildcards, `..` traversal, UNC/relative paths, non-allowed registry roots and shared system/Microsoft/class/uninstall/Run registry trees are rejected. Review every proposed match against the current implementation.

`is_protected()` matches case-insensitively against exact roots or backslash-separated children of:

- `C:\Windows`
- `C:\Program Files\Common Files`, `C:\Program Files (x86)\Common Files`
- `C:\ProgramData\Microsoft`
- `C:\Users\<user>\AppData\Roaming\Microsoft`, `C:\Users\<user>\AppData\Local\Microsoft`
- `C:\Users\<user>\Documents`, `Desktop`, `Pictures`, `Videos`, `Music`
- `C:\Users\<user>\.config`, `C:\Users\<user>\.local\share`, `C:\Users\<user>\scoop`

Reject bare token roots, undeclared tokens, `..` traversal, wildcards, UNC paths, and near-miss prefixes crafted to slip past exact-prefix checks.

## Risk guidelines

| Risk | Allowed content | Example |
| --- | --- | --- |
| `safe` | Regenerable caches, logs, crash dumps, temporary files created by the app. Losing them only costs rebuild time. | `%APPDATA%\Code\Cache` |
| `moderate` | App-specific settings, backups, or profiles under a dedicated app directory. Losing them costs user preferences or recovery copies. | `%APPDATA%\Notepad++\backup` |
| `aggressive` | Rejected by `safe_rule()` on load; reserved for future opt-in residual removal. | — |

When a rule mixes paths, use the highest risk of any path. When in doubt, split the rule or drop the path.

## Review and validation

1. Parse the pack as JSON and check the six fields and types.
2. Check unique `id` namespacing and the path-safety rules above.
3. Run `blood check`, `blood lint` and `blood test` in the repo root for code-adjacent changes. `scripts/build.ps1` calls `scripts/sync-config.ps1` first so identity and version stay single-sourced from `bleep.conf`; build from a clean copy with `pwsh -File .\scripts/build.ps1` (see "Build and test" in [README.md](README.md) for prerequisites).
4. After building, run `.\build\bleep-cli.exe --mode deep --json --rules <dir>` on a test host and inspect findings for false positives. Rule paths are checked in the `deep` tier.

## Attribution and license compatibility

- Project code is MIT. Rule packs are accepted under CC-BY-SA-4.0-compatible terms so they can be shared with Winapp2.ini-style collections ([MoscaDotTo/Winapp2](https://github.com/MoscaDotTo/Winapp2), CC-BY-SA-4.0).
- If a rule is adapted from another project, cite the project, file/section, and license in the PR and in a `rules/SOURCES.md` entry; do not add extra keys to rule objects.
- Do not copy GPL-3.0-only CleanerML expressions verbatim into CC-BY-SA-4.0-compatible packs; use them as design reference only ([BleachBit](https://github.com/bleachbit/bleachbit)).
- By submitting, you confirm you have the right to license your contribution under these terms.
