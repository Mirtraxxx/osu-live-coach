import fs from 'node:fs';
import vm from 'node:vm';
import assert from 'node:assert/strict';
import path from 'node:path';

const htmlPath = path.resolve('gallop_killer.html');
const html = fs.readFileSync(htmlPath, 'utf8');

// 1. Verify zero external CDN/network links in HTML & all $('id') exist in HTML
assert.ok(!/<script[^>]+src=/i.test(html), 'Should have no external <script src>');
assert.ok(!/<link[^>]+href=["']https?:/i.test(html), 'Should have no external stylesheet links');

const htmlIds = new Set([...html.matchAll(/\bid=["']([^"']+)["']/g)].map(m => m[1]));
for (const m of html.matchAll(/\$\(\s*['"]([^'"]+)['"]\s*\)/g)) {
  assert.ok(htmlIds.has(m[1]), `Missing HTML element for id="${m[1]}"`);
}

// 2. Extract inline <script> and validate syntax + load GallopEngine
const match = html.match(/<script>([\s\S]*?)<\/script>/);
assert.ok(match && match[1], 'Inline <script> tag must exist');
const scriptSrc = match[1];

// Verify all el.<prop> references exist in el = { ... }
const elBlockMatch = scriptSrc.match(/const el = \{([\s\S]*?)\};/);
assert.ok(elBlockMatch, 'el map must exist');
const elKeys = new Set([...elBlockMatch[1].matchAll(/(\w+)\s*:/g)].map(m => m[1]));
for (const m of scriptSrc.matchAll(/\bel\.(\w+)\b/g)) {
  assert.ok(elKeys.has(m[1]), `Missing el.${m[1]} in DOM ref map`);
}

// Syntax check via vm.Script
new vm.Script(scriptSrc, { filename: 'gallop_killer.inline.js' });

// Minimal DOM stub so the IIFE initializes cleanly and exposes window.GallopEngine
function makeStubEl() {
  return {
    textContent: '',
    innerHTML: '',
    className: '',
    value: '0',
    style: {},
    dataset: {},
    classList: {
      toggle() {},
      add() {},
      remove() {}
    },
    addEventListener() {},
    querySelectorAll() { return []; },
    appendChild() {},
    blur() {},
    getBoundingClientRect() { return { width: 800, height: 120 }; },
    getContext() {
      return {
        setTransform() {}, clearRect() {}, fillRect() {}, beginPath() {},
        moveTo() {}, lineTo() {}, stroke() {}, fill() {}, arc() {},
        closePath() {}, fillText() {}, setLineDash() {}
      };
    }
  };
}

const elCache = new Map();
const sandbox = {
  Math, Number, String, Array, Object, Set, Map, Infinity,
  performance: { now: () => 0 },
  devicePixelRatio: 1,
  requestAnimationFrame: () => 1,
  setInterval: () => 1,
  clearInterval: () => {},
  window: null,
  document: {
    getElementById(id) {
      if (!elCache.has(id)) elCache.set(id, makeStubEl());
      return elCache.get(id);
    },
    createElement() { return makeStubEl(); }
  }
};
sandbox.window = sandbox;
sandbox.window.addEventListener = () => {};

vm.runInNewContext(scriptSrc, sandbox);
const Engine = sandbox.window.GallopEngine;
assert.ok(Engine, 'GallopEngine should be exposed');

// 3. Test alternating gallop: K1->K2 = 125ms, K2->K1 = 110ms => 15.0ms gallop
{
  const eng = Engine.createEngineState();
  let t = 1000;
  // Tap sequence: K1, +125 K2, +110 K1, +125 K2, +110 K1, +125 K2
  const seq = [
    ['k1', 0],
    ['k2', 125],
    ['k1', 110],
    ['k2', 125],
    ['k1', 110],
    ['k2', 125]
  ];
  for (const [k, delta] of seq) {
    t += delta;
    Engine.processKeyDown(eng, k, t);
    Engine.processKeyUp(eng, k, t + (k === 'k1' ? 55 : 40)); // clean non-overlapping holds
  }
  const tel = Engine.computeTelemetry(eng, 'free', 'S', 'F');
  assert.equal(tel.med12, 125);
  assert.equal(tel.med21, 110);
  assert.equal(tel.gallopGap, 15);
  assert.equal(tel.signedSplit, 15);
  assert.equal(tel.meanSplit, 15);
  assert.equal(tel.callout, 'K2 (F) firing late');
  assert.equal(tel.severity, 'bad');
  assert.ok(Math.abs(tel.jumpBpm - 30000 / 117.5) < 1e-6);
  assert.ok(Math.abs(tel.streamBpm - 15000 / 117.5) < 1e-6);
  assert.equal(tel.k1HoldMed, 55);
  assert.equal(tel.k2HoldMed, 40);
  assert.equal(tel.holdDiff, 15);
  assert.equal(tel.overlapPct, 0);
  assert.equal(tel.chatterPct, 0);
}

// 4. Test reverse gallop + dead even + idle gap (>600ms)
{
  const eng = Engine.createEngineState();
  Engine.processKeyDown(eng, 'k1', 100);
  Engine.processKeyUp(eng, 'k1', 140);
  Engine.processKeyDown(eng, 'k2', 200); // +100ms
  Engine.processKeyUp(eng, 'k2', 240);
  Engine.processKeyDown(eng, 'k1', 312); // +112ms
  Engine.processKeyUp(eng, 'k1', 352);
  // Idle pause of 900ms (> 600ms) should be ignored!
  Engine.processKeyDown(eng, 'k2', 1212);
  Engine.processKeyUp(eng, 'k2', 1252);
  Engine.processKeyDown(eng, 'k1', 1324); // +112ms
  Engine.processKeyUp(eng, 'k1', 1364);

  const tel = Engine.computeTelemetry(eng, 'free', 'S', 'F');
  assert.equal(tel.med12, 100);
  assert.equal(tel.med21, 112);
  assert.equal(tel.gallopGap, 12);
  assert.equal(tel.callout, 'K1 (S) firing late');
}

// 5. Test dead even (<4ms)
{
  const eng = Engine.createEngineState();
  Engine.processKeyDown(eng, 'k1', 100);
  Engine.processKeyUp(eng, 'k1', 140);
  Engine.processKeyDown(eng, 'k2', 215); // +115
  Engine.processKeyUp(eng, 'k2', 255);
  Engine.processKeyDown(eng, 'k1', 328); // +113
  Engine.processKeyUp(eng, 'k1', 368);
  const tel = Engine.computeTelemetry(eng, 'free', 'D', 'F');
  assert.equal(tel.gallopGap, 2);
  assert.equal(tel.callout, 'Dead even (<4ms)');
  assert.equal(tel.severity, 'good');
}

// 6. Test overlap detection & rapid-trigger micro-chatter (<45ms same-key repress)
{
  const eng = Engine.createEngineState();
  // Press K1 at 0, press K2 at 110 WHILE K1 is still held -> overlap!
  const t1 = Engine.processKeyDown(eng, 'k1', 0);
  const t2 = Engine.processKeyDown(eng, 'k2', 110);
  assert.equal(t1.isOverlap, false);
  assert.equal(t2.isOverlap, true);
  Engine.processKeyUp(eng, 'k2', 120);

  // Release K1 at 130, re-press K1 at 155 (25ms < 45ms) -> chatter!
  Engine.processKeyUp(eng, 'k1', 130);
  const t3 = Engine.processKeyDown(eng, 'k1', 155);
  assert.equal(t3.isChatter, true);
  assert.equal(t3.releaseToRepressMs, 25);

  // Release K1 at 180, re-press K1 at 230 (50ms >= 45ms) -> NOT chatter
  Engine.processKeyUp(eng, 'k1', 180);
  const t4 = Engine.processKeyDown(eng, 'k1', 230);
  assert.equal(t4.isChatter, false);

  assert.equal(eng.overlapCount, 1);
  assert.equal(eng.chatterCount, 1);
}

// 7. Test Burst Grading
{
  const cleanBurst = [
    { key: 'k1', time: 1000, hitErrorMs: -1, isChatter: false },
    { key: 'k2', time: 1060, hitErrorMs: 1, isChatter: false },
    { key: 'k1', time: 1121, hitErrorMs: -0.5, isChatter: false },
    { key: 'k2', time: 1180, hitErrorMs: 0.5, isChatter: false },
    { key: 'k1', time: 1240, hitErrorMs: 0, isChatter: false }
  ];
  const res = Engine.gradeBurst(cleanBurst, 5);
  assert.equal(res.grade, 'SS');
  assert.ok(res.gallop < 2);
}

console.log('ALL GALLOP KILLER CHECKS PASSED (syntax, zero-CDN, gallop=15.0ms, idle-gap, overlap, <45ms chatter, burst grade).');
