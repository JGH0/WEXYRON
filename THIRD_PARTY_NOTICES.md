# Third-Party Notices

WEXYRON is distributed under the [MIT License](LICENSE). This file lists
the third-party components it bundles or links against. Their licenses apply
to those components only and do not change the MIT license of the project's
own code.

## GLFW 3.4

Location: `.mingw-deps/glfw/`, `glfw3.dll` in Windows builds
License: zlib/libpng

```text
Copyright (c) 2002-2006 Marcus Geelnard

Copyright (c) 2006-2019 Camilla Löwy

This software is provided 'as-is', without any express or implied
warranty. In no event will the authors be held liable for any damages
arising from the use of this software.

Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not
   claim that you wrote the original software. If you use this software
   in a product, an acknowledgment in the product documentation would
   be appreciated but is not required.

2. Altered source versions must be plainly marked as such, and must not
   be misrepresented as being the original software.

3. This notice may not be removed or altered from any source
   distribution.
```

## miniaudio

Location: `third_party/miniaudio/`
License: public domain (Unlicense) or MIT No Attribution (MIT-0), at your option

Copyright 2026 David Reid. The full dual-license text is at the end of
`third_party/miniaudio/miniaudio.h`.

## stb_image v2.30

Location: `include/stb/stb_image.h`
License: public domain or MIT, at your option

```text
Copyright (c) 2017 Sean Barrett

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## glad 0.1.36

Location: `glad.c`, `include/glad/`
License: MIT

Generated OpenGL loader. See <https://github.com/Dav1dde/glad>.

## Khronos khrplatform.h

Location: `include/KHR/khrplatform.h`
License: MIT-style Khronos license

Copyright (c) 2008-2018 The Khronos Group Inc. The full license text is in the
header.

## GLM

License: MIT

Header-only math library used at build time. It is not redistributed as a
binary component. See <https://github.com/g-truc/glm>.

## Mesa 3D (Windows software-renderer fallback)

Location: `mesa-deps/x64/` (`opengl32.dll`, `libgallium_wgl.dll`,
`libdlclose-skip.dll`)
License: MIT

See <https://docs.mesa3d.org/license.html>.

## NVRHI

Location: `third_party/nvrhi/` (git submodule, NVIDIA-RTX/NVRHI)
License: MIT

Copyright (c) 2014-2021, NVIDIA CORPORATION. See `third_party/nvrhi/LICENSE.txt`.

## Vulkan-Headers

Location: `third_party/vulkan-headers/` (git submodule, KhronosGroup/Vulkan-Headers)
License: Apache-2.0 OR MIT

Copyright 2015-2023 The Khronos Group Inc. See `third_party/vulkan-headers/LICENSE.md`.

## AMD FidelityFX / FSR SDK (frame generation, Windows)

Files: `amd_fidelityfx_loader_vk.dll`, `amd_fidelityfx_framegeneration_vk.dll`
(fetched by `tools/fetch_sdks.py` from GPUOpen-LibrariesAndSDKs/FidelityFX-SDK
v2.4.0; not stored in this repository)
License: AMD FidelityFX SDK licence (redistribution in binary form only)

Copyright (C) Advanced Micro Devices, Inc. All rights reserved. The licence
permits installing, reproducing and distributing the software in binary form
only, prohibits reverse engineering, decompilation and disassembly, and
provides the software "AS IS" without warranty of any kind; AMD and its
licensors are not liable for any damages arising from its use. The complete
licence text, including all disclaimers, ships next to the DLLs as
`AMD_FidelityFX_LICENSE.md`.

## NVIDIA Streamline, DLSS Frame Generation and Reflex (Windows)

Files: `sl.interposer.dll`, `sl.common.dll`, `sl.dlss_g.dll`, `sl.reflex.dll`,
`sl.pcl.dll`, `nvngx_dlssg.dll`, `NvLowLatencyVk.dll` and the Streamline
headers (fetched by `tools/fetch_sdks.py` from NVIDIA-RTX/Streamline v2.14.16;
not stored in this repository and not covered by this project's MIT licence)

- Streamline: MIT, Copyright (c) 2022-2023 NVIDIA CORPORATION
  (`NVIDIA_Streamline_LICENSE.txt`).
- DLSS Frame Generation (`nvngx_dlssg.dll`): NVIDIA RTX SDKs licence
  (`NVIDIA_DLSS_LICENSE.txt`). Licensed for systems with NVIDIA GPUs only; the
  game loads it only there.
- Reflex (`NvLowLatencyVk.dll`): NVIDIA SDK licence with the Reflex supplement
  (`NVIDIA_Reflex_LICENSE.txt`).

The NVIDIA licences add conditions for distributing a game that includes these
files (notifying NVIDIA before a commercial release, NVIDIA marks on splash /
about / credits screens with NVIDIA's approval, an "NVIDIA Reflex" reference in
the UI). `tools/package.sh` therefore leaves them out of release zips unless
`WEXYRON_SHIP_NVIDIA=1` is set.

## MinGW-w64 runtime libraries

Location: `libgcc_s_seh-1.dll`, `libstdc++-6.dll`, `libwinpthread-1.dll` in
Windows builds

- `libgcc_s_seh-1.dll` and `libstdc++-6.dll` are distributed under the GNU
  General Public License v3 or later **with the GCC Runtime Library
  Exception**. The exception permits distributing them with an independent
  program without applying the GPL to that program.
- `libwinpthread-1.dll` is distributed under a permissive MIT/BSD-style
  license.

See <https://www.gnu.org/licenses/gcc-exception-3.1.html>.

## Discord RPC (discord-rpc)

Location: `third_party/discord-rpc/`
License: MIT

```text
Copyright 2017 Discord, Inc.

Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## RapidJSON

