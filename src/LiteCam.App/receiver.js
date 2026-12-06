(() => {
  if (window !== window.top || !window.chrome?.webview) return;
  const c = window.__litecamConfig;
  let bytes, busy = false, previousTime = -1, waitingAt = 0;
  const canvas = document.createElement('canvas');
  canvas.width = c.width; canvas.height = c.height;
  const ctx = canvas.getContext('2d', { alpha: false, willReadFrequently: true });
  const post = type => chrome.webview.postMessage({ type, nonce: c.nonce });
  chrome.webview.addEventListener('sharedbufferreceived', e => {
    if (bytes) chrome.webview.releaseBuffer(bytes.buffer);
    bytes = new Uint8Array(e.getBuffer()); busy = false;
  });
  chrome.webview.addEventListener('message', e => { if (e.data === 'ack') busy = false; });
  function sample() {
    if (!bytes || busy) return;
    const video = [...document.querySelectorAll('video')].find(v => v.readyState >= 2 && v.videoWidth && !v.paused && !v.ended && (!v.srcObject || v.srcObject.getVideoTracks().some(t => t.readyState === 'live' && !t.muted)));
    if (!video || video.currentTime === previousTime) {
      if (Date.now() - waitingAt > 2000) { post('waiting'); waitingAt = Date.now(); }
      return;
    }
    previousTime = video.currentTime;
    try {
      const quarter = c.rotation === 90 || c.rotation === 270;
      const w = quarter ? video.videoHeight : video.videoWidth;
      const h = quarter ? video.videoWidth : video.videoHeight;
      const scale = Math.min(c.width / w, c.height / h);
      ctx.setTransform(1, 0, 0, 1, 0, 0);
      ctx.fillStyle = '#000'; ctx.fillRect(0, 0, c.width, c.height);
      ctx.translate(c.width / 2, c.height / 2);
      ctx.scale(c.mirror ? -1 : 1, 1); ctx.rotate(c.rotation * Math.PI / 180);
      ctx.drawImage(video, -video.videoWidth * scale / 2, -video.videoHeight * scale / 2, video.videoWidth * scale, video.videoHeight * scale);
      bytes.set(ctx.getImageData(0, 0, c.width, c.height).data);
      busy = true; post('frame');
    } catch { post('waiting'); }
  }
  // Timed raw pixels, not encoded screenshots. The host acknowledges before the buffer is reused.
  setInterval(sample, 1000 / c.fps);
  document.addEventListener('DOMContentLoaded', () => post('ready'), { once: true });
})();
