import ctypes
import os
import queue
import threading
from collections import OrderedDict

import addonHandler
import config
import nvwave
import synthDriverHandler
from autoSettingsUtils.driverSetting import DriverSetting, NumericDriverSetting
from autoSettingsUtils.utils import StringParameterInfo
from logHandler import log
from synthDriverHandler import VoiceInfo
from speech.commands import IndexCommand, PitchCommand

addonHandler.initTranslation()

AUDIO_CB = ctypes.CFUNCTYPE(
	None, ctypes.POINTER(ctypes.c_int16), ctypes.c_int32, ctypes.c_void_p)

_MIN_RATE = 40
_MAX_RATE = 600
_MAX_RATE_BOOST = 960
_MIN_PITCH = 40
_MAX_PITCH = 800

# preset ids passed to sharpvox_set_voice, paul is the default
_VOICES = (
	"paul", "dan", "beth", "chris", "deborah", "jack", "jess",
	"john", "matt", "mika", "pirate", "reader", "robot", "tommy", "whisper",
)

# code passed to [:lang], display name
_LANGS = (
	("en", "English"),
	("es", "Spanish (Mexico)"),
	("pt", "Portuguese (Brazil)"),
	("ja", "Japanese"),
)

# setting id -> (engine param, value at slider 0, value at slider 100)
_PARAMS = {
	"inflection": ("intonation", 0, 200),
	"headSize": ("tract", 1.25, 0.75),
	"breathiness": ("breath", 0, 100),
}


def _load_dll():
	dll_path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "sharpvox.dll")
	return ctypes.CDLL(dll_path)


def _get_output_device():
	# NVDA 2025.1 moved outputDevice from [speech] to [audio]
	try:
		return config.conf["audio"]["outputDevice"]
	except KeyError:
		return config.conf["speech"]["outputDevice"]


