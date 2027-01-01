#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Several Windows machines on one host from ONE installed Windows: each machine is a Docker
# volume that is an overlay of the installed one. What a machine reads and never changes
# (nearly all of Windows, 7 GB) is on disk once and in the host's page cache once; what it
# writes (registry, the user's folder, what it installs) goes to a layer of its own.
#
#   scripts/a1-machines.sh add BASE NAME     make the volume NAME, a machine on top of BASE
#   scripts/a1-machines.sh rm NAME           remove the machine NAME and what it wrote
#   scripts/a1-machines.sh ls                the machines, their base, and what each wrote
#
#   # BASE is the volume of a container that installed Windows and was then stopped:
#   docker run -d --name pocketnt-setup -e ACCEPT_MICROSOFT_LICENSE=yes -v pocketnt-base:/data ghcr.io/ptrinh/pocketnt-oci-a1
#   docker logs -f pocketnt-setup            # until the desktop is up; install in it what every machine shall have
#   docker stop -t 30 pocketnt-setup && docker rm pocketnt-setup
#   scripts/a1-machines.sh add pocketnt-base pocketnt-1
#   scripts/a1-machines.sh add pocketnt-base pocketnt-2
#   docker run -d --name pocketnt-1 ... -v pocketnt-1:/data -p 127.0.0.1:8098:8080 -p 127.0.0.1:5908:5900 ghcr.io/ptrinh/pocketnt-oci-a1
#
# Rules that follow from the base being shared:
#   - Once a machine exists, NO container may mount BASE itself any more: changing the lower
#     layer of a mounted overlay is not allowed by Linux and the machines would see torn
#     files. "add" refuses while a container uses BASE. To change the base: remove the
#     machines, start a container on BASE, change it, stop it, make the machines again.
#   - A machine that updates Windows or PocketNT's drivers (a newer image) gets the changed
#     files in its own layer: it works, and that part is then no longer shared.
#   - Each machine gets a MachineGuid and a drive serial number of its own at its first start
#     (docker/entrypoint.sh). The computer's name (POCKETNT), the user's name and the
#     installed license state are the base's in every machine.
#
# Hard links, which the same script of iDroid-OCI-A1 uses for macOS, are not used here: a
# Windows program may write into any file of drive C: in place, and that would change the
# file in every machine. An overlay copies the file into the machine's layer first.
#
# Needs: Docker with the "local" volume driver on a Linux host whose kernel has overlayfs
# (every Docker host has), the volumes on a file system that overlayfs takes as upper layer
# (ext4, xfs: yes), and the right to run docker. Nothing is changed on the host outside
# Docker's own volumes.
set -euo pipefail

IMAGE="${A1_IMAGE_NAME:-ghcr.io/ptrinh/pocketnt-oci-a1:latest}"
die() { echo "a1-machines: $*" >&2; exit 1; }
name_ok() { case "$1" in ""|*[!a-zA-Z0-9_.-]*) die "bad name: $1" ;; esac; }
mountpoint() { docker volume inspect -f '{{.Mountpoint}}' "$1"; }

add() {
  local base="$1" name="$2" lower layer
  name_ok "$base"; name_ok "$name"
  docker volume inspect "$base" >/dev/null 2>&1 || die "no volume $base"
  docker volume inspect "$name" >/dev/null 2>&1 && die "the volume $name exists"
  [ "$(docker volume inspect -f '{{index .Options "type"}}' "$base" 2>/dev/null)" != overlay ] || die "$base is itself a machine; name the installed volume"
  [ -z "$(docker ps -q --filter "volume=$base")" ] || die "a running container uses $base: stop it first (see the rules at the head of this file)"
  lower="$(mountpoint "$base")"
  case "$lower" in *[:,\\]*) die "Docker keeps $base at a path with ':' or ',' in it, which overlay options cannot name" ;; esac
  # The machine's own layer: a plain volume with the two folders overlayfs wants, owned like the base.
  docker volume create --label a1.machine.layer-of="$name" "$name-layer" >/dev/null
  docker run --rm --user 0 --entrypoint sh -v "$base:/base:ro" -v "$name-layer:/layer" "$IMAGE" -c '
    [ -d /base/rootfs/Windows ] || { echo "no installed Windows in the base (rootfs/Windows)" >&2; exit 1; }
    owner=$(stat -c %u:%g /base/rootfs)
    mkdir -p /layer/upper/state /layer/work && : > /layer/upper/state/a1-new-identity
    chown "$owner" /layer/upper /layer/upper/state /layer/upper/state/a1-new-identity
    chmod "$(stat -c %a /base)" /layer/upper; chmod "$(stat -c %a /base/state 2>/dev/null || echo 755)" /layer/upper/state' \
    || { docker volume rm "$name-layer" >/dev/null; die "the layer was not made"; }
  layer="$(mountpoint "$name-layer")"
  docker volume create --driver local --label a1.machine.base="$base" \
    --opt type=overlay --opt device=overlay \
    --opt "o=lowerdir=$lower,upperdir=$layer/upper,workdir=$layer/work" "$name" >/dev/null
  echo "made $name on $base: run a container with  -v $name:/data"
}

remove() {
  local name="$1"
  name_ok "$name"
  [ -n "$(docker volume inspect -f '{{index .Labels "a1.machine.base"}}' "$name" 2>/dev/null)" ] || die "$name is not a machine made by this script"
  [ -z "$(docker ps -aq --filter "volume=$name")" ] || die "a container still has $name: docker rm it first"
  docker volume rm "$name" >/dev/null
  docker volume rm "$name-layer" >/dev/null
  echo "removed $name and what it wrote"
}

list() {
  local v base
  for v in $(docker volume ls -q --filter label=a1.machine.base); do
    base="$(docker volume inspect -f '{{index .Labels "a1.machine.base"}}' "$v")"
    echo "$v  on $base  wrote $(docker run --rm --user 0 --entrypoint sh -v "$v-layer:/layer:ro" "$IMAGE" -c 'du -sm /layer/upper | cut -f1') MB  $(docker ps --filter "volume=$v" --format 'used by {{.Names}}')"
  done
}

case "${1:-}" in
  add) [ "$#" = 3 ] || die "add BASE NAME"; add "$2" "$3" ;;
  rm) [ "$#" = 2 ] || die "rm NAME"; remove "$2" ;;
  ls) list ;;
  *) sed -n '3,21p' "$0" >&2; exit 2 ;;
esac
