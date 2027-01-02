# SPDX-License-Identifier: GPL-3.0-or-later
#
# Upstream's programs for Linux (ARM64 or x64), with what a server without a screen needs around it.
# The image contains no file of Windows: docker/entrypoint.sh has PocketNT's own setup.sh fetch
# Windows from Microsoft into the volume, after the user has accepted Microsoft's terms.
#
# Two images, the second with the layers of the first and one more:
#   (default)      docker/vnc_host.py is the screen, Windows' own WARP draws Direct3D: tag "latest"
#   --target full  also the X server with upstream's window (A1_VIEWER=x11), Mesa's lavapipe (A1_RENDERER=lavapipe)
#                  and ImageMagick: tag "latest-full". A1_PROFILE=upstream needs it.
FROM ubuntu:24.04 AS base

# The archive of upstream's programs for Linux, for ARM64 or for x64. When dist/ holds the one for this
# processor (the workflow builds both from the source in this repository, .github/workflows/docker.yml), that
# one is used. Otherwise upstream's published release of this version is downloaded and checked against
# the checksum for this processor.
ARG POCKETNT_VERSION=0.6.3
ARG POCKETNT_SHA256_ARM64=6d4dc66590bcb3921bdfaf3ff87a89761b44e7e0ea39c3590d59e199fa2acd79
ARG POCKETNT_SHA256_X64=7bd7d6b136b44fee0aecdcfe5130b8aa8f7c6b1c39e5bd967eb601bc9ef563db
ARG TARGETARCH

RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        ca-certificates curl gawk procps python3 python3-numpy websockify \
    && rm -rf /var/lib/apt/lists/*

# noVNC, the viewer for browsers: what the page needs and the licences, from its authors' release. Ubuntu's package is
# 1.3.0 and brings Node.js and ICU, 80 MB that nothing here runs.
ARG NOVNC_VERSION=1.7.0
ARG NOVNC_SHA256=b1003a11b6e6e8d8f7f5e5586daae7f8ca651d8aee0aa155ff9ac841c48f52c6
RUN curl -fsSL --retry 3 -o /tmp/novnc.tgz "https://github.com/novnc/noVNC/archive/refs/tags/v${NOVNC_VERSION}.tar.gz" \
    && echo "$NOVNC_SHA256  /tmp/novnc.tgz" | sha256sum -c - \
    && mkdir -p /usr/share/novnc && tar -xzf /tmp/novnc.tgz -C /usr/share/novnc --strip-components=1 --no-same-owner --wildcards \
        'noVNC-*/app' 'noVNC-*/core' 'noVNC-*/vendor' 'noVNC-*/vnc.html' 'noVNC-*/vnc_lite.html' 'noVNC-*/*.json' \
        'noVNC-*/LICENSE.txt' 'noVNC-*/AUTHORS' 'noVNC-*/docs/LICENSE.*' \
    && rm /tmp/novnc.tgz

RUN --mount=type=bind,source=dist,target=/dist \
    case "${TARGETARCH:-$(dpkg --print-architecture)}" in \
        arm64) cpu=arm64 sum=$POCKETNT_SHA256_ARM64 ;; \
        amd64) cpu=x64 sum=$POCKETNT_SHA256_X64 ;; \
        *) echo "no archive for this processor" >&2; exit 1 ;; \
    esac \
    && if ls /dist/PocketNT-*-linux-$cpu.tar.gz >/dev/null 2>&1; then \
        cp /dist/PocketNT-*-linux-$cpu.tar.gz /tmp/p.tgz && origin="built from this repository's source ($(cat /dist/ORIGIN 2>/dev/null))"; \
    else \
        curl -fsSL -o /tmp/p.tgz "https://github.com/everettjf/PocketNT/releases/download/v${POCKETNT_VERSION}/PocketNT-${POCKETNT_VERSION}-linux-$cpu.tar.gz" \
        && echo "$sum  /tmp/p.tgz" | sha256sum -c - && origin="upstream's release ${POCKETNT_VERSION} for $cpu, sha256 $sum"; \
    fi \
    && tar -xzf /tmp/p.tgz -C /opt && mv /opt/PocketNT-linux-$cpu /opt/pocketnt && rm /tmp/p.tgz \
    && echo "$origin" > /opt/pocketnt/ORIGIN && cat /opt/pocketnt/ORIGIN \
    && userdel -r ubuntu 2>/dev/null; useradd -m -u 1000 -s /bin/bash nt \
    && mkdir -p /data && chown nt:nt /data

