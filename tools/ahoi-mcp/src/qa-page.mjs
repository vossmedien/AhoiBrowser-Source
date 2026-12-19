import { fail, origin } from './qa-browser.mjs';

// Each returned ref is tied to a specific document and DOM node. Never replay a
// write after a navigation, timeout, stale reference or ambiguous lookup.
export async function page(send, refs, loader) {
  const { frameTree: { frame } } = await send('Page.getFrameTree');
  if (!origin(frame.url) || (loader && frame.loaderId !== loader)) {
    fail('navigation', 'Expected the new HTTP(S) document. Re-open the page');
  }
  const { executionContextId } = await send('Page.createIsolatedWorld', { frameId: frame.id,
    worldName: 'ahoi-qa' });
  if (loader) {
    // Committing a streaming response can precede its first HTML element.
    const { result } = await send('Runtime.evaluate', {
      contextId: executionContextId, awaitPromise: true, returnByValue: true,
      expression: `new Promise(resolve => {
        if (document.documentElement) return resolve(true);
        const observer = new MutationObserver(() => {
          if (document.documentElement) finish(true);
        });
        const timer = setTimeout(() => finish(false), 5000);
        function finish(value) { observer.disconnect(); clearTimeout(timer); resolve(value); }
        observer.observe(document, { childList: true });
      })`,
    });
    if (!result.value) fail('timeout', 'No document root after navigation');
  }
  const { root } = await send('DOM.getDocument', { depth: 0 });
  async function resolve({ selector, scope, role, name, ref, all }) {
    let ids;
    if (ref) {
      const entry = refs.get(ref);
      if (entry?.loader !== frame.loaderId) fail('stale_ref', 'Inspect the element again');
      ids = [entry.backendNodeId];
    } else {
      let nodeId = root.nodeId;
      if (scope) {
        const { nodeIds } = await send('DOM.querySelectorAll', { nodeId, selector: scope });
        if (nodeIds.length !== 1) fail('scope', 'Choose one scope', { count: nodeIds.length });
        [nodeId] = nodeIds;
      }
      if (role || name) {
        const { nodes } = await send('Accessibility.queryAXTree', {
          nodeId, role, accessibleName: name });
        ids = nodes.filter(n => !n.ignored && n.backendDOMNodeId).map(n => n.backendDOMNodeId);
      } else {
        const { nodeIds } = await send('DOM.querySelectorAll', { nodeId, selector: selector || 'html' });
        if (nodeIds.length > 64 || (!all && nodeIds.length !== 1)) ambiguous(nodeIds.length);
        ids = [];
        for (const id of nodeIds) {
          const { node } = await send('DOM.describeNode', { nodeId: id, depth: 0 });
          ids.push(node.backendNodeId);
        }
      }
    }
    if (!ids.length || ids.length > 64 || (!all && ids.length !== 1)) ambiguous(ids.length);
    const targets = [];
    for (const backendNodeId of ids) {
      const { object } = await send('DOM.resolveNode', {
        backendNodeId, executionContextId, objectGroup: 'qa-step',
      }).catch(() => fail('stale_ref', 'Inspect the element again'));
      if (!object.objectId) fail('stale_ref', 'Inspect the element again');
      const key = ref || 'r' + frame.loaderId.slice(-8) + '-' + backendNodeId;
      refs.set(key, { loader: frame.loaderId, backendNodeId });
      if (refs.size > 256) refs.delete(refs.keys().next().value);
      targets.push({ ref: key, objectId: object.objectId });
    }
    return targets;
  }
  function ambiguous(count) {
    fail('target', 'Use a unique selector or narrow role and name with scope', { count });
  }
  async function measure(target, options) {
    const { result, exceptionDetails } = await send('Runtime.callFunctionOn', {
      objectId: target.objectId, functionDeclaration: probe.toString(),
      arguments: [{ value: options }], returnByValue: true, awaitPromise: true,
    });
    if (exceptionDetails || !result.value) fail('stale_ref', 'Inspect the element again');
    if (result.value.frameBlocked) fail('frame', 'Input is restricted to the top document');
    if (result.value.timeout) fail('timeout', 'Page state did not settle', { last: result.value });
    return { ref: target.ref, ...result.value };
  }
  async function checkDocument() {
    const { frameTree: { frame: current } } = await send('Page.getFrameTree');
    if (current.id !== frame.id || current.loaderId !== frame.loaderId ||
        current.url !== frame.url) fail('navigation', 'Document changed. Inspect again');
  }
  async function boundSend(method, params) {
    await checkDocument();
    if (method.startsWith('Input.')) {
      const isMouse = method === 'Input.dispatchMouseEvent';
      if (!isMouse || params.x >= 0) {
        const { result } = await send('Runtime.evaluate', {
          contextId: executionContextId, returnByValue: true,
          expression: `(${topLevelInput.toString()})(${isMouse ? params.x : 'null'},${isMouse ? params.y : 'null'})`,
        });
        if (!result.value) fail('frame', 'Input outside the top document');
      }
    }
    const result = await send(method, params);
    if (method === 'Page.captureScreenshot') await checkDocument();
    return result;
  }
  return { resolve, measure, boundSend };
}

// Repeat the frame check just before input, including open shadow trees.
function topLevelInput(x, y) {
  function hit(root) { return x === null ? root.activeElement : root.elementFromPoint(x, y); }
  let node = hit(document);
  while (node?.shadowRoot) {
    const inner = hit(node.shadowRoot);
    if (!inner || inner === node) break;
    node = inner;
  }
  return !!node && !node.matches('iframe,frame,object,embed,fencedframe');
}

