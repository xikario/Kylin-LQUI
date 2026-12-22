#!/bin/sh
# Opt-in UKUI X11 login fix for a single 1920x1200 internal panel. Do not
# install globally. Remember the EDID locally, never in the source tree.
set -eu
export LC_ALL=C
case ":${XDG_CURRENT_DESKTOP:-}:" in *:UKUI:*) ;; *) exit 0 ;; esac
[ -n "${DISPLAY:-}" ] && [ "${XDG_SESSION_TYPE:-x11}" = x11 ] || exit 0
[ "$#" = 1 ] && [ "${#1}" = 64 ] || exit 2
# Allow the monitor daemon to finish applying its preferred scale at login.
sleep 3
outputs=$(xrandr --query | awk '$2=="connected" {print $1,$3,$4}')
[ "$outputs" = 'eDP-1 primary 1920x1200+0+0' ] || exit 0
set -- "$1" /sys/class/drm/card*-eDP-1/edid
[ "$#" = 2 ] && [ -r "$2" ] || exit 0
actual=$(sha256sum "$2")
[ "${actual%% *}" = "$1" ] || exit 0
schema=org.ukui.SettingsDaemon.plugins.xsettings
# Only undo this model's observed 125% auto-selection. Never poll or restart
# the user's apps. Removing the autostart entry restores normal UKUI policy.
[ "$(gsettings get "$schema" scaling-factor)" = 1.25 ] || exit 0
gsettings set "$schema" scaling-factor 1.0
[ "$(gsettings get "$schema" scaling-factor)" = 1.0 ]
