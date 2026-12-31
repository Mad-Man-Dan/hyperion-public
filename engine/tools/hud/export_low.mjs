// The lower screen's plates and the design the upper screen wears with it, as Hyperion's HUD files:
// engine/huds/low-pages.json, low-console.json, low-trade.json and low-top.json.
//
//   node engine/tools/hud/export_low.mjs [<the design center's folder>]
//
// The plates are the design center's (69-android/lower-parts.mjs). A tab's lit and plain plates are
// both in the file, each shown by the page that is up ("low.page", "low.follow"), and what goes in
// the glass is drawn by port_low.cpp, whose boxes are the same numbers.
import fs from 'fs';
import path from 'path';
import { fileURLToPath, pathToFileURL } from 'url';

const here = path.dirname(fileURLToPath(import.meta.url)), engine = path.join(here, '..', '..');
const design = path.resolve(process.argv[2] || path.join(engine, '..', 'design'));
const at = f => import(pathToFileURL(path.join(design, f)).href);
const { pages, consoleDeck, trade } = await at('69-android/lower-parts.mjs');
const { cbox, poly, plate, trim, part, screen, pips, slot } = await at('04-widescreen-ui/huds/kits/mech-parts.mjs');

const note = "Hyperion's: made by engine/tools/hud/export_low.mjs.";
const put = (name, hud) => {
  const f = path.join(engine, 'huds', name + '.json');
  fs.writeFileSync(f, JSON.stringify(Object.assign({ version: hud.version, screen: hud.screen, name: hud.name, note }, hud), null, 1).replace(/\n/g, '\r\n') + '\r\n');
  console.log(path.relative(process.cwd(), f));
};

// The layers of a layout with page i lit, for every i, as one list: what differs is shown by rule(i).
function merged(make, n, rule) {
  const all = Array.from({ length: n }, (_, i) => make(i).hud), out = JSON.parse(JSON.stringify(all[0])), panel = out.panels[0];
  const keys = l => JSON.stringify(Object.assign({}, l, { id: 0 })), layers = [];
  const ids = [...new Set(all.flatMap(h => h.panels[0].layers.map(l => l.id)))], order = [];
  // each id where the layout that has it draws it
  all.forEach(h => h.panels[0].layers.forEach((l, k, a) => { if (!order.includes(l.id)) { const p = k ? order.indexOf(a[k - 1].id) : -1; order.splice(p + 1, 0, l.id); } }));
  for (const id of order.filter(i => ids.includes(i))) {
    const looks = new Map();
    all.forEach((h, i) => { const l = h.panels[0].layers.find(q => q.id === id); if (l) { const k = keys(l); if (!looks.has(k)) looks.set(k, { l, on: [] }); looks.get(k).on.push(i); } });
    const v = [...looks.values()];
    v.forEach((e, j) => {
      const l = JSON.parse(JSON.stringify(e.l)); if (j) l.id = id + '_' + j;
      if (e.on.length < n) l.visible = '{' + rule(e.on, n) + '}';
      layers.push(l);
    });
  }
  panel.layers = layers;
  return out;
}
// "is one of": the language has no "or", so a longer list is told by what it leaves out
const oneOf = name => (on, n) => { const f = l => l.reduceRight((s, i) => (s ? `(${name} == ${i} ? 1 : ${s})` : `${name} == ${i}`), ''), off = Array.from({ length: n }, (_, i) => i).filter(i => !on.includes(i)); return on.length <= off.length ? f(on) : off.length === 1 ? `${name} != ${off[0]}` : `(${f(off)}) ? 0 : 1`; };

put('low-pages', merged(pages, 5, oneOf('low.page')));
put('low-console', merged(consoleDeck, 5, oneOf('low.page')));
put('low-trade', merged(i => trade(i === 1), 2, on => (on[0] === 1 ? 'low.follow' : 'low.follow ? 0 : 1')));

// The upper screen: the resources in its corner, the map in the other while the lower one shows
// something else. Its design is for a screen 720 units high, so everything is half as large again.
const S = 1.5, up = v => v * S, ups = l => l.map(p => (Array.isArray(p) ? ups(p) : up(p)));
{
  const w = [120, 112, 128], W = 412, H = 56, b = part(), places = [];
  b.f(poly('resBody', 'hull', ups([[0, 0], [W, 0], [W, H], [24, H], [0, 32]])));
  b.f(trim('resTrim', 'trim', ups([[W, H], [24, H], [0, 32]]), 3.5));
  pips(b, 'rp', up(11), up(12), 3, up(4), up(4), up(4), true);
  let x = 26;
  w.forEach((q, i) => { b.f(plate('res' + i, i === 2 ? 'cell.lit' : 'cell', up(x), up(9), up(q), up(37), [2, 7, 2, 7])); places.push([up(x - 26), 0, up(q), up(37)]); x += q + 6; });
  b.s(slot('resources', up(26), up(9), up(372), up(37), { places }));
  const m = part(), s = 203;
  m.f(poly('mapHull', 'hull', cbox(0, 0, up(236), up(236), [0, up(22), 0, 0])));
  m.f(trim('mapTrim', 'trim', ups([[0, 0], [214, 0], [236, 22], [236, 236]]), 3.5));
  screen(m, 'mm', up(16), up(17), up(s), up(s), { arm: 27 });
  m.s(slot('minimap', up(16) + 2, up(17) + 2, up(s) - 4, up(s) - 4));
  const text = (id, y, h) => ({ id, ax: 'left', ay: 'bottom', x: 24, y, w: 620, h, layers: [{ id, slot: id, x: 0, y: 0, w: 620, h }] });
  put('low-top', { version: 3, screen: 1080, name: 'Mech, with a lower screen', race: 'terran', assets: {},
    panels: [text('alerts', 380, 110), text('chat', 500, 140),
      { id: 'minimap', ax: 'left', ay: 'bottom', x: 0, y: 0, w: up(236), h: up(236), visible: '{low.map}', layers: m.layers() },
      { id: 'resources', ax: 'right', ay: 'top', x: 0, y: 0, w: up(W), h: up(H), layers: b.layers() }],
    timelines: [{ id: 'attack', on: 'alert.attack', tracks: [{ target: 'minimap.mmEdge', prop: 'energyColor', keys: [[0, '$alert']] }, { target: 'minimap.mmEdge', prop: 'energy', keys: [[0, 0], [90, 1, 'out'], [420, 0.2], [560, 1, 'out'], [1300, 0, 'in']] }] }] });
}
