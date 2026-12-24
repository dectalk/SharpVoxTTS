set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../..)
# English only, flash is limited
set(SHARPVOX_ASSETS english/words.dict english/g2p.delta english/intonation.delta spanish/g2p.delta spanish/intonation.delta portuguese/intonation.delta)
include(${ROOT}/cmake/SharpVoxAssets.cmake)

idf_component_register(
    SRCS
        "${ROOT}/src/Synthesizer.c"
        "${ROOT}/src/SynthData.c"
        "${ROOT}/src/IdentityProfiles.c"
        "${ROOT}/src/Tables.c"
        "${ROOT}/src/PitchInterpolator.c"
        "${ROOT}/src/AudioProcessor.c"
        "${ROOT}/src/SpeechRenderer.c"
        "${ROOT}/src/TtsEngine.c"
        "${ROOT}/src/Phonemizer.c"
        "${ROOT}/src/Delta.c"
        "${ROOT}/src/DictionaryReader.c"
        "${ROOT}/src/AssetArchive.c"
        "${ROOT}/src/JapaneseTokenizer.c"
        "${ROOT}/src/JapaneseAccent.c"
        "${ROOT}/src/PortugueseParser.c"
        "${ROOT}/src/JapaneseDict.c"
        "${ROOT}/src/JapaneseNumbers.c"
        "${ROOT}/src/PortugueseNumbers.c"
        "${ROOT}/src/RomanceNormalizer.c"
        "${ROOT}/src/EnglishNormalizer.c"
        "${ROOT}/src/EnglishWords.c"
        "${ROOT}/src/EnglishSpelling.c"
        "${ROOT}/src/TextTokenizer.c"
        "${ROOT}/src/SpanishNumbers.c"
        "${ROOT}/src/Helpers.c"
        "${ROOT}/src/Language.c"
        "${ROOT}/src/VoiceData.c"
        "${ROOT}/src/Frame.c"
        "${SHARPVOX_ASSETS_SOURCE}"
        "${ROOT}/src/LibraryDataSymbols.c"
        "${ROOT}/src/JapaneseParser.c"
        "${ROOT}/src/stb_ds.c"
        "${ROOT}/src/HeteronymResolver.c"
        "${ROOT}/src/TextCommands.c"
        "${ROOT}/src/KlattschParser.c"
        "${ROOT}/src/VoicePresets.c"
        "sharpvox_wrapper.cpp"
    INCLUDE_DIRS
        "${ROOT}/include"
        "."
)

target_compile_options(${COMPONENT_LIB} PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:"-std=c++17" "-fexceptions" "-fno-rtti" "-O3" "-ffast-math">
    $<$<COMPILE_LANGUAGE:C>:"-std=c11" "-O3" "-ffast-math">)
target_compile_definitions(${COMPONENT_LIB} PRIVATE _HAS_EXCEPTIONS=1)