# zlib-ng for vnc_host.py, which compresses the picture with it. Ubuntu 24.04 has no package of it for Python; this is its
# authors' wheel, which is an archive that needs no pip, with its licences inside.
ARG ZLIB_NG_SHA256_ARM64=640bb3bdb78ac0323d13062d76dc8d1f73cd9b89811fd73c204affbb0998fdbb
ARG ZLIB_NG_SHA256_X64=69dd8c72c2e04dfefa86a0d71d79cbe5ec918629469cd91b6e55cea4c945f845
RUN files=https://files.pythonhosted.org/packages \
    && case "${TARGETARCH:-$(dpkg --print-architecture)}" in \
        arm64) sum=$ZLIB_NG_SHA256_ARM64 url=$files/6a/2b/f80eec0516a6a99f99521f86b88d46fed8e8fe3cec34d31f50c51888cab9/zlib_ng-1.1.0-cp312-cp312-manylinux2014_aarch64.manylinux_2_17_aarch64.manylinux_2_28_aarch64.whl ;; \
        amd64) sum=$ZLIB_NG_SHA256_X64 url=$files/3a/f0/3be09ace0a317461686f266a8179a39972898bcdd32de7f15e9ffe483559/zlib_ng-1.1.0-cp312-cp312-manylinux2014_x86_64.manylinux_2_17_x86_64.manylinux_2_28_x86_64.whl ;; \
        *) echo "no zlib-ng for this processor" >&2; exit 1 ;; \
    esac \
    && curl -fsSL --retry 3 -o /tmp/zlib_ng.whl "$url" && echo "$sum  /tmp/zlib_ng.whl" | sha256sum -c - \
    && python3 -I -m zipfile -e /tmp/zlib_ng.whl /usr/lib/python3/dist-packages && rm /tmp/zlib_ng.whl \
    && chmod -R a+rX /usr/lib/python3/dist-packages/zlib_ng* && python3 -c 'from zlib_ng import zlib_ng; zlib_ng.compressobj(2)'

COPY docker/entrypoint.sh docker/openbox.xml docker/measure.py docker/vnc_host.py /opt/a1/
COPY LICENSE ADDITIONAL-TERMS.md /opt/a1/

# So that "docker exec" finds the Windows and the screen: pocketnt cmd.exe, pocketnt-desktop FILE.
ENV POCKETNT_ROOT=/data/rootfs DISPLAY=:1 PATH=/opt/pocketnt:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
USER nt
WORKDIR /home/nt
VOLUME /data
EXPOSE 8080 5900
LABEL org.opencontainers.image.source="https://github.com/ptrinh/Win11-OCI-A1" \
      org.opencontainers.image.description="Windows 11 ARM64 programs in a container, made for Oracle Cloud Ampere A1: no GPU, no KVM, a browser or VNC as the screen. Based on PocketNT (github.com/everettjf/PocketNT). Contains no Windows files." \
      org.opencontainers.image.licenses="GPL-3.0-only"
ENTRYPOINT ["/opt/a1/entrypoint.sh"]

FROM base AS full
USER root
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        tigervnc-standalone-server tigervnc-tools openbox \
        x11-utils x11-xserver-utils imagemagick fonts-dejavu-core xkb-data \
        libx11-6 libxext6 libxcursor1 libxi6 libxrandr2 libxfixes3 libxss1 libxkbcommon0 libx11-xcb1 \
        libvulkan1 mesa-vulkan-drivers \
    && rm -rf /var/lib/apt/lists/*
USER nt

# The last one is what is built when no target is named.
FROM base AS default
