#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
out="${1:-build/site}"
mkdir -p "$out/media"
cp site/index.html site/style.css site/main.js site/version.json "$out/"
node site/catalog.mjs >"$out/catalog.js"
for name in frog egg mouse chicken dog; do
  ffmpeg -loglevel error -y -i "assets/art/heroes/$name.png" -vf 'scale=-2:430:flags=lanczos' -c:v libwebp -quality 92 "$out/media/$name.webp"
done
ffmpeg -loglevel error -y -i assets/art/Terrace.png -c:v libwebp -quality 91 "$out/media/terrace.webp"
ffmpeg -loglevel error -y -i assets/art/HeroCards.png -c:v libwebp -quality 94 "$out/media/cards.webp"
ffmpeg -loglevel error -y -i assets/audio/map.ogg -b:a 160k "$out/media/map.mp3"
ffmpeg -loglevel error -y -i assets/art/CoreCards.png -c:v libwebp -quality 94 "$out/media/core.webp"
cp assets/art/Logo.png "$out/media/logo.png"
cp apps/game/MilkTower.ico "$out/media/tower.ico"
cp site/trailer.mp4 "$out/media/"
ffmpeg -loglevel error -y -ss 1.52 -i site/trailer.mp4 -frames:v 1 -c:v libwebp -quality 96 "$out/media/poster.webp"
touch "$out/.nojekyll"
