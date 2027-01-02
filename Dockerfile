# SPDX-License-Identifier: GPL-3.0-or-later
#
# Upstream's programs for Linux (ARM64 or x64), with what a server without a screen needs around it:
# an X server that is a VNC server, a viewer for browsers and a window manager for one window.
# The image contains no file of Windows: docker/entrypoint.sh has PocketNT's own setup.sh fetch
# Windows from Microsoft into the volume, after the user has accepted Microsoft's terms.
FROM ubuntu:24.04

# The archive of upstream's programs for Linux, for ARM64 or for x64. When dist/ holds the one for this
# processor (the workflow builds both from the source in this repository, .github/workflows/docker.yml), that
# one is used. Otherwise upstream's published release of this version is downloaded and checked against
# the checksum for this processor.
ARG POCKETNT_VERSION=0.6.3
ARG POCKETNT_SHA256_ARM64=6d4dc66590bcb3921bdfaf3ff87a89761b44e7e0ea39c3590d59e199fa2acd79
ARG POCKETNT_SHA256_X64=7bd7d6b136b44fee0aecdcfe5130b8aa8f7c6b1c39e5bd967eb601bc9ef563db
ARG TARGETARCH

RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        ca-certificates curl gawk procps python3 python3-numpy \
        tigervnc-standalone-server tigervnc-tools openbox novnc websockify \
        x11-utils x11-xserver-utils imagemagick fonts-dejavu-core xkb-data \
        libx11-6 libxext6 libxcursor1 libxi6 libxrandr2 libxfixes3 libxss1 libxkbcommon0 libx11-xcb1 \
        libvulkan1 mesa-vulkan-drivers \
    && rm -rf /var/lib/apt/lists/*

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