class SynthDriver(synthDriverHandler.SynthDriver):
	name = "sharpvox"
	description = "SharpVox TTS"

	supportedCommands = {IndexCommand, PitchCommand}
	supportedNotifications = {
		synthDriverHandler.synthIndexReached,
		synthDriverHandler.synthDoneSpeaking,
	}
	supportedSettings = (
		DriverSetting("lang", _("&Language"), availableInSettingsRing=True),
		synthDriverHandler.SynthDriver.VoiceSetting(),
		synthDriverHandler.SynthDriver.RateSetting(),
		synthDriverHandler.SynthDriver.RateBoostSetting(),
		synthDriverHandler.SynthDriver.PitchSetting(),
		synthDriverHandler.SynthDriver.VolumeSetting(),
		synthDriverHandler.SynthDriver.InflectionSetting(),
		NumericDriverSetting(
			"headSize", _("&Head size"), availableInSettingsRing=True),
		NumericDriverSetting(
			"breathiness", _("&Breathiness"), availableInSettingsRing=True,
			defaultVal=0),
	)

	@classmethod
	def check(cls):
		try:
			dll = _load_dll()
			dll.sharpvox_create.restype = ctypes.c_void_p
			dll.sharpvox_destroy.argtypes = [ctypes.c_void_p]
			h = dll.sharpvox_create()
			if not h:
				log.error("SharpVox check(): sharpvox_create() returned NULL")
				return False
			dll.sharpvox_destroy(h)
			return True
		except Exception:
			log.error("SharpVox check(): failed", exc_info=True)
			return False

	def __init__(self):
		super().__init__()
		self._dll = _load_dll()
		self._dll.sharpvox_create.restype = ctypes.c_void_p
		self._dll.sharpvox_destroy.argtypes = [ctypes.c_void_p]
		self._dll.sharpvox_speak.argtypes = [
			ctypes.c_void_p, ctypes.c_char_p, AUDIO_CB, ctypes.c_void_p,
		]
		self._dll.sharpvox_stop.argtypes = [ctypes.c_void_p]
		self._dll.sharpvox_is_speaking.argtypes = [ctypes.c_void_p]
		self._dll.sharpvox_is_speaking.restype = ctypes.c_int
		self._dll.sharpvox_set_rate.argtypes = [ctypes.c_void_p, ctypes.c_int32]
		self._dll.sharpvox_get_rate.argtypes = [ctypes.c_void_p]
		self._dll.sharpvox_get_rate.restype = ctypes.c_int32
		self._dll.sharpvox_set_pitch.argtypes = [ctypes.c_void_p, ctypes.c_int32]
		self._dll.sharpvox_get_pitch.argtypes = [ctypes.c_void_p]
		self._dll.sharpvox_get_pitch.restype = ctypes.c_int32
		self._dll.sharpvox_set_volume.argtypes = [ctypes.c_void_p, ctypes.c_float]
		self._dll.sharpvox_get_volume.argtypes = [ctypes.c_void_p]
		self._dll.sharpvox_get_volume.restype = ctypes.c_float
		self._dll.sharpvox_set_voice.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
		self._dll.sharpvox_set_voice.restype = ctypes.c_int32
		self._dll.sharpvox_set_param.argtypes = [
			ctypes.c_void_p, ctypes.c_char_p, ctypes.c_float,
		]
		self._dll.sharpvox_set_param.restype = ctypes.c_int
		self._dll.sharpvox_get_param.argtypes = [
			ctypes.c_void_p, ctypes.c_char_p, ctypes.POINTER(ctypes.c_float),
		]
		self._dll.sharpvox_get_param.restype = ctypes.c_int
		self._dll.sharpvox_get_sample_rate.argtypes = [ctypes.c_void_p]
		self._dll.sharpvox_get_sample_rate.restype = ctypes.c_int32

		self._handle = self._dll.sharpvox_create()
		if not self._handle:
			raise RuntimeError("sharpvox_create failed")

		sr = self._dll.sharpvox_get_sample_rate(self._handle)
		self._player = nvwave.WavePlayer(
			channels=1, samplesPerSec=sr, bitsPerSample=16,
			outputDevice=_get_output_device())

		self._voice = _VOICES[0]
		self._lang = _LANGS[0][0]
		self._rate = 50
		self._rateBoost = False
		self._pitch = 50
		self._volume = 100
		self._params = {}
		self._readParams()
		self._applyRate()
		self._applyPitch()
		self._applyVolume()

		self._stopSignal = object()
		self._cancelled = False
		self._drainDone = threading.Event()
		self._drainDone.set()
		self._queue = queue.Queue()
		self._thread = threading.Thread(target=self._run, daemon=True)
		self._thread.start()

	def _run(self):
		while True:
			item = self._queue.get()
			if item is self._stopSignal:
				return
			try:
				self._speakNow(item)
			except Exception:
				log.error("SharpVox: speak failed", exc_info=True)
			synthDriverHandler.synthDoneSpeaking.notify(synth=self)

	def _speakNow(self, text):
		if not text:
			return
		self._drainDone.clear()

		def on_audio(samples, count, _ud):
			if self._cancelled:
				return
			self._player.feed(ctypes.string_at(samples, count * 2))

		cb = AUDIO_CB(on_audio)
		try:
			self._dll.sharpvox_speak(self._handle, text.encode("utf-8"), cb, None)
			if not self._cancelled:
				self._player.idle()
		finally:
			if "[:pitch " in text:
				self._applyPitch()
			# cancel() waits on this, so set it even if playback failed
			self._drainDone.set()

	def speak(self, speechSequence):
		text_parts = []
		indexes = []
		for item in speechSequence:
			if isinstance(item, str):
				text_parts.append(item)
			elif isinstance(item, IndexCommand):
				indexes.append(item.index)
			elif isinstance(item, PitchCommand):
				# newValue is on the 0-100 slider scale, offsets can push it past 100
				text_parts.append(" [:pitch %d] " % self._pitchToHz(item.newValue))
		text = "".join(text_parts)
		if text:
			text = "[:lang %s] %s" % (self._lang, text)
			self._queue.put(text)
		for idx in indexes:
			synthDriverHandler.synthIndexReached.notify(synth=self, index=idx)

	def cancel(self):
		try:
			while True:
				self._queue.get_nowait()
		except queue.Empty:
			pass
		self._cancelled = True
		self._dll.sharpvox_stop(self._handle)
		# shift pauses the player, so a feed or idle would block forever, stop it first
		self._player.stop()
		self._drainDone.wait()
		self._player.stop()
		self._cancelled = False

	def pause(self, switch):
		self._player.pause(switch)

	def terminate(self):
		self.cancel()
		self._queue.put(self._stopSignal)
		self._thread.join()
		self._player.close()
		self._dll.sharpvox_destroy(self._handle)
		self._handle = None

	def _getAvailableVoices(self):
		return OrderedDict(
			(v, VoiceInfo(v, v.capitalize(), "en")) for v in _VOICES)

	def _get_availableLangs(self):
		return OrderedDict(
			(code, StringParameterInfo(code, name)) for code, name in _LANGS)

	def _get_lang(self):
		return self._lang

	def _set_lang(self, code):
		if code in dict(_LANGS):
			self._lang = code

	def _get_voice(self):
		return self._voice

	def _set_voice(self, v):
		hz = self._dll.sharpvox_set_voice(self._handle, v.encode("ascii"))
		if not hz:
			log.error("SharpVox: unknown voice %s", v)
			return
		self._voice = v
		# the preset brings its own pitch, so move the slider to match
		frac = (hz - _MIN_PITCH) / float(_MAX_PITCH - _MIN_PITCH)
		self._pitch = max(0, min(100, int(round(frac * 100))))
		self._readParams()

	def _readParams(self):
		# read the slider values back from the engine
		val = ctypes.c_float()
		for key, (name, lo, hi) in _PARAMS.items():
			self._dll.sharpvox_get_param(
				self._handle, name.encode("ascii"), ctypes.byref(val))
			v = int(round((val.value - lo) * 100.0 / (hi - lo)))
			self._params[key] = max(0, min(100, v))

	def _setParam(self, key, v):
		self._params[key] = max(0, min(100, int(v)))
		name, lo, hi = _PARAMS[key]
		val = lo + self._params[key] * (hi - lo) / 100.0
		self._dll.sharpvox_set_param(self._handle, name.encode("ascii"), val)

	def _get_inflection(self):
		return self._params["inflection"]

	def _set_inflection(self, v):
		self._setParam("inflection", v)

	def _get_headSize(self):
		return self._params["headSize"]

	def _set_headSize(self, v):
		self._setParam("headSize", v)

	def _get_breathiness(self):
		return self._params["breathiness"]

	def _set_breathiness(self, v):
		self._setParam("breathiness", v)

	def _get_rate(self):
		return self._rate

	def _set_rate(self, v):
		self._rate = max(0, min(100, int(v)))
		self._applyRate()

	def _get_rateBoost(self):
		return self._rateBoost

	def _set_rateBoost(self, v):
		self._rateBoost = bool(v)
		self._applyRate()

	def _applyRate(self):
		frac = self._rate / 100.0
		top = _MAX_RATE_BOOST if self._rateBoost else _MAX_RATE
		wpm = int(round(_MIN_RATE + frac * (top - _MIN_RATE)))
		self._dll.sharpvox_set_rate(self._handle, wpm)

	def _get_pitch(self):
		return self._pitch

	def _set_pitch(self, v):
		self._pitch = max(0, min(100, int(v)))
		self._applyPitch()

	def _pitchToHz(self, v):
		hz = int(round(_MIN_PITCH + v / 100.0 * (_MAX_PITCH - _MIN_PITCH)))
		return max(_MIN_PITCH, min(_MAX_PITCH, hz))

	def _applyPitch(self):
		self._dll.sharpvox_set_pitch(self._handle, self._pitchToHz(self._pitch))

	def _get_volume(self):
		return self._volume

	def _set_volume(self, v):
		self._volume = max(0, min(100, int(v)))
		self._applyVolume()

	def _applyVolume(self):
		self._dll.sharpvox_set_volume(self._handle, self._volume / 100.0)
