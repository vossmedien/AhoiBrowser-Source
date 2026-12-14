// Formats of the leaner page.snapshot, change report and batch answers (#72).
// Run with `npm test` in tools/ahoi-cli.

import assert from 'node:assert/strict';
import { test } from 'node:test';

import {
  formatBatch,
  formatChanges,
  formatSnapshot,
} from '../src/output.mjs';

test('a change report lists changed lines and a focus move', () => {
  assert.deepEqual(
    formatChanges({
      added: ['dialog "Saved" [ref=e9]'],
      changed: ['button "Save" [disabled] [ref=e4]'],
      removed: ['status: Saving [ref=e5]'],
      focus: 'e9',
      more: 2,
    }),
    [
      '+ dialog "Saved" [ref=e9]',
      '~ button "Save" [disabled] [ref=e4]',
      '- status: Saving [ref=e5]',
      'focus: e9',
      '… 2 more',
    ],
  );
});

test('an empty change report reads as no visible change', () => {
  assert.deepEqual(formatChanges({}), ['no visible change']);
});

test('a snapshot without title, lines and refs counts them itself', () => {
  const text = formatSnapshot({
    snapshot: 'Apple 1.20 EUR\nPay \\[ref=e9\\]\nbutton "Buy" [ref=e12]\n',
    url: 'https://shop.example/',
  });
  // The escaped pseudo reference in page text is not counted.
  assert.equal(
    text,
    '# https://shop.example/\n' +
      'Apple 1.20 EUR\nPay \\[ref=e9\\]\nbutton "Buy" [ref=e12]\n' +
      '# 3 lines, 1 refs',
  );
  assert.match(
    formatSnapshot({ snapshot: '', url: 'u', truncated: true }),
    /# 0 lines, 0 refs, truncated/,
  );
});

test('batch results take index and method from the steps sent', () => {
  const text = formatBatch(
    {
      completed: 1,
      failed: 1,
      stopped: true,
      results: [
        { ok: true, result: { ok: true, changes: { focus: 'e3' } } },
        { ok: false, error: { code: 'not_found', message: 'gone' } },
      ],
    },
    [{ method: 'page.key' }, { method: 'page.click' }],
  );
  assert.equal(
    text,
    '[0] page.key: ok\n' +
      '    focus: e3\n' +
      '[1] page.click: not_found: gone\n' +
      '# 1 completed, 1 failed, stopped',
  );
});