// Runs in an isolated world, never in the site's JS context. No caller-supplied
// expressions, form values, text, attributes or cross-origin frame traversal.
async function probe({ input, scroll, focus, wait, timeout = 5000, transition, trace, geometryOnly }) {
  const el = this;
  if (!(el instanceof Element) || !el.isConnected) return null;
  const embedded = 'iframe,frame,object,embed,fencedframe';
  if (input && el.matches(embedded)) return { frameBlocked: true };
  if (scroll) el.scrollIntoView({ block: 'center', inline: 'nearest', behavior: 'instant' });
  if (focus) el.focus({ preventScroll: true });
  const until = performance.now() + timeout;
  let previous, stable = 0, last;
  const samples = [];
  do {
    // IntersectionObserver intersects all ancestor clips, including overflow
    // containers, at the same rendering update as the target's bounding box.
    const entry = await new Promise(resolve => {
      const observer = new IntersectionObserver(([entry]) => {
        observer.disconnect();
        resolve(entry);
      });
      observer.observe(el);
    });
    if (!el.isConnected) return null;
    const { x, y, width, height } = entry.boundingClientRect;
    const { left, top, width: w, height: h } = entry.intersectionRect;
    const point = { x: left + w / 2, y: top + h / 2 };
    const hit = w && h ? document.elementFromPoint(point.x, point.y) : null;
    if (input === 'pointer' && hit?.matches(embedded)) return { frameBlocked: true };
    if (input === 'keyboard') {
      let activeElement = document.activeElement;
      while (activeElement?.shadowRoot?.activeElement) activeElement = activeElement.shadowRoot.activeElement;
      if (activeElement?.matches(embedded)) return { frameBlocked: true };
    }
    const style = getComputedStyle(el);
    const visible = !!(w && h && el.checkVisibility({ opacityProperty: true,
      visibilityProperty: true }));
    const coveredBy = hit && !el.contains(hit) ? hit.localName : null;
    const focused = document.activeElement === el;
    const animations = el.getAnimations().filter(a =>
      (a.pending || a.playState === 'running') &&
      Number.isFinite(a.effect?.getComputedTiming().endTime) &&
      (!transition || a.transitionProperty === transition));
    const box = { x, y, width, height };
    const active = el.matches(':active');
    const fonts = document.fonts.status === 'loaded';
    const images = (el instanceof HTMLImageElement ? [el] : [...el.querySelectorAll('img')])
      .filter(i => {
        if (i.complete) return false;
        const r = i.getBoundingClientRect();
        return r.height && r.width && r.top < innerHeight && r.bottom > 0 &&
          r.left < innerWidth && r.right > 0;
      })
      .length;
    const key = JSON.stringify([box, left, top, w, h, scrollX, scrollY, style.backgroundColor, style.color, style.boxShadow]);
    stable = key === previous ? stable + 1 : 0;
    previous = key;
    if (trace && samples.length < 48) samples.push({
      ms: Math.round(performance.now() - (until - timeout)), shadow: style.boxShadow, background: style.backgroundColor,
      color: style.color, opacity: style.opacity, animations: animations.length });
    last = { box, visible, point, coveredBy, focused, active, fonts, pendingImages: images,
      animations: animations.length, stableFrames: stable + 1 };
    const state = { visible, covered: !!coveredBy, focused, active,
      ready: visible && !!hit && !coveredBy, stable: true }[wait || 'stable'];
    if (state && fonts && (geometryOnly || !images) && stable >= 2 && !animations.length &&
        document.readyState !== 'loading') {
      const range = document.createRange();
      range.selectNodeContents(el);
      return { ...last, clipped: { x: left, y: top, width: w, height: h },
        documentBox: { x: x + scrollX, y: y + scrollY, width, height },
        lines: el.childElementCount ? undefined : range.getClientRects().length,
        overflowX: Math.max(0, el.scrollWidth - el.clientWidth), padding: style.padding,
        font: style.fontFamily, fontSize: style.fontSize, color: style.color,
        shadow: style.boxShadow, background: style.backgroundColor, transition: style.transitionDuration,
        focusVisible: el.matches(':focus-visible'), hovered: el.matches(':hover'),
        expanded: el.closest('details')?.open, samples: trace ? samples : undefined,
        viewport: { innerWidth, innerHeight, dpr: devicePixelRatio,
          touch: navigator.maxTouchPoints > 0, scrollX, scrollY,
          dark: matchMedia('(prefers-color-scheme: dark)').matches,
          reducedMotion: matchMedia('(prefers-reduced-motion: reduce)').matches,
          visualViewport: { width: visualViewport.width, height: visualViewport.height,
            scale: visualViewport.scale, pageX: visualViewport.pageLeft, pageY: visualViewport.pageTop } } };
    }
  } while (performance.now() < until);
  return { ...last, timeout: true };
}

export async function emulate(send, { reset, width, height, dpr = 1, touch = false,
  color = 'light', reducedMotion = false }) {
  await send('Emulation.setScrollbarsHidden', { hidden: !reset });
  if (reset) await send('Emulation.clearDeviceMetricsOverride');
  else await send('Emulation.setDeviceMetricsOverride', {
    width, height, deviceScaleFactor: dpr, mobile: touch,
  });
  await send('Emulation.setTouchEmulationEnabled', { enabled: !reset && touch });
  await send('Emulation.setEmulatedMedia', { features: reset ? [] : [
    { name: 'prefers-color-scheme', value: color },
    { name: 'prefers-reduced-motion', value: reducedMotion ? 'reduce' : 'no-preference' },
  ] });
}
