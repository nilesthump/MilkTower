// Build from the same rules and texture coordinates as the client. Fail on unfamiliar effects.
import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';

const read = path => JSON.parse(readFileSync(path, 'utf8'));
const {loadouts} = read('content/tower.json');
const {pictures} = read('assets/ui/client.json');
const keys = ['frog', 'egg', 'mouse', 'chicken', 'dog'];
const names = ['奶蛙', '奶蛋', '奶鼠', '奶鸡', '奶狗'];
const triggers = {drawn: '抽到牌后', damaged: '造成伤害后', restored: '实际回血后',
  wounded: '自身未满血时', killed: '击杀后', shielded: '有盾时'};

function describe(step) {
  const {type, target, hits, amount, count, team, when} = step;
  const scope = target === 'allEnemies' ? '全体' : target === 'randomEnemy' ? '随机' : '单体';
  const effect = {
    attack: scope + '伤害 ' + amount + (hits > 1 ? ' × ' + hits : ''),
    draw: '抽 ' + count + ' 张牌', shield: '获得 ' + count + ' 层护盾',
    gainEnergy: (team ? '全队' : '') + '回 ' + amount + ' 费',
    heal: '回复 ' + amount + ' 生命', drain: '按实际伤害吸血',
    killReward: '击杀后回 ' + amount + ' 费'
  }[type];
  assert(effect && (!when || triggers[when.type]), 'Update web effect descriptions for ' + type);
  return (when ? triggers[when.type] : '') + effect;
}

const decks = keys.map((key, i) => {
  const {name, style, deck} = loadouts[i];
  const rules = read('content/cards/' + key + '.json').cards;
  assert.equal(rules.length, 5);
  assert.equal(deck.length, 10);
  const cards = rules.map(({name, cost, steps, id, exhaust}) => {
    const {rect, file} = pictures['card.' + id];
    assert.equal(file, 'art/HeroCards.png');
    assert(deck.includes(id));
    return {name, cost, rect, exhaust, lines: steps.map(describe)};
  });
  return {key, hero: names[i], name, style, cards};
});
console.log('const decks = ' + JSON.stringify(decks) + ';');

// Inline temporary Actions links for offline use, independently of the release feed.
const preview = read('site/preview.json');
assert.equal(preview.schemaVersion, 1);
assert.match(preview.revision, /^[0-9a-f]{40}$/);
assert(Number.isFinite(Date.parse(preview.downloads.expiresAt)));
for (const platform of ['windows', 'android']) {
  const {run, artifact} = preview.downloads[platform];
  assert.match(run, /^[1-9][0-9]*$/);
  assert.match(artifact, /^[1-9][0-9]*$/);
}
const {version, buildNumber, downloads} = preview;
console.log('const preview = ' + JSON.stringify({version, buildNumber, downloads}) + ';');
