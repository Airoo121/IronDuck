#!/usr/bin/env python3
"""Collects the license texts of everything in the app into assets/licenses, one file for each part.

Run it from anywhere when a library is added or updated. The app shows the folder in
About IronDuck > Licenses, and it is in the APK and in the Windows package.
"""
import re
import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "assets" / "licenses"

# name: (what it is, where it comes from, files with the text). "file#": its longest comment about a license,
# "file#1": the first one.
PARTS = {
    "aemu_postoffice": ("Relay for ad hoc multiplayer. GPL 3.0", "https://github.com/kethen/aemu_postoffice", ["ext/aemu_postoffice/gpl-3.0.txt"]),
    "armips": ("PSP assembler", "https://github.com/Kingcom/armips", ["ext/armips/LICENSE.txt", "ext/armips/ext/filesystem/LICENSE"]),
    "at3_standalone (FFmpeg)": ("ATRAC3 sound, taken from FFmpeg. LGPL 2.1 or later", "https://ffmpeg.org", ["ext/at3_standalone/atrac3plus.cpp#", "ffmpeg/COPYING.LGPLv2.1"]),
    "basis_universal": ("Texture decoder. Apache 2.0", "https://github.com/BinomialLLC/basis_universal", ["ext/basis_universal/basisu_transcoder.h#", "ext/cpu_features/LICENSE"]),
    "cityhash": ("Hash", "https://github.com/google/cityhash", ["ext/cityhash/COPYING"]),
    "cpu_features": ("Finds what a processor can do. Apache 2.0", "https://github.com/google/cpu_features", ["ext/cpu_features/LICENSE"]),
    "discord-rpc": ("Discord status", "https://github.com/discord/discord-rpc", ["ext/discord-rpc/LICENSE"]),
    "ENet": ("UDP connections", "https://github.com/zpl-c/enet", ["ext/aemu_postoffice/ext/enet/enet.h#"]),
    "FFmpeg": ("Video and sound. LGPL 2.1 or later", "https://ffmpeg.org", ["ffmpeg/LICENSE.md", "ffmpeg/COPYING.LGPLv2.1"]),
    "gason": ("JSON reader", "https://github.com/vivkin/gason", ["ext/gason/LICENSE"]),
    "GGPO": ("Rollback networking", "https://github.com/pond3r/ggpo", ["ext/ggpo/LICENSE"]),
    "GLEW": ("OpenGL functions", "https://glew.sourceforge.net", ["ext/glew/GL/glew.h#"]),
    "glslang": ("Shader compiler", "https://github.com/KhronosGroup/glslang", ["ext/glslang/LICENSE.txt"]),
    "jpge": ("JPEG pictures. Public domain or Apache 2.0", "https://github.com/richgel999/jpeg-compressor", ["ext/jpge/jpge.h#", "ext/cpu_features/LICENSE"]),
    "libadrenotools": ("Graphics drivers on Android", "https://github.com/bylaws/libadrenotools", ["ext/libadrenotools/LICENSE", "ext/libadrenotools/lib/linkernsbypass/LICENSE"]),
    "libchdr": ("CHD game files", "https://github.com/rtissera/libchdr", ["ext/libchdr/LICENSE.txt"]),
    "libkirk": ("PSP decryption. GPL 3.0 or later", "https://www.ppsspp.org", ["ext/libkirk/kirk_engine.h#"]),
    "libpng": ("PNG pictures", "http://www.libpng.org", ["ext/libpng17/png.h#"]),
    "libzip": ("Zip files", "https://libzip.org", ["ext/libzip/zip.h#"]),
    "LoongArch disassembler": ("Debugger", "https://github.com/loongson", ["ext/loongarch-disasm.h#"]),
    "Lua": ("Script language of the debugger", "https://www.lua.org", ["ext/lua/lua.h#"]),
    "LZMA SDK": ("Compression", "https://7-zip.org/sdk.html", ["ext/libchdr/deps/lzma-24.05/LICENSE"]),
    "MiniUPnP": ("Opens router ports", "https://miniupnp.tuxfamily.org", ["ext/miniupnp/LICENSE"]),
    "naett": ("HTTPS", "https://github.com/erkkah/naett", ["ext/naett-lib/LICENSE"]),
    "NanoSVG": ("SVG pictures", "https://github.com/memononen/nanosvg", ["ext/nanosvg/LICENSE.txt"]),
    "OpenXR SDK": ("VR. Apache 2.0", "https://github.com/KhronosGroup/OpenXR-SDK", ["ext/OpenXR-SDK/LICENSE"]),
    "Dear ImGui": ("Windows of the debugger", "https://github.com/ocornut/imgui", []),
    "pugixml": ("XML reader", "https://pugixml.org", ["ext/pugixml/pugixml.hpp#"]),
    "RapidJSON": ("JSON of the debugger", "https://rapidjson.org", ["ext/rapidjson/license.txt"]),
    "rcheevos": ("RetroAchievements", "https://github.com/RetroAchievements/rcheevos", ["ext/rcheevos/LICENSE"]),
    "RISC-V disassembler": ("Debugger", "https://github.com/michaeljclark/riscv-disassembler", ["ext/riscv-disas.h#"]),
    "SFMT": ("Random numbers", "https://github.com/MersenneTwister-Lab/SFMT", ["ext/sfmt19937/SFMT.h#"]),
    "snappy": ("Compression", "https://github.com/google/snappy", ["ext/snappy/COPYING"]),
    "sol2": ("Lua for C++", "https://github.com/ThePhD/sol2", []),
    "SPIRV-Cross": ("Shader compiler. Apache 2.0", "https://github.com/KhronosGroup/SPIRV-Cross", ["ext/SPIRV-Cross/LICENSE"]),
    "udis86": ("Debugger", "https://github.com/vmt/udis86", ["ext/udis86/LICENSE"]),
    "Vulkan Memory Allocator": ("Graphics memory", "https://gpuopen.com/vulkan-memory-allocator", ["ext/vma/vk_mem_alloc.h#1"]),
    "xBRZ": ("Sharper textures. GPL 3.0", "https://sourceforge.net/projects/xbrz", ["ext/xbrz/xbrz.h#"]),
    "xxHash": ("Hash", "https://github.com/Cyan4973/xxHash", ["ext/xxhash.h#"]),
    "zlib": ("Compression", "https://zlib.net", ["ext/zlib/LICENSE"]),
    "Zstandard": ("Compression", "https://facebook.github.io/zstd", ["ext/zstd/LICENSE"]),
}
FONTS = {
    "Font Inconsolata": "Copyright 2006 The Inconsolata Project Authors (https://github.com/cyrealtype/Inconsolata)",
    "Font Roboto Condensed": "Copyright 2011 The Roboto Project Authors (https://github.com/googlefonts/roboto-classic)",
}
MIT = """Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE."""

