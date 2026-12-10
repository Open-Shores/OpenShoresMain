FROM debian:13-slim AS toolchain

ARG DEBIAN_FRONTEND=noninteractive
ARG MXE_COMMIT=a5e9fac6b46ef9d96b78094aaf4e737a2b09d848
ARG MXE_OPENAL_COMMIT=6e368a5537941472b1940d575be8e11f4a380bfc
ARG MXE_TARGET=x86_64-w64-mingw32.shared

RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        autoconf \
        automake \
        autopoint \
        bash \
        bison \
        bzip2 \
        ca-certificates \
        cmake \
        flex \
        g++ \
        g++-multilib \
        gettext \
        git \
        gperf \
        intltool \
        libc6-dev-i386 \
        libclang-dev \
        libgdk-pixbuf-2.0-dev \
        libgl-dev \
        libltdl-dev \
        libpcre2-dev \
        libssl-dev \
        libtool-bin \
        libxml-parser-perl \
        lzip \
        make \
        ninja-build \
        openssl \
        p7zip-full \
        patch \
        perl \
        python3 \
        python3-mako \
        python3-packaging \
        python3-pkg-resources \
        python3-setuptools \
        python3-yaml \
        python-is-python3 \
        ruby \
        sed \
        sqlite3 \
        unzip \
        wget \
        xz-utils \
    && rm -rf /var/lib/apt/lists/*

RUN git clone https://github.com/mxe/mxe.git /opt/mxe \
    && git -C /opt/mxe checkout "${MXE_COMMIT}" \
    && git -C /opt/mxe checkout "${MXE_OPENAL_COMMIT}" -- src/openal.mk

WORKDIR /opt/mxe
RUN make -j"$(nproc)" \
        MXE_TARGETS="${MXE_TARGET}" \
        qtbase \
        sdl2 \
        openal

ENV PATH="/opt/mxe/usr/bin:${PATH}"
ENV MXE_TARGET="${MXE_TARGET}"

ADD --checksum=sha256:eb33e51f49a15e023950cd7825ca74a4a2b43db8354825ac24fc1b7ee09e6fa3 \
    https://github.com/facebook/zstd/releases/download/v1.5.7/zstd-1.5.7.tar.gz /opt/zstd-1.5.7.tar.gz
RUN mkdir /tmp/zstd \
    && tar -xzf /opt/zstd-1.5.7.tar.gz -C /tmp/zstd --strip-components=1 \
    && make -C /tmp/zstd/lib -j2 libzstd.a \
        CC="${MXE_TARGET}-gcc" AR="${MXE_TARGET}-ar" \
        ZSTD_NO_ASM=1 ZSTD_LEGACY_SUPPORT=0 ZSTD_LIB_DICTBUILDER=0 \
        MOREFLAGS="-DZSTD_TRACE=0" \
    && install -D -m 0644 /tmp/zstd/lib/libzstd.a /opt/zstd-1.5.7/lib/libzstd.a \
    && install -D -m 0644 -t /opt/zstd-1.5.7/include /tmp/zstd/lib/zstd.h /tmp/zstd/lib/zstd_errors.h \
    && rm -rf /tmp/zstd

WORKDIR /src
CMD ["/bin/bash"]
