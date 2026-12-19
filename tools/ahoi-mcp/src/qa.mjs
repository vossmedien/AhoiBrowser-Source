import { mkdtemp, writeFile } from 'node:fs/promises';
import { McpStdioServer } from './mcp-server.mjs';
import { launch, fail, origin } from './qa-browser.mjs';
import { page, emulate } from './qa-page.mjs';
import { capture, MAX_BYTES } from './qa-image.mjs';

const bool = { type: 'boolean' };
const str = { type: 'string', minLength: 1, maxLength: 512 };
const integer = (minimum, maximum) => ({ type: 'integer', minimum, maximum });
const choice = (...values) => ({ type: 'string', enum: values });
const object = (properties, required = []) =>
  ({ type: 'object', additionalProperties: false, properties, required });
const viewport = { width: integer(240, 4096), height: integer(200, 4096),
  dpr: { type: 'number', minimum: .5, maximum: 3 }, touch: bool,
  color: choice('light', 'dark'), reducedMotion: bool };
const target = { ref: str, scope: str, selector: str, role: str, name: str };
const ready = { wait: choice('visible', 'covered', 'ready', 'focused', 'active', 'stable'),
  transition: str, timeout: integer(100, 10000) };
const image = { fullPage: bool, element: bool,
  clip: object({ x: integer(0, 1000000), y: integer(0, 1000000),
    width: integer(1, 16384), height: integer(1, 32768) }, ['x', 'y', 'width', 'height']),
  scale: { type: 'number', minimum: .05, maximum: 1 }, maxWidth: integer(64, 4096),
  maxBytes: integer(16384, MAX_BYTES), quality: integer(1, 100), format: choice('png', 'jpeg') };
const keys = ['Tab', 'Enter', 'Escape', 'ArrowDown', 'ArrowUp', 'ArrowLeft', 'ArrowRight', 'Space'];
const definitions = [
  ['open', 'Open an HTTP(S) page in the disposable Ahoi tab. Optionally emulate before navigation.',
    { url: { ...str, maxLength: 4096 }, ...viewport }, ['url']],
  ['viewport', 'Set width + height in CSS pixels and optional media, or reset all overrides.',
    { ...viewport, reset: bool }],
  ['inspect', 'Measure one target or all matches (up to 64). Use selector or AX role + name within a CSS scope.',
    { ...target, ...ready, all: bool }],
  ['capture', 'Stable PNG or JPEG with exact geometry. clip uses document CSS pixels. element crops to target.',
    { ...target, ...ready, ...image }],
  ['interact', 'Perform one action. Optional capture after settling, trace for transition samples.',
    { ...target, ...ready, ...image, capture: bool, trace: bool,
      action: choice('hover', 'leave', 'scroll', 'focus', 'click', 'key', 'type'),
      key: choice(...keys), text: str }, ['action']],
  ['diagnostics', 'Last 128 resource/status, console and exception events. since in epoch ms, site as origin.',
    { since: integer(0, Number.MAX_SAFE_INTEGER), site: str }],
  ['close', 'Discard the isolated browser and temporary profile.', {}],
];
export const tools = definitions.map(([id, description, properties, required]) =>
  ({ name: 'qa.' + id, description, inputSchema: object(properties, required) }));

function validate(schema, value, key) {
  const invalid = () => fail('arguments', 'Invalid or missing ' + key);
  if (schema.type === 'object') {
    if (!value || Array.isArray(value) || typeof value !== 'object') invalid();
    for (const name of schema.required) if (!Object.hasOwn(value, name)) invalid();
    for (const [k, v] of Object.entries(value)) {
      if (!Object.hasOwn(schema.properties, k)) invalid();
      validate(schema.properties[k], v, k);
    }
  } else if (schema.type === 'integer' ? !Number.isSafeInteger(value) :
    typeof value !== schema.type) invalid();
  else if (schema.enum && !schema.enum.includes(value)) invalid();
  else if (typeof value === 'string' &&
    (value.length < schema.minLength || value.length > schema.maxLength)) invalid();
  else if (typeof value === 'number' &&
    (!Number.isFinite(value) || value < schema.minimum || value > schema.maximum)) invalid();
}

