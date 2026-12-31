# Third-party notices

The native Vulkan renderer and Horizon integration incorporate work from [StevensND/nfsmw-nx](https://github.com/StevensND/nfsmw-nx/tree/900e8bdcb73467922da3cb66593d619640de115b), which is based on NFSMW Recompiled by madelrandel-blip. The port-level code derived from that project is distributed under GPL-3.0. See [COPYING](COPYING) and [the upstream notices](https://github.com/StevensND/nfsmw-nx/blob/900e8bdcb73467922da3cb66593d619640de115b/THIRD_PARTY_NOTICES.md).

[ReXGlue](https://github.com/rexglue/rexglue-sdk) is by Tom Clay and incorporates code from the Xenia project by Ben Vanik and contributors. The SDK's BSD-3-Clause license is in [third\_party/rexglue-sdk/LICENSE](third_party/rexglue-sdk/LICENSE). The bundled SDK contains changes for ProStreet. The exact upstream commits of its dependencies are in [dependencies.json](dependencies.json).

The SDK builds FFmpeg's VP6 decoder from the pinned LGPL source with the accompanying configuration overlays. The restored FFmpeg and libmspack trees contain their license notices and source. The build links those libraries from source.

The analog trigger support is by Wivi2013, under GPL-3.0 with required author credit. See [its license terms](third_party/rexglue-sdk/ANALOG_TRIGGERS_LICENSE.md). It uses the unmodified client library of [Controller ToolBox](https://github.com/zktvml/Controller-ToolBox-CTB) 0.6.23 by zktvml, under GPL-2.0-or-later. Its source and license are in [third\_party/rexglue-sdk/thirdparty/ctb-client](third_party/rexglue-sdk/thirdparty/ctb-client).

The quick settings menu embeds the fonts Barlow, Teko, Saira Condensed, IBM Plex Mono and Rajdhani, plus Exo 2, Oswald and Play for Russian text, unmodified and under the SIL Open Font License 1.1. The font files and their licenses are in [src/menu\_fonts](src/menu_fonts).

The installer's shader compiler contains XenosRecomp by hedge-dev (MIT, with GPL-3.0 changes) and Microsoft's DirectXShaderCompiler. Its source is in [shader-compiler](../shader-compiler), and the license texts are in [dist/shader-compiler-licenses.txt](../dist/shader-compiler-licenses.txt).

Need for Speed and Need for Speed ProStreet are Electronic Arts trademarks. This fan project is unaffiliated with Electronic Arts, Microsoft, and Nintendo.

