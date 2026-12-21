#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
target=${1:-all}
case "$target" in
    all|system|compact|portable) ;;
    *) echo "Usage: $0 [all|system|compact|portable]" >&2; exit 2 ;;
esac
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j3
mkdir -p dist
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
payload=$stage/runtime
app=$stage/NeuralDeck
mkdir -p "$app" "$payload/gio"
printf '%s\n' '{"url":"","project":"","theme":"terminal 80"}' > "$app/config.json"
chmod 600 "$app/config.json"
cp -r themes "$app/"

install_app() {
    local dest="$1"
    mkdir -p "$dest"
    cp -r "$app/themes" "$dest/"
    if [[ ! -e $dest/config.json ]];then install -m600 "$app/config.json" "$dest/config.json"; fi
    install -m755 "$app/neuraldeck" "$dest/.next-$$"
    mv -f "$dest/.next-$$" "$dest/neuraldeck"
}

if [[ "$target" == all || "$target" == system ]]; then
    strip -s -o "$app/neuraldeck" build/neuraldeck
    chmod 755 "$app/neuraldeck"
    tar --owner=0 --group=0 --numeric-owner -C "$stage" -cf - NeuralDeck | xz -6 -T1 > "$stage/system.tar.xz"
    mv "$stage/system.tar.xz" dist/NeuralDeck-linux-x86_64-system.tar.xz
    install_app dist/NeuralDeck-system
fi
if [[ "$target" == system ]]; then exit 0; fi

install -m755 build/neuraldeck "$payload/app"
cp -L /usr/lib/gio/modules/libgiognutls.so "$payload/gio/"
strip -s -o "$stage/loader" build/bootstrap
strip -s "$payload/app"
pack_runtime() {
    test -f "$payload/libgtk-3.so.0"
    test -f "$payload/libvte-2.91.so.0"
    {
        cat "$stage/loader"
        tar --owner=0 --group=0 --numeric-owner -C "$payload" -cf - . | zstd -q -19 -T2
        # Skippable Zstandard frame containing the loader's 20-byte offset.
        printf '\x50\x2a\x4d\x18\x14\x00\x00\x00'
        printf '%020d' "$(stat -c%s "$stage/loader")"
    } > "$app/neuraldeck"
    chmod 755 "$app/neuraldeck"
}

if [[ "$target" == compact || "$target" == all ]]; then
    touch "$payload/compact"
    # Keep the terminal, toolkit, and selected dependencies in the executable.
    # ICU data and common desktop libraries come from the host.
    cp -L /usr/lib/{libvte-2.91.so.0,libgtk-3.so.0,libgdk-3.so.0,libsoup-3.0.so.0,libcloudproviders.so.0,libtinysparql-3.0.so.0} "$payload/"
    for lib in libsodium libsimdutf; do
        file=$(ldd build/neuraldeck | awk -v lib="$lib.so." 'index($1,lib)==1 {print $3}')
        cp -L "$file" "$payload/"
    done
    pack_runtime
    # Keep all images at their original dimensions. Only the compact copy
    # gets indexed previews and indexed artwork for the largest backgrounds.
    index_png() {
        local png="$1"
        [[ -f "$png" ]] || return 0
        magick "$png" -strip +dither -colors 128 -define png:compression-level=9 "PNG8:$stage/indexed.png"
        if (( $(stat -c%s "$stage/indexed.png") < $(stat -c%s "$png") )); then
            mv "$stage/indexed.png" "$png"
        fi
    }
    for theme in "$app"/themes/*.json; do
        base=${theme%.json}
        index_png "$base.png"
        if [[ -f "$base.screen.png" ]] && (( $(stat -c%s "$base.screen.png") > 1000000 )); then
            index_png "$base.screen.png"
            index_png "$base.sidebar.png"
        fi
    done
    tar --owner=0 --group=0 --numeric-owner -C "$stage" -cf - NeuralDeck | xz -9 -T1 > "$stage/compact.tar.xz"
    if (( $(stat -c%s "$stage/compact.tar.xz") >= 18000000 )); then
        echo "Compact package must stay below 18 MB" >&2
        exit 1
    fi
    mv "$stage/compact.tar.xz" dist/NeuralDeck-linux-x86_64-compact.tar.xz
    install_app dist/NeuralDeck-compact
fi
if [[ "$target" == compact ]]; then exit 0; fi
if [[ "$target" == all ]]; then
    cp -r themes "$app/"
fi

rm -f "$payload/compact"
bash packaging/clipboard.sh "$payload"
install -Dm644 /usr/share/licenses/spdx/GPL-2.0-only.txt "$payload/licenses/xclip/COPYING"
install -Dm644 /usr/share/licenses/spdx/GPL-3.0-or-later.txt "$payload/licenses/wl-clipboard/COPYING"
ldd build/neuraldeck "$payload"/clipboard-tools/* "$payload/gio/libgiognutls.so" | awk '$2=="=>" && $3 ~ /^\// {print $3}' | sort -u |
while read -r file; do
    case "${file##*/}" in
        libc.so.*|libm.so.*|libdl.so.*|libpthread.so.*|libresolv.so.*|libutil.so.*|librt.so.*|ld-linux*) continue ;;
    esac
    cp -L "$file" "$payload/"
done
pack_runtime
tar --owner=0 --group=0 --numeric-owner -C "$stage" -czf "$stage/portable.tar.gz" NeuralDeck
mv "$stage/portable.tar.gz" dist/NeuralDeck-linux-x86_64.tar.gz
install_app dist/NeuralDeck