export function check(name, a) {
  validate(tools.find(t => t.name === name).inputSchema, a, name);
  if (a.url && !origin(a.url)) fail('url', 'Use HTTP(S) without credentials');
  const metrics = Object.keys(viewport).some(k => k in a);
  if ((a.reset && metrics) || (!a.reset && (metrics || name === 'qa.viewport') &&
      (!a.width || !a.height || a.width * a.height * (a.dpr ?? 1) ** 2 > 16000000))) {
    fail('viewport', 'Provide width and height within 16 MP or reset alone');
  }
  if (a.wait === 'active' && a.action !== 'click') {
    fail('arguments', 'Use active with click to measure while pressed');
  }
  const targets = [a.selector, a.ref, a.role || a.name].filter(Boolean).length;
  if (targets > 1 || (a.scope && (!targets || a.ref)) || (a.element && !targets) ||
      (!targets && a.action && !['leave', 'key'].includes(a.action))) {
    fail('target', 'Specify a selector, a ref or an accessible role/name');
  }
  if ([a.fullPage, a.clip, a.element].filter(Boolean).length > 1 ||
      (a.quality && a.format !== 'jpeg')) fail('image', 'Choose one crop mode. Quality requires JPEG');
  if ((a.action === 'key') !== !!a.key || (a.action === 'type') !== !!a.text) {
    fail('arguments', 'Use key only for key and text only for type');
  }
}

async function interact(send, measure, target, a, observe) {
  const { action, key, text, timeout } = a;
  const targetedKey = action === 'key' && (a.selector || a.ref || a.role || a.name);
  const focus = Boolean(targetedKey || action === 'focus' || action === 'type');
  let before, stage = 'prepare', dispatched = false;
  try {
    const pointer = ['hover', 'click'].includes(action);
    before = await measure(target, {
      scroll: !['leave', 'key'].includes(action) || Boolean(targetedKey), focus, timeout,
      input: pointer ? 'pointer' : focus || action === 'key' ? 'keyboard' : undefined,
      wait: focus ? 'focused' : pointer ? 'ready' : 'stable',
    });
    if (action === 'key') {
      const windowsVirtualKeyCode = [9, 13, 27, 40, 38, 37, 39, 32][keys.indexOf(key)];
      const event = { windowsVirtualKeyCode, code: key, key: key === 'Space' ? ' ' : key };
      const char = key === 'Space' ? ' ' : key === 'Enter' ? '\r' : undefined;
      stage = 'keyDown';
      await send('Input.dispatchKeyEvent', {
        ...event, type: char ? 'keyDown' : 'rawKeyDown', text: char });
      dispatched = true;
      stage = 'keyUp';
      await send('Input.dispatchKeyEvent', { ...event, type: 'keyUp' });
    } else if (action === 'type') {
      stage = 'insertText';
      await send('Input.insertText', { text });
    } else if (['hover', 'leave', 'click'].includes(action)) {
      stage = 'mouseMoved';
      await send('Input.dispatchMouseEvent', { type: 'mouseMoved',
        ...(action === 'leave' ? { x: -1, y: -1 } : before.point) });
      if (action === 'click') {
        stage = 'revalidate';
        const now = await measure(target, { timeout, input: 'pointer', wait: 'ready' });
        if (!now.hovered || now.point.x !== before.point.x || now.point.y !== before.point.y) {
          fail('target_moved', 'Target moved on hover. Inspect again before clicking');
        }
        const event = { ...now.point, button: 'left', clickCount: 1 };
        stage = 'mousePressed';
        await send('Input.dispatchMouseEvent', { ...event, type: 'mousePressed', buttons: 1 });
        dispatched = true;
        try {
          if (a.wait === 'active') {
            stage = 'measure';
            return { before, dispatched, settled: true, ...await observe() };
          }
        } finally {
          const previous = stage;
          stage = 'mouseReleased';
          await send('Input.dispatchMouseEvent', { ...event, type: 'mouseReleased' });
          stage = previous;
        }
      }
    }
    dispatched = true;
    stage = 'measure';
    return { before, dispatched, settled: true, ...await observe() };
  } catch (error) {
    // A command timeout can occur after the renderer has acted. Do not retry.
    return { before, dispatched: dispatched || (stage === 'revalidate' ? false : 'unknown'),
      stage, settled: false, reason: error.data?.qaCode ?? 'protocol', last: error.data?.last };
  }
}

