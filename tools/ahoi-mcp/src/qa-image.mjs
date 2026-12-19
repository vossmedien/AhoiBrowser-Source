import { fail } from './qa-browser.mjs';

export const MAX_BYTES = 3 * 1024 * 1024 - 16384;

export function pngSize(bytes) {
  if (bytes.length < 24 || bytes.readUInt32BE(12) !== 0x49484452) return null;
  return { width: bytes.readUInt32BE(16), height: bytes.readUInt32BE(20) };
}

function dimensions(buffer, format) {
  if (format === 'png') {
    const size = pngSize(buffer);
    if (!size) fail('image', 'Invalid PNG dimensions');
    return [size.width, size.height];
  }
  for (let i = 2; i + 9 < buffer.length && buffer[i] === 255;) {
    if ([192, 193, 194].includes(buffer[i + 1])) {
      return [buffer.readUInt16BE(i + 7), buffer.readUInt16BE(i + 5)];
    }
    i += 2 + buffer.readUInt16BE(i + 2);
  }
  fail('image', 'Invalid JPEG dimensions');
}

export async function capture(send, { fullPage, clip, element, scale = 1, maxWidth = 4096,
  format = 'png', quality = 85, maxBytes = MAX_BYTES }, measurement) {
  const { viewport: { visualViewport: v, dpr }, documentBox } = measurement;
  const { cssContentSize: doc } = await send('Page.getLayoutMetrics');
  const mode = fullPage ? 'fullPage' : clip ? 'clip' : element ? 'element' : 'viewport';
  const area = fullPage ? doc : clip || (element ? documentBox :
    { x: v.pageX, y: v.pageY, width: v.width, height: v.height });
  const { x, y, width, height } = area;
  if (x < 0 || y < 0 || width < 1 || height < 1 ||
      x + width > Math.max(doc.width, v.width) + 1 ||
      y + height > Math.max(doc.height, v.height) + 1 ||
      width > 16384 || height > 32768 || width * height > 64000000) {
    fail('area', 'Use a smaller document CSS clip within bounds', { mode, area, doc,
      retry: { clip: { x: 0, y: 0, width: Math.min(doc.width, 1024),
        height: Math.min(doc.height, 1024) } } });
  }
  // Sample the same CSS area on each attempt. Never resize the viewport or
  // silently replace a full-page image by a crop.
  let factor = Math.min(scale, maxWidth / width / dpr, 8192 / height / dpr,
    Math.sqrt(8000000 / width / height) / dpr);
  let bytes;
  for (let attempt = 1; attempt <= 5 && factor * dpr * Math.min(width, height) >= 1; ++attempt) {
    const { data } = await send('Page.captureScreenshot', { format, fromSurface: true,
      ...(format === 'jpeg' ? { quality } : {}), captureBeyondViewport: true,
      clip: { x, y, width, height, scale: factor } });
    const buffer = Buffer.from(data, 'base64');
    bytes = buffer.length;
    const [pixelWidth, pixelHeight] = dimensions(buffer, format);
    if (bytes <= maxBytes && pixelWidth <= maxWidth) {
      return { dataBase64: data, mimeType: 'image/' + format, mode, area, bytes,
        width: pixelWidth, height: pixelHeight, scale: factor, attempts: attempt };
    }
    factor *= Math.min(.85, .9 * Math.sqrt(maxBytes / bytes), .99 * maxWidth / pixelWidth);
  }
  fail('budget', 'Try JPEG or a smaller CSS clip', { mode, area, bytes, maxBytes,
    retry: { format: 'jpeg', quality: 75, maxWidth: 768 } });
}
