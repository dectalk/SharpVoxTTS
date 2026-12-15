import './AudioPlayer.js';

// Build id from make wasm, fetched uncached and put on every engine URL so a new build is never served stale
const buildId = await fetch(new URL('./build.txt', import.meta.url), { cache: 'no-store' })
    .then(r => (r.ok ? r.text() : '')).catch(() => '');
const buildTag = encodeURIComponent(buildId.trim() || String(Date.now()));
const worker = new Worker(new URL(`./worker.js?v=${buildTag}`, import.meta.url), { type: 'module' });

let _pendingPlayAt = null;
let _glotMono = null;
let _glotSrcRate = 0;
let _pendingCustomString = null;
let _renderSeq = 0;
const _pendingRenders = new Map();
const _pendingPhonemize = new Map();

worker.onmessage = ({ data }) => {
    switch (data.type) {
        case 'ready': {
            const activeTab = document.querySelector('.tab-btn.active');
            if (activeTab) {
                const mode = activeTab.id.replace('tab-', '');
                worker.postMessage({ type: 'init', klattsch: mode === 'klattsch' || mode === 'tools' });
            }
            window.svReady = true;
            document.body.classList.remove('sv-loading');
            window.ui?.updateStatus('ready');
            window.dispatchEvent(new Event('sharpvox-ready'));
            break;
        }
        case 'initAudio':
            window.initAudio(moonbaseRate(data.sr));
            _pendingPlayAt = window.reserveStartTime(moonbaseRate(data.sr));
            break;
        case 'playPcm':
            window.playAudioStream(moonbaseBytes(data.pcm), moonbaseRate(data.sr));
            break;
        case 'stopAudio':
            window.stopAudio();
            _pendingPlayAt = null;
            break;
        case 'stopPhonemeTracking':
            window.stopPhonemeTracking();
            break;
        case 'startPhonemeTracking':
            window.startPhonemeTracking(data.codes, data.times, _pendingPlayAt ?? 0);
            _pendingPlayAt = null;
            break;
        case 'updateStatus':
            window.ui?.updateStatus(data.msg);
            break;
        case 'updatePhonemes':
            window.ui?.updatePhonemes(data.json, data.idx);
            break;
        case 'updateAllParams':
            window.ui?.updateAllParams(data.json);
            break;
        case 'downloadBytes':
            window.downloadBytes(moonbaseWav(data.data, data.mime), data.filename, data.mime);
            break;
        case 'downloadFile':
            window.downloadFile(data.filename, data.content);
            break;
        case 'customString':
            if (_pendingCustomString) { _pendingCustomString(data.value); _pendingCustomString = null; }
            break;
        case 'phonemized': {
            const resolve = _pendingPhonemize.get(data.requestId);
            if (!resolve) break;
            _pendingPhonemize.delete(data.requestId);
            resolve(data.value.split('\n').map(l => l.trim() ? l.trim().split(/\s+/) : []));
            break;
        }
        case 'renderResult': {
            const pending = _pendingRenders.get(data.requestId);
            if (!pending) break;
            _pendingRenders.delete(data.requestId);
            if (data.error) {
                pending.reject(new Error(data.error));
            } else {
                pending.resolve({
                    samples: moonbaseI16(new Int16Array(data.pcm.buffer, data.pcm.byteOffset, data.pcm.byteLength >> 1)),
                    sampleRate: moonbaseRate(data.sr),
                    codes: JSON.parse(data.codesJson),
                    times: JSON.parse(data.timesJson),
                });
            }
            break;
        }
        case 'startVideoExport':
            window.ui?.startVideoExport(
                moonbaseBytes(data.pcm), moonbaseRate(data.sr),
                data.eventsJson, data.timesJson, data.wordTimesJson,
                data.duration, data.sourceText,
                data.lipsyncTimesJson, data.lipsyncV1Json, data.lipsyncV2Json);
            break;
    }
};

