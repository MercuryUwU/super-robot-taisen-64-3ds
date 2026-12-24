Super Robot Taisen 64 in English: add-on for the 3DS port

english_3ds.cpp    draws the English in place of the Japanese (wraps 8008DC40, 8008EB5C, 8008CF14)
english_data.S     links english.bin into the program (2.8 MB; nothing to copy to the SD card)
english.bin        text and fonts, made by: python3 -I tools/build_english.py <srw64-recomp checkout> fonts english.bin
                   (made from dyzz/srw64-recomp 415e0a6)

Add it to the port:
1. generate_cpu.py, beside the 8007F704 rename and also with SRW64_VANILLA=1, three more definition renames
   (callers keep calling resident_func_*, which english_3ds.cpp defines):
     RECOMP_FUNC void resident_func_8008DC40(  ->  RECOMP_FUNC void srw64_original_text_back(
     RECOMP_FUNC void resident_func_8008EB5C(  ->  RECOMP_FUNC void srw64_original_text_front(
     RECOMP_FUNC void resident_func_8008CF14(  ->  RECOMP_FUNC void srw64_original_label_load(
   sed on the generated funcs_8.c / funcs_9.c does the same. Declare the three in srw64_host_protos.h if the build asks.
2. CMakeLists.txt: add english_3ds.cpp and english_data.S to SRW64_3DS, and for english_data.S the include path of
   english.bin: set_source_files_properties(english_data.S PROPERTIES COMPILE_OPTIONS "-Wa,-I<this folder>").
   .incbin looks in the current directory first: keep no other english.bin there.
Log: "SRW64_ENGLISH ready: 50975 ids" on the first frame. /3ds/SRW64/JAPANESE.TXT (any content) = original Japanese.
RDRAM used: 0x80900000-0x80970000 (224 line images), between the mod area and the recomp heap at 0x80A00000.

Tested on a PC only: the game's recompiled text functions + this file on the memory capture, drawn by rt64-3ds's
reference renderer; every record and page under AddressSanitizer/UBSan; the game's own 8 MB unchanged. Not yet compiled
with devkitARM, not run on a 3DS.
Still Japanese: text that is a picture (title screen, chapter title cards, opening and ending story text), name entry
grid, music titles/lyrics and debug menus.

Credits: English text from srw64-recomp by dyzz (GPL-3.0 project). Fonts: Fusion Pixel by TakWolf (OFL, fonts/OFL.txt).
