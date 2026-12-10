FROM ubuntu:22.04 AS toolchain

ARG DEBIAN_FRONTEND=noninteractive

RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        build-essential \
        ca-certificates \
        ccache \
        cmake \
        libgl1-mesa-dev \
        libglu1-mesa-dev \
        libopenal-dev \
        libqt5opengl5-dev \
        libqt5sql5-psql \
        libsdl2-dev \
        ninja-build \
        python3 \
        qtbase5-dev \
        qtbase5-dev-tools \
    && rm -rf /var/lib/apt/lists/*

ADD --checksum=sha256:eb33e51f49a15e023950cd7825ca74a4a2b43db8354825ac24fc1b7ee09e6fa3 \
    https://github.com/facebook/zstd/releases/download/v1.5.7/zstd-1.5.7.tar.gz /opt/zstd-1.5.7.tar.gz
RUN mkdir /tmp/zstd \
    && tar -xzf /opt/zstd-1.5.7.tar.gz -C /tmp/zstd --strip-components=1 \
    && make -C /tmp/zstd/lib -j2 libzstd.a \
        ZSTD_NO_ASM=1 ZSTD_LEGACY_SUPPORT=0 ZSTD_LIB_DICTBUILDER=0 \
        MOREFLAGS="-fPIC -fvisibility=hidden -DZSTDLIB_VISIBLE= -DZSTDERRORLIB_VISIBLE= -DZSTD_TRACE=0" \
    && install -D -m 0644 /tmp/zstd/lib/libzstd.a /opt/zstd-1.5.7/lib/libzstd.a \
    && install -D -m 0644 -t /opt/zstd-1.5.7/include /tmp/zstd/lib/zstd.h /tmp/zstd/lib/zstd_errors.h \
    && rm -rf /tmp/zstd

WORKDIR /src
CMD ["/bin/bash"]
