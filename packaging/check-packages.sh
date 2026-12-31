#!/usr/bin/env bash
# Scan decompressed packages without logging any matched data.
set -euo pipefail
export LC_ALL=C
export BUILD_HOST=$(hostname)

check() {
  perl -0777 -ne '
    die "Empty package stream\n" unless length;
    die "Build metadata found in package\n"
      if m{/(home|root|Users)/|\.debug_info|\.debug_line|\Q$ENV{PWD}\E/}
      || ($ENV{BUILD_HOST} ne "localhost" && index($_, $ENV{BUILD_HOST}) >= 0);
    END { die "No package data\n" unless $. }
  '
}

for pkg in "$@"; do
  case "$pkg" in
    *.deb)
      dpkg-deb --ctrl-tarfile "$pkg" | check
      dpkg-deb --fsys-tarfile "$pkg" | check ;;
    *.rpm)
      check < "$pkg"
      7z x -so "$pkg" | check ;;
    *) exit 1 ;;
  esac
  echo "Checked $pkg"
done
