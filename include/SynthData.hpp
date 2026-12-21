#ifndef SHARPVOX_SYNTH_DATA_HPP
#define SHARPVOX_SYNTH_DATA_HPP

#include "SynthData.h"

#include <cstdint>
#include <vector>

namespace KonTalk {

	struct ClausePlan {
		int32_t		     PhonBufInIndex;
		std::vector<int16_t> PhonBuf;
		std::vector<int64_t> PhonCtrlBuf;
		std::vector<int32_t> DurBuf;
		std::vector<int16_t> UserPitchBuf;
		std::vector<int16_t> UserNoteBuf;
		std::vector<uint8_t> AspirationBuf;
		std::vector<uint8_t> TiltBuf;
		std::vector<uint8_t> EffortBuf;
		std::vector<uint8_t> VibDepthBuf;
		std::vector<uint8_t> VibRateBuf;
		std::vector<uint8_t> TremDepthBuf;
		std::vector<uint8_t> TremRateBuf;

		uint32_t	     PitchBufInIndex;
		std::vector<int16_t> PitchBufFreq;
		std::vector<int16_t> PitchBufTime;
		std::vector<int16_t> PitchBufFlags;
		std::vector<int16_t> PitchBufDuration;

		// Clause-terminating punctuation (_Period_, _Quest_, ...; 0 = none)
		int16_t EndPunctuation = 0;

		PitchState Pitch;

		static ClausePlan Create(
		    int32_t		 phonBufInIndex,
		    std::vector<int16_t> phonBuf,
		    std::vector<int64_t> controls,
		    std::vector<int32_t> durBuf,
		    std::vector<int16_t> userPitchBuf,
		    std::vector<int16_t> userNoteBuf,
		    std::vector<uint8_t> aspirationBuf,
		    std::vector<uint8_t> tiltBuf,
		    std::vector<uint8_t> effortBuf,
		    std::vector<uint8_t> vibDepthBuf,
		    std::vector<uint8_t> vibRateBuf,
		    std::vector<uint8_t> tremDepthBuf,
		    std::vector<uint8_t> tremRateBuf,
		    uint32_t		 pitchBufInIndex,
		    std::vector<int16_t> pitchBufFreq,
		    std::vector<int16_t> pitchBufTime,
		    std::vector<int16_t> pitchBufFlags,
		    std::vector<int16_t> pitchBufDuration,
		    PitchState		 pitch,
		    int16_t		 endPunctuation) {
			ClausePlan d;
			d.PhonBufInIndex   = phonBufInIndex;
			d.PhonBuf	   = std::move(phonBuf);
			d.PhonCtrlBuf	   = std::move(controls);
			d.DurBuf	   = std::move(durBuf);
			d.UserPitchBuf	   = std::move(userPitchBuf);
			d.UserNoteBuf	   = std::move(userNoteBuf);
			d.AspirationBuf	   = std::move(aspirationBuf);
			d.TiltBuf	   = std::move(tiltBuf);
			d.EffortBuf	   = std::move(effortBuf);
			d.VibDepthBuf	   = std::move(vibDepthBuf);
			d.VibRateBuf	   = std::move(vibRateBuf);
			d.TremDepthBuf	   = std::move(tremDepthBuf);
			d.TremRateBuf	   = std::move(tremRateBuf);
			d.PitchBufInIndex  = pitchBufInIndex;
			d.PitchBufFreq	   = std::move(pitchBufFreq);
			d.PitchBufTime	   = std::move(pitchBufTime);
			d.PitchBufFlags	   = std::move(pitchBufFlags);
			d.PitchBufDuration = std::move(pitchBufDuration);
			d.EndPunctuation   = endPunctuation;
			d.Pitch		   = pitch;
			return d;
		}
	};

} // namespace KonTalk

#endif // SHARPVOX_SYNTH_DATA_HPP
