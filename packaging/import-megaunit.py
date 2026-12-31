#!/usr/bin/python3
"""Provision the system Megaunit profile for the invoking desktop user."""
import argparse
import hmac
import ipaddress
import os
from pathlib import Path
import pwd
import re
import subprocess
import tomllib
import uuid

import dbus


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument('--temporary-test', action='store_true')
    test = parser.parse_args().temporary_test
    user = pwd.getpwuid(int(os.environ['SUDO_UID'])).pw_name
    base = Path('/etc/tiredvpn')
    servers = tomllib.loads((base / 'megaunit.toml').read_text())['servers']
    gateway = f"{ipaddress.IPv4Address(servers[0]['address'])}:{int(servers[0]['port'])}"
    env = (base / 'megaunit.env').read_text().rstrip()
    if not re.fullmatch(r'TIREDVPN_SECRET=[a-zA-Z0-9_+=/-]+', env):
        raise SystemExit('Unsupported environment format')
    uid = str(uuid.uuid4())
    name = 'Megaunit-test' if test else 'Megaunit'
    if name in subprocess.check_output(['nmcli', '-g', 'NAME', 'con', 'show'], text=True).splitlines():
        raise SystemExit('Profile already exists')
    routes = '1.0.0.1/32'
    if not test:
        command = subprocess.check_output(['systemctl', 'show', 'tiredvpn-megaunit', '-p', 'ExecStart', '--value'], text=True)
        match = re.search(r'-tun-routes[ =]([^ ;]+)', command)
        if not match:
            raise SystemExit('No split routes found')
        networks = [ipaddress.IPv4Network(cidr, strict=False) for cidr in match[1].split(',')]
        if any(not net.prefixlen for net in networks):
            raise SystemExit('Expected split routing')
        routes = ','.join(map(str, networks))
    message = f'megaunit-v1\n{uid}\n{gateway}\n{routes}'
    token = hmac.digest(env.split('=', 1)[1].encode(), message.encode(), 'sha256').hex()
    nm = 'org.freedesktop.NetworkManager'
    settings = dbus.Interface(dbus.SystemBus().get_object(nm, '/org/freedesktop/NetworkManager/Settings'), nm + '.Settings')
    profile = {
        'connection': {'id': name, 'uuid': uid, 'type': 'vpn', 'autoconnect': False,
                       'permissions': dbus.Array([f'user:{user}:'], signature='s')},
        'vpn': {'service-type': nm + '.tiredvpn',
                'data': dbus.Dictionary({'server': 'megaunit', 'gateway': gateway, 'routes': routes}, signature='ss'),
                'secrets': dbus.Dictionary({'secret': token}, signature='ss')},
        'ipv4': {'method': 'auto', 'never-default': True, 'ignore-auto-dns': True},
        'ipv6': {'method': 'disabled', 'never-default': True},
    }
    add = settings.AddConnectionUnsaved if test else settings.AddConnection
    add(profile)
    print(uid)


if __name__ == '__main__':
    main()
