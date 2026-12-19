#!/bin/bash
# Default is a read-only check. All failure injection is confined to private fixtures.
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/../../.." && pwd)
export PYTHONDONTWRITEBYTECODE=1
case "${1:---live}" in
    --live) exec /usr/bin/python3 "$root/integration/session/desktop_health.py" --wait 6 ;;
    --isolated) ;;
    *) echo 'usage: test_ha_recovery.sh [--live|--isolated [output-dir]]' >&2; exit 2 ;;
esac
out=${2:-$(mktemp -d)}
mkdir -p "$out"
for test in "$root"/integration/systemd/tests/test_*.py "$root"/integration/session/{test_recovery_errors,test_recovery_center,test_login,test_im_launch}.py \
            "$root"/apps/ukui-panel-liquid/tests/{launcher_guard_test,session_start_test}.py; do
    /usr/bin/python3 "$test"
done
xvfb-run -a dbus-run-session -- env LQUI_TEST_PRIVATE_BUS=1 /usr/bin/python3 \
    "$root/../fcitx-liquid-panel/tests/tray_lifecycle_test.py" "$root/../fcitx-liquid-panel/build/fcitx-liquid-panel"
env LIQUID_SESSION_ISOLATED=1 QT_SCALE_FACTOR=1 xvfb-run -a -s '-screen 0 1920x1080x24' \
    dbus-run-session -- /usr/bin/python3 "$root/integration/session/test_desktop_trial.py" \
    --fences "$root/apps/ukui-fences/build/ukui-fences" --output "$out"
echo "Isolated tests passed. Evidence: $out (not a real login or a live systemd crash test)"
