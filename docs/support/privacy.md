# Privacy and update checks

Cliptiq must not upload diagnostics, usage analytics or crash reports on any platform. Do not add a telemetry SDK, a reporting endpoint or a setting to enable uploads. The retired `t09.diagnostics` preference has no effect, regardless of its stored value.

Cliptiq must not generate or export local diagnostic reports. Keep error messages limited to the operation that failed. Files saved by users of previous versions remain untouched.

Linux automatic checks default OFF. Linux opt-in checks request only the fixed project release Atom URL over system TLS; no payload, history, snippets, machine identifier or query parameters are attached. The server/proxy naturally observes the network address and versioned Cliptiq user agent. The parser accepts at most128KiB, fixed project release links and stable three-component versions. This feed is an **unverified availability hint**, not cryptographic release authentication. No code is downloaded, executed or installed by this metadata worker.

Windows checks the ten latest GitHub releases daily by default for new profiles. Existing preferences are preserved. Settings → Updates controls the schedule. Requests use the system proxy and TLS, a versioned Cliptiq user agent and no cookies or clipboard data. GitHub sees the network address. The available and last offered tags are cached in the current user's registry. With confirmation, the per-user x64 installation downloads the executable and its detached signature from GitHub release storage and verifies them locally before restarting.

After a click on Update, Sparkle requests the selected tag’s architecture-specific signed feed and update archive from GitHub Releases. System profiling and release-note downloads are disabled. Cliptiq handles discovery and scheduling. Base macOS checks the ten most recent GitHub Releases daily by default, preserving existing settings. Disable checks or change the interval in Settings → Updates. The ephemeral request to api.github.com uses a Cliptiq version user agent, no saved credentials, cookies or clipboard data, and a 128 KiB response limit. GitHub receives the network address. Only the available and last offered tags are cached in user defaults. Opening a release requires explicit confirmation.

Source capture filtering remains governed by [POLICY.md](../../core/POLICY.md). T15 does not change capture, preview/OCR or migration ownership policy. Manual T04–T14 acceptance stays OPEN; no T16 work is included.
