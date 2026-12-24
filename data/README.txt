assets/ holds the data files linked into the engine in a folder per language, every build packs them into one tar, and assets.S links it
compile.py is only needed when updating the dictionary, it generates assets/english/words.dict from english.dict
compile_japanese.py generates assets/japanese/words.dict from a compiled Open JTalk NAIST-jdic, see COPYING.naist-jdic
compile_delta.py is only needed when changing english.delta, it packs those English spelling to sound and stress rules into assets/english/g2p.delta, for words english.dict lacks
