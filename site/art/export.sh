#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
for art in Beetle Moth Lantern; do
  inkscape "site/art/$art.svg" -w 256 -h 256 -o "assets/art/$art.png"
done

# 96 格原稿按四倍导出。小图专门保留瞳孔、手和塔窗，避免缩放时丢失。
inkscape site/art/Logo.svg -o assets/art/Logo.png
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for size in 16 32; do
  inkscape "site/art/Logo$size.svg" -o "$tmp/$size.png"
done
for size in 256 128 64 48; do
  magick assets/art/Logo.png -filter Box -resize "${size}x${size}" "$tmp/$size.png"
done
magick "$tmp/32.png" -filter Box -resize 24x24 "$tmp/24.png"
magick "$tmp"/{256,128,64,48,32,24,16}.png -type TrueColorAlpha -depth 8 -strip apps/game/MilkTower.ico
node --input-type=module <<'JS' >platform/android/app/src/main/res/drawable/tower.xml
import {readFileSync} from 'node:fs';
const art = readFileSync('site/art/Logo.svg', 'utf8');
const [, width, height] = art.match(/viewBox="0 0 (\d+) (\d+)"/);
const paths = [...art.matchAll(/<path fill="(#[0-9A-F]+)" d="([^"]+)"\/>/g)];
if (!paths.length || paths.length !== art.match(/<path\b/g).length) {
  throw new Error('请核对 Logo.svg 的路径格式');
}
console.log(`<?xml version="1.0" encoding="utf-8"?>
<vector xmlns:android="http://schemas.android.com/apk/res/android"
    android:width="48dp" android:height="48dp"
    android:viewportWidth="${width}" android:viewportHeight="${height}">`);
for (const [, color, path] of paths) {
  console.log(`    <path android:fillColor="${color}" android:pathData="${path}" />`);
}
console.log('</vector>');
JS
