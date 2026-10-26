# Resource System project rules

Project-specific additions to the workspace style guide. Everything not
named here follows the guide.

## Local reference installation

- The single user reference is `D:\gta stuff\modpacks\gta sa glb`.
  After successful checks keep the latest verified main-branch Release ASI,
  current converter and compatible verified content/textures installed.
- Back up before updates. Roll back failed/incomplete candidates; do not
  restore an old ASI solely because a test started with it. Temporary
  Debug/Profile runs end on the current verified Release. Preserve foreign
  plugins, user mods/IDs, settings and saves. Keep a matching build cache.
- Record source identity, artifact hashes, content origin and actual checks.
  Never fake a cache marker or infer currency from dates/version strings.
- `perf lab glb` is an optional pinned performance/SA-MP experiment, not a
  second reference or a source for downgrading the user installation.
- Follow `D:\gta stuff\dev\_tmp\CODEX-INGAME-TESTS.md` rule 4. Historical
  exact-restore harness cleanup needs a separate verified update step;
  preserve frozen scripts and their evidence.

## Products

- `ResourceSystem.asi` is the plugin. `ResourceConverter.exe` is its
  offline tool: it converts the player's own game files into
  `content` and validates mods. Both take their version from
  `src\version.h`, and both `.rc` files carry a `VERSIONINFO` block with the
  public name as `ProductName`.
- The release archive holds `ResourceSystem.asi`, `ResourceConverter.exe`
  and `README.txt`. The converter ships because every player converts their
  own copy of the game; no Rockstar file is ever distributed.
- The Blender add-on lives in `extras\blender\resource_system` and is not in
  the archive; the README links it. Its version in `bl_info` and
  `blender_manifest.toml` agree.

## Configuration and diagnostics

- The plugin has no INI: its only key would be `log`. The Release build
  writes no log; the Debug build writes `ResourceSystem.log`.
- Modders see errors through `ResourceConverter validate`, which runs the
  loader's own code. A new way for an asset to fail at runtime is reported
  by validate, or documented in `docs\format.md` when validate cannot see
  it.

## Start-up

- `DllMain` makes one patch besides starting the thread: the redirect of the
  `CdStreamInit` probe open (`vfs::RedirectStreamProbe`), a byte-checked
  4-byte store with no locks, loads or logging. Without archives the probe
  read never returns, and only `DllMain` runs before `CdStreamInit` for
  certain. The redirected open waits until the init thread has installed
  every hook or given up, so the hooks are live before RenderWare starts.
  Nothing else is added there.

## Layout

- Game addresses live under `game\`: `addresses.h` and one
  `<area>_addresses.h` per area, because a single header would exceed the
  size limit. No address, pattern or offset is defined outside `game\`.
- `docs\format.md` is the public format specification and
  `docs\modding.md` the modding guide. A change to the format or to what the
  loader accepts updates `format.md` in the same commit, and `modding.md`
  there too wherever it describes the changed behaviour.
- The JSON schema is `src\converter\validate\schemas\gtasa-extras.schema.json`;
  the add-on's copy is identical, and a test checks it.
- `tests\` holds the unit test project; `build.yml` runs it after each
  build.

## Release

- With no INI, `release.yml` checks `src\version.h` against the tag in its
  place. The version-bearing files are `src\version.h`, the `CHANGELOG.md`
  top heading and the README `Release Integrity` example.
- GitHub keeps no attestations for private user-owned repositories, so the
  attest step runs only while the repository is public.
