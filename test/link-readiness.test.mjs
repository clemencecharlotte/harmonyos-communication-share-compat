// SPDX-License-Identifier: MIT
// Synthetic event sequences only; no equipment, network, or process access.
import test from 'node:test';
import assert from 'node:assert/strict';
import { createLinkReadiness } from '../src/link-readiness.mjs';

const control = 10;
const candidate = 20;
const peer = 'example-a';

function makeModel() {
  return createLinkReadiness({ controlSession: control, peer });
}

function event(kind, session = control, sender = peer) {
  return { kind, session, peer: sender };
}

function apply(model, events) {
  return events.map(item => model.handle(item));
}

function normalSequence() {
  return [
    event('request'),
    event('confirm'),
    event('candidate', candidate),
    event('dispatch', candidate),
    event('observe', candidate),
  ];
}

test('initial state is idle', () => {
  const model = makeModel();
  assert.equal(model.status(), 'idle');
});

test('ready occurs exactly once after all prerequisites', () => {
  const model = makeModel();
  assert.deepEqual(apply(model, normalSequence()), [false, false, false, false, true]);
  assert.equal(model.status(), 'ready');
  assert.equal(model.handle(event('observe', candidate)), false);
});

test('candidate and dispatch may precede confirmation after request', () => {
  const model = makeModel();
  const events = [event('request'), event('candidate', candidate),
    event('dispatch', candidate), event('confirm'), event('observe', candidate)];
  assert.deepEqual(apply(model, events), [false, false, false, false, true]);
});

test('no event except a valid request starts the pending phase', () => {
  const model = makeModel();
  assert.deepEqual(apply(model, normalSequence().slice(1)), [false, false, false, false]);
  assert.equal(model.status(), 'idle');
});

test('a missing confirmation prevents readiness', () => {
  const model = makeModel();
  const seq = normalSequence().filter(item => item.kind !== 'confirm');
  assert.ok(apply(model, seq).every(value => value === false));
  assert.equal(model.status(), 'pending');
});

test('a missing candidate prevents readiness', () => {
  const model = makeModel();
  const seq = normalSequence().filter(item => item.kind !== 'candidate');
  assert.ok(apply(model, seq).every(value => value === false));
  assert.equal(model.status(), 'pending');
});

test('a missing dispatch prevents readiness', () => {
  const model = makeModel();
  const seq = normalSequence().filter(item => item.kind !== 'dispatch');
  assert.ok(apply(model, seq).every(value => value === false));
  assert.equal(model.status(), 'pending');
});

test('an early observation is not retained', () => {
  const model = makeModel();
  const seq = [event('request'), event('candidate', candidate),
    event('dispatch', candidate), event('observe', candidate), event('confirm')];
  assert.ok(apply(model, seq).every(value => value === false));
  assert.equal(model.status(), 'pending');
  assert.equal(model.handle(event('observe', candidate)), true);
});

test('confirmation must belong to the control session', () => {
  const model = makeModel();
  const seq = normalSequence().map(item =>
    item.kind === 'confirm' ? event('confirm', candidate) : item);
  assert.ok(apply(model, seq).every(value => value === false));
});

test('the control session cannot bind itself as a candidate', () => {
  const model = makeModel();
  const seq = [event('request'), event('confirm'), event('candidate'),
    event('dispatch'), event('observe')];
  assert.ok(apply(model, seq).every(value => value === false));
});

test('an invalid alternative candidate cannot override the first binding', () => {
  const model = makeModel();
  const seq = [event('request'), event('confirm'), event('candidate', candidate),
    event('candidate', 30), event('dispatch', 30), event('observe', 30)];
  assert.ok(apply(model, seq).every(value => value === false));
  assert.equal(model.handle(event('dispatch', candidate)), false);
  assert.equal(model.handle(event('observe', candidate)), true);
});

test('repeated requests and duplicate events are idempotent', () => {
  const model = makeModel();
  const seq = normalSequence().flatMap(item => [item, item]);
  assert.equal(apply(model, seq).filter(Boolean).length, 1);
  assert.equal(model.status(), 'ready');
});

