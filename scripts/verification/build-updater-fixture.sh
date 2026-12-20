#!/usr/bin/env bash
set -euo pipefail
root=$1
sudo apt-get update
sudo apt-get install -y xvfb xauth imagemagick fonts-dejavu-core libegl1 libgl1 libpulse0 libssl3t64 libva2 libva-drm2 libva-x11-2 libxcb-cursor0 libxcb-icccm4 libxcb-keysyms1 libxcb-render-util0 libxkbcommon-x11-0 libc++1-18 libc++abi1-18
mkdir -p "$root/current" "$root/evidence" "$root/src"
echo "87529f3edadeddf5cd0da5f28b6f78b5849efd6077425f9b341b9ed7873bae1c  $root/candidate/EndstoneManager-1.3.1-Linux-x86_64.tar.gz" | sha256sum -c
tar xzf "$root/candidate/EndstoneManager-1.3.1-Linux-x86_64.tar.gz" -C "$root/current"
git archive 9f7ef82e8649e23bfc601b1f05f9d61bac5aaed8 | tar xf - -C "$root/src"
python3 scripts/verification/overlay.py "$root/src"
cmake -S "$root/src" -B "$root/build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$QT_ROOT_DIR" -DENDSTONE_RELEASE_BUILD=ON
cmake --build "$root/build" --parallel 3 --target EndstoneManager
cp "$root/build/EndstoneManager" "$root/current/EndstoneManager"
sed -i 's/project(EndstoneManager VERSION 1.3.1 /project(EndstoneManager VERSION 1.3.2 /' "$root/src/CMakeLists.txt"
cmake --build "$root/build" --parallel 3 --target EndstoneManager
mkdir "$root/next"
cp "$root/build/EndstoneManager" "$root/next/EndstoneManager"
