#!/usr/bin/env bash
# Stage 6 test: run the engine as a temporary systemd user service (nothing is
# installed), kill it hard, and check systemd restarts it with settings intact;
# then check the "restart engine" command. Uses a throwaway settings folder.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/../.."
ENGINE="${1:-$HOME/.cache/spudmix-build/spudmix-engine}"
CFG="$(mktemp -d)"
UNIT="spudmix-test"
cleanup() { systemctl --user stop "$UNIT" 2>/dev/null || true; systemctl --user reset-failed "$UNIT" 2>/dev/null || true; rm -rf "$CFG"; }
trap cleanup EXIT
systemd-run --user --unit="$UNIT" -p Restart=always -p RestartSec=1 --setenv=XDG_CONFIG_HOME="$CFG" "$ENGINE" --quiet --service >/dev/null
python3 -I - <<'EOF'

import os, sys, time, subprocess
sys.path.insert(0, os.path.join(os.getcwd(), "tests/integration")); import spudmix_testlib as t
check = t.Checker()
def wait_client(timeout=10):
    end = time.time() + timeout
    while time.time() < end:
        try:
            return t.Client()
        except Exception:
            time.sleep(0.3)
    raise TimeoutError("engine did not come back")
def pid():
    return subprocess.run(["systemctl","--user","show","-p","MainPID","--value","spudmix-test"],capture_output=True,text=True).stdout.strip()
c = wait_client()
info = c.call({"cmd":"engine_info"})
check(info["service"] is True and info["version"] == "0.6.0", f"running as a service, version {info['version']}")
c.call({"cmd":"set_strip","strip":"V2","gain_db":-13.5,"mute":True,"fx":{"reverb":3}})
time.sleep(2.6)  # auto-save interval
p1 = pid(); os.kill(int(p1), 9)
print(f"killed engine pid {p1} with SIGKILL")
time.sleep(1.5)
c = wait_client()
p2 = pid()
v2 = next(s for s in c.call({"cmd":"get_state"})["state"]["strips"] if s["name"] == "V2")
check(p2 != p1, f"systemd restarted it (new pid {p2})")
check(v2["gain_db"] == -13.5 and v2["mute"] and v2["fx"]["reverb"] == 3, "settings restored after the crash")
r = c.call({"cmd":"restart_engine"})
check(r["ok"] and r["restarting"], "restart_engine accepted")
time.sleep(1.0)
c = wait_client()
check(pid() not in (p2, "0", ""), "engine came back after a requested restart")
check(next(s for s in c.call({"cmd":"get_state"})["state"]["strips"] if s["name"] == "V2")["gain_db"] == -13.5, "settings kept across restart")
sys.exit(check.finish())
EOF
