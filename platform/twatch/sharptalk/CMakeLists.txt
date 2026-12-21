set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../..)
# English only, flash is limited
set(SHARPVOX_ASSETS english.dict flite.lts)
include(${ROOT}/cmake/SharpVoxAssets.cmake)

idf_component_register(
    SRCS
        "${ROOT}/src/Synthesizer.c"
        "${ROOT}/src/SynthData.c"
        "${ROOT}/src/IdentityProfiles.c"
        "${ROOT}/src/Tables.c"
        "${ROOT}/src/PitchInterpolator.cpp"
        "${ROOT}/src/AudioProcessor.cpp"
        "${ROOT}/src/SpeechRenderer.cpp"
        "${ROOT}/src/TtsEngine.cpp"
        "${ROOT}/src/Phonemizer.cpp"
        "${ROOT}/src/LetterToSoundFlite.cpp"
        "${ROOT}/src/DictionaryReader.cpp"
        "${ROOT}/src/AssetArchive.c"
        "${ROOT}/src/JapaneseTokenizer.cpp"
        "${ROOT}/src/JapaneseAccent.cpp"
        "${ROOT}/src/PortugueseParser.cpp"
        "${ROOT}/src/SpanishParser.cpp"
        "${ROOT}/src/JapaneseDict.cpp"
        "${ROOT}/src/JapaneseNumbers.c"
        "${ROOT}/src/PortugueseNumbers.c"
        "${ROOT}/src/RomanceNormalizer.c"
        "${ROOT}/src/SpanishNumbers.c"
        "${ROOT}/src/Helpers.c"
        "${ROOT}/src/VoiceData.c"
        "${ROOT}/src/Frame.c"
        "${SHARPVOX_ASSETS_SOURCE}"
        "${ROOT}/src/LibraryDataSymbols.c"
        "${ROOT}/src/JapaneseParser.cpp"
        "${ROOT}/src/stb_ds.c"
        "${ROOT}/src/HeteronymResolver.c"
        "${ROOT}/src/TextCommands.cpp"
        "${ROOT}/src/KlattschParser.cpp"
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
