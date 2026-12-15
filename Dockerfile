FROM ubuntu:24.04
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    binutils ca-certificates clang cmake gcc libc6-dev lld make nasm ninja-build \
    ffmpeg ovmf python3 qemu-system-x86 xorriso && rm -rf /var/lib/apt/lists/*
WORKDIR /aether
COPY . .
RUN make
CMD ["python3", "tools/qemu.py"]
