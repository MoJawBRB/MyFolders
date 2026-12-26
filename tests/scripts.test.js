// Runs the home screen and Game Library scripts against stand-ins for the
// PS5's own modules (React Native home app, webpack cache, jotai lists).
const fs = require('fs'), vm = require('vm'), path = require('path');
const dir = path.join(__dirname, '../module/scripts/');
let ok = 0;
const check = (c, m) => { if (!c) { console.error('FAIL', m); process.exit(1); } ok++; console.log('  ok ', m); };
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);

const tile = (t, n, hub) => ({id: 'x-' + t, titleId: t, experienceName: n, iconPath: {uri: 'orig'}, hubUri: hub || 'psgamehub:main?titleId=' + t, linkUri: 'l'});
const ROW = [tile('NPXS40047', 'PlayStation Store'), tile('PPSA00001', 'Alpha'), tile('PPSA00002', 'Beta'), tile('CUSA00003', 'Gamma'),
  tile('PPSA00004', 'Delta'), tile('NPXS40071', 'Game Library', 'pslibraryhub:main?space=game')];
const MEDIA = [tile('CUSA00900', 'Video App')];

function home(folders, row = ROW) {
  const logs = [];
  const timers = [];
  const jotai = {atom: (a, w) => ({init: typeof a === 'function' ? undefined : a, read: a, write: w || (() => {})})};
  const lists = {game: {init: [], write: () => {}, data: row}, media: {init: [], write: () => {}, data: MEDIA}};
  const listModule = {default: (p) => lists[p] || {init: [], write: () => {}, data: ['other']}};
  const options = {useTileOptionsMenu: () => []};
  const c = {2: {l: true, exports: {createElement: (t, p, ...k) => ({t, p, k}), useState: () => [], memo: (x) => x}},
    7: {l: true, exports: jotai}, 46: {l: true, exports: listModule}};
  const req = (id) => { if (!c[id]) throw Error('no ' + id); return c[id].exports; };
  req.c = c; req.m = {};
  const jsxModule = {jsx: (t, p) => ({t, p}), jsxs: (t, p) => ({t, p})};
  const g = {console: {log: (t) => logs.push(t)}, __nexhenRequire: req, __nexhenFolders: folders, __nexhenInstance: 1, __nexhenFoldersVersion: 1,
    base_dll: Object.assign(() => null, {c: {9: {l: true, exports: jsxModule}}}),
    setTimeout: (f, d) => { timers.push([f, d]); return timers.length; }, setInterval: () => 1};
  g.globalThis = g;
  vm.createContext(g);
  for (const f of ['core.js', 'home.js']) vm.runInContext(fs.readFileSync(dir + f, 'utf8'), g, {filename: f});
  const get = (a) => a.data !== undefined ? a.data : typeof a.read === 'function' ? a.read(get) : a.read;
  return {g, logs, jsx: jsxModule.jsx, row: (s = 'game') => JSON.parse(JSON.stringify(get(listModule.default(s)))),
    flush: () => { for (const [f] of timers.splice(0)) f(); }};
}
const names = (r) => r.map((t) => t.experienceName);

console.log('home row');
let h = home([]);
check(same(h.row(), ROW), 'no folders: the home row is exactly the original');
h = home([{name: 'رياضة', titles: ['PPSA00002', 'CUSA00003'], icon: 'file:///i.png'}]);
let r = h.row();
check(same(names(r), ['PlayStation Store', 'Alpha', 'رياضة', 'Delta', 'Game Library']), 'two games become one folder tile in their place, Store and Library stay');
check(r[2].iconPath.uri === 'file:///i.png' && r[2].linkUri === null, 'folder tile uses the folder picture');
check(r[2].hubUri.startsWith('pslibraryhub:main?space=game&') && !/https?:/.test(r[2].hubUri), "folder opens the PS5's own Game Library, no web address");
check(decodeURIComponent(r[2].hubUri).includes('nexhenFolder=رياضة&nexhenTitles=PPSA00002,CUSA00003'), 'folder link carries its name and games');
check(same(ROW[2], tile('PPSA00002', 'Beta')), "the PS5's own tile data is not modified");
check(same(h.row('media'), MEDIA), 'Media tab unchanged');
h = home([{name: 'Empty', titles: [], icon: ''}]);
check(names(h.row()).includes('Empty') && names(h.row()).length === ROW.length + 1, 'an empty folder still shows');
h = home([{name: 'A', titles: ['PPSA00001'], icon: ''}, {name: 'B', titles: ['PPSA00001', 'PPSA00004'], icon: ''}]);
check(same(names(h.row()), ['PlayStation Store', 'A', 'Beta', 'Gamma', 'B', 'Game Library']), 'a game in two folders shows once, in the first');
h.g.__nexhenFoldersSync([], 2); h.flush();
check(same(h.row(), ROW), 'deleting the folders brings every game back');
h.g.__nexhenFoldersSync([{name: 'C', titles: ['PPSA00004'], icon: ''}], 3); h.flush();
check(names(h.row()).includes('C') && !names(h.row()).includes('Delta'), 'a change shows without a restart');
h = home([{name: 'A', titles: ['PPSA00001'], icon: ''}]);
const menu = {testID: 'm', contextItems: [{id: 'MENU_ID_ADD_TO_PLAYLIST_MENU'}, {id: 'MENU_ID_CHECK_PATCH'}]};
check(h.jsx('x', menu).p.contextItems.length === 2, 'stock menu entries are kept');
check(!h.logs.some((l) => /failed|threw/.test(l)), 'no script errors: ' + h.logs.filter((l) => /failed|threw/.test(l)).join());

