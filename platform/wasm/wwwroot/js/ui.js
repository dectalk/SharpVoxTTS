window.ui = {
    _getCookie: (name) => {
        const m = document.cookie.match('(?:^|;)\\s*' + name + '=([^;]*)');
        return m ? decodeURIComponent(m[1]) : null;
    },
    _setCookie: (name, val) => {
        const d = new Date();
        d.setTime(d.getTime() + 365 * 864e5);
        document.cookie = name + '=' + encodeURIComponent(val) + ';expires=' + d.toUTCString() + ';path=/';
    },
    _collectVoiceJson: () => {
        const intMap = {
            'Rate':'Rate','PitchHz':'PitchHz','PitchOffsetHz':'PitchOffsetHz',
            'VGain':'VoicingGain','AGain':'AspirationGain','ACycle':'AspirationCycle',
            'TremoloDepth':'TremoloDepth','TremoloRate':'TremoloRate',
            'VibratoDepth':'VibratoDepth','VibratoRate':'VibratoRate',
            'Jitter':'Jitter','Shimmer':'Shimmer','Diplophonia':'Diplophonia',
            'FryAmount':'FryAmount','SubglottalAmt':'SubglottalAmt','BreathAmt':'BreathAmt','OpenQuotient':'OpenQuotient','OQStressLink':'OQStressLink','OQF0Link':'OQF0Link','OnsetHardness':'OnsetHardness',
            'LarynxOffset':'LarynxOffset','PharyngealAmt':'PharyngealAmt','LipRounding':'LipRounding',
            'NGain':'NGain',
            'F4Freq':'F4Freq','F4BW':'F4BW','F5Freq':'F5Freq','F5BW':'F5BW',
            'BwGain1':'BwGain1','BwGain2':'BwGain2','BwGain3':'BwGain3',
            'NasalBase':'NasalBase','NasalTarg':'NasalTarg','NasalBW':'NasalBW',
            'PitchRange':'PitchRange','StressGain':'StressGain','Intonation':'Intonation',
            'RiseAmt1':'RiseAmt1','Assertiveness':'Assertiveness','BaselineFall':'BaselineFall',
            'UptalkAmt':'UptalkAmt','StressEarly':'StressEarly','BreakStrength':'BreakStrength',
            'EmphasisBoost':'EmphasisBoost','VocalConfidence':'VocalConfidence',
        };
        const obj = {};
        for (const [domId, key] of Object.entries(intMap)) {
            const el = document.getElementById(`v-${domId}`);
            if (el) obj[key] = parseInt(el.value);
        }
        const ts = document.getElementById('v-TractScale');
        if (ts) obj.TractScale = parseFloat(ts.value);
        const cb = document.getElementById('voice-female');
        if (cb) obj.VoiceType = cb.checked ? 1 : 0;
        return JSON.stringify(obj);
    },
    _markCustom: () => {
        const sel = document.getElementById('presetSelect');
        if (sel) sel.value = 'custom';
        window.ui._setCookie('st_last_preset', 'custom');
        window.ui._setCookie('st_custom_voice', window.ui._collectVoiceJson());
    },

    // UI Event Handlers
    onParamInput: (name, value, isFloat) => {
        const display = document.getElementById(`v-${name}-val`);
        if (display) {
            if (isFloat) {
                const f = parseFloat(value);
                display.innerText = f.toLocaleString(undefined, { minimumFractionDigits: 0, maximumFractionDigits: 2 });
            } else {
                display.innerText = value;
            }
        }
        window.sharpVox?.UpdateParam(name, value);
        if (name !== 'sampleRate' && name !== 'OutputVolume' && !name.startsWith('kl'))
            window.ui._markCustom();
    },

    updateDesc: (title, desc) => {
        document.getElementById('activeTitle').innerText = title;
        document.getElementById('activeDesc').innerText = desc;
    },

    // Prefix every utterance, since an inline [:lang] persists across calls
    withLang: (text) => {
        const lang = document.getElementById('speechLang')?.value || 'en';
        return `[:lang ${lang}] ${text}`;
    },

    onSpeechLangChanged: () => {
        try { localStorage.setItem('speechLang', document.getElementById('speechLang').value); } catch (e) {}
    },

    speak: () => {
        const text = window.ui.withLang(document.getElementById('inputText').value);
        if (!window.svReady) window.ui.updateStatus('loading voice engine, will speak when ready…');
        window.sharpVox?.Speak(text);
    },

    refreshHighlight: () => {
        const shell = document.getElementById('editorShell');
        const hl = document.getElementById('inputHighlight');
        if (!shell || !hl || !shell.classList.contains('hl-on') || !window.KlattschHighlight) return;
        const text = document.getElementById('inputText').value;
        hl.replaceChildren(window.KlattschHighlight.build(text));
        window.ui._syncHighlightScroll();
    },

    _syncHighlightScroll: () => {
        const hl = document.getElementById('inputHighlight');
        const ta = document.getElementById('inputText');
        if (!hl || !ta) return;
        hl.scrollTop = ta.scrollTop;
        hl.scrollLeft = ta.scrollLeft;
    },

    stop: () => {
        window.sharpVox?.StopBtn();
    },

    setMode: (mode) => {
        const klattsch = mode === 'klattsch';
        const tools = mode === 'tools';
        const tts = mode === 'tts';
        const currentMode = location.hash.slice(1).split(':')[0];
        if (currentMode !== mode) location.hash = mode;

        document.querySelectorAll('.tab-btn').forEach(b => b.classList.remove('active'));
        document.getElementById('tab-' + mode).classList.add('active');

        document.querySelectorAll('.kl-only').forEach(el => el.style.display = klattsch ? 'block' : 'none');
        document.querySelectorAll('.tools-only').forEach(el => el.style.display = tools ? 'block' : 'none');

        const inputTextArea = document.getElementById('inputText');
        const editorShell = document.getElementById('editorShell');
        if (editorShell) editorShell.style.display = tools ? 'none' : 'block';
        inputTextArea.style.display = tools ? 'none' : 'block';

        if (klattsch) {
            inputTextArea.placeholder = "HH AH L OW\nb140 AY+15 D IH D ...";
        } else if (tts) {
            inputTextArea.placeholder = "Enter text to speak...";
        }

        if (editorShell) editorShell.classList.toggle('hl-on', klattsch);
        window.ui.refreshHighlight();

        window.sharpVox?.SetMode(klattsch || tools);
    },

    onUstFileSelected: () => {
        const input = document.getElementById('ustFile');
        const span = document.getElementById('ustFileName');
        if (input.files.length > 0) {
            span.innerText = input.files[0].name;
        } else {
            span.innerText = "no file selected";
        }
    },

    convertUst: async () => {
        const input = document.getElementById('ustFile');
        if (input.files.length === 0) {
            window.ui.updateStatus("Please select a .ust file first.");
            return;
        }

        window.ui.updateStatus("converting ust...");
        const file = input.files[0];
        const buffer = await file.arrayBuffer();
        const bytes = new Uint8Array(buffer);

        // Detect encoding in JS, browser TextDecoder has native Shift-JIS support
        let text;
        try { text = new TextDecoder('utf-8', { fatal: true }).decode(bytes); } catch(e) {
        try { text = new TextDecoder('shift-jis', { fatal: true }).decode(bytes); } catch(e) {
            text = new TextDecoder('iso-8859-1').decode(bytes);
        }}

        const language = document.getElementById('ustLanguage').value;
        const offset = parseInt(document.getElementById('ustOffset').value) || 0;
        const compat = document.getElementById('ustCompat').checked;
        let bank = document.getElementById('ustBank').value;

        if (bank === "none") {
            bank = compat ? "auto" : null;
        }

        const sampleRate = parseInt(document.getElementById('sampleRate')?.value) || 24000;
        const result = window.UstConverter.convert(text, language, offset, bank, sampleRate);
        document.getElementById('inputText').value = result.klattsch;
        document.getElementById('toolsDiagnostics').innerText = result.diagnostics;
        window.ui.updateStatus("conversion complete — klattsch ready");
        window.ui.setMode('klattsch');
    },

    onMidiFileSelected: async () => {
        const input = document.getElementById('midiFile');
        if (input.files.length === 0) return;
        const file = input.files[0];
        document.getElementById('midiFileName').innerText = file.name;

        window.ui._midiResult = null;
        document.getElementById('midiResults').style.display = 'none';

        const buffer = await file.arrayBuffer();
        const result = window.MidiConverter.parse(buffer);

        if (result.error) {
            document.getElementById('toolsDiagnostics').innerText = `Parse error: ${result.error}`;
            window.ui.updateStatus("midi parse failed");
            return;
        }

        let lyricLine = '';
        window.ui._midiHasLyrics = !!result.lyrics;
        if (result.lyrics) {
            await window.ui._phonemizeMidiLyrics();
            lyricLine = `\nlyrics: ${result.lyrics.syllables} syllables on channel ${result.lyrics.channel}, ${result.lyrics.sungNotes} notes sung`;
        }

        window.ui._buildMidiChannelRows(result.channels);
        const summary = result.channels.map(c => `  ${c.label}`).join('\n');
        document.getElementById('toolsDiagnostics').innerText =
            `MIDI loaded — ${result.tpb} ticks/beat, ${result.channels.length} channel(s)${lyricLine}\n${summary}`;
        window.ui.updateStatus("midi loaded — configure channels and render");
    },

    _midiHasLyrics: false,

    _midiLang: () => document.getElementById('midiLang')?.value || 'en',

    _phonemizeMidiLyrics: async () => {
        const queries = window.MidiConverter.lyricQueries(window.ui._midiLang());
        window.MidiConverter.applyLyricPhonemes(await window.sharpVox.PhonemizeWords(queries));
    },

    onMidiLangChanged: async () => {
        if (!window.ui._midiHasLyrics) return;
        await window.ui._phonemizeMidiLyrics();
        window.ui.updateStatus(`lyrics phonemized as ${window.ui._midiLang()}`);
    },

    // Per-channel render settings keyed by channel id: enabled, phoneme
    // (empty = channel default vowel), voice (empty = current UI voice), volume.
    _midiChannelCfg: new Map(),
    _midiVoices: ['beth', 'chris', 'deborah', 'jack', 'jess', 'john', 'matt', 'tommy', 'whisper'],

    _buildMidiChannelRows: (channels) => {
        const cfgMap = new Map();
        window.ui._midiChannelCfg = cfgMap;
        const box = document.getElementById('midiChannels');
        box.innerHTML = '';
        box.style.display = channels.length ? 'flex' : 'none';
        const inputStyle = 'background:#262626; color:var(--fg); border:1px solid var(--line); border-radius:2px; padding:3px 6px; font:inherit; font-size:0.8rem;';
        for (const ch of channels) {
            // Detected instruments prefill a matching voice and phoneme.
            const inst = ch.instrument;
            const cfg = { enabled: true, phoneme: inst ? inst.phoneme : '', voice: inst ? inst.voice : '', volume: 1, lyrics: !!ch.hasLyrics };
            cfgMap.set(ch.id, cfg);
            const row = document.createElement('div');
            row.className = 'controls-row';
            row.style.gap = '6px';
            row.title = inst ? `${ch.label}\ninstrument: ${inst.name} (from ${inst.source})` : ch.label;

            const en = document.createElement('input');
            en.type = 'checkbox';
            en.checked = true;
            en.title = 'Include this channel in the render';
            en.onchange = () => { cfg.enabled = en.checked; row.style.opacity = en.checked ? '1' : '0.45'; };

            const name = document.createElement('span');
            name.style.cssText = 'min-width:118px; max-width:190px; overflow:hidden; text-overflow:ellipsis; white-space:nowrap; color:var(--dim);';
            name.textContent = `ch${ch.id} ${inst ? inst.name : (ch.id === 9 ? 'drums' : '')} (${ch.noteCount})`;

            const ph = document.createElement('input');
            ph.type = 'text';
            ph.placeholder = ch.defaultPhoneme;
            ph.value = cfg.phoneme;
            ph.title = 'ARPABET phoneme for this channel, empty for the default vowel';
            ph.style.cssText = 'width:52px;' + inputStyle;
            ph.oninput = () => { cfg.phoneme = ph.value; };

            const vo = document.createElement('select');
            vo.title = 'Voice preset for this channel';
            vo.innerHTML = '<option value="">current voice</option>' +
                window.ui._midiVoices.map(v => `<option value="${v}">${v}</option>`).join('');
            vo.value = cfg.voice;
            vo.onchange = () => { cfg.voice = vo.value; };

            const vol = document.createElement('input');
            vol.type = 'range';
            vol.min = '0';
            vol.max = '200';
            vol.step = '5';
            vol.value = '100';
            vol.title = 'Channel volume';
            vol.style.cssText = 'width:90px;';
            const volLbl = document.createElement('span');
            volLbl.style.cssText = 'min-width:38px; color:var(--dim);';
            volLbl.textContent = '100%';
            vol.oninput = () => { cfg.volume = vol.value / 100; volLbl.textContent = `${vol.value}%`; };

            row.append(en, name, ph, vo, vol, volLbl);
            if (ch.hasLyrics) {
                const ly = document.createElement('label');
                ly.style.cssText = 'display:flex; align-items:center; gap:3px; color:var(--dim);';
                ly.title = 'Sing the karaoke lyrics on this channel';
                const lyBox = document.createElement('input');
                lyBox.type = 'checkbox';
                lyBox.checked = true;
                lyBox.onchange = () => { cfg.lyrics = lyBox.checked; };
                ly.append(lyBox, 'lyrics');
                row.append(ly);
            }
            box.appendChild(row);
        }
    },

    _midiResult: null,
    _midiBusy: false,

    // Progress bar shared by the MIDI render and video export jobs. Pass a
    // fraction 0..1 for determinate progress, or null/undefined for an
    // animated indeterminate bar.
    showProgress: (label) => {
        const bar = document.getElementById('midiProgress');
        if (!bar) return;
        bar.style.display = 'block';
        window.ui.setProgress(null, label);
    },
    setProgress: (frac, label) => {
        const bar = document.getElementById('midiProgress');
        const fill = document.getElementById('midiProgressFill');
        const lbl = document.getElementById('midiProgressLabel');
        if (!bar || !fill) return;
        if (frac === null || frac === undefined || frac < 0) {
            bar.classList.add('indeterminate');
            fill.style.width = '35%';
        } else {
            bar.classList.remove('indeterminate');
            fill.style.width = (Math.max(0, Math.min(1, frac)) * 100).toFixed(1) + '%';
        }
        if (lbl && label !== undefined) lbl.textContent = label || '';
    },
    hideProgress: () => {
        const bar = document.getElementById('midiProgress');
        if (bar) { bar.style.display = 'none'; bar.classList.remove('indeterminate'); }
    },

    toggleExportMenu: (e) => {
        if (e) e.stopPropagation();
        const menu = document.getElementById('midiExportMenu');
        if (menu) menu.classList.toggle('open');
    },
    closeExportMenu: () => {
        const menu = document.getElementById('midiExportMenu');
        if (menu) menu.classList.remove('open');
    },

    // Render the loaded MIDI directly: one engine render per monophonic
    // voice from t=0 with exact open-loop onsets, gain-enveloped into a
    // master mix plus per-channel buffers for the grid video export.
    renderMidi: async () => {
        if (window.ui._midiBusy) return;
        const sampleRate = parseInt(document.getElementById('sampleRate')?.value) || 24000;

        const job = window.MidiConverter.buildVoices(window.ui._midiChannelCfg, sampleRate, window.ui._midiLang());
        if (!job) {
            window.ui.updateStatus("no midi file loaded or no channels enabled");
            return;
        }

        window.ui._midiBusy = true;
        window.ui._midiResult = null;
        document.getElementById('midiResults').style.display = 'none';
        window.ui.showProgress('preparing...');
        const diag = [];
        try {
            const mix = new Float64Array(job.masterLen);
            const chAudio = new Map();
            const chPhonemes = new Map();
            for (const ch of job.channels) {
                chAudio.set(ch, new Float32Array(job.masterLen));
                chPhonemes.set(ch, []);
            }

            for (let i = 0; i < job.voices.length; i++) {
                const v = job.voices[i];
                const label = `rendering voice ${i + 1}/${job.voices.length} (${v.name})...`;
                window.ui.updateStatus(label);
                window.ui.setProgress(i / job.voices.length, label);
                await window.yieldToEventLoop();
                const res = await window.sharpVox.RenderBuffer(v.text);
                const drift = res.samples.length - v.layout.totalSamples;
                if (Math.abs(drift) > v.layout.unitSamples) {
                    diag.push(`warning: ${v.name} rendered ${drift > 0 ? '+' : ''}${drift} samples vs prediction`);
                }
                window.MidiConverter.accumulateWithGain(
                    res.samples, v.layout.onsetSamples, v.notes.map(n => n.gain * v.volume),
                    sampleRate, mix, chAudio.get(v.channel));
                const evs = chPhonemes.get(v.channel);
                for (let k = 0; k < res.codes.length; k++) {
                    evs.push({ timeMs: res.times[k] * 1000, code: res.codes[k] });
                }
            }
            for (const evs of chPhonemes.values()) evs.sort((a, b) => a.timeMs - b.timeMs);

            window.ui.updateStatus("mixing...");
            window.ui.setProgress(null, "mixing...");
            await window.yieldToEventLoop();
            const fin = window.MidiConverter.finalizeMix(mix, sampleRate);

            const fileName = document.getElementById('midiFileName').innerText
                .replace(/\.(midi?|kar)$/i, '').trim() || 'midi';
            window.ui._midiResult = {
                samples: fin.samples,
                sampleRate,
                chAudio,
                chPhonemes,
                durationMs: (job.masterLen / sampleRate) * 1000,
                fileName,
                job,
            };

            diag.push(`${job.voices.length} voice(s) across ${job.channels.length} channel(s), ` +
                `${(job.masterLen / sampleRate).toFixed(2)}s at ${sampleRate}Hz`);
            if (fin.upScale > 1) {
                diag.push(`normalized up x${fin.upScale.toFixed(2)}`);
            } else if (fin.minGain < 1) {
                diag.push(`limiter: raw peak ${Math.round(fin.peak)}, ` +
                    `max reduction ${(20 * Math.log10(fin.minGain)).toFixed(1)}dB, ` +
                    `active ${(fin.limitedFraction * 100).toFixed(1)}% of time`);
            }
            document.getElementById('toolsDiagnostics').innerText = diag.join('\n');

            document.getElementById('midiResults').style.display = 'flex';
            window.ui.updateStatus("midi render complete");
            window.ui.playMidiResult();
        } catch (e) {
            document.getElementById('toolsDiagnostics').innerText = diag.join('\n');
            window.ui.updateStatus("midi render failed: " + e.message);
        } finally {
            window.ui._midiBusy = false;
            window.ui.hideProgress();
        }
    },

    playMidiResult: () => {
        const r = window.ui._midiResult;
        if (!r) return;
        window.stopAudio();
        window.initAudio(r.sampleRate);
        window.playAudioStream(r.samples, r.sampleRate);
    },

    downloadMidiWav: () => {
        const r = window.ui._midiResult;
        if (!r) return;
        const wav = window.MidiConverter.buildWav(r.samples, r.sampleRate);
        window.downloadBytes(wav, `${r.fileName}.wav`, 'audio/wav');
    },

    downloadMidiTokens: () => {
        const r = window.ui._midiResult;
        if (!r) return;
        const text = window.MidiConverter.tokensFileText(r.job, r.fileName);
        window.downloadBytes(new TextEncoder().encode(text), `${r.fileName}_tokens.txt`, 'text/plain');
    },

    exportMidiVideo: async () => {
        const r = window.ui._midiResult;
        if (!r || window.ui._midiBusy) return;
        window.ui._midiBusy = true;
        window.ui.showProgress('exporting video...');
        const onStatus = (label, frac) => {
            window.ui.updateStatus(label);
            window.ui.setProgress(frac === undefined ? null : frac, label);
        };
        try {
            window.stopAudio();
            await window.MidiVideo.exportVideo(r, onStatus);
        } catch (e) {
            window.ui.updateStatus("video export failed: " + e.message);
        } finally {
            window.ui._midiBusy = false;
            window.ui.hideProgress();
        }
    },

    convertDec: () => {
        const text = document.getElementById('decInput').value;
        if (!text.trim()) {
            window.ui.updateStatus("paste DECtalk input first");
            return;
        }
        let result = window.Dec2KlattschConverter.convert(text);
        const tempo = parseFloat(document.getElementById('decTempo').value) || 1.0;
        const pitch = parseInt(document.getElementById('decPitch').value) || 0;
        if (tempo !== 1.0) result = window.Dec2KlattschConverter.applyTempo(result, tempo);
        if (pitch !== 0) result = window.Dec2KlattschConverter.applyPitch(result, pitch);
        const tokenCount = result.trim() ? result.trim().split(/\s+/).length : 0;
        document.getElementById('inputText').value = result;
        document.getElementById('toolsDiagnostics').innerText = `DECtalk conversion complete — ${tokenCount} tokens`;
        window.ui.updateStatus("conversion complete — klattsch ready");
        window.ui.setMode('klattsch');
    },

    onPresetChange: async (val) => {
        window.ui._setCookie('st_last_preset', val);
        if (val === 'custom') {
            const json = window.ui._getCookie('st_custom_voice');
            if (json) window.sharpVox?.HandleImport(json);
            return;
        }
        if (val === 'baseline') {
            window.sharpVox?.OnPresetChange(val);
        } else {
            try {
                const resp = await fetch(`voices/${val}.json`);
                if (resp.ok) {
                    const json = await resp.text();
                    window.sharpVox?.HandleImport(json);
                } else {
                    // Fallback to C# hardcoded presets if fetch fails (like whisper)
                    window.sharpVox?.OnPresetChange(val);
                }
            } catch (e) {
                window.sharpVox?.OnPresetChange(val);
            }
        }
    },

    toggleFemale: (checked) => {
        window.sharpVox?.UpdateParam('VoiceType', checked ? "1" : "0");
        window.ui._markCustom();
    },

    exportPreset: () => {
        window.sharpVox?.ExportPreset();
    },

    importPreset: () => {
        window.ui.triggerFileInput('importFile');
    },

    copyCustomString: async () => {
        const str = await window.sharpVox?.GetCustomString();
        if (!str) return;
        navigator.clipboard.writeText(str).then(() => {
            window.ui.updateStatus('[:custom] copied to clipboard');
        }).catch(() => {
            prompt('Copy this [:custom] command:', str);
        });
    },

    handleImport: async () => {
        const json = await window.ui.readFileContent('importFile');
        if (json) {
            window.sharpVox?.HandleImport(json);
        }
    },

    downloadWav: () => {
        const text = window.ui.withLang(document.getElementById('inputText').value);
        window.sharpVox?.DownloadWav(text);
    },

    auditionPhoneme: (code) => {
        window.sharpVox?.AuditionPhoneme(code);
    },

    renderVideo: () => {
        const text = window.ui.withLang(document.getElementById('inputText').value);
        window.sharpVox?.ExportVideo(text);
    },

    startVideoExport: async (pcmBytes, sampleRate, eventsJson, timesJson, wordTimesJson, duration, sourceText, lipsyncTimesJson, lipsyncV1Json, lipsyncV2Json) => {
        const events = JSON.parse(eventsJson);
        const times = JSON.parse(timesJson);
        const wordTimes = JSON.parse(wordTimesJson);
        const lipsyncTimes = JSON.parse(lipsyncTimesJson);
        const lipsyncV1 = JSON.parse(lipsyncV1Json);
        const lipsyncV2 = JSON.parse(lipsyncV2Json);
        
        window.ui.updateStatus("starting video export...");
        
        const W = 1280, H = 720;
        const FPS = 30;

        const canvas = document.createElement('canvas');
        canvas.width = W; canvas.height = H;
        Object.assign(canvas.style, {
            position: 'fixed', bottom: '1rem', right: '1rem',
            width: '320px', height: 'auto',
            border: '1px solid #333', borderRadius: '3px',
            boxShadow: '0 4px 16px rgba(0,0,0,0.5)',
            background: '#050510',
            zIndex: 9999,
        });
        document.body.appendChild(canvas);
        const cctx = canvas.getContext('2d');

        const specCanvas = document.createElement('canvas');
        specCanvas.width = W; specCanvas.height = H;
        const sctx = specCanvas.getContext('2d');
        sctx.fillStyle = '#050510';
        sctx.fillRect(0, 0, W, H);

        const actx = new (window.AudioContext || window.webkitAudioContext)({ sampleRate });
        const analyser = actx.createAnalyser();
        analyser.fftSize = 2048;
        analyser.smoothingTimeConstant = 0.2;
        analyser.minDecibels = -90;
        analyser.maxDecibels = -20;

        const dest = actx.createMediaStreamDestination();
        analyser.connect(dest);

        const pcmData = new Int16Array(pcmBytes.buffer, pcmBytes.byteOffset, pcmBytes.byteLength >> 1);
        const floatData = new Float32Array(pcmData.length);
        for (let i = 0; i < pcmData.length; i++) floatData[i] = pcmData[i] / 32768.0;

        const audioBuffer = actx.createBuffer(1, floatData.length, sampleRate);
        audioBuffer.copyToChannel(floatData, 0);

        const stream = new MediaStream([
            ...canvas.captureStream(FPS).getVideoTracks(),
            ...dest.stream.getAudioTracks(),
        ]);

        const mimeType = ['video/mp4', 'video/webm'].find(m => MediaRecorder.isTypeSupported(m)) || 'video/webm';
        const ext = mimeType.includes('mp4') ? 'mp4' : 'webm';
        const recorder = new MediaRecorder(stream, { 
            mimeType, 
            videoBitsPerSecond: 2_000_000,
            audioBitsPerSecond: 128_000
        });
        const chunks = [];
        recorder.ondataavailable = e => { if (e.data.size > 0) chunks.push(e.data); };

        const freq = new Float32Array(analyser.frequencyBinCount);
        const fMin = 40, fMax = 10000;
        const lnMin = Math.log(fMin), lnRange = Math.log(fMax) - lnMin;
        const yToBinF = new Float32Array(H);
        for (let y = 0; y < H; y++) {
            const t = 1 - y / H;
            const f = Math.exp(lnMin + lnRange * t);
            yToBinF[y] = Math.min(freq.length - 1.001, f * analyser.fftSize / sampleRate);
        }

        const blueStops = [[0, 2, 20], [0, 20, 80], [0, 80, 200], [0, 150, 255], [180, 240, 255]];
        const colorLUT = new Uint8Array(256 * 3);
        for (let i = 0; i < 256; i++) {
            const t = Math.pow(i / 255, 0.8);
            const f = t * (blueStops.length - 1);
            const ii = Math.min(blueStops.length - 2, Math.floor(f));
            const fr = f - ii;
            const a = blueStops[ii], b = blueStops[ii + 1];
            colorLUT[i * 3]     = a[0] + (b[0] - a[0]) * fr;
            colorLUT[i * 3 + 1] = a[1] + (b[1] - a[1]) * fr;
            colorLUT[i * 3 + 2] = a[2] + (b[2] - a[2]) * fr;
        }


        const lipsyncMode = document.getElementById('lipsyncMode')?.value ?? 'ziofox';
        const modelUrls = { ziofox: 'FoxHead.glb', ziowolf: 'WolfHead.glb', ziokitsune: 'KitsuneHead.glb', ziogoat: 'GoatHead.glb', zioredpanda: 'RedPandaHead.glb', ziodeer: 'ZioDeer.glb', ziocat: 'ZioCat.glb' };
        if (modelUrls[lipsyncMode]) {
            if (!window.lipsyncRenderer) await import('./LipsyncRenderer.js');
            await window.lipsyncRenderer?.loadModel(modelUrls[lipsyncMode]);
        }

        const MAX_CW = 24;
        const colImg = sctx.createImageData(MAX_CW, H);
        const colPx = colImg.data;
        for (let i = 3; i < colPx.length; i += 4) colPx[i] = 255;

        // Display logic for word-wrapped subtitle pixel positions and karaoke highlighting.
        const pad = 60, lh = 52;
        const maxW = W - pad * 2;
        cctx.font = 'bold 36px ui-monospace, monospace';
        const spaceW = cctx.measureText(' ').width;

        const displayLines = [];
        const allLineWords = [];

        sourceText.split('\n').forEach(block => {
            // text without spaces like Japanese is split by character so it can wrap
            const rawWords = [];
            block.trim().split(/\s+/).filter(w => w).forEach(word => {
                if (cctx.measureText(word).width <= maxW) { rawWords.push(word); return; }
                let piece = "";
                for (const ch of word) {
                    const noBreak = /[\u3001\u3002\uFF0C\uFF0E\u300D\u300F\uFF09\uFF01\uFF1F\u30FC\u2026\u3063\u30C3\u3083\u3085\u3087\u30E3\u30E5\u30E7]/.test(ch);
                    if (piece && !noBreak && cctx.measureText(piece + ch).width > maxW) {
                        rawWords.push(piece);
                        piece = "";
                    }
                    piece += ch;
                }
                if (piece) rawWords.push(piece);
            });
            if (rawWords.length === 0) { displayLines.push({ wordStart: allLineWords.length, words: [] }); return; }
            let lineWordsBuf = [], lineText = "";
            rawWords.forEach(word => {
                const test = lineText ? lineText + " " + word : word;
                if (cctx.measureText(test).width > maxW && lineWordsBuf.length > 0) {
                    // flush current line
                    const wordStart = allLineWords.length;
                    let x = pad;
                    const measured = lineWordsBuf.map(w => { const entry = { text: w, x }; x += cctx.measureText(w).width + spaceW; allLineWords.push({ lineIdx: displayLines.length, text: w, x: entry.x }); return entry; });
                    displayLines.push({ wordStart, words: measured });
                    lineWordsBuf = [word];
                    lineText = word;
                } else {
                    lineWordsBuf.push(word);
                    lineText = test;
                }
            });
            if (lineWordsBuf.length > 0) {
                const wordStart = allLineWords.length;
                let x = pad;
                const measured = lineWordsBuf.map(w => { const entry = { text: w, x }; x += cctx.measureText(w).width + spaceW; allLineWords.push({ lineIdx: displayLines.length, text: w, x: entry.x }); return entry; });
                displayLines.push({ wordStart, words: measured });
            }
        });

        // Clamp wordTimes length to allLineWords so we never over-index
        const wordCount = Math.min(wordTimes.length, allLineWords.length);

        // Binary search: largest index in arr where arr[i] <= val
        const bisect = (arr, val, len) => {
            let lo = 0, hi = len - 1, result = -1;
            while (lo <= hi) {
                const mid = (lo + hi) >> 1;
                if (arr[mid] <= val) { result = mid; lo = mid + 1; } else hi = mid - 1;
            }
            return result;
        };

        const source = actx.createBufferSource();
        source.buffer = audioBuffer;
        source.connect(analyser);

        recorder.start();
        source.start();
        const t0 = performance.now();
        let xLast = 0;
        let scrollY = H - 150;
        let scrollTargetY = H - 150;

        const renderLoop = () => {
            const elapsed = (performance.now() - t0) / 1000;
            const xNow = Math.min(W, (elapsed / duration) * W);

            if (xNow > xLast) {
                analyser.getFloatFrequencyData(freq);
                const cw = Math.min(MAX_CW, Math.max(1, Math.ceil(xNow - xLast)));
                for (let y = 0; y < H; y++) {
                    const bf = yToBinF[y];
                    const i = bf | 0;
                    const frac = bf - i;
                    const dB = freq[i] * (1 - frac) + freq[i + 1] * frac;
                    const norm = Math.max(0, Math.min(1, (dB + 90) / 70));
                    const ci = (norm * 255) | 0;
                    const r = colorLUT[ci * 3], g = colorLUT[ci * 3 + 1], b = colorLUT[ci * 3 + 2];
                    const rowBase = y * MAX_CW * 4;
                    for (let x = 0; x < cw; x++) {
                        const off = rowBase + x * 4;
                        colPx[off] = r; colPx[off + 1] = g; colPx[off + 2] = b;
                    }
                }
                sctx.putImageData(colImg, Math.floor(xLast), 0, 0, 0, cw, H);
                xLast = xNow;
            }

            cctx.drawImage(specCanvas, 0, 0);

            // Current active phoneme (binary search on times array)
            const phonIdx = bisect(times, elapsed, times.length);
            const activePhoneme = phonIdx >= 0 ? events[phonIdx] : '';

            // Scroll by phoneme index ratio — works correctly for TTS, Klattsch, and mixed content
            let activeLineIdx = 0;
            if (times.length > 1) {
                const phonProgress = phonIdx >= 0 ? phonIdx / (times.length - 1) : 0;
                activeLineIdx = Math.min(displayLines.length - 1, Math.floor(phonProgress * displayLines.length));
            } else {
                const progress = Math.max(0, Math.min(1, elapsed / duration));
                activeLineIdx = Math.min(displayLines.length - 1, Math.floor(progress * displayLines.length));
            }

            // Subtitle backplate gradient
            const grad = cctx.createLinearGradient(0, H - 300, 0, H);
            grad.addColorStop(0, 'transparent');
            grad.addColorStop(0.5, 'rgba(5, 5, 20, 0.6)');
            grad.addColorStop(1, 'rgba(5, 5, 20, 0.9)');
            cctx.fillStyle = grad;
            cctx.fillRect(0, H - 300, W, 300);

            scrollTargetY = (H - 150) - (activeLineIdx * lh);
            scrollY += (scrollTargetY - scrollY) * 0.1;

            cctx.save();
            cctx.font = 'bold 36px ui-monospace, monospace';
            cctx.textBaseline = 'middle';
            cctx.textAlign = 'left';

            displayLines.forEach((line, lineIdx) => {
                const y = scrollY + lineIdx * lh;
                if (y < H - 400 || y > H + 100) return;
                const alpha = Math.max(0, Math.min(1, (y - (H - 400)) / 100));
                cctx.globalAlpha = alpha;
                cctx.shadowColor = 'rgba(0, 0, 0, 0.6)';
                cctx.shadowBlur = 8;

                cctx.fillStyle = '#fff';
                cctx.fillText(line.words.map(e => e.text).join(' '), pad, y);
            });
            cctx.restore();

            // Active phoneme overlay — top-left corner
            if (activePhoneme) {
                cctx.save();
                cctx.font = 'bold 52px ui-monospace, monospace';
                cctx.textBaseline = 'top';
                cctx.textAlign = 'left';
                cctx.shadowColor = 'rgba(0,0,0,0.8)';
                cctx.shadowBlur = 12;
                cctx.fillStyle = 'rgba(120, 200, 255, 0.9)';
                cctx.fillText(activePhoneme, 40, 60);
                cctx.restore();
            }

            // Lipsync viseme — bottom-right corner
            if (window.lipsyncRenderer?.ready) {
                let v1 = '', v2 = '', progress = 0;
                if (lipsyncTimes.length > 0) {
                    const lsIdx = bisect(lipsyncTimes, elapsed, lipsyncTimes.length);
                    if (lsIdx >= 0) {
                        v1 = lipsyncV1[lsIdx];
                        v2 = lipsyncV2[lsIdx];
                        const tStart = lipsyncTimes[lsIdx];
                        const tEnd = lsIdx + 1 < lipsyncTimes.length ? lipsyncTimes[lsIdx + 1] : duration;
                        progress = tEnd > tStart ? (elapsed - tStart) / (tEnd - tStart) : 0;
                    }
                }
                window.lipsyncRenderer.tick(v1, v2, progress, 1 / FPS);
                const sz = 300;
                cctx.save();
                cctx.globalAlpha = 0.92;
                cctx.drawImage(window.lipsyncRenderer.canvas, W - sz - 20, H - sz - 20, sz, sz);
                cctx.restore();
            }

            // Watermark
            cctx.save();
            cctx.font = '20px ui-monospace, monospace';
            cctx.fillStyle = 'rgba(255, 255, 255, 0.3)';
            cctx.textAlign = 'right';
            cctx.fillText('bytesizedfox.dev/sharpvox/', W - 40, 40);
            cctx.restore();

            if (elapsed < duration + 0.3) {
                requestAnimationFrame(renderLoop);
            } else {
                recorder.stop();
                recorder.onstop = () => {
                    const blob = new Blob(chunks, { type: mimeType });
                    const url = URL.createObjectURL(blob);
                    const a = document.createElement('a');
                    a.href = url;
                    a.download = `sharpvox_${Date.now()}.${ext}`;
                    a.click();
                    canvas.remove();
                    actx.close();
                    window.ui.updateStatus("video export complete");
                };
            }
        };

        renderLoop();
    },

    triggerFileInput: (id) => {
        document.getElementById(id).click();
    },

    readFileContent: async (id) => {
        const input = document.getElementById(id);
        if (input.files.length === 0) return null;
        const file = input.files[0];
        return await file.text();
    },

    // Methods called by .NET
    updateStatus: (text) => {
        document.getElementById('status').innerText = text;
    },

    updatePhonemes: (codesJson, activeIdx) => {
        const container = document.getElementById('phoneme-tracker');
        if (!container) return;
        const codes = typeof codesJson === 'string' ? JSON.parse(codesJson) : codesJson;
        if (!codes || codes.length === 0) {
            container.innerHTML = '';
            return;
        }
        container.innerHTML = codes.map((code, i) =>
            `<span class="phon ${i === activeIdx ? 'active' : ''}">${code}</span>`
        ).join('');
    },

    updateAllParams: (json) => {
        const params = typeof json === 'string' ? JSON.parse(json) : json;
        for (const [name, value] of Object.entries(params)) {
            if (name === 'VoiceType') {
                const cb = document.getElementById('voice-female');
                if (cb) cb.checked = (value === 1);
                continue;
            }
            if (name === 'sampleRate') {
                const sel = document.getElementById('sampleRate');
                if (sel) sel.value = value;
                continue;
            }

            const input = document.getElementById(`v-${name}`);
            const display = document.getElementById(`v-${name}-val`);
            if (input) input.value = value;
            if (display) {
                if (typeof value === 'number' && !Number.isInteger(value)) {
                    display.innerText = value.toLocaleString(undefined, { minimumFractionDigits: 0, maximumFractionDigits: 2 });
                } else {
                    display.innerText = value;
                }
            }
        }
        if (!window.ui._initDone) {
            window.ui._initDone = true;
            const lastPreset = window.ui._getCookie('st_last_preset');
            const customJson = window.ui._getCookie('st_custom_voice');
            const sel = document.getElementById('presetSelect');
            if (lastPreset && lastPreset !== 'custom') {
                if (sel) sel.value = lastPreset;
                setTimeout(() => window.ui.onPresetChange(lastPreset), 0);
            } else if (customJson) {
                if (sel) sel.value = 'custom';
                setTimeout(() => window.sharpVox?.HandleImport(customJson), 0);
            } else {
                if (sel) sel.value = 'baseline';
                setTimeout(() => window.sharpVox?.OnPresetChange('baseline'), 0);
            }
        }
    },

    showDownloadBtn: (show) => {
        document.getElementById('downloadBtn').style.display = show ? 'inline-block' : 'none';
    },

    onGlotFileChange: async (input) => {
        const file = input.files[0];
        if (!file) return;
        const naturalPitchHz = parseFloat(document.getElementById('glot-pitch').value) || 120;
        document.getElementById('glot-status').textContent = 'loading…';
        try {
            await window.sharpVox.SetGlottalSample(file, naturalPitchHz);
            document.getElementById('glot-status').textContent = file.name;
        } catch (e) {
            document.getElementById('glot-status').textContent = 'error: ' + e.message;
        }
        input.value = '';
    },

    clearGlotSample: () => {
        window.sharpVox.ClearGlottalSample();
        document.getElementById('glot-status').textContent = 'polynomial (default)';
    },

    onGlotPitchChange: (value) => {
        window.sharpVox.UpdateGlotPitch(parseFloat(value) || 120);
    },

    onGlotPitchShiftChange: (checked) => {
        window.sharpVox.SetGlottalPitchShift(checked);
    },
};

