# SPDX-License-Identifier: GPL-3.0-or-later
#
# PocketNT's Linux archive for ARM64, unchanged, with what a server without a screen needs around it:
# an X server that is a VNC server, a viewer for browsers and a window manager for one window.
# The image contains no file of Windows: docker/entrypoint.sh has PocketNT's own setup.sh fetch
# Windows from Microsoft into the volume, after the user has accepted Microsoft's terms.
FROM ubuntu:24.04

ARG POCKETNT_VERSION=0.5.7
ARG POCKETNT_SHA256=cdf58a2c0e13b778c73c22467884c19bf75a4b6aeb8f3e011b2f7b5995bff897

RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        ca-certificates curl gawk procps python3 python3-numpy \
        tigervnc-standalone-server tigervnc-tools openbox novnc websockify \
        x11-utils x11-xserver-utils imagemagick fonts-dejavu-core xkb-data \
        libx11-6 libxext6 libxcursor1 libxi6 libxrandr2 libxfixes3 libxss1 libxkbcommon0 libx11-xcb1 \
        libvulkan1 mesa-vulkan-drivers \
    && rm -rf /var/lib/apt/lists/*

RUN curl -fsSL -o /tmp/p.tgz "https://github.com/everettjf/PocketNT/releases/download/v${POCKETNT_VERSION}/PocketNT-${POCKETNT_VERSION}-linux-arm64.tar.gz" \
    && echo "${POCKETNT_SHA256}  /tmp/p.tgz" | sha256sum -c - \
    && tar -xzf /tmp/p.tgz -C /opt && mv /opt/PocketNT-linux-arm64 /opt/pocketnt && rm /tmp/p.tgz \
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
LABEL org.opencontainers.image.source="https://github.com/ptrinh/PocketNT-OCI-A1" \
      org.opencontainers.image.description="Unchanged PocketNT (github.com/everettjf/PocketNT) in a container for Oracle Cloud Ampere A1: no GPU, no KVM, a browser or VNC as the screen. Contains no Windows files." \
      org.opencontainers.image.licenses="GPL-3.0-only"
ENTRYPOINT ["/opt/a1/entrypoint.sh"]
