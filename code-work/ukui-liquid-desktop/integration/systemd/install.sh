#!/bin/sh
# Install Phase 1 systemd --user units, watchdog, and XDG autostart bridges.
set -eu
case "${1:-}" in
    ''|--fences-only) ;;
    *) echo 'usage: install.sh [--fences-only]' >&2; exit 2 ;;
esac
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
USER_SYSTEMD="${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user"
AUTOSTART="${XDG_CONFIG_HOME:-$HOME/.config}/autostart"
BIN="$HOME/.local/bin"

HELPERS="$HOME/.local/libexec/ukui-liquid-desktop"
install -d "$USER_SYSTEMD" "$AUTOSTART" "$BIN" "$HELPERS"
install -m 0755 "$ROOT/../session/session_bridge.py" "$ROOT/../session/desktop_health.py" "$HELPERS/"
install -m 0644 "$ROOT/ukui-fences-native.service" "$ROOT/ukui-fences-takeover.service" "$ROOT/kylin-liquid-login-check.service" "$USER_SYSTEMD/"
install -m 0755 "$ROOT/ukui-fences-watchdog.py" "$BIN/ukui-fences-watchdog.py"
install -m 0644 "$ROOT/ukui-fences.service" "$USER_SYSTEMD/ukui-fences.service"
install -m 0644 "$ROOT/ukui-fences-fallback.service" "$USER_SYSTEMD/ukui-fences-fallback.service"
install -m 0644 "$ROOT/ukui-fences-user.desktop" "$AUTOSTART/ukui-fences.desktop"
/usr/bin/python3 -B "$ROOT/../session/install_recovery.py"
if [ "${1:-}" = --fences-only ]; then
    systemctl --user daemon-reload
    systemctl --user enable ukui-fences.service >/dev/null
    exit 0
fi
/usr/bin/python3 -B "$ROOT/../session/install_im_launch.py"
/usr/bin/python3 -B "$ROOT/../peony/install-user.py"
install -m 0644 "$ROOT/fcitx-liquid-panel.service" "$USER_SYSTEMD/fcitx-liquid-panel.service"
install -m 0644 "$ROOT/fcitx-liquid-panel-user.desktop" "$AUTOSTART/fcitx-liquid-panel.desktop"
install -m 0644 "$ROOT/kylin-liquid-dock.service" "$USER_SYSTEMD/kylin-liquid-dock.service"
install -m 0644 "$ROOT/ukui-panel-fallback.service" "$USER_SYSTEMD/ukui-panel-fallback.service"
install -m 0755 "$ROOT/find_session_pids.py" "$BIN/find_session_pids.py"
install -m 0755 "$ROOT/switch-dock.sh" "$BIN/kylin-switch-dock"
# Updating Fences must not change the user's current panel selection.
if [ ! -e "$AUTOSTART/kylin-liquid-dock.desktop" ]; then
    install -m 0644 "$ROOT/kylin-liquid-dock-user.desktop" "$AUTOSTART/kylin-liquid-dock.desktop"
fi

systemctl --user daemon-reload
systemctl --user enable ukui-fences.service fcitx-liquid-panel.service >/dev/null

echo "Installed Kylin-LQUI user units:"
echo "  $USER_SYSTEMD/ukui-fences-takeover.service"
echo "  $USER_SYSTEMD/kylin-liquid-login-check.service"
echo "  $USER_SYSTEMD/ukui-fences.service"
echo "  $USER_SYSTEMD/ukui-fences-fallback.service"
echo "  $USER_SYSTEMD/fcitx-liquid-panel.service"
echo "  $USER_SYSTEMD/ukui-peony-blur-compat.service"
echo "  $USER_SYSTEMD/kylin-liquid-dock.service"
echo "  $USER_SYSTEMD/ukui-panel-fallback.service"
echo "  $BIN/ukui-fences-watchdog.py"
echo "  $BIN/find_session_pids.py"
echo "  $BIN/kylin-switch-dock"
echo "Autostart bridges:"
echo "  $AUTOSTART/ukui-fences.desktop"
echo "  $AUTOSTART/fcitx-liquid-panel.desktop"
echo "  $AUTOSTART/ukui-peony-blur-compat.desktop"
echo "  $AUTOSTART/kylin-liquid-dock.desktop"
