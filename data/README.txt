assets/ holds the data files linked into the engine in a folder per language, every build packs them into one tar, and assets.S links it
compile.py is only needed when updating the dictionary, it generates assets/english/words.dict from english/words.dict
compile_japanese.py generates assets/japanese/words.dict from a compiled Open JTalk NAIST-jdic, see COPYING.naist-jdic
compile_delta.py is only needed when changing a g2p.delta, it packs those spelling to sound and stress rules into assets, English for words the dictionary lacks and Spanish for every word
