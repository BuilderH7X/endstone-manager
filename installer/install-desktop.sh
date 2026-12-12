#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
data=${XDG_DATA_HOME:-"$HOME/.local/share"}
# These characters require shell-independent desktop entry quoting.
case "$root" in
    *'%'*|*'\'*|*'"'*|*'$'*|*'`'*|*'
'*) echo "Extract the app into a folder with a simple absolute path." >&2; exit 1 ;;
esac
desktop=io.github.BuilderH7X.EndstoneManager
install -d "$data/applications" "$data/icons/hicolor/256x256/apps"
install -m 0644 "$root/$desktop.png" "$data/icons/hicolor/256x256/apps/$desktop.png"
sed "s|^Exec=.*|Exec=\"$(printf '%s' "$root" | sed 's/[&|]/\\&/g')/launch.sh\"|" \
    "$root/$desktop.desktop" > "$data/applications/$desktop.desktop"
printf '%s\n' "Added Endstone Manager to the application menu."
