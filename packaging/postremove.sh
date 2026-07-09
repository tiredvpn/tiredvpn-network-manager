#!/bin/sh
# Reload D-Bus after removing the system policy file.
set -e

if command -v systemctl >/dev/null 2>&1; then
	systemctl reload dbus 2>/dev/null || systemctl reload dbus.service 2>/dev/null || true
	systemctl reload NetworkManager 2>/dev/null || true
fi

exit 0
