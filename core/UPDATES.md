# T15 update contract

Use **Settings → Updates → Check for Updates** for an immediate check, even when scheduled checks are disabled. The button uses the same provider as the tray command. It does not apply unsaved settings or install an update without confirmation.

## GitHub Releases on macOS

Base builds check the public GitHub Releases API at every startup when automatic checks are enabled and periodically while running. A right-click on the menu bar icon allows a manual check. The highest stable version among the ten latest entries turns the icon blue and triggers one automatic offer per tag. Declining leaves the Update action in the menu. Network errors retain the cached indicator. Installing the advertised version clears it. Clicking Update starts Sparkle for the selected tag on builds with the framework. A signed appcast and matching signed ZIP are required. The installer checks for unsaved snippet edits before relaunch. Builds without the framework open the release page instead.

Run `python3 tools/prepare-macos-updates.py` with Python 3.12+ and Xcode before `cmake --preset release`. The build picks up the pinned patched framework and embeds the public key. The private Ed25519 key stays in macOS Keychain under the account `io.github.hydrock.Cliptiq.updates`. Preserve this key across releases. The app requests `appcast-arm64.xml` or `appcast-x86_64.xml` from the selected GitHub tag. The release script signs each feed and the matching ZIP. Each archive must fit the 5 MiB limit.

For a new release bump PROJECT_VERSION in CMakeLists.txt, build and notarize Cliptiq.app, staple the ticket and complete the existing release checklist. Set CLIPTIQ_SIGNER_SHA256 to the trusted publisher certificate fingerprint. Run `python3 tools/publish-macos-release.py /path/to/Cliptiq.app` for a local check. After pushing the matching vMAJOR.MINOR.PATCH tag, run the same command with `--publish` using an authenticated GitHub CLI. This creates a stable release with the verified macOS ZIP and generated notes. Use a universal bundle to support both Intel and Apple silicon.

## Windows x64

The per-user installation at `%LOCALAPPDATA%\Programs\Cliptiq\Cliptiq.exe` checks the ten latest GitHub releases on every startup when automatic checks are enabled and once per configured interval. The default interval is 24 hours. Hourly, weekly and 30-day checks are also available. Manual checks reset the timer. If the GitHub API returns HTTP 403 or 429, Windows checks the latest stable release redirect and both asset sizes via HTTPS HEAD. The same signature verification is required before installation. Existing preferences are preserved. Right-click the tray icon to check manually. Only stable releases with both uploaded Windows assets qualify. The blue icon and Update action remain after dismissal. The registry under HKCU\Software\Hydrock\Cliptiq\Updates stores the available and last offered tags. An automatic offer appears once per tag. Portable and packaged copies open the release page instead of replacing files.

For each release bump PROJECT_VERSION, configure and rebuild the x64 application from the matching source, then run `pwsh -File tools/sign-windows-release.ps1 -BuildDirectory out/your-build` on the signing PC. Use only trusted builds. Upload both generated files to `windows-vX.Y.Z` for Windows-only releases. Use `vX.Y.Z` only for a shared release with macOS assets, since existing macOS clients check stable version tags without filtering for platform.

* `Cliptiq-X.Y.Z-Windows-x64.exe` is the standalone application (maximum 5 MiB).
* `Cliptiq-X.Y.Z-Windows-x64.exe.sig` is the 64-byte P1363 ECDSA P-256 signature over SHA-256 of the ASCII filename, LF byte and exact executable bytes.

The private CNG key `Cliptiq.Windows.x64.Updates.v1` is non-exportable and belongs to the Windows user who created it. Keep this account and computer available. Rotate the pinned public key through an update signed by the old key before retiring the machine. Losing access requires a manual reinstall. This signature is independent of Authenticode.

After confirmation the app downloads both assets, checks the pinned signature, asks the editor to close, and releases the session and database. It verifies again before writing, keeps the old image as Cliptiq.exe.previous, and compares the replacement under a read lock before launching. Launch failure or exit within three seconds triggers an attempt to restore the previous file. Restart it manually after rollback. This cannot recover from arbitrary power loss or later crashes.

## Provider contracts

See [delivery routes and bounded SDK build](../packaging/updates/README.md), [privacy](../docs/support/privacy.md), [measured results](../docs/support/t15-results.md) and [manual acceptance](../tests/manual/updates.md).

`check_update(UpdateProvider&, UpdateChannel, current_version, UpdateTarget)` returns authenticated `UpdateInfo`; `apply_update` validates/re-authenticates immediately before a trusted provider delegates installation. The provider is trusted application code, not an untrusted plugin or a boolean read from the feed. Metadata alone is never authenticity. The supplied base application uses repository metadata only for availability and never sends it to an installer. The Windows per-user path above verifies signed application bytes directly.

Version format is strict unsigned canonical MAJOR.MINOR.PATCH, no leading zeros/build/prerelease suffix, components≤UINT32_MAX. Stable hints ignore non-stable tags and choose the highest newer supported version, independent of publish order. Unknown channel/target/route, zero/oversized package, malformed version, unapproved URL or missing signing metadata rejects. Policy-provider tests cover offline/timeout, invalid/missing signature, wrong platform/arch, downgrade, size ceiling, cancellation and no package-managed overwrite. Native Authenticode and SDK CLI fixtures separately exercise real cryptographic verifiers.

Settings keys: updates_auto (macOS and Windows default 1, others 0), updates_interval (3600/86400/604800/2592000, default 86400). update.last_attempt is stored outside t09.* so Apply does not reset it; failures are attempts, not success. Future/invalid timestamps fail conservatively. Current version and attempt/status are visible in the menu/settings status. Native menu actions cover manual checks and downloads. Linux workers poll the fixed project Atom feed only on manual action or opt-in schedule; no network by default/smoke. Cliptiq owns scheduling. Sparkle starts only after the user chooses to update.

Both Sparkle downloader targets compile a SHA-pinned narrow source patch: ephemeral uncached NSURLSession,20s resource timeout,128KiB temporary appcast and5MiB persistent update retained-byte limits, checked before append even for unknown length. Only complete bounded archives are written inside a private exclusive directory. The upstream installer/Ed25519 verification is unchanged. The memory ceiling describes retained application response data, not total NSURLSession/process RSS. A native synthetic transport fixture demonstrates RED with original source and GREEN with bounded source, including a valid response and both oversized modes. A real configured feed/update installation remains manual acceptance.

Portable Windows/Linux unattended installation is not implemented; package-manager files are never overwritten. No hidden update/rollback helper is fetched after installation. Windows optional verification utility inspects trust plus exact publisher certificate pin but never launches code. Production identities, own appcast, signed installers/repositories, actual cancellation/relaunch/rollback and clean-system verification remain OPEN. T16 is excluded.

The updater must not generate, export or upload diagnostic reports. See the [privacy policy](../docs/support/privacy.md).
