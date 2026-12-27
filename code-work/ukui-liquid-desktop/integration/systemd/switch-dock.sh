#!/bin/sh
# Three-way dock switch: independent | liquid-panel | native-panel
set -eu
BIN="$HOME/.local/bin"
AUTOSTART="${XDG_CONFIG_HOME:-$HOME/.config}/autostart"
USER_SYSTEMD="${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user"
PANEL_DESKTOP="$AUTOSTART/ukui-panel.desktop"
DOCK_DESKTOP="$AUTOSTART/kylin-liquid-dock.desktop"
SESSION_DESKTOP="$AUTOSTART/ukui-panel-liquid-session.desktop"
HELPER="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)/find_session_pids.py"

import_session() {
    systemctl --user import-environment DISPLAY XAUTHORITY XDG_CURRENT_DESKTOP QT_QPA_PLATFORMTHEME QT_IM_MODULE GTK_IM_MODULE XMODIFIERS LANG 2>/dev/null || true
}

session_pids() {
    python3 "$HELPER" "$1" 2>/dev/null || true
}

stop_kind() {
    python3 "$HELPER" --stop --timeout 2 "$1" >/dev/null 2>&1 || true
}

first_pid() {
    session_pids "$1" | awk 'NF{print; exit}'
}

stop_native_panel() {
    systemctl --user stop ukui-panel-fallback.service 2>/dev/null || true
    stop_kind liquid-supervisor
    stop_kind native-panel
}

stop_independent() {
    systemctl --user stop kylin-liquid-dock.service 2>/dev/null || true
    stop_kind dock
}

set_desktop_hidden() {
    file=$1
    hidden=$2
    if [ ! -f "$file" ]; then
        return 0
    fi
    if grep -q '^Hidden=' "$file"; then
        sed -i "s/^Hidden=.*/Hidden=$hidden/" "$file"
    else
        printf '\nHidden=%s\n' "$hidden" >> "$file"
    fi
}

write_panel_desktop() {
    exec_line=$1
    autorestart=${2:-true}
    mkdir -p "$AUTOSTART"
    cat > "$PANEL_DESKTOP" <<EOF
[Desktop Entry]
Name=ukui-panel
Comment=任务栏
Exec=$exec_line
Terminal=false
Type=Application
Icon=panel
X-UKUI-AutoRestart=$autorestart
OnlyShowIn=UKUI;
NoDisplay=true
X-UKUI-Autostart-Phase=Panel
X-LiquidPanel-Managed=true
EOF
}

current_mode() {
    dock_pid=$(first_pid dock)
    if [ -n "${dock_pid:-}" ]; then
        echo "independent $dock_pid"
        return
    fi
    liquid_pid=$(first_pid liquid-supervisor)
    panel_pid=$(first_pid native-panel)
    if [ -n "${liquid_pid:-}" ] && [ -n "${panel_pid:-}" ]; then
        echo "liquid-panel $liquid_pid $panel_pid"
        return
    fi
    if [ -n "${panel_pid:-}" ]; then
        echo "native-panel $panel_pid"
        return
    fi
    echo "none"
}

usage() {
    echo "usage: kylin-switch-dock --mode independent|liquid-panel|native-panel | --status"
}

mode=${1:-}
arg=${2:-}
case "$mode" in
    --status)
        current_mode
        ;;
    --mode)
        import_session
        case "$arg" in
            independent)
                stop_native_panel
                stop_independent
                set_desktop_hidden "$SESSION_DESKTOP" true
                write_panel_desktop "$BIN/kylin-liquid-dock" false
                set_desktop_hidden "$PANEL_DESKTOP" true
                mkdir -p "$AUTOSTART"
                if [ -f "$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)/kylin-liquid-dock-user.desktop" ]; then
                    install -m 0644 "$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)/kylin-liquid-dock-user.desktop" "$DOCK_DESKTOP"
                elif [ ! -f "$DOCK_DESKTOP" ]; then
                    cat > "$DOCK_DESKTOP" <<EOF
[Desktop Entry]
Type=Application
Name=Kylin Liquid Dock
Exec=systemctl --user --no-block start kylin-liquid-dock.service
OnlyShowIn=UKUI;
NoDisplay=true
X-UKUI-Autostart-Phase=Panel
EOF
                fi
                set_desktop_hidden "$DOCK_DESKTOP" false
                systemctl --user daemon-reload
                systemctl --user enable kylin-liquid-dock.service >/dev/null 2>&1 || true
                systemctl --user start kylin-liquid-dock.service
                sleep 0.5
                current_mode
                ;;
            liquid-panel)
                stop_independent
                stop_native_panel
                systemctl --user disable kylin-liquid-dock.service >/dev/null 2>&1 || true
                set_desktop_hidden "$DOCK_DESKTOP" true
                set_desktop_hidden "$SESSION_DESKTOP" false
                write_panel_desktop "\"$BIN/ukui-panel-liquid\"" true
                set_desktop_hidden "$PANEL_DESKTOP" false
                if [ -x "$BIN/ukui-panel-liquid" ]; then
                    nohup "$BIN/ukui-panel-liquid" --retry-liquid >/dev/null 2>&1 &
                else
                    nohup /usr/bin/ukui-panel >/dev/null 2>&1 &
                fi
                sleep 0.8
                current_mode
                ;;
            native-panel)
                stop_independent
                stop_native_panel
                systemctl --user disable kylin-liquid-dock.service >/dev/null 2>&1 || true
                set_desktop_hidden "$DOCK_DESKTOP" true
                set_desktop_hidden "$SESSION_DESKTOP" true
                write_panel_desktop "/usr/bin/ukui-panel" true
                set_desktop_hidden "$PANEL_DESKTOP" false
                nohup /usr/bin/ukui-panel >/dev/null 2>&1 &
                sleep 0.8
                current_mode
                ;;
            *)
                usage >&2
                exit 2
                ;;
        esac
        ;;
    *)
        usage >&2
        exit 2
        ;;
esac
