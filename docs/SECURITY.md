# Security review: SpudMix

Last pass: 2026-12-29 (read-only code review; the build and tests were not run). Scope: a Linux desktop mixer (C++, Qt, PipeWire). No accounts, database, cookies, uploads or payments. Network features are optional and off by default. HIPAA does not apply (no health data). Built to align with ISO 27001, SOC 2 and HIPAA controls; **not certified or audited**.

| # | Check | Status | Notes |
|---|---|---|---|
| 1, 9 | Authentication, admin | OK | Local socket: only the same Linux user (0700 folder, 0600 socket). Remote API: token required before any command (`ControlServer::authorise`); token commands cannot be used remotely. |
| 2, 11 | Keys and secrets | OK | Token is generated from random bytes, at least 32 characters, held in the user's config file. **Open:** confirm the config file mode is 0600. |
| 3, 10 | Database, queries | N/A | No database. |
| 4 | HTTPS | **Open (accepted)** | The remote API and VBAN are plain TCP/UDP with no TLS. Documented as trusted-LAN only. Keep bind on 127.0.0.1 unless needed; consider an SSH tunnel for remote use. |
| 6 | Validation | OK | Line length 64 KiB, JSON parsed without exceptions, queue cap 1 MiB, `bind` must be an IPv4 address, text commands over VBAN need an allowed sender IP. Fuzz tests: not found in this review. |
| 7 | XSS | N/A | Desktop app. |
| 8 | Log suspicious activity | **Open** | Wrong-token attempts get an error reply but are not logged or rate-limited. A 32-character random token makes guessing impractical, but log failed auth attempts and add a short delay. |
| 12 | Rate limiting | Open | See 8. Client count is capped (4 remote, 8 local). |
| 13-16, 18, 19, 23 | Web checks | N/A | No web server. |
| 20 | Debug | Not checked | |
| 21 | Dependencies | Not run | Qt, PipeWire, nlohmann_json come from the container's distribution; run its security updates. |
| 24 | Git history | Not run | `gitleaks git` (public repo): run before the next push. |
| 25 | Revoke leaked keys | Not needed | None known. |
| 26, 27 | Review and report | Partly | Code review only. Tests exist (`tests/`, including integration and ASAN folders) but were not run today. |

## Framework alignment (ISO 27001 / SOC 2 / HIPAA), first pass 2026-12-29

| # | Control | Status | Notes |
|---|---|---|---|
| 1 | Least privilege | OK | Per-user socket; remote off by default. |
| 2 | MFA | Open: needs the user | GitHub account. |
| 3, 5 | Session timeout, unique IDs | N/A | Local desktop tool. |
| 4 | Access reviews | Open: needs the user | Due 2027-06-29. |
| 6 | Data classification | Done | Token = secret; settings = non-sensitive. |
| 7 | Encryption | Open (accepted) | See check 4. |
| 8 | Minimum necessary | OK | No telemetry. |
| 9 | Retention and deletion | OK | Local files. |
| 10 | Backups | N/A | Settings are plain files. |
| 11 | Change control | Partly | Git on GitHub, tests exist; no CI (`.github` missing). |
| 12 | Audit logging | Open | Failed remote auth not logged (check 8). |
| 13 | Monitoring | N/A | Desktop tool. |
| 14 | Vulnerability management | Open | See check 21. |
| 15 | Incident response | Done | `docs/SECURITY_POLICIES.md` section 6. |
| 16 | Continuity | OK | Rebuild from source. |
| 17 | Clean builds | Partly | Built in a fixed container. |
| 18 | Risk register | Done | Below. |
| 19 | Vendor review | OK | Open-source libraries only. |
| 20 | Asset inventory | Done | Engine, GUI, config, GitHub repo, dev container. |
| 21 | Policies | Done | `docs/SECURITY_POLICIES.md`. |
| 22 | Device hygiene | Open: needs the user | Disk encryption. |
| 23 | Physical | N/A | |

### Risk register (reviewed 2026-12-29, next review 2027-06-29)

| Risk | Likelihood | Impact | Control | Status |
|---|---|---|---|---|
| Someone on the LAN uses the remote API or VBAN when enabled | Low | Medium | Off by default, token, allowed-IP for text | Partly: no TLS, no failed-auth log |
| Token read from a world-readable config file | Low | Medium | Per-user home directory | Open: confirm 0600 |
| Memory bug in packet parsing | Low | Medium | Validation, ASAN tests exist | Open: run tests and fuzz |