Location: `third_party/rapidjson/`
License: MIT (with the third-party notices reproduced below)

Header-only JSON library used by discord-rpc.

```text
Tencent is pleased to support the open source community by making RapidJSON available. 
 
Copyright (C) 2015 THL A29 Limited, a Tencent company, and Milo Yip.  All rights reserved.

If you have downloaded a copy of the RapidJSON binary from Tencent, please note that the RapidJSON binary is licensed under the MIT License.
If you have downloaded a copy of the RapidJSON source code from Tencent, please note that RapidJSON source code is licensed under the MIT License, except for the third-party components listed below which are subject to different license terms.  Your integration of RapidJSON into your own projects may require compliance with the MIT License, as well as the other licenses applicable to the third-party components included within RapidJSON. To avoid the problematic JSON license in your own projects, it's sufficient to exclude the bin/jsonchecker/ directory, as it's the only code under the JSON license.
A copy of the MIT License is included in this file.

Other dependencies and licenses:

Open Source Software Licensed Under the BSD License:
--------------------------------------------------------------------

The msinttypes r29 
Copyright (c) 2006-2013 Alexander Chemeris 
All rights reserved.

Redistribution and use in source and binary forms, with or without modification, are permitted provided that the following conditions are met:

* Redistributions of source code must retain the above copyright notice, this list of conditions and the following disclaimer. 
* Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following disclaimer in the documentation and/or other materials provided with the distribution.
* Neither the name of  copyright holder nor the names of its contributors may be used to endorse or promote products derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE REGENTS AND CONTRIBUTORS ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE REGENTS AND CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

Open Source Software Licensed Under the JSON License:
--------------------------------------------------------------------

json.org 
Copyright (c) 2002 JSON.org
All Rights Reserved.

JSON_checker
Copyright (c) 2002 JSON.org
All Rights Reserved.

	
Terms of the JSON License:
---------------------------------------------------

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

The Software shall be used for Good, not Evil.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.


Terms of the MIT License:
--------------------------------------------------------------------

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
```

## Assets

Most textures and audio files in `assets/` are generated by the project's own
scripts (`tools/generate_textures.py` and `tools/generate_sounds.py`) and are
covered by the project's MIT license. The exception is the Undead wave-10 boss
model listed below.

### Ghost Lady v2 (Undead wave-10 boss)

- Asset: **Ghost Lady v2** (`assets/models/undead_ghost_lady.glb`)
- Creator: **Loves_Art** — <https://sketchfab.com/Loves_Art>
- Source: <https://sketchfab.com/3d-models/ghost-lady-v2-a453a33fb311400d9dda4b113d59b7bc>
- License: **Creative Commons Attribution 4.0 International (CC BY 4.0)** —
  <http://creativecommons.org/licenses/by/4.0/>
