import test from 'node:test';
import assert from 'node:assert/strict';
import { diagnostics } from '../src/qa-browser.mjs';
import { capture } from '../src/qa-image.mjs';
import { check } from '../src/qa.mjs';

test('rejects access to profiles, files, raw scripts and unrestricted dimensions', () => {
  for (const url of ['file:///tmp/test', 'https://me:password@example.org/', 'chrome://settings',
    'javascript:void(0)', 'data:text/html,test', 'blob:https://example.org/']) {
    assert.throws(() => check('qa.open', { url }));
  }
  for (const arg of [{ path: '/tmp/test' }, { expression: '1' }, { tabId: 'secret' },
    { fullPage: true, element: true, selector: 'b' }, { maxBytes: 4 * 1024 * 1024 },
    { clip: { x: 0, y: 0, width: 10, height: -2 } }, { ref: 'a', selector: 'b' }]) {
    assert.throws(() => check('qa.capture', arg));
  }
  assert.throws(() => check('qa.viewport', { width: 4096, height: 4096, dpr: 3 }));
  assert.throws(() => check('qa.interact', { action: 'click' }));
  check('qa.open', { url: 'https://example.org/', width: 1748, height: 990, dpr: 2 });
  check('qa.interact', { action: 'hover', scope: '#a', role: 'button', name: 'Next', capture: true });
});

test('diagnostic ring retains status but no raw request, resource path or exception text', () => {
  const d = diagnostics();
  for (let i = 0; i < 140; ++i) {
    d.record({ method: 'Network.responseReceived', params: {
      type: 'Document', requestId: String(i), timestamp: i, response: {
        status: 502, url: 'https://example.org/SECRET?q=SECRET', headers: { cookie: 'SECRET' },
      } } });
  }
  d.record({ method: 'Runtime.exceptionThrown', params: { exceptionDetails: { text: 'SECRET' } } });
  assert.equal(d.list().length, 128);
  assert.equal(d.list({ site: 'https://example.org' }).length, 127);
  assert.equal(d.list()[0].status, 502);
  assert.equal(d.list().at(-1).type, 'exception');
  assert.ok(!JSON.stringify(d.list()).includes('SECRET'));
});

test('limited image retry preserves the exact CSS crop and never resizes the page', async () => {
  const clips = [];
  const send = async (method, params) => {
    if (method === 'Page.getLayoutMetrics') return { cssContentSize: { width: 1748, height: 9000 } };
    assert.equal(method, 'Page.captureScreenshot');
    const { scale, ...area } = params.clip;
    clips.push(area);
    const header = Buffer.alloc(clips.length === 1 ? 33000 : 1000);
    header.write('IHDR', 12);
    header.writeUInt32BE(Math.round(area.width * 2 * scale), 16);
    header.writeUInt32BE(Math.round(area.height * 2 * scale), 20);
    return { data: header.toString('base64') };
  };
  const clip = { x: 40, y: 500, width: 800, height: 640 };
  const result = await capture(send, { clip, maxBytes: 16384 }, { viewport: { dpr: 2, visualViewport: { width: 1748, height: 980 } } });
  assert.deepEqual(clips, [clip, clip]);
  assert.ok(result.width < 1600 && result.height < 1280);
  assert.equal(result.bytes, 1000);
});