console.log('a different home screen');
h = home([{name: 'A', titles: ['PPSA00001'], icon: ''}]);
for (const mode of ['none', 'odd']) {
  const g = {console: {log() {}}, __nexhenFolders: [{name: 'A', titles: ['PPSA00001'], icon: ''}], setTimeout() {}, setInterval() {}};
  if (mode === 'odd') { const q = () => { throw Error('x'); }; q.c = {5: {l: true, exports: {default: () => 3}}}; g.__nexhenRequire = q; }
  g.globalThis = g; vm.createContext(g);
  let threw = null;
  try { for (const f of ['core.js', 'home.js']) vm.runInContext(fs.readFileSync(dir + f, 'utf8'), g); } catch (e) { threw = e; }
  check(!threw, 'unknown modules (' + mode + '): the script stops quietly ' + (threw || ''));
}

console.log('game library');
function library(folders) {
  const jsxModule = {jsx: (t, p) => ({t, p}), jsxs: (t, p) => ({t, p})}, logs = [];
  const c = {2: {l: true, exports: {createElement: (t, p, ...k) => ({t, p, k}), useState: () => [], memo: (x) => x}}};
  const req = (id) => { if (!c[id]) throw Error('no ' + id); return c[id].exports; };
  req.c = c; req.m = {};
  const g = {console: {log: (t) => logs.push(t)}, __nexhenRequire: req, __nexhenFolders: folders, __nexhenInstance: 1, __nexhenFoldersVersion: 1,
    base_dll: Object.assign(() => null, {c: {9: {l: true, exports: jsxModule}}}), setTimeout() {}, setInterval() {}};
  g.globalThis = g; vm.createContext(g);
  for (const f of ['core.js', 'library.js']) vm.runInContext(fs.readFileSync(dir + f, 'utf8'), g, {filename: f});
  return {jsx: (p) => jsxModule.jsx('x', p), logs};
}
const src = fs.readFileSync(dir + 'library.js', 'utf8');
const rail = /HIDDEN_RAIL = \{\s*"?([\w-]+)"?:/.exec(src)[1];
const tabId = /HIDDEN_TABS = \{\s*"?([\w-]+)"?:/.exec(src)[1];
const tabBar = {testID: 'hubsdk-TabViewPS', a: 1}, tileProps = {appBrowseData: {tileDeeplinkUri: 'psgamehub:main?titleId=PPSA00001', titleId: 'PPSA00001', isInstalled: true}};
let l = library([{name: 'A', titles: ['PPSA00001'], icon: ''}]);
for (const [p, m] of [[tabBar, 'tab bar'], [tileProps, 'game tiles'], [{iconTestID: rail}, 'side icons'], [{contextItems: [{id: 'MENU_ID_ADD_TO_PLAYLIST_MENU'}]}, 'game menu']])
  { const o = l.jsx(p); check(o && o.p === p, 'normal Game Library: ' + m + ' untouched'); }
l.jsx({value: {isHubFocused: true, queryParams: {space: 'game', nexhenFolder: 'A', nexhenTitles: 'PPSA00001'}}});
check(l.logs.some((x) => /showing A \(1 title/.test(x)), 'opening a folder switches the library to it');
check(l.jsx({iconTestID: rail}) === null, 'inside a folder: extra side icons are gone');
l.jsx({value: {isHubFocused: true, queryParams: {space: 'game'}}});
check(l.jsx(tabBar).p === tabBar && l.jsx({iconTestID: rail}) !== null, 'back in the normal library: everything is stock again');
check(!l.logs.some((x) => /handler .* failed/.test(x)), 'no script errors');
console.log(ok + ' checks passed');
