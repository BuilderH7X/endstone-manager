#!/usr/bin/env bash
set -euo pipefail
root=$1
mkdir -p "$root/stable" "$root/current" "$root/evidence"
curl --fail --silent --show-error --location --retry 3 \
  https://github.com/BuilderH7X/endstone-manager/releases/download/v1.3.0/EndstoneManager-1.3.0-Linux-x86_64.tar.gz \
  -o "$root/stable.tar.gz"
echo "7fee790f432eb4c7f16bd8a4756b6550e0384ef1e1ceef3bfb971cecabc88e81  $root/stable.tar.gz" | sha256sum -c
echo "59fb5bbe02b78000d44c523f4ecaa4b5f7d8723199ef40eff34597223696e50c  $root/candidate/EndstoneManager-Linux-x86_64.tar.gz" | sha256sum -c
tar xzf "$root/stable.tar.gz" -C "$root/stable"
tar xzf "$root/candidate/EndstoneManager-Linux-x86_64.tar.gz" -C "$root/current"
g++ -std=c++20 -O2 -shared -fPIC scripts/verification/idle-probe.cpp \
  -I"$QT_ROOT_DIR/include" -L"$QT_ROOT_DIR/lib" -lQt6Widgets -lQt6Core -ldl -o "$root/idle-probe.so"
if [[ $2 == active-server ]]; then
  python3 -m venv "$root/endstone"
  "$root/endstone/bin/pip" install --only-binary=:all: endstone==0.11.17
fi
