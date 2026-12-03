// SPDX-License-Identifier: Apache-2.0
(async () => {
  const s = await navigator.mediaDevices.getUserMedia(
      {video: {width: 1280, height: 720, frameRate: 30}, audio: false});
  const a = new RTCPeerConnection(), b = new RTCPeerConnection();
  a.onicecandidate = e => e.candidate && b.addIceCandidate(e.candidate);
  b.onicecandidate = e => e.candidate && a.addIceCandidate(e.candidate);
  const tr = a.addTransceiver(s.getVideoTracks()[0], {streams: [s]});
  const want = window.__codec || 'video/VP8';
  const caps = RTCRtpSender.getCapabilities('video').codecs.filter(c => c.mimeType === want);
  if (caps.length) tr.setCodecPreferences(caps);
  b.ontrack = e => { const v = document.createElement('video'); v.muted = true; v.autoplay = true;
                     v.playsInline = true; v.srcObject = e.streams[0]; v.style.width = '640px';
                     document.body.prepend(v); v.play(); };
  const o = await a.createOffer(); await a.setLocalDescription(o); await b.setRemoteDescription(o);
  const an = await b.createAnswer(); await b.setLocalDescription(an); await a.setRemoteDescription(an);
  window.__a = a; window.__b = b; window.__s = s;
  const st = s.getVideoTracks()[0].getSettings();
  return 'started ' + want + ' camera ' + st.width + 'x' + st.height + '@' + st.frameRate;
})()
