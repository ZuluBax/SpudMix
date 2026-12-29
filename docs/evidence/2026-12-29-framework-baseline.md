# 2026-12-29: framework baseline (ISO 27001 / SOC 2 / HIPAA alignment)

Done by Claude Code for the owner. First pass; nothing was backdated.

## Checked (read-only)
- Read `src/api/ControlServer.cpp` and `RemoteApi.cpp`: Unix control socket in a 0700 folder with a 0600 socket (umask, no race); TCP remote API off by default, 127.0.0.1 default, token at least 16 (generated 32) characters, constant-time token comparison, 4 clients, token commands blocked remotely; text commands over VBAN need an allowed sender IP.
- Read `docs/ARCHITECTURE.md` section 7 (security notes).

## Not run
- The build and test suite need the `spudmix-dev` container; they were not run in this pass, so no test result is claimed.
- Dependency vulnerability scan of the system libraries (Qt, PipeWire, nlohmann_json): not done.

## Changed
- Added `docs/SECURITY.md` and `docs/SECURITY_POLICIES.md`. No code changed.
