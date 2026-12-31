#!/usr/bin/env bash
# Build .deb and .rpm for both arches with nfpm from a meson-installed tree.
# Requires: meson, ninja, nfpm, and (cross) toolchains for the target arch.
# VERSION must be set in the environment. Native arch only unless a cross file
# is provided (CI builds arm64 in an arm64 runner/container).
set -euo pipefail

VERSION="${VERSION:?VERSION env required}"
ARCHES="${ARCHES:-amd64}"
mkdir -p dist

for ARCH in $ARCHES; do
  root="pkgroot-${ARCH}"
  rm -rf "$root" "build-${ARCH}"
  # Deterministic layout: prefix=/usr, libdir=lib so plugins land in
  # /usr/lib/NetworkManager (paths referenced absolutely from the .name file).
  CFLAGS="${CFLAGS:-} -ffile-prefix-map=$PWD=." \
    meson setup "build-${ARCH}" --buildtype=release --strip \
    --prefix=/usr --libdir=lib --libexecdir=libexec \
    -Dgnome=true
  meson compile -C "build-${ARCH}"
  DESTDIR="$(pwd)/${root}" meson install -C "build-${ARCH}"

  # nfpm does NOT expand env vars inside contents.src, so stage the per-arch
  # tree into a fixed ./pkgroot that nfpm.yaml references literally.
  rm -rf pkgroot
  cp -a "$root" pkgroot

  ARCH="$ARCH" VERSION="$VERSION" \
    nfpm package -f nfpm.yaml -p deb -t dist/
  ARCH="$ARCH" VERSION="$VERSION" \
    nfpm package -f nfpm.yaml -p rpm -t dist/
done

bash packaging/check-packages.sh dist/*.deb dist/*.rpm

echo "built packages:"
ls -1 dist/
