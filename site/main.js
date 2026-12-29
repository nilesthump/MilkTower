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

const chapters = [...find('.chapters').querySelectorAll('button')];
function markChapter() {
  const current = chapters.filter(button => Number(button.dataset.at) <= video.currentTime).pop();
  for (const button of chapters) {
    if (button === current) button.setAttribute('aria-current', 'time');
    else button.removeAttribute('aria-current');
  }
}
for (const button of chapters) {
  button.setAttribute('aria-controls', video.id);
  button.addEventListener('click', () => {
    video.currentTime = Number(button.dataset.at);
    video.play().catch(() => video.focus());
  });
}
video.addEventListener('timeupdate', markChapter);
video.addEventListener('seeked', markChapter);
markChapter();
find('.chapters').hidden = false;

const accents = ['#86f6cf', '#ffcd76', '#cec0ff', '#ffa278', '#95caff'];
const tabs = find('.tabs');
const gallery = find('.cards');
function add(parent, tag, text = '') {
  const node = document.createElement(tag);
  node.textContent = text;
  parent.append(node);
  return node;
}
function renderCards(parent, cards) {
  parent.replaceChildren();
  for (const {name, cost, count, lines, rect, core, exhaust, priority, policy} of cards) {
    const card = add(parent, 'article');
    const title = add(card, 'h4', name);
    add(title, 'span', '消耗 ' + cost + ' 点能量');
    const art = add(card, 'div');
    if (core) art.className = 'core';
    const [x, y, w, h] = rect;
    art.style.backgroundSize = (1774 / w * 100) + '% ' + (887 / h * 100) + '%';
    art.style.backgroundPosition = (x / (1774 - w) * 100) + '% ' + (y / (887 - h) * 100) + '%';
    if (count) add(card, 'small', '起始 ' + count + ' 张');
    if (exhaust) add(card, 'small', '消耗');
    if (priority) add(card, 'small', '优先级 ' + priority);
    for (const {phase, text} of lines) {
      const row = add(card, 'p');
      add(row, 'b', phase);
      row.append(text);
    }
    if (policy) add(add(card, 'details'), 'summary', '目标失效时').after(policy);
  }
}
function select(index) {
  const deck = decks[index];
  find('.heroes').style.setProperty('--accent', accents[index % accents.length]);
  [...tabs.children].forEach((tab, i) => tab.setAttribute('aria-pressed', String(i === index)));
  find('h3').textContent = deck.name;
  find('.description p').textContent = deck.style;
  find('.hint').textContent = '开局 ' + deck.count + ' 张，起手抽 ' + deck.handSize + ' 张。' +
    (deck.bonusGold == null ? '' : '流派提供 ' + deck.bonusGold + ' 金。');
  find('.pool').textContent = '战后奖励池 · ' + deck.rewards.join('、');
  renderCards(gallery, deck.cards);
}
renderCards(find('#common-cards'), commons);
decks.forEach(({key, hero}, i) => {
  const tab = add(tabs, 'button');
  const image = add(tab, 'img');
  image.alt = '';
  image.src = 'media/' + key + '.webp';
  add(tab, 'span', hero);
  tab.addEventListener('click', () => select(i));
});
select(0);

// Only the Windows archive expires. The APK always points to its public release.
if (Date.now() < Date.parse(preview.downloads.expiresAt)) {
  const {run, artifact} = preview.downloads.windows;
  find('#windows').href = 'https://github.com/nilesthump/MilkTower/actions/runs/' + run + '/artifacts/' + artifact;
  find('#windows-note').textContent = 'Windows ' + preview.version + ' · 构建 ' + preview.buildNumber + ' · 请登录 GitHub 下载 ZIP。';
}
