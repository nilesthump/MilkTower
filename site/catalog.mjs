// 与客户端共用卡牌声明，完整句子由两端在同一份回归样本上逐条核对。
import {readFileSync, writeFileSync, readdirSync} from 'node:fs';
import assert from 'node:assert/strict';

const read = path => JSON.parse(readFileSync(path, 'utf8'));
const {loadouts, handSize} = read('content/tower.json');
const {pictures} = read('assets/ui/client.json');
const keys = ['frog', 'egg', 'mouse', 'chicken', 'dog'];
const names = ['奶蛙', '奶蛋', '奶鼠', '奶鸡', '奶狗'];
const policies = {
  refund: '若目标失效且卡牌尚未生效，返还卡牌和消耗的能量。',
  retarget: '目标失效时改选首个存活敌人。若没有目标且卡牌尚未生效，返还卡牌和消耗的能量。',
  consume: '目标失效时不返还卡牌和消耗的能量。'
};

function attack({target = 'selected', hits = 1, amount, batch}) {
  const times = hits > 1 ? '连续 ' + hits + ' 次' : '';
  if (target === 'randomEnemy') {
    if (hits === 1) return '随机对一个存活敌人造成 ' + amount + ' 点伤害';
    return batch === 'combined'
      ? '随机选择一个存活敌人，' + times + '造成 ' + amount + ' 点伤害'
      : '连续攻击 ' + hits + ' 次，每次随机选择一个存活敌人造成 ' + amount + ' 点伤害';
  }
  assert(['selected', 'allEnemies'].includes(target));
  return times + (target === 'allEnemies' ? '对所有敌人各造成 ' : '对单体造成 ') + amount + ' 点伤害';
}

function describe({type, amount, count, team, when, from, ...step}, steps) {
  const attacks = steps.filter(s => s.type === 'attack');
  const source = steps.find(s => s.id && s.id === (from || when?.from));
  const n = attacks.indexOf(source);
  const ref = attacks.length <= 1 ? '本次攻击' : n === 0 ? '首轮攻击' :
    n === attacks.length - 1 ? '最后一轮攻击' : '第 ' + (n + 1) + ' 轮攻击';
  const conditions = {
    applied: '关联效果生效后', damaged: ref + '造成伤害后', killed: ref + '击杀敌人后',
    targetLost: '目标失效时', drawn: '抽到牌后', restored: '实际恢复生命值后',
    wounded: '自身生命值未满时', shielded: '自身有护盾时'
  };
  const effect = type === 'attack' ? attack({...step, amount}) : {
    draw: '抽 ' + count + ' 张牌',
    shield: '自身获得 ' + count + ' 层护盾，每层抵挡一次伤害',
    heal: '自身恢复 ' + amount + ' 点生命值',
    gainEnergy: (team ? '全队存活角色各' : '自身') + '恢复 ' + amount + ' 点能量',
    drain: '自身恢复等同于' + ref + '实际伤害总和的生命值',
    killReward: ref + '击杀敌人后，自身恢复 ' + amount + ' 点能量'
  }[type];
  assert(effect && (!when || conditions[when.type]), '未知效果或条件 ' + type);
  if (from || when?.from) assert(source, '未找到触发来源');
  const once = (type === 'killReward' || ['killed', 'damaged'].includes(when?.type)) &&
    (source.hits > 1 || source.target === 'allEnemies');
  return (when ? conditions[when.type] + '，' : '') + effect + (once ? '。每次出牌最多触发一次。' : '。');
}

const cards = new Map();
const sentences = [];
const files = readdirSync('content/cards').filter(f => f.endsWith('.json')).sort();
for (const file of files) {
  for (const {id, name, cost, steps, exhaust, priority = 0, targetLoss = 'refund'} of read('content/cards/' + file).cards) {
    const art = pictures['card.' + id];
    assert(!cards.has(id) && art && policies[targetLoss]);
    let delayed = false;
    const lines = steps.map(step => {
      delayed ||= step.type === 'attack' || step.timing === 'delayed';
      const phase = delayed ? '结算' : '即时';
      const text = describe(step, steps);
      sentences.push([id, phase, text].join('|'));
      return {phase, text};
    });
    const needsTarget = steps.some(step => step.type === 'attack' && (!step.target || step.target === 'selected'));
    cards.set(id, {id, name, cost, lines, exhaust, priority, policy: needsTarget ? policies[targetLoss] : '',
      rect: art.rect, core: art.file === 'art/CoreCards.png'});
  }
}
const expected = 'site/card-sentences.txt';
const sample = sentences.join('\n') + '\n';
if (process.argv.includes('--update-sample')) {
  writeFileSync(expected, sample);
} else {
  assert.equal(sample, readFileSync(expected, 'utf8').replaceAll('\r\n', '\n'), '请核对游戏与网页的卡牌文案，再更新样本');
}

const decks = loadouts.map(({avatar, name, style, deck, rewards, bonusGold}, i) => {
  const hero = avatar ?? i;
  const copies = new Map();
  for (const id of deck) {
    assert(cards.has(id));
    copies.set(id, (copies.get(id) || 0) + 1);
  }
  return {key: keys[hero], hero: names[hero], name, style, count: deck.length, handSize, bonusGold,
    rewards: rewards.map(id => cards.get(id).name),
    cards: [...copies].map(([id, count]) => ({...cards.get(id), count}))};
});
console.log('const decks = ' + JSON.stringify(decks) + ';');
console.log('const commons = ' + JSON.stringify([...cards.values()].filter(c => c.core)) + ';');
// Inline the temporary Windows Actions link for offline use, independently of the release feed.
const preview = read('site/preview.json');
assert.equal(preview.schemaVersion, 1);
assert.match(preview.revision, /^[0-9a-f]{40}$/);
assert(Number.isFinite(Date.parse(preview.downloads.expiresAt)));
const {version, buildNumber, downloads: {expiresAt, windows}} = preview;
assert.match(windows.run, /^[1-9][0-9]*$/);
assert.match(windows.artifact, /^[1-9][0-9]*$/);
const downloads = {expiresAt, windows};
console.log('const preview = ' + JSON.stringify({version, buildNumber, downloads}) + ';');
