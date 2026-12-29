#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
for art in Logo Beetle Moth Lantern; do
  inkscape "site/art/$art.svg" -w 256 -h 256 -o "assets/art/$art.png"
done
magick assets/art/Logo.png -filter point -define icon:auto-resize=256,128,64,48,32,24,16 apps/game/MilkTower.ico
node --input-type=module <<'JS' >platform/android/app/src/main/res/drawable/tower.xml
import {readFileSync} from 'node:fs';
const art = readFileSync('site/art/Logo.svg', 'utf8');
console.log(`<?xml version="1.0" encoding="utf-8"?>
<vector xmlns:android="http://schemas.android.com/apk/res/android"
    android:width="48dp" android:height="48dp"
    android:viewportWidth="32" android:viewportHeight="32">`);
for (const [, color, path] of art.matchAll(/<path fill="(#[0-9A-F]+)" d="([^"]+)"\/>/g)) {
  console.log(`    <path android:fillColor="${color}" android:pathData="${path}" />`);
}
console.log('</vector>');
JS