window.sharpVox = {
    Speak:           (text)                        => worker.postMessage({ type: 'Speak', text }),
    StopBtn:         ()                            => worker.postMessage({ type: 'StopBtn' }),
    SetMode:         (klattsch)                    => worker.postMessage({ type: 'SetMode', klattsch }),
    UpdateParam:     (name, value)                 => worker.postMessage({ type: 'UpdateParam', name, value: String(value) }),
    OnPresetChange:  (val)                         => worker.postMessage({ type: 'OnPresetChange', val }),
    HandleImport:    (json)                        => worker.postMessage({ type: 'HandleImport', json }),
    ExportPreset:    ()                            => worker.postMessage({ type: 'ExportPreset' }),
    GetCustomString: ()                            => new Promise(resolve => { _pendingCustomString = resolve; worker.postMessage({ type: 'GetCustomString' }); }),
    DownloadWav:     (text)                        => worker.postMessage({ type: 'DownloadWav', text }),
    AuditionPhoneme: (code)                        => worker.postMessage({ type: 'AuditionPhoneme', code }),
    ExportVideo:     (text)                        => worker.postMessage({ type: 'ExportVideo', text }),
    PhonemizeWords:  (words)                       => new Promise(resolve => {
        const requestId = ++_renderSeq;
        _pendingPhonemize.set(requestId, resolve);
        worker.postMessage({ type: 'PhonemizeWords', requestId, words: words.map(w => w.replace(/\n/g, ' ')).join('\n') });
    }),
    RenderBuffer:    (text)                        => new Promise((resolve, reject) => {
        const requestId = ++_renderSeq;
        _pendingRenders.set(requestId, { resolve, reject });
        worker.postMessage({ type: 'RenderBuffer', requestId, text });
    }),
    SetGlottalSample: async (file, naturalPitchHz) => {
        const arrayBuf = await file.arrayBuffer();
        const audioCtx = new OfflineAudioContext(1, 1, 44100);
        const decoded  = await audioCtx.decodeAudioData(arrayBuf);
        // Mix down to mono by averaging all channels
        const numCh = decoded.numberOfChannels;
        const len   = decoded.length;
        const mono  = new Float32Array(len);
        for (let ch = 0; ch < numCh; ch++) {
            const ch_data = decoded.getChannelData(ch);
            for (let i = 0; i < len; i++) mono[i] += ch_data[i];
        }
        if (numCh > 1) { for (let i = 0; i < len; i++) mono[i] /= numCh; }
        _glotMono = mono;
        _glotSrcRate = decoded.sampleRate;
        const copy = mono.slice();
        worker.postMessage({ type: 'SetGlottalSample', pcm: copy, srcRate: _glotSrcRate, naturalPitchHz }, [copy.buffer]);
    },
    UpdateGlotPitch: (naturalPitchHz) => {
        if (!_glotMono) return;
        const copy = _glotMono.slice();
        worker.postMessage({ type: 'SetGlottalSample', pcm: copy, srcRate: _glotSrcRate, naturalPitchHz }, [copy.buffer]);
    },
    ClearGlottalSample: () => {
        _glotMono = null; _glotSrcRate = 0;
        worker.postMessage({ type: 'ClearGlottalSample' });
    },
    SetGlottalPitchShift: (enabled) => worker.postMessage({ type: 'SetGlottalPitchShift', enabled }),
};

for (const c of (window.__svEarly || []).splice(0)) {
    Promise.resolve().then(() => window.sharpVox[c.name](...c.args)).then(c.resolve, c.reject);
}

let _moonbase = false;

/**
 * Convert a normal buffer into Moonbase Alpha
 * @param i16 int16 buffer
 * @returns Moonbase Alpha-ified audio
 */
function improveTheAudio(i16) {
    const factor = 4;
    if (!i16.length) return new Int16Array(0);

    const out = new Float32Array((i16.length - 1) * factor + 1);
    for (let i = 0; i < i16.length - 1; i++) {
        const a = i16[i] / 32768;
        const base = i * factor;
        for (let j = 0; j < factor; j++) out[base + j] = a;
    }
    out[out.length - 1] = i16[i16.length - 1] / 32768;

    return Int16Array.from(out, x => x * 32768);
}

window.moonbaseToggle = (on) => {
    _moonbase = on;
    const sel = document.getElementById('sampleRate');
    if (sel) sel.disabled = on;
    window.sharpVox.UpdateParam('sampleRate', on ? 11025 : (sel ? sel.value : 24000));
};

function moonbaseRate(sr) {
    return _moonbase ? 44100 : sr;
}

function moonbaseI16(i16) {
    return _moonbase ? improveTheAudio(i16) : i16;
}

function moonbaseBytes(bytes) {
    if (!_moonbase) return bytes;
    const out = improveTheAudio(new Int16Array(bytes.buffer, bytes.byteOffset, bytes.byteLength >> 1));
    return new Uint8Array(out.buffer);
}

function moonbaseWav(bytes, mime) {
    if (!_moonbase || !/wav/.test(mime || '')) return bytes;
    const u8 = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes);
    const dv = new DataView(u8.buffer, u8.byteOffset, u8.byteLength);
    let p = 12;
    while (p + 8 <= u8.length) {
        const id = String.fromCharCode(u8[p], u8[p + 1], u8[p + 2], u8[p + 3]);
        const size = dv.getUint32(p + 4, true);
        if (id === 'data') {
            const pcm = improveTheAudio(new Int16Array(u8.slice(p + 8, p + 8 + size).buffer));
            const out = new Uint8Array(44 + pcm.byteLength);
            const o = new DataView(out.buffer);
            out.set([82, 73, 70, 70], 0); o.setUint32(4, 36 + pcm.byteLength, true);
            out.set([87, 65, 86, 69, 102, 109, 116, 32], 8); o.setUint32(16, 16, true);
            o.setUint16(20, 1, true); o.setUint16(22, 1, true); o.setUint32(24, 44100, true);
            o.setUint32(28, 88200, true); o.setUint16(32, 2, true); o.setUint16(34, 16, true);
            out.set([100, 97, 116, 97], 36); o.setUint32(40, pcm.byteLength, true);
            out.set(new Uint8Array(pcm.buffer), 44);
            return out;
        }
        p += 8 + size + (size & 1);
    }
    return bytes;
}
