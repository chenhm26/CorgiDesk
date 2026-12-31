ARG BASE=ubuntu:22.04
FROM ${BASE} AS base
ENV DEBIAN_FRONTEND=noninteractive LANG=C.UTF-8
# Runtime checks have no Qt, FFmpeg or development packages from the builder.
FROM base AS smoke
RUN apt-get update && apt-get install -y --no-install-recommends \
    python3 xvfb xauth xdotool imagemagick fonts-dejavu-core libgl1 libegl1 \
    libx11-6 libxcb1 libxkbcommon0 xkb-data ca-certificates \
    && rm -rf /var/lib/apt/lists/*

FROM base AS builder
RUN set -eu; . /etc/os-release; \
    case "$ID:$VERSION_ID" in \
        ubuntu:22.04) set -- libqt6svg6-dev g++-12 xvfb xauth ;; \
        debian:12) set -- qt6-svg-dev ;; \
        *) echo "Unsupported builder $ID:$VERSION_ID" >&2; exit 1 ;; \
    esac; \
    apt-get update && apt-get install -y --no-install-recommends "$@" \
    build-essential cmake ninja-build pkg-config python3 python3-cryptography fonts-dejavu-core binutils dpkg-dev desktop-file-utils \
    qt6-base-dev qt6-base-dev-tools qt6-qpa-plugins qt6-wayland qt6-image-formats-plugins \
    libglib2.0-dev libsecret-1-dev libxkbcommon-dev libavcodec-dev libavutil-dev libswscale-dev \
    libasound2-dev zlib1g-dev nettle-dev libgmp-dev libgl-dev libssl3 \
    squashfs-tools librsvg2-bin ca-certificates \
    && rm -rf /var/lib/apt/lists/*