export async function qaMain(argv) {
  if (argv.length === 1 && argv[0] === '--list-tools') {
    process.stdout.write(JSON.stringify({ tools }) + '\n');
    return;
  }
  const save = argv.length === 1 && argv[0] === '--save-images';
  if (!save && argv.length) fail('arguments', 'Use --qa with --list-tools or --save-images only');
  let directory, count = 0;
  let browser, launching;
  const refs = new Map();
  async function close() {
    await launching?.catch(() => {});
    await browser?.close();
    browser = undefined;
    refs.clear();
  }
  async function call(name, a) {
    check(name, a);
    if (name === 'qa.close') {
      await close();
      return { closed: true };
    }
    if (!browser && name !== 'qa.open') fail('closed', 'Run qa.open first');
    if (!browser) {
      launching = launch().then(b => { browser = b; });
      await launching;
    }
    const { send, events, product, protocolVersion } = browser;
    if (name === 'qa.diagnostics') return { events: events.list(a), product, protocolVersion };
    if (name === 'qa.viewport' || a.width) await emulate(send, a);
    let loader;
    if (name === 'qa.open') {
      refs.clear();
      const nav = await send('Page.navigate', { url: a.url });
      if (nav.errorText || nav.isDownload) fail('navigation', 'Navigation failed or download blocked');
      loader = nav.loaderId;
    }
    const { resolve, measure, boundSend } = await page(send, refs, loader);
    const options = { geometryOnly: name === 'qa.viewport', wait: a.wait, timeout: a.timeout, transition: a.transition };
    try {
      const targets = await resolve(a);
      if (a.all) return { matches: await Promise.all(targets.map(t => measure(t, options))) };
      const [target] = targets;
      async function observe() {
        const result = await measure(target, { ...options, trace: a.trace });
        if (name === 'qa.viewport' || name === 'qa.open') {
          return { viewport: result.viewport, fonts: result.fonts, product, protocolVersion };
        }
        try {
          const shot = a.capture || name === 'qa.capture' ? await capture(boundSend, a, result) : {};
          return { result, ...shot };
        } catch (error) {
          if (!a.action) throw error;
          return { result, captureError: error.data ?? { qaCode: 'image' } };
        }
      }
      return await (a.action ? interact(boundSend, measure, target, a, observe) : observe());
    } finally {
      await send('Runtime.releaseObjectGroup', { objectGroup: 'qa-step' }).catch(() => {});
    }
  }
  let tail = Promise.resolve(), queued = 0;
  const server = new McpStdioServer({
    tools, serverInfo: { name: 'ahoi-qa', version: '0.1.0' },
    instructions: 'Isolated Ahoi QA, one disposable tab. Start with qa.open. No ACP or profile access.',
    callTool(name, args) {
      if (queued >= 16) fail('busy', 'Too many queued steps');
      ++queued;
      const current = tail.then(async () => {
        const start = Date.now();
        const value = await call(name, args);
        if (save && value.dataBase64) {
          if (count < 16) {
            try {
              directory ??= await mkdtemp('/private/tmp/ahoi-images-');
              const path = directory + '/' + (++count) + (value.mimeType === 'image/png' ? '.png' : '.jpg');
              await writeFile(path, Buffer.from(value.dataBase64, 'base64'), { flag: 'wx', mode: 0o600 });
              value.file = path;
            } catch {
              value.fileError = 'write_failed';
            }
          } else value.fileError = 'limit_16';
        }
        return { ...value, elapsedMs: Date.now() - start };
      }).finally(() => { --queued; });
      tail = current.catch(() => {});
      return current;
    },
  });
  const shutdown = () => { void close().finally(() => process.exit(1)); };
  process.stdout.on('error', shutdown);
  process.once('SIGHUP', shutdown);
  process.once('SIGINT', shutdown);
  process.once('SIGTERM', shutdown);
  try { await server.run(); } finally { await close(); }
}
