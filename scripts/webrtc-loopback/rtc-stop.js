// SPDX-License-Identifier: Apache-2.0
(() => { try { window.__s.getTracks().forEach(t => t.stop()); window.__a.close(); window.__b.close(); } catch (e) {}
  document.querySelectorAll('video').forEach(v => v.remove()); return 'stopped'; })()
