'use strict';
const find = s => document.querySelector(s);
const music = find('#map');
const video = find('video');
const listen = find('#listen');
music.volume = 0.55;

function soundState() {
  listen.setAttribute('aria-pressed', String(!music.paused));
  listen.setAttribute('aria-label', music.paused ? '播放探索音乐' : '暂停探索音乐');
}
music.addEventListener('play', soundState);
music.addEventListener('pause', soundState);
video.addEventListener('play', () => music.pause());
listen.addEventListener('click', () => {
  if (music.paused) {
    video.pause();
    music.play().catch(soundState);
  } else music.pause();
});
find('#watch').addEventListener('click', () => video.play().catch(() => video.focus()));

const accents = ['#86f6cf', '#ffcd76', '#cec0ff', '#ffa278', '#95caff'];
const tabs = find('.tabs');
const gallery = find('.cards');
function add(parent, tag, text = '') {
  const node = document.createElement(tag);
  node.textContent = text;
  parent.append(node);
  return node;
}
function select(index) {
  const deck = decks[index];
  find('.heroes').style.setProperty('--accent', accents[index]);
  [...tabs.children].forEach((tab, i) => tab.setAttribute('aria-pressed', String(i === index)));
  find('h3').textContent = deck.name;
  find('.description p').textContent = deck.style;
  gallery.replaceChildren();
  for (const {name, cost, lines, rect, exhaust} of deck.cards) {
    const card = add(gallery, 'article');
    const title = add(card, 'h4', name);
    add(title, 'span', cost + ' 费');
    const art = add(card, 'div');
    const [x, y, w, h] = rect;
    art.style.backgroundSize = (1774 / w * 100) + '% ' + (887 / h * 100) + '%';
    art.style.backgroundPosition = (x / (1774 - w) * 100) + '% ' + (y / (887 - h) * 100) + '%';
    for (const line of lines) add(card, 'p', line);
    if (exhaust) add(card, 'small', '消耗');
  }
}
decks.forEach(({key, hero}, i) => {
  const tab = add(tabs, 'button');
  const image = add(tab, 'img');
  image.alt = '';
  image.src = 'media/' + key + '.webp';
  add(tab, 'span', hero);
  tab.addEventListener('click', () => select(i));
});
select(0);

// Actions expires the archives. Keep the workflow links as a fallback for later visits.
if (Date.now() < Date.parse(preview.downloads.expiresAt)) {
  const runs = 'https://github.com/nilesthump/MilkTower/actions/runs/';
  for (const platform of ['windows', 'android']) {
    const {run, artifact} = preview.downloads[platform];
    find('#' + platform).href = runs + run + '/artifacts/' + artifact;
  }
  find('#source').textContent = preview.version + ' · 构建 ' + preview.buildNumber + '　登录 GitHub 下载试玩包。';
}
