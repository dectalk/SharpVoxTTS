// Same build tag the page put on this worker's URL, passed on to the engine files
const buildTag = new URL(self.location.href).searchParams.get('v');
const withTag = (url) => (buildTag ? `${url}?v=${buildTag}` : url);
let instance = null;
const early = [];
self.onmessage = ({ data }) => { if (instance) handle(data); else early.push(data); };

const { default: SharpVoxModule } = await import(withTag('./sharpvox.js'));

const Module = await SharpVoxModule({ locateFile: (path, dir) => withTag(dir + path) });
instance = new Module.SharpVoxInterop();
instance.Initialize();
self.postMessage({ type: 'ready' });
for (const data of early.splice(0)) handle(data);

function handle(data) {
    switch (data.type) {
        case 'init':
            instance.SetMode(data.klattsch);
            break;
        case 'Speak':
            instance.Speak(data.text);
            break;
        case 'StopBtn':
            instance.StopBtn();
            break;
        case 'SetMode':
            instance.SetMode(data.klattsch);
            break;
        case 'UpdateParam':
            instance.UpdateParam(data.name, String(data.value));
            break;
        case 'OnPresetChange':
            instance.OnPresetChange(data.val);
            break;
        case 'HandleImport':
            instance.HandleImport(data.json);
            break;
        case 'ExportPreset':
            instance.ExportPreset();
            break;
        case 'GetCustomString':
            self.postMessage({ type: 'customString', value: instance.GetCustomString() });
            break;
        case 'DownloadWav':
            instance.DownloadWav(data.text);
            break;
        case 'AuditionPhoneme':
            instance.AuditionPhoneme(data.code);
            break;
        case 'ExportVideo':
            instance.ExportVideo(data.text);
            break;
        case 'PhonemizeWords':
            self.postMessage({ type: 'phonemized', requestId: data.requestId, value: instance.PhonemizeWords(data.words) });
            break;
        case 'RenderBuffer':
            instance.RenderBuffer(data.requestId, data.text);
            break;
        case 'SetGlottalSample':
            instance.SetGlottalSample(data.pcm, data.srcRate, data.naturalPitchHz);
            break;
        case 'ClearGlottalSample':
            instance.ClearGlottalSample();
            break;
        case 'SetGlottalPitchShift':
            instance.SetGlottalPitchShift(data.enabled);
            break;
    }
}
