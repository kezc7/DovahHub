# Third-party notices and borrowed code

## From the Dovah suite (same author, same licence)

- `tools/build-release.ps1` follows DovahHeraldry's release script (`DovahHeraldry/tools/build-release.ps1`): the
  version resource check, the PE export reader and the packing rules are copied from it.
- `src/plugin/main.cpp`: the SKSE plugin declaration and log set-up are DovahHeraldry's (`src/plugin/main.cpp`).
- `tests/core/Harness.h` and `tests/core/main.cpp`: DovahHeraldry's test harness.
- `src/core/Json.h`, `src/core/Json.cpp`: DovahHeraldry's small JSON value (`src/core/Json.h`), namespace renamed.
- `src/core/Localization.*` and `tools/localization/` (catalogue builder, coverage check and its tests): DovahHeraldry's,
  with Keepsakes' paths. The coverage check also reads `\"` inside a C++ string as a quote.
- `tools/esp.ps1`: DovahHeraldry's Spriggit build, serialize and round-trip check, for DovahHubKeepsakes.esp.
- `tools/esp/make_yaml.py`: after DovahStable's record generator (`tools/esp/make_yaml.py`).
- `tools/blender/keepsake_models.py`: the Parts helper, collision and PyNifly export follow DovahHeraldry's
  `tools/blender/banner_model.py`; the plaque's heater outline is DovahHeraldry's renderer shape.
- `src/core/texture/Image.*` and `Dds.*`: the suite's BC3 encoder and DDS reader, from DovahHeraldry
  (`src/core/texture`), itself from DovahStable (`src/core/coat`).
- `src/plugin/Textures.*`: DovahHeraldry's texture worker (`src/plugin/Textures.cpp`), with a drawing callback in
  place of its SVG.
- `src/plugin/Dress.*`: DovahHeraldry's `src/plugin/Cloth.cpp` (a shader property and material of the shape's own,
  DHR-41).
- `third_party/dovah-api/`: the suite's API headers (DovahHub, DovahDamage, DovahHeraldry, and Chronicle's from Chronicle
  itself), copied unchanged.
- `tools/posters/starter_spots.py` reads the game's own Skyrim.esm (read-only) for the doors the starter poster spots
  are beside; `PosterSpots.json` holds only their worldspaces, form IDs, positions and headings.

## What is the game's, and how it is used

Nothing from the game is in this mod. The meshes are built from primitives by script and the five textures (poster,
plaque, oak, forged iron and leather) and their normal maps are drawn by code. The game's own files are only
referenced:

- by path, as a texture the game supplies: `textures\clutter\common\iron01.dds` (with its normal map) on the posters'
  nails; `Clutter\Books\Note01.nif` as the sealed letters' mesh;
- as their own objects, which the DLL places in the world: Hearthfire's trophy statics (HearthFires.esm), the mammoth
  skull, the giant's club and a dragon priest mask (Skyrim.esm).

## Tools used to build it (not shipped)

- Spriggit (Mutagen-Modding), pinned 0.41.0, builds the plugin from its YAML.
- Blender 5.2 with PyNifly writes the meshes; texconv (DirectXTex) compresses the textures.

## Libraries linked into DovahHubKeepsakes.dll

- MinHook 1.3.4 by Tsuda Kageyu, BSD-2-Clause, supplies the native note reader's book-open hook. Its licence,
  including the Hacker Disassembler Engine notices, is in `third_party/minhook/LICENSE.txt` in the source and
  `MinHook-LICENSE.txt` in the installed package. https://github.com/TsudaKageyu/minhook
- CommonLibSSE-NG, MIT, copyright (c) 2018 Ryan-rsm-McKenzie (https://github.com/alandtse/CommonLibSSE-NG). The build
  uses the suite's copy in DovahStable (`lib/commonlibsse-ng`), which matches upstream commit
  `b93280e832f263dbef44e44cbe2936622a02f91a` (3 Sep 2024): 2,041 of its 2,043 files in `include` and `src` are the
  same, ignoring line endings. The other two are the suite's fixes, `src/RE/B/BGSDefaultObjectManager.cpp` (the
  default-object lookup) and `include/RE/T/TES.h` (an AE layout check). That commit is before upstream relicensed to
  GPL-3.0-or-later (`12f8518`, 25 Jul 2026), so the copy is MIT. Its licence, exactly as upstream has it at that
  commit, is in `third_party/commonlibsse-ng/LICENSE` in the source and `CommonLibSSE-NG-LICENSE.txt` in the installed
  package. The exceptions in `EXCEPTIONS.md` are this mod's own, for its own code; CommonLibSSE-NG doesn't grant them.
- spdlog 1.16.0, MIT, copyright (c) 2016 Gabi Melman (https://github.com/gabime/spdlog), through the suite's
  CommonLibSSE-NG build: the log. Its licence, exactly as spdlog 1.16.0 ships it, is in `third_party/spdlog/LICENSE` in
  the source and `spdlog-LICENSE.txt` in the installed package. It is built with the standard library's `std::format`,
  so the fmt library its licence mentions isn't linked.
- stb_truetype 1.26, stb_image 2.30 and stb_image_write 1.16 by Sean Barrett (https://github.com/nothings/stb), public
  domain or MIT at your choice (the licence is at the end of each file), in `third_party/stb`. They draw the posters'
  words, read DovahHub's saved portrait and write a kept poster's picture.

## Fonts (in SKSE\Plugins\DovahHubKeepsakes\fonts, each with its licence)

- Barlow Condensed Regular and SemiBold, copyright 2017 The Barlow Project Authors, SIL Open Font License 1.1
  (`OFL-BarlowCondensed.txt`): the posters in the Latin-script languages. The same files DovahHub ships.
- Noto Sans CJK SC, JP and KR 2.004 Regular, Google, SIL Open Font License 1.1 (`OFL-NotoSansCJK.txt`), each cut down
  by `tools/fonts/subset_cjk.py` (after DovahWheel's `tools/subset_cjk.py`) to the characters Keepsakes shows in
  Simplified Chinese, Japanese and Korean.