test('another peer cannot satisfy prerequisites', () => {
  for (const kind of ['request', 'confirm', 'candidate', 'dispatch', 'observe']) {
    const model = makeModel();
    const seq = normalSequence().map(item =>
      item.kind === kind ? { ...item, peer: 'example-b' } : item);
    assert.ok(apply(model, seq).every(value => value === false), kind);
  }
});

test('unknown event kinds are ignored', () => {
  const model = makeModel();
  assert.equal(model.handle(event('unknown')), false);
  assert.equal(model.status(), 'idle');
});

test('invalid event shapes are ignored', () => {
  const model = makeModel();
  for (const value of [null, undefined, 1, 'request', [], {}, { kind: 'request' }]) {
    assert.equal(model.handle(value), false);
  }
  assert.equal(model.status(), 'idle');
});

test('invalid session values are rejected without coercion', () => {
  const model = makeModel();
  for (const value of [-1, 1.1, Infinity, NaN, Number.MAX_SAFE_INTEGER + 1, '10', null]) {
    assert.equal(model.handle(event('request', value)), false);
  }
  assert.equal(model.status(), 'idle');
});

test('missing and non-string peer values are rejected', () => {
  const model = makeModel();
  for (const value of ['', ' ', 3, null, false, {}]) {
    assert.equal(model.handle(event('request', control, value)), false);
  }
});

test('invalid construction arguments fail clearly', () => {
  for (const options of [undefined, {}, { controlSession: '10', peer },
    { controlSession: -1, peer }, { controlSession: control, peer: '' }]) {
    assert.throws(() => createLinkReadiness(options), TypeError);
  }
});

test('zero is a valid session identifier', () => {
  const model = createLinkReadiness({ controlSession: 0, peer });
  const seq = [event('request', 0), event('confirm', 0),
    event('candidate', 1), event('dispatch', 1), event('observe', 1)];
  assert.equal(apply(model, seq).filter(Boolean).length, 1);
});

test('close from the control session makes the instance terminal', () => {
  const model = makeModel();
  assert.equal(model.handle(event('request')), false);
  assert.equal(model.handle(event('close')), false);
  assert.equal(model.status(), 'closed');
  assert.ok(apply(model, normalSequence()).every(value => value === false));
});

test('close from the selected candidate makes the instance terminal', () => {
  const model = makeModel();
  apply(model, normalSequence().slice(0, 4));
  assert.equal(model.handle(event('close', candidate)), false);
  assert.equal(model.status(), 'closed');
  assert.equal(model.handle(event('observe', candidate)), false);
});

test('an unrelated close does not terminate a pending instance', () => {
  const model = makeModel();
  apply(model, normalSequence().slice(0, 4));
  assert.equal(model.handle(event('close', 30)), false);
  assert.equal(model.handle(event('close', control, 'example-b')), false);
  assert.equal(model.status(), 'pending');
  assert.equal(model.handle(event('observe', candidate)), true);
});

test('a relevant close also ends a ready instance', () => {
  const model = makeModel();
  apply(model, normalSequence());
  model.handle(event('close', candidate));
  assert.equal(model.status(), 'closed');
  assert.equal(model.handle(event('observe', candidate)), false);
});

test('a new attempt uses a new independent instance', () => {
  const oldModel = makeModel();
  oldModel.handle(event('close'));
  const newModel = makeModel();
  assert.equal(apply(newModel, normalSequence()).filter(Boolean).length, 1);
  assert.equal(oldModel.status(), 'closed');
});

test('separate model instances do not share candidate or phase state', () => {
  const a = makeModel();
  const b = makeModel();
  apply(a, normalSequence().slice(0, 4));
  assert.equal(b.status(), 'idle');
  assert.equal(b.handle(event('observe', candidate)), false);
  assert.equal(a.handle(event('observe', candidate)), true);
});
