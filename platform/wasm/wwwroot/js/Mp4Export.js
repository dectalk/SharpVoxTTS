// Offline MP4 video export. WebCodecs encodes H.264 + AAC (Opus where AAC is
// missing) as fast as the machine allows and a minimal muxer writes the file
// (ISO/IEC 14496-12/14/15, Opus in ISOBMFF per the Opus mapping spec).
(function (global) {
  'use strict';

  const enc = new TextEncoder();

  function u8(v) { return new Uint8Array([v & 255]); }
  function u16(v) { return new Uint8Array([(v >>> 8) & 255, v & 255]); }
  function u24(v) { return new Uint8Array([(v >>> 16) & 255, (v >>> 8) & 255, v & 255]); }
  function u32(v) { return new Uint8Array([(v >>> 24) & 255, (v >>> 16) & 255, (v >>> 8) & 255, v & 255]); }
  function zeros(n) { return new Uint8Array(n); }
  function ascii(s) { return enc.encode(s); }

  function concat(parts) {
    let n = 0;
    for (const p of parts) n += p.length;
    const out = new Uint8Array(n);
    let o = 0;
    for (const p of parts) { out.set(p, o); o += p.length; }
    return out;
  }

  function box(type, ...parts) {
    const body = concat(parts);
    return concat([u32(body.length + 8), ascii(type), body]);
  }

  function fullBox(type, version, flags, ...parts) {
    return box(type, u8(version), u24(flags), ...parts);
  }

  // Identity transform, 16.16 and 2.30 fixed point
  const MATRIX = concat([u32(0x00010000), u32(0), u32(0), u32(0), u32(0x00010000), u32(0), u32(0), u32(0), u32(0x40000000)]);

  // MPEG-4 descriptor with a single-byte length (all ours are under 128 bytes)
  function descriptor(tag, ...parts) {
    const body = concat(parts);
    return concat([u8(tag), u8(body.length), body]);
  }

  // Run-length time-to-sample table
  function stts(durs) {
    const runs = [];
    for (const d of durs) {
      if (runs.length && runs[runs.length - 1][1] === d) runs[runs.length - 1][0]++;
      else runs.push([1, d]);
    }
    return fullBox('stts', 0, 0, u32(runs.length), ...runs.map(([c, d]) => concat([u32(c), u32(d)])));
  }

  // Durations in track timescale from microsecond timestamps, last one from its own duration
  function durations(samples, timescale) {
    const t = samples.map(s => Math.round(s.ts * timescale / 1e6));
    return samples.map((s, i) => i + 1 < samples.length
      ? Math.max(1, t[i + 1] - t[i])
      : Math.max(1, Math.round(s.dur * timescale / 1e6)));
  }

  class Mp4Muxer {
    constructor() {
      this.video = null;
      this.audio = null;
    }

    // avcC is the AVCDecoderConfigurationRecord (VideoEncoder description)
    setVideo(width, height, avcC) {
      this.video = { width, height, config: avcC ? new Uint8Array(avcC) : null, samples: [], timescale: 90000, rebuilt: false };
    }

    // Rebuild avcC from in-band SPS and PPS (4-byte NAL lengths), since some encoders hand over a malformed record
    _avcFromSample(data) {
      let sps = null, pps = null;
      const dv = new DataView(data.buffer, data.byteOffset, data.byteLength);
      for (let p = 0; p + 4 <= data.length;) {
        const len = dv.getUint32(p);
        if (len < 1 || p + 4 + len > data.length) return null;
        const nal = data.subarray(p + 4, p + 4 + len);
        const type = nal[0] & 31;
        if (type === 7 && !sps) sps = nal;
        else if (type === 8 && !pps) pps = nal;
        p += 4 + len;
      }
      if (!sps || !pps || sps.length < 4) return null;
      return concat([u8(1), sps.subarray(1, 4), u8(0xff), u8(0xe1), u16(sps.length), sps, u8(1), u16(pps.length), pps]);
    }

    // codec 'aac' takes the AudioSpecificConfig, 'opus' the OpusHead (both are the AudioEncoder description)
    setAudio(codec, sampleRate, channels, config) {
      this.audio = { codec, sampleRate, channels, config: config ? new Uint8Array(config) : null, samples: [], timescale: sampleRate };
    }

    addVideo(data, tsUs, durUs, key) {
      if (key && !this.video.rebuilt) {
        const avcC = this._avcFromSample(data);
        if (avcC) { this.video.config = avcC; this.video.rebuilt = true; }
      }
      this.video.samples.push({ data, ts: tsUs, dur: durUs, key });
    }
    addAudio(data, tsUs, durUs) { this.audio.samples.push({ data, ts: tsUs, dur: durUs, key: true }); }

    _sampleEntry(tr, isVideo) {
      if (isVideo) {
        return box('avc1',
          zeros(6), u16(1), zeros(16),
          u16(tr.width), u16(tr.height),
          u32(0x00480000), u32(0x00480000), u32(0), u16(1),
          zeros(32), u16(0x0018), u16(0xffff),
          box('avcC', tr.config));
      }
      if (tr.codec === 'opus') {
        // dOps is OpusHead minus its magic, big-endian. Pre-skip defaults to 312 without a header.
        const h = tr.config && tr.config.length >= 19 ? new DataView(tr.config.buffer, tr.config.byteOffset) : null;
        const preSkip = h ? h.getUint16(10, true) : 312;
        const inRate = h ? h.getUint32(12, true) : tr.sampleRate;
        const dOps = box('dOps', u8(0), u8(tr.channels), u16(preSkip), u32(inRate), u16(0), u8(0));
        return box('Opus',
          zeros(6), u16(1), zeros(8),
          u16(tr.channels), u16(16), u16(0), u16(0),
          u32(48000 * 65536 >>> 0),
          dOps);
      }
      const esds = fullBox('esds', 0, 0, descriptor(3,
        u16(0), u8(0),
        descriptor(4, u8(0x40), u8(0x15), u24(0), u32(0), u32(0), descriptor(5, tr.config)),
        descriptor(6, u8(2))));
      return box('mp4a',
        zeros(6), u16(1), zeros(8),
        u16(tr.channels), u16(16), u16(0), u16(0),
        u32(tr.sampleRate * 65536 >>> 0),
        esds);
    }

    _trak(tr, id, isVideo, offsets, movieTimescale) {
      const durs = durations(tr.samples, tr.timescale);
      const total = durs.reduce((a, b) => a + b, 0);
      const movieDur = Math.round(total * movieTimescale / tr.timescale);
      const tkhd = fullBox('tkhd', 0, 3,
        u32(0), u32(0), u32(id), u32(0), u32(movieDur), zeros(8),
        u16(0), u16(0), u16(isVideo ? 0 : 0x0100), u16(0), MATRIX,
        u32(isVideo ? tr.width * 65536 : 0), u32(isVideo ? tr.height * 65536 : 0));
      const mdhd = fullBox('mdhd', 0, 0, u32(0), u32(0), u32(tr.timescale), u32(total), u16(0x55c4), u16(0));
      const hdlr = fullBox('hdlr', 0, 0, u32(0), ascii(isVideo ? 'vide' : 'soun'), zeros(12),
        ascii(isVideo ? 'VideoHandler' : 'SoundHandler'), u8(0));
      const mhd = isVideo ? fullBox('vmhd', 0, 1, zeros(8)) : fullBox('smhd', 0, 0, zeros(4));
      const dinf = box('dinf', fullBox('dref', 0, 0, u32(1), fullBox('url ', 0, 1)));
      const stblParts = [
        fullBox('stsd', 0, 0, u32(1), this._sampleEntry(tr, isVideo)),
        stts(durs),
      ];
      if (isVideo) {
        const sync = [];
        tr.samples.forEach((s, i) => { if (s.key) sync.push(i + 1); });
        stblParts.push(fullBox('stss', 0, 0, u32(sync.length), ...sync.map(u32)));
      }
      stblParts.push(
        fullBox('stsc', 0, 0, u32(1), u32(1), u32(1), u32(1)),
        fullBox('stsz', 0, 0, u32(0), u32(tr.samples.length), ...tr.samples.map(s => u32(s.data.length))),
        fullBox('stco', 0, 0, u32(offsets.length), ...offsets.map(u32)));
      const minf = box('minf', mhd, dinf, box('stbl', ...stblParts));
      return { box: box('trak', tkhd, box('mdia', mdhd, hdlr, minf)), movieDur };
    }

    // Returns the finished file. Samples are interleaved by time, one chunk each, moov last.
    finalize() {
      const tracks = [this.video, this.audio].filter(Boolean);
      const order = [];
      tracks.forEach((tr, ti) => tr.samples.forEach((s, si) => order.push([s.ts, ti, si])));
      order.sort((a, b) => a[0] - b[0] || a[1] - b[1]);

      const ftyp = box('ftyp', ascii('isom'), u32(0x200), ascii('isom'), ascii('iso2'), ascii('avc1'), ascii('mp41'));
      let mdatSize = 8;
      for (const [, ti, si] of order) mdatSize += tracks[ti].samples[si].data.length;
      const offsets = tracks.map(() => []);
      const mdat = new Uint8Array(mdatSize);
      mdat.set(u32(mdatSize), 0);
      mdat.set(ascii('mdat'), 4);
      let o = 8;
      for (const [, ti, si] of order) {
        const d = tracks[ti].samples[si].data;
        offsets[ti].push(ftyp.length + o);
        mdat.set(d, o);
        o += d.length;
      }

      const movieTimescale = 1000;
      const traks = tracks.map((tr, ti) => this._trak(tr, ti + 1, tr === this.video, offsets[ti], movieTimescale));
      const mvhd = fullBox('mvhd', 0, 0,
        u32(0), u32(0), u32(movieTimescale), u32(Math.max(...traks.map(t => t.movieDur))),
        u32(0x00010000), u16(0x0100), zeros(10), MATRIX, zeros(24), u32(tracks.length + 1));
      const moov = box('moov', mvhd, ...traks.map(t => t.box));
      return concat([ftyp, mdat, moov]);
    }
  }

  // AAC-LC AudioSpecificConfig, used when the encoder gives no description
  function aacConfig(sampleRate, channels) {
    const rates = [96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000, 7350];
    const fi = rates.indexOf(sampleRate);
    return new Uint8Array([(2 << 3) | (fi >> 1), ((fi & 1) << 7) | (channels << 3)]);
  }

  function chunkBytes(chunk) {
    const b = new Uint8Array(chunk.byteLength);
    chunk.copyTo(b);
    return b;
  }

  // Baseline, main, then high profile, all level 3.1 (enough for 1280x720 at 30 fps)
  const VIDEO_CODECS = ['avc1.42001f', 'avc1.4d001f', 'avc1.64001f'];

  async function pickVideoConfig(width, height, fps, bitrate) {
    if (typeof VideoEncoder === 'undefined') return null;
    for (const codec of VIDEO_CODECS) {
      const cfg = { codec, width, height, bitrate, framerate: fps, avc: { format: 'avc' } };
      try {
        if ((await VideoEncoder.isConfigSupported(cfg)).supported) return cfg;
      } catch (e) { }
    }
    return null;
  }

  // AAC at the source rate when the browser allows it, else 48 kHz, Opus always runs at 48 kHz
  async function pickAudioConfig(rate) {
    if (typeof AudioEncoder === 'undefined') return null;
    const tries = [['mp4a.40.2', rate], ['mp4a.40.2', 48000], ['opus', 48000]];
    for (const [codec, sampleRate] of tries) {
      const cfg = { codec, sampleRate, numberOfChannels: 1, bitrate: Math.min(128000, sampleRate * 4) };
      try {
        if ((await AudioEncoder.isConfigSupported(cfg)).supported) return cfg;
      } catch (e) { }
    }
    return null;
  }

  // True when this browser can export MP4 through WebCodecs
  async function supported(width, height, fps) {
    return !!(await pickVideoConfig(width, height, fps, 2_000_000)) && !!(await pickAudioConfig(48000));
  }

  // Resample mono float PCM through the browser's resampler
  async function resample(pcm, fromRate, toRate) {
    if (fromRate === toRate) return pcm;
    const len = Math.ceil(pcm.length * toRate / fromRate);
    const octx = new OfflineAudioContext(1, len, toRate);
    const buf = octx.createBuffer(1, pcm.length, fromRate);
    buf.copyToChannel(pcm, 0);
    const src = octx.createBufferSource();
    src.buffer = buf;
    src.connect(octx.destination);
    src.start();
    return (await octx.startRendering()).getChannelData(0);
  }

  // drawFrame(timeSec) must leave the frame on canvas. pcm is mono Float32Array.
  // Resolves to an MP4 Blob, or null when WebCodecs cannot do H.264 + AAC here.
  async function encode({ canvas, fps, durationSec, drawFrame, pcm, sampleRate, videoBitrate, status }) {
    const vcfg = await pickVideoConfig(canvas.width, canvas.height, fps, videoBitrate);
    const acfg = await pickAudioConfig(sampleRate);
    if (!vcfg || !acfg) return null;
    const rate = acfg.sampleRate;

    const mux = new Mp4Muxer();
    let failure = null;
    const fail = e => { failure = failure || e; };

    const venc = new VideoEncoder({
      output: (chunk, meta) => {
        if (!mux.video) mux.setVideo(canvas.width, canvas.height, meta?.decoderConfig?.description);
        mux.addVideo(chunkBytes(chunk), chunk.timestamp, chunk.duration, chunk.type === 'key');
      },
      error: fail,
    });
    venc.configure(vcfg);

    const aenc = new AudioEncoder({
      output: (chunk, meta) => {
        if (!mux.audio) {
          const desc = meta?.decoderConfig?.description;
          if (acfg.codec === 'opus') mux.setAudio('opus', rate, 1, desc || null);
          else mux.setAudio('aac', rate, 1, desc || aacConfig(rate, 1));
        }
        mux.addAudio(chunkBytes(chunk), chunk.timestamp, chunk.duration);
      },
      error: fail,
    });
    aenc.configure(acfg);

    status?.('encoding audio...', 0);
    const audio = await resample(pcm, sampleRate, rate);
    const block = 4096;
    for (let i = 0; i < audio.length; i += block) {
      const part = audio.subarray(i, Math.min(audio.length, i + block));
      const data = new AudioData({
        format: 'f32-planar', sampleRate: rate, numberOfFrames: part.length,
        numberOfChannels: 1, timestamp: Math.round(i * 1e6 / rate), data: part,
      });
      aenc.encode(data);
      data.close();
    }

    const frames = Math.ceil(durationSec * fps);
    const frameUs = 1e6 / fps;
    for (let f = 0; f < frames; f++) {
      if (failure) break;
      drawFrame(f / fps);
      const vf = new VideoFrame(canvas, { timestamp: Math.round(f * frameUs), duration: Math.round(frameUs) });
      venc.encode(vf, { keyFrame: f % (fps * 2) === 0 });
      vf.close();
      // Keep the encoder queue short so memory stays flat and the page stays responsive
      while (venc.encodeQueueSize > 8) await new Promise(r => setTimeout(r, 1));
      if ((f & 15) === 15) {
        status?.(`encoding video ${Math.round(100 * f / frames)}%...`, f / frames);
        await new Promise(r => setTimeout(r, 0));
      }
    }

    await venc.flush();
    await aenc.flush();
    venc.close();
    aenc.close();
    if (failure) throw failure;
    if (!mux.video || !mux.audio) throw new Error('encoder produced no output');
    if (!mux.video.config) throw new Error('no H.264 decoder configuration');
    status?.('writing mp4...', 1);
    return new Blob([mux.finalize()], { type: 'video/mp4' });
  }

  // Fallback for browsers without WebCodecs, records the canvas in realtime
  async function recordRealtime({ canvas, fps, durationSec, drawFrame, pcm, sampleRate, videoBitrate, status }) {
    const actx = new (global.AudioContext || global.webkitAudioContext)({ sampleRate });
    const dest = actx.createMediaStreamDestination();
    const buf = actx.createBuffer(1, pcm.length, sampleRate);
    buf.copyToChannel(pcm, 0);
    const src = actx.createBufferSource();
    src.buffer = buf;
    src.connect(dest);
    const stream = new MediaStream([
      ...canvas.captureStream(fps).getVideoTracks(),
      ...dest.stream.getAudioTracks(),
    ]);
    const mimeType = ['video/mp4', 'video/webm'].find(m => MediaRecorder.isTypeSupported(m)) || 'video/webm';
    const rec = new MediaRecorder(stream, { mimeType, videoBitsPerSecond: videoBitrate, audioBitsPerSecond: 128000 });
    const chunks = [];
    rec.ondataavailable = e => { if (e.data.size > 0) chunks.push(e.data); };
    try {
      await new Promise((resolve, reject) => {
        rec.onstop = resolve;
        rec.onerror = e => reject(e.error || new Error('MediaRecorder error'));
        rec.start();
        src.start();
        const t0 = performance.now();
        const loop = () => {
          const t = (performance.now() - t0) / 1000;
          drawFrame(t);
          status?.('recording video...', Math.min(1, t / durationSec));
          if (t < durationSec) requestAnimationFrame(loop);
          else rec.stop();
        };
        loop();
      });
    } finally {
      actx.close();
    }
    return { blob: new Blob(chunks, { type: mimeType }), ext: mimeType.includes('mp4') ? 'mp4' : 'webm' };
  }

  // MP4 through WebCodecs when available, otherwise realtime recording. Resolves to { blob, ext }.
  async function render(opts) {
    try {
      const blob = await encode(opts);
      if (blob) return { blob, ext: 'mp4' };
    } catch (e) {
      console.warn('MP4 export failed, recording in realtime instead', e);
    }
    return recordRealtime(opts);
  }

  function download(blob, name) {
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = name;
    a.click();
    setTimeout(() => URL.revokeObjectURL(url), 60000);
  }

  global.Mp4Export = { Mp4Muxer, aacConfig, supported, encode, render, download };

})(typeof window !== 'undefined' ? window : globalThis);
