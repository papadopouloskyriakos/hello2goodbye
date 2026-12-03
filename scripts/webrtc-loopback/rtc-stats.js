// SPDX-License-Identifier: Apache-2.0
(async () => {
  const out = [];
  for (const [name, pc] of [['send', window.__a], ['recv', window.__b]]) {
    (await pc.getStats()).forEach(r => {
      if (r.type === 'outbound-rtp' && r.kind === 'video')
        out.push(`send ${r.frameWidth}x${r.frameHeight} ${r.framesPerSecond}fps enc=${r.encoderImplementation} ` +
                 `limit=${r.qualityLimitationReason} kbps~${Math.round((r.targetBitrate || 0) / 1000)} ` +
                 `encms=${r.framesEncoded ? (1000 * r.totalEncodeTime / r.framesEncoded).toFixed(1) : '-'}`);
      if (r.type === 'inbound-rtp' && r.kind === 'video')
        out.push(`recv ${r.frameWidth}x${r.frameHeight} ${r.framesPerSecond}fps dec=${r.decoderImplementation} ` +
                 `dropped=${r.framesDropped} decms=${r.framesDecoded ? (1000 * r.totalDecodeTime / r.framesDecoded).toFixed(1) : '-'}`);
    });
  }
  return out.join(' | ');
})()
