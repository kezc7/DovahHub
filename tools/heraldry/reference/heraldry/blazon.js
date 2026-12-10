// DovahHeraldry: the blazon, the arms described in words ("Azure, a dragon displayed Or, a bordure argent"). DovahHub
// shows it beside the shield; the shield itself never carries text.
//
// English blazon is a term of art with its own word order, so each language has a whole phrase table here rather than
// word-by-word strings. Phase 1 fills the other eight from tools/localization (DESIGN.md, languages).
(function (root) {
  'use strict';
  const H = (root.DovahHeraldry = root.DovahHeraldry || {});

  const en = {
    tinctures: { or: 'Or', argent: 'argent', gules: 'gules', azure: 'azure', vert: 'vert', sable: 'sable', purpure: 'purpure' },
    // {1} and {2}: the field's tinctures
    fields: {
      plain: '{1}',
      perPale: 'per pale {1} and {2}',
      perFess: 'per fess {1} and {2}',
      perBend: 'per bend {1} and {2}',
      perBendSinister: 'per bend sinister {1} and {2}',
      quarterly: 'quarterly {1} and {2}',
      perChevron: 'per chevron {1} and {2}',
      gyronny: 'gyronny {1} and {2}',
      paly: 'paly of six {1} and {2}',
      barry: 'barry of six {1} and {2}',
      chequy: 'chequy {1} and {2}',
    },
    ordinaries: { chief: 'a chief', fess: 'a fess', pale: 'a pale', bend: 'a bend', chevron: 'a chevron', cross: 'a cross', saltire: 'a saltire', bordure: 'a bordure' },
    // [one, many]
    charges: {
      dragon: ['a dragon displayed', 'dragons displayed'],
      wolf: ["a wolf's head erased", "wolves' heads erased"],
      bear: ['a bear passant', 'bears passant'],
      horse: ["a horse's head couped", "horses' heads couped"],
      hawk: ['a hawk displayed', 'hawks displayed'],
      sabreCat: ["a sabre cat's head erased", "sabre cats' heads erased"],
      mammoth: ['a mammoth statant', 'mammoths statant'],
      tree: ['a tree eradicated', 'trees eradicated'],
      sword: ['a sword erect', 'swords erect'],
      axe: ['an axe', 'axes'],
      crown: ['a crown', 'crowns'],
      moon: ['a crescent', 'crescents'],
      sun: ['a sun in splendour', 'suns in splendour'],
      tower: ['a tower', 'towers'],
      ship: ['a ship', 'ships'],
      anvil: ['an anvil', 'anvils'],
      wolfRampant: ['a wolf rampant', 'wolves rampant'],
      bearRampant: ['a bear rampant', 'bears rampant'],
      horseRampant: ['a horse rampant', 'horses rampant'],
      sabreCatRampant: ['a sabre cat rampant', 'sabre cats rampant'],
      mammothRampant: ['a mammoth rampant', 'mammoths rampant'],
    },
    numbers: { 2: 'two', 3: 'three', 4: 'four' },
    counterchanged: 'counterchanged',
    // {field}, {charge} (with its tincture), {ordinary} (with its tincture), {count} {charges} (plural with tincture)
    lone: '{field}, {charge}',
    withOrdinary: '{field}, {ordinary}',
    chargeAndOrdinary: '{field}, {charge}, {ordinary}',
    between: '{field}, {ordinary} between {count} {charges}',
  };

  H.BLAZON = { en };

  const fill = (pattern, values) => pattern.replace(/\{(\w+)\}/g, (_, k) => (values[k] != null ? values[k] : ''));
  const capital = (s) => s.charAt(0).toUpperCase() + s.slice(1);

  // The arms in words, in the given language (English when that language has no table yet).
  H.blazon = function (arms, lang) {
    const T = H.BLAZON[lang] || en;
    const t = arms.tinctures || [];
    const tw = (x) => T.tinctures[x] || x;
    const field = fill(T.fields[arms.field] || T.fields.plain, { 1: tw(t[0]), 2: tw(t[1]) });
    const ord = arms.ordinary && arms.ordinary !== 'none' ? `${T.ordinaries[arms.ordinary]} ${tw(arms.ordinaryTincture)}` : '';
    const has = arms.charge && arms.charge !== 'none' && T.charges[arms.charge];
    const ct = arms.counterchanged ? T.counterchanged : tw(arms.chargeTincture);
    const count = has ? H.chargeCount(arms) : 0;
    let text;
    if (!has) text = ord ? fill(T.withOrdinary, { field, ordinary: ord }) : field;
    else if (count > 1) text = fill(T.between, { field, ordinary: ord, count: T.numbers[count], charges: `${T.charges[arms.charge][1]} ${ct}` });
    else if (ord) text = fill(T.chargeAndOrdinary, { field, charge: `${T.charges[arms.charge][0]} ${ct}`, ordinary: ord });
    else text = fill(T.lone, { field, charge: `${T.charges[arms.charge][0]} ${ct}` });
    return capital(text);
  };
})(typeof globalThis !== 'undefined' ? globalThis : this);
