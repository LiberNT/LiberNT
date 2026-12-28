# Optional LiberPy dictionary

LiberPy can use the small built-in vocabulary without any external data.
A builder may select the offline dictionary described here for one image.
The target needs neither libime nor Python. No build step fetches data or
runs the import tool.

## Data and notices

The Simplified Chinese dictionary and language model come from
[Debian's libime 1.1.10+dict20250327-1](https://packages.debian.org/source/trixie/libime).
The [upstream licensing metadata](https://github.com/fcitx/libime/blob/edca63e62210e2f3153b4a13999610428e0e5b4c/REUSE.toml)
identifies both data archive families as LGPL-2.1-or-later.

- Dictionary data © 2002–2005 Yuking and © 2014–2026 CSSlayer.
- Language model data © 2022–2026 CSSlayer.
- The Debian package notice also credits CSSlayer for the data in 2015–2022.
  See `/usr/share/doc/libime-data/copyright` on the reference host.

The LiberPy conversion selects and ranks single characters and phrases,
adds desktop vocabulary, and indexes full spelling and initials. It stores
the result as a little-endian LBPY version 1 file with UTF-16LE candidates.
The reference output contains 43,499 keys and 76,794 candidate entries.

The converted dictionary is licensed under the GNU Lesser General Public
License, version 2.1 or any later version, without warranty. Images selecting
the dictionary install this notice and `LiberPy-LGPL-2.1.txt` with the file.
For redistribution, retain the notices and license and provide corresponding
source including the data, conversion tools and any changes. The links below
identify the reference inputs for reproduction.

## Source inputs

The [Debian source archive](https://deb.debian.org/debian/pool/main/libi/libime/libime_1.1.10+dict20250327.orig.tar.xz)
contains both data archives in `data/`. Its `data/CMakeLists.txt` shows how
libime converts `dict_sc.txt` and `lm_sc.arpa` into the installed files.
The [Debian packaging](https://deb.debian.org/debian/pool/main/libi/libime/libime_1.1.10+dict20250327-1.debian.tar.xz)
identifies the package build rules.

| Archive or file | SHA-256 |
| --- | --- |
| libime_1.1.10+dict20250327.orig.tar.xz | `91cbe6fc62a51825a74377b77b12bddc429fcb4f3b6f8a8f42fc96836fee3aa0` |
| dict-20250327.tar.zst | `7ca6be4754c0d4c27ba7702c0dce651659bd2ca1faa5cbf2848d81a0053c8c13` |
| lm_sc.arpa-20250113.tar.zst | `ee83ecf20d52e8bccdba4cf6cd57183d53c257713a5eb77ee3a63d50fc3796dd` |
| sc.dict | `2a3d0ae1f66567b9b61c7f348da090394374a7140ed7a601b12a6fca5ee575cc` |
| zh_CN.lm | `6befd99fc39dc4eb8ba4410d24109fe73b94ee4655fa252ba739cbc308e349a7` |
| liberpy.dat | `fe4f104b9c2deccd71092de8f6ce5ecd153593547e540edee21ceba5ab4e13cc` |

## Reproduce on a Linux host

Use Python 3.11 or newer, a C++17 compiler and the Debian 13 packages
`libime-bin`, `libime-data`, `libime-data-language-model`, `libimecore-dev`
and `libfcitx5utils-dev`. The reference host uses Debian amd64 and libime
1.1.10+dict20250327-1. Generate once on the host for all target architectures.
Run these commands at the root of the LiberNT checkout.

```sh
out=$(mktemp -d)
tools=base/ctf/liberpy/tools
c++ -std=c++17 -O2 -I/usr/include/LibIME -I/usr/include/Fcitx5/Utils \
    "$tools/score.cpp" -lIMECore -o "$out/liberpy-score"
python3 "$tools/gen_liberpy_dict.py" \
    --dict /usr/share/libime/sc.dict \
    --model "/usr/lib/$(dpkg-architecture -qDEB_HOST_MULTIARCH)/libime/zh_CN.lm" \
    --scorer "$out/liberpy-score" --output "$out/liberpy.dat"
sha256sum "$out/liberpy.dat"
```

The tool checks both source hashes and the output hash and refuses to
overwrite an existing file. Keep the result outside the source tree.
Pass `-DLIBERPY_FULL_DICTIONARY:FILEPATH="$out/liberpy.dat"` to the LiberNT
configuration to package it as `system32/liberpy.dat`. To return to the
built-in vocabulary, clear the option with `-DLIBERPY_FULL_DICTIONARY:FILEPATH=`.

With the same option set on the host-tests CMake configuration, build
`liberpy_full_dictionary` and run `ctest -R '^liberpy[.]full_dictionary$'`
in that build directory. The native test walks all index records and pools
and checks sample rankings for both full spelling and initials.