BSD3 = """Redistribution and use in source and binary forms, with or without modification, are permitted provided that the following conditions are met:

* Redistributions of source code must retain the above copyright notice, this list of conditions and the following disclaimer.
* Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following disclaimer in the documentation and/or other materials provided with the distribution.
* Neither the names of Hiroshima University, The University of Tokyo nor the names of its contributors may be used to endorse or promote products derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE."""


def read(path):
    return (ROOT / path).read_text(encoding="utf-8", errors="replace").replace("\r\n", "\n").strip()


def comments(path, first):
    """The comments that speak of a license."""
    text = read(path)
    found = [m.group(0) for m in re.finditer(r"/\*.*?\*/|(?:^[ \t]*//[^\n]*\n)+", text + "\n", re.S | re.M)]
    found = [c for c in found if re.search(r"licen[sc]e|permission is hereby|redistribution|public domain", c, re.I)]
    wanted = [c for c in found if re.search(r"copyright|public domain", c, re.I)] or found
    if not wanted:
        raise SystemExit(f"no license text in {path}")
    lines = []
    for line in (wanted[0] if first else max(wanted, key=len)).split("\n"):
        lines.append(re.sub(r"^\s*(/\*+|\*+/|\*\*?|//+)\s?|\s*\*+/?\s*$", "", line).rstrip())
    return "\n".join(lines).strip()


def main():
    if OUT.exists():
        shutil.rmtree(OUT)
    OUT.mkdir(parents=True)

    def write(name, text):
        (OUT / (name + ".txt")).write_text(text.strip() + "\n", encoding="utf-8", newline="\n")

    write("GPL 3.0", read("ext/aemu_postoffice/gpl-3.0.txt"))
    write("PPSSPP (GPL 2.0 or later)", "PPSSPP, copyright 2012- Henrik Rydgard and the PPSSPP project. GPL 2.0 or later.\nhttps://www.ppsspp.org\n\n" + read("LICENSE.TXT"))
    ofl = read("ext/OpenXR-SDK/LICENSES/OFL-1.1-RFN.txt")
    ofl = ofl[ofl.index("SIL OPEN FONT LICENSE"):]
    for name, owner in FONTS.items():
        write(name, f"{owner}\n\nThis Font Software is licensed under the SIL Open Font License, Version 1.1.\nhttps://openfontlicense.org\n\n{ofl}")
    for name, (what, url, files) in PARTS.items():
        texts = [comments(f.split("#")[0], f.endswith("#1")) if "#" in f else read(f) for f in files]
        if name == "Dear ImGui":
            texts = ["The MIT License (MIT)\n\nCopyright (c) 2014- Omar Cornut\n\n" + MIT]
        if name == "sol2":
            texts = ["The MIT License (MIT)\n\nCopyright (c) 2013-2020 Rapptz, ThePhD and contributors\n\n" + MIT]
        if name == "SFMT":
            texts = ["Copyright (c) 2006, 2007 Mutsuo Saito, Makoto Matsumoto and Hiroshima University.\nCopyright (c) 2012 Mutsuo Saito, Makoto Matsumoto, Hiroshima University and The University of Tokyo.\nAll rights reserved.\n\n" + BSD3]
        write(name, f"{name}: {what}\n{url}\n\n" + "\n\n----------------------------------------\n\n".join(texts))
    write("SHA-1, stb_rect_pack, 7-Zip code", "Public domain: the SHA-1 code (Steve Reid), stb_rect_pack (Sean Barrett) and Igor Pavlov's LZMA code.\nNo conditions, and thank you.")
    print(len(list(OUT.iterdir())), "license files")


if __name__ == "__main__":
    main()