- Changes: the original cloth/hair skeleton and animation clips were
  preserved and the clothing mesh was split into 23 localized skin parts (each
  using at most 192 bones) for the engine's multi-part skinning path;
  animation tracks were filtered to runtime-used nodes, static tracks and
  unused morph targets / unreferenced data were removed, duplicate animation
  time accessors were shared, the unused Pratfall/GetUp clips were removed, and
  an additional CrawlAttack clip was derived from the Crawl animation for the
  crawling melee attack. Full cloth/hair keyframes are preserved to prevent
  clipping through the body. Textures, materials, likeness and the remaining
  original animation clips were preserved.
### Phil the Stick — Stickbug (Animated) PSX Analog Creature

- Asset: **Stickbug (Animated) - PSX Analog Creature**
  (`assets/models/undead_phil_the_stick.glb`)
- Creator: **RunBun Studios** — <https://sketchfab.com/RunBunStudios>
- Source: <https://sketchfab.com/3d-models/stickbug-animated-psx-analog-creature-cb914b8577e14dfcb78fe25ea9168bdf>
- License: **Creative Commons Attribution 4.0 International (CC BY 4.0)** —
  <http://creativecommons.org/licenses/by/4.0/>
- Changes: clip names normalized, nearest/point texture filtering applied, root
  scale normalized to the project's 1.8 m character bind height, and the skinned
  mesh node detached to an identity scene root for upright runtime rendering.
  Geometry, rig, texture and animation data were preserved.

### Placeable prop packs

The models under `assets/models/props/` are extracted from Sketchfab
collections and licensed under Creative Commons Attribution 4.0 International
(CC BY 4.0) — <http://creativecommons.org/licenses/by/4.0/>:

- **Barn Day1 3December2022challenge** by **buresin.eduard** —
  <https://sketchfab.com/3d-models/barn-day1-3december2022challenge-3e5914d846d84d1995e8d73575fbf615>
- **Various Forest Assets Pack** by **dariiiii** —
  <https://sketchfab.com/3d-models/various-forest-assets-pack-cf138b8eb2d340cda643ed59f824989c>
- **Medieval Wall of Bricks Assets** by **nathan.arditti** —
  <https://sketchfab.com/3d-models/medieval-wall-of-bricks-assets-3ca0a433138c4c4299da7a2b03eecc28>
- **Stylised Rocks Asset Pack** by **Bl4ckGh0st** —
  <https://sketchfab.com/3d-models/stylised-rocks-asset-pack-d17f102674e84593831f80bc4a451d4d>
- **Construction School** by **Stasgunko** —
  <https://sketchfab.com/3d-models/construction-school-eb4b7a91e0ad4106a2fe787ac74b0598>
- **Abandoned Metro Station - Backrooms Subway** by **syedabbas0815** —
  <https://sketchfab.com/3d-models/abandoned-metro-station-backrooms-subway-e2967505d53e4fd8b6c8c4b2dd8a0dc3>
- **Low_poly City v2** by **Riyan Afridi** —
  <https://sketchfab.com/3d-models/low-poly-city-v2-9c06dab22dfa4292b5d6390a5148dda4>
- **F-series light vehicles (V1)** by **EddyNL** —
  <https://sketchfab.com/3d-models/f-series-light-vehicles-v1-acc5ab0ec0a946faba7d9cd364302f4e>
- **SISU GTP 4x4 Armored Vehicle** by **tamminen** —
  <https://sketchfab.com/3d-models/sisu-gtp-4x4-armored-vehicle-ed875358ba4d458d9761ada7821497b7>
- **Centauro 2 (P) tank destroyer** by **Jeyhun1985** —
  <https://sketchfab.com/3d-models/centauro-2-p-tank-destroyer-857b84ed2efa4287a17f7fac0c83722f>
- **Vespa 150 TAP** by **JackofSpades261** —
  <https://sketchfab.com/3d-models/vespa-150-tap-fbff6299bcbc4406b1f24a0e6215824a>

Changes: collections split into individual models, normalised to bottom-centre
metre units, unused texture channels removed, spec-gloss materials converted
to metallic-roughness, and heavy meshes decimated for real-time use.

See also `docs/ATTRIBUTION.md`.

## SpatialKit

Location: `third_party/spatialkit/`

A vendored header snapshot from the author's SpatialKit project, covered by
the MIT license of this project.
