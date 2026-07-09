#!/bin/sh
# Reload D-Bus so the new system policy applies, and nudge NetworkManager to
# rescan VPN plugins so "TiredVPN" shows up without a reboot.
set -e

if command -v systemctl >/dev/null 2>&1; then
	systemctl reload dbus 2>/dev/null || systemctl reload dbus.service 2>/dev/null || true
	# NM re-reads .name files on SIGHUP / restart; a reload is enough on modern NM.
	systemctl reload NetworkManager 2>/dev/null || true
fi

exit 0
