assets/ holds the data files linked into the engine, every build runs pack.py to pack them into one tar, and assets.S links it
compile.py is only needed when updating the dictionary, it generates assets/english.dict from english.dict
compile_japanese.py generates assets/japanese.dict from a compiled Open JTalk NAIST-jdic, see COPYING.naist-jdic
compile_delta.py is only needed when changing english.delta, it packs those English spelling to sound and stress rules into assets/english.delta, for words english.dict lacks
