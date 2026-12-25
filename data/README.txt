assets/ holds the data files linked into the engine in a folder per language, every build packs them into one tar, and assets.S links it
compile.py is only needed when updating the dictionary, it generates assets/english/words.dict from english/words.dict
compile_japanese.py generates assets/japanese/words.dict from a compiled Open JTalk NAIST-jdic, see COPYING.naist-jdic
compile_delta.py is only needed when changing a .delta file, it packs those rules into assets
g2p.delta turns spelling into sounds and stress, English for words the dictionary lacks, Spanish and Portuguese for every word
intonation.delta places accents and picks a pitch move for every syllable, the moves are in src/PitchInterpolator.c