(function () {
    async function compress(str) {
        const src = new TextEncoder().encode(str);
        const cs = new CompressionStream('deflate-raw');
        const w = cs.writable.getWriter(); w.write(src); w.close();
        const chunks = []; const r = cs.readable.getReader();
        for (;;) { const { done, value } = await r.read(); if (done) break; chunks.push(value); }
        const buf = new Uint8Array(chunks.reduce((n, c) => n + c.length, 0));
        let i = 0; for (const c of chunks) { buf.set(c, i); i += c.length; }
        return buf;
    }

    async function decompress(bytes) {
        const ds = new DecompressionStream('deflate-raw');
        const w = ds.writable.getWriter(); w.write(bytes); w.close();
        const chunks = []; const r = ds.readable.getReader();
        for (;;) { const { done, value } = await r.read(); if (done) break; chunks.push(value); }
        const buf = new Uint8Array(chunks.reduce((n, c) => n + c.length, 0));
        let i = 0; for (const c of chunks) { buf.set(c, i); i += c.length; }
        return new TextDecoder().decode(buf);
    }

    function toB64url(bytes) {
        let bin = ''; for (const b of bytes) bin += String.fromCharCode(b);
        return btoa(bin).replace(/\+/g, '-').replace(/\//g, '_').replace(/=/g, '');
    }

    function fromB64url(s) {
        s = s.replace(/-/g, '+').replace(/_/g, '/');
        const bin = atob(s + '='.repeat((4 - s.length % 4) % 4));
        const out = new Uint8Array(bin.length);
        for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
        return out;
    }

    const MODES = new Set(['tts', 'klattsch', 'tools']);

    window.ui.copyLink = async () => {
        const mode = document.querySelector('.tab-btn.active')?.id.replace('tab-', '') || 'tts';
        if (mode === 'tools') { window.ui.updateStatus('sharing not available in tools mode'); return; }
        const text = document.getElementById('inputText').value;
        const hash = text ? `#${mode}:${toB64url(await compress(text))}` : `#${mode}`;
        const url = location.origin + location.pathname + hash;
        navigator.clipboard?.writeText(url).then(
            () => window.ui.updateStatus('link copied to clipboard'),
            () => { location.hash = hash; window.ui.updateStatus('link ready in address bar'); }
        );
    };

    const fromHash = async () => {
        const raw = location.hash.slice(1);
        const ci = raw.indexOf(':');
        const mode = ci >= 0 ? raw.slice(0, ci) : raw;
        const encoded = ci >= 0 ? raw.slice(ci + 1) : '';
        if (!MODES.has(mode)) return;
        window.ui.setMode(mode);
        if (encoded) try {
            document.getElementById('inputText').value = await decompress(fromB64url(encoded));
            window.ui.refreshHighlight();
        } catch (_) {}
    };

    const inputEl = document.getElementById('inputText');
    if (inputEl) {
        inputEl.addEventListener('input', window.ui.refreshHighlight);
        inputEl.addEventListener('scroll', window.ui._syncHighlightScroll);
    }

    // Close the export popup when clicking anywhere outside its wrapper.
    document.addEventListener('click', (e) => {
        if (!e.target.closest('.export-wrap')) window.ui.closeExportMenu();
    });

    // Collapse/expand a right-panel section by clicking its legend.
    document.querySelectorAll('.right fieldset > legend').forEach((lg) => {
        lg.addEventListener('click', () => lg.parentElement.classList.toggle('collapsed'));
    });

    window.addEventListener('hashchange', fromHash);
    fromHash();
}());
