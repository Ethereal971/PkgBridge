# Third-party components

## In this repository

| Component | Author | Licence |
|---|---|---|
| stb_truetype, stb_image (`ps4/third_party`) | Sean Barrett and contributors | MIT or public domain (used under MIT) |
| Inter, cut down to fewer characters (`assets`) | The Inter Project Authors | SIL Open Font License 1.1, in `INTER-LICENSE.txt` |

## Downloaded by the build

| Component | Author | Licence | In the built PS4 app |
|---|---|---|---|
| [OpenOrbis PS4 Toolchain](https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain) | OpenOrbis | GPL-3.0 | Yes |
| [musl for PS4](https://github.com/OpenOrbis/musl) | Rich Felker et al., OpenOrbis | MIT | Yes |
| [libjbc](https://github.com/sleirsgoevy/ps4-libjbc) | sleirsgoevy | None stated | Yes |
| [create-fself](https://github.com/OpenOrbis/create-fself), [create-gp4](https://github.com/OpenOrbis/create-gp4) | OpenOrbis | GPL-3.0 | No, build tools |
| [orbis-lib-gen](https://github.com/OpenOrbis/orbis-lib-gen) | OpenOrbis | None stated | No, build tool |
| [ps4libdoc](https://github.com/idc/ps4libdoc) | idc | None stated | No, build data |
| [LibOrbisPkg](https://github.com/maxton/LibOrbisPkg) | maxton | LGPL-3.0 | No, build tool |

Projects marked "None stated" publish no licence, so their authors keep all rights. Their code is not copied here; the
build fetches it from the authors' own repositories.

## Studied as references, no code copied

- [ps4_remote_pkg_installer](https://github.com/flatz/ps4_remote_pkg_installer) by flatz (no licence stated)
- [ps4-ezremote-client](https://github.com/cy33hc/ps4-ezremote-client) by cy33hc (GPL-2.0)

## MIT licence text

stb: Copyright (c) 2017 Sean Barrett

musl: Copyright (c) 2005-2020 Rich Felker, et al.

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit
persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
