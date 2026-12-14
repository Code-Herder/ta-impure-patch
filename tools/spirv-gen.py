#!/usr/bin/env python3
"""The shader pipeline: the fork's GLSL, translated to SPIR-V.

WHY THIS TOOL EXISTS AT ALL, AND WHY IT DOES NOT SIMPLY COMPILE A DIRECTORY OF
`.vert` / `.frag` FILES. The fork's shaders live as C string literals in the
source of the pass that owns them, next to the comment that explains the maths.
That is the one copy. A second edition of each shader in its own file would be
a copy of the fork's programs that nothing forces to agree with the first, and
the restorer's text is shared with tools/tascene's browser lab besides.

So the GLSL source of truth does not move. The shaders are written in GL 3.3
GLSL; this tool READS them back out of the C sources -- through the C
preprocessor, so a spliced macro like `TAGPU_EDGE_NUDGE` expands exactly as the
compiler expands it -- applies a documented, mechanical GL-330-to-Vulkan
transform, and compiles the result with glslang. Editing a shader means editing
the C string; the Vulkan edition follows on the next `spirv-gen`.

  the C string  --(cc -E)-->  GL 3.3 GLSL  --(transform)-->  Vulkan GLSL
                                                    --(glslang)--> SPIR-V
                                                    --(this)--> uint32_t[] .h

WHERE THE TRANSLATION RUNS: NOT IN THE BUILD -- deliberately, not because CI
could not be taught to install glslang. The build has four entry points (this Makefile, the CI job that
runs it, `build.cmd`, and the MSVC project), and only the first two are ours. A
compiler in the build would break the other two outright and would put a 30 MB
toolchain between a contributor and a DLL, to translate text that changes when a
shader changes -- which is to say, almost never. So the SPIR-V is generated
here, committed as text, and the build only CHECKS it.

WHAT STOPS THE COMMITTED HEADERS FROM ROTTING, which is the only real objection
to committing generated code. Every generated header carries, per shader, THREE
hashes: the SHA-256 of the Vulkan GLSL it was compiled from, the SHA-256 of the
WORDS themselves, and the hash of this tool's own transform. `--check` re-runs
the extraction and the transform -- both of which need the C preprocessor and
nothing else, never glslang -- and compares all three. A shader edited in its C
string without re-running this tool fails the build with the shader named; so
does a word array that has been hand-edited, truncated or badly merged, which
the GLSL hash alone could not see and which `-fsyntax-only` would accept.
`tools/spirv-check.sh` is what the Makefile calls, in the same place and for the
same reason as `thread-split-check.sh`.

What is still NOT asserted, and cannot be without the compiler: that these words
are what glslang would emit TODAY from that GLSL. The compiler is pinned by
version and by hash instead (`tools/glslang-vendor.json`).

THE TRANSFORM, in full. Each item is mechanical and applies to every shader:

  1. `#version 330 core` becomes `#version 450`.
  2. NON-OPAQUE UNIFORMS MOVE INTO A BLOCK. Vulkan GLSL has no default uniform
     block, so every `uniform vec2 uGame;` and friends are collected, in
     declaration order, into one unnamed std140 block. Unnamed, so every
     reference in the body still reads `uGame` and no line of the shader body
     is touched. The block's std140 offsets are computed here and written into
     the header beside the code, because the C side has to fill that buffer and
     the offsets are the contract.
  3. OPAQUE UNIFORMS (samplers) GET A BINDING, in declaration order.
  4. BINDINGS ARE A PROPERTY OF THE SHADER, NOT OF THE PROGRAM. A shader
     compiles once and may be used by several programs -- `QVS` is the vertex
     stage of six of them -- so a per-program allocation would need the same
     source compiled once per program, and two programs could then disagree
     about what binding 3 is. The allocation is therefore fixed by STAGE:

         vertex    set 0, binding  0 = the globals block
                                  1.. = named blocks, in declaration order
                                        (uniform or readonly buffer)
                                  8.. = samplers, in declaration order
         fragment  set 0, binding 32 = the globals block
                                 33.. = named blocks
                                 40.. = samplers

     Sparse, and deliberately so: a binding NUMBER costs nothing (the limits
     are on counts), and the gap means a vertex stage and a fragment stage can
     never collide whatever either one declares.

     A NAMED BLOCK MAY BE A STORAGE BLOCK, `layout(std430) readonly buffer X
     { vec4 a[]; };`, and it passes through exactly as a uniform block does:
     same allocation, its qualifier kept. GLSL 330 has no such block, so a
     source that declares one is Vulkan-only -- which every shader here is,
     since nothing compiles the 330 text. `readonly` is required, not a
     choice: a vertex stage that WRITES a storage buffer needs the
     `vertexPipelineStoresAndAtomics` feature, and no pass enables it.
  5. VARYINGS GET EXPLICIT LOCATIONS, AND THE VERTEX STAGE DECIDES THEM. Each
     vertex `out` takes locations in declaration order; the fragment stage's
     `in` of the same name takes the NUMBER ITS VERTEX STAGE GAVE IT, so a
     fragment stage that declares a subset, or declares them in another order,
     still matches. A fragment `in` with no matching vertex `out` is an error
     here rather than a link failure in a driver. Where one fragment shader is
     used with more than one vertex stage, every mapping is computed and they
     must agree: `tagpu_native`'s fragment shader is paired with three of
     `tagpu_posedraw`'s vertex stages (VS, FXVS, WVS), which is why the three
     declare their outputs identically.
  6. FRAGMENT OUTPUTS take locations in declaration order, unless the source
     already gives one a `layout(location=)`.
  7. `gl_VertexID` / `gl_InstanceID` become `gl_VertexIndex` /
     `gl_InstanceIndex`. `gl_VertexIndex` counts from the draw's `firstVertex`
     as GL's `gl_VertexID` counts from `first`, so the two mean the same value
     in every draw: the effects pass's event draws (tagpu_vk_fx.c) pass a
     nonzero `firstVertex` and read the index as a place in the whole event
     buffer. `firstInstance` is 0 in the one draw whose shader reads
     `gl_InstanceID` (the terrain, tagpu_vk_terr.c), where GL's does not count
     from it and Vulkan's does, so the two names mean the same value there. The line draws (tagpu_vk_mark.c, tagpu_vk_fx.c) pass a
     nonzero `firstInstance`, which only moves the fetch of their per-instance
     attributes; their shaders do not read `gl_InstanceID`, and one that did
     would be offset by it under Vulkan.
  8. Vertex `in` declarations are NOT touched: every vertex stage in the fork
     already carries `layout(location=)` on each attribute. One that does not
     is an error here.

WHAT THE TRANSFORM DOES NOT DO, and these are pipeline-state questions rather
than source ones -- they belong to the pass being ported, not here:

  * THE Y FLIP. GL's clip space has +Y up and Vulkan's has +Y down, so the same
    `gl_Position` draws the frame upside down. The fix is a negative-height
    viewport (core since Vulkan 1.1), NOT a source edit, because the transform
    touches declarations only (see `residual()` below) and a shader body stays
    written in GL's convention.
  * THE DEPTH RANGE. GL maps clip z [-1, 1] to [0, 1]; Vulkan takes [0, 1]
    directly. Every shader here writes a z already in [0, 1] (they all
    `clamp(1.0 - enc/uDepthScale, 0.0, 1.0)`), which GL's convention would
    halve and Vulkan uses whole. Passes that depth-test must account for it;
    `tagpu_fps` does not depth-test at all.
  * `gl_FragCoord`. GL's origin is the lower left and Vulkan's the upper left.
    A flipped viewport puts it back, but a pass that reads it (the GUI sharp
    layer, the restorer) should say so where it sets its viewport up.

THE COMPUTE SHADERS are the one set that is not translated. Two headers hold
them as macros written in Vulkan GLSL, since nothing ever compiled them for GL:
`tagpu_restore_comp.h`, the restorer's, and `tagpu_chain_comp.h`, the mip
chains' reducer (`COMPUTE_HDRS`). The transform below does not apply to them,
glslang preprocesses them itself, and each is its own program (a compute
pipeline has one stage). The restorer's conv shader is compiled once per LAYER SHAPE, and
the shapes are READ OUT OF THE SHIPPED WEIGHT FILES (`restore_shapes`) rather
than written down, so the weights are part of what the headers are generated
from: a model with a shape no variant covers fails the build until it is
regenerated.

THE ONE INVARIANT THAT MAKES THIS SAFE, and it is checked on every run rather
than argued: strip the global-scope `in` / `out` / `uniform` declarations out of
a shader and out of its translation, and the two must be BYTE-IDENTICAL --
every function, every constant, every line of every body. The transform may
touch declarations and the two built-in renames of item 7, and the build fails
if it ever touches anything else. `residual()` below is that check.

USAGE
    tools/spirv-gen.py                 regenerate the headers (needs glslang)
    tools/spirv-gen.py --check         verify the committed headers (no glslang)
    tools/spirv-gen.py --dump DIR      write the transformed GLSL for reading
"""

import argparse
import hashlib
import os
import pathlib
import re
import subprocess
import sys

REPO = pathlib.Path(__file__).resolve().parents[1]
DDRAW = REPO / "tagpu" / "ddraw"
OUTDIR = DDRAW / "inc" / "spirv"
GLSLANG = REPO / "tools" / "glslang" / "bin" / "glslang"

# ---------------------------------------------------------------- the manifest
#
# THE PROGRAMS, as the C code pairs them. This table is the one thing here that
# is not derived: which vertex stage goes with which fragment stage is a fact
# about the pipelines the `tagpu_vk_*.c` files build, and there is no honest way
# to read it out of the source. Each entry is (program name, vertex
# "file::symbol", fragment one). Where a group names a `tagpu_vk_*.c`, that is
# where its pairing is made; the one-pass-each group pairs in its own
# `tagpu_vk_<pass>.c`.
PROGRAMS = [
    # tagpu_gui_surf.c (paired in tagpu_vk_gui.c) -- two vertex stages (QVS and
    # LAY_VS) and eight fragment stages, from ten GLSL strings in that file.
    # `LAY_FS` does not sample TA's frame, so none of the eight puts an engine
    # pixel anywhere -- `TINT_FS` included: what it samples is a copy of OUR OWN
    # twin, made one command earlier, and the table it indexes through is the
    # engine's palette-derived LUT and not a picture.
    ("gui_spr",      "tagpu_gui_surf::QVS",     "tagpu_gui_surf::SPR_FS"),
    ("gui_cpy",      "tagpu_gui_surf::QVS",     "tagpu_gui_surf::CPY_FS"),
    ("gui_tint",     "tagpu_gui_surf::QVS",     "tagpu_gui_surf::TINT_FS"),
    ("gui_lay",      "tagpu_gui_surf::LAY_VS",  "tagpu_gui_surf::LAY_FS"),
    ("gui_sharp",    "tagpu_gui_surf::QVS",     "tagpu_gui_surf::SHARP_FS"),
    ("gui_curs",     "tagpu_gui_surf::QVS",     "tagpu_gui_surf::CURS_FS"),
    ("gui_str",      "tagpu_gui_surf::QVS",     "tagpu_gui_surf::STR_FS"),
    ("gui_mm",       "tagpu_gui_surf::QVS",     "tagpu_gui_surf::MM_FS"),
    # No program here resolves TA's 8-bit frame through the palette onto the
    # screen: that would be an engine pixel by definition.
    # tagpu_native.c (paired in tagpu_vk_world.c: the world target's resolve)
    ("native_d",     "tagpu_native::DVS",       "tagpu_native::DFS"),
    # ...and the same resolve with the engine's Gamma curve applied to it
    ("native_g",     "tagpu_native::DVS",       "tagpu_native::GFS"),
    # ...and the Gamma on a frame with no world target: a full-frame quad whose
    # blend multiplies what the world passes drew by the factor
    ("native_k",     "tagpu_native::DVS",       "tagpu_native::KFS"),
    # src/tagpu_shadow_glsl.h (paired in tagpu_vk_shadow.c) -- the heightfield
    # caster, depth-only, with an empty fragment stage
    ("shadow_hires", "tagpu_shadow::VS_H",      "tagpu_shadow::FS_NONE"),
    # tagpu_terr.c (paired in tagpu_vk_terr.c)
    ("terr",         "tagpu_terr::VS",          "tagpu_terr::FS"),
    # tagpu_posedraw.c (paired in tagpu_vk_unit.c) -- the fragment stage is
    # tagpu_native's, shared deliberately: tools/tascene pairs the same FS with
    # tagpu_native's own VS for the browser lab, so the two unit programs share
    # the half they do not replace.
    ("pose_unit",    "tagpu_posedraw::VS",      "tagpu_native::FS"),
    ("pose_depth",   "tagpu_posedraw::VS",      "tagpu_posedraw::DFS"),
    # ...and the effects models: the runs of the engine's own rasterisers
    # (tagpu_fxmodel.c), drawn by the same fragment stage the units take
    ("pose_fx",      "tagpu_posedraw::FXVS",    "tagpu_native::FS"),
    # ...and the nanoframe wire: line records posed on the CPU, drawn as bands
    ("pose_wire",    "tagpu_posedraw::WVS",     "tagpu_native::FS"),
    # ...and the wire's stencil draws, which write the engine's whole-height
    # key (VARIANTS): the wire's mark and draw, and the model that hides it
    ("pose_wire_h",  "tagpu_posedraw::WVS",     "tagpu_native::WFS"),
    ("pose_hide",    "tagpu_posedraw::VS",      "tagpu_native::WFS"),
    # one pass each
    ("fps",          "tagpu_fps::VS",           "tagpu_fps::FS"),
    # tagpu_huddraw.c (paired in tagpu_vk_hud.c) -- the replay HUD: parts, fills and glyphs
    ("hud",          "tagpu_huddraw::VS",       "tagpu_huddraw::FS"),
    ("mark",         "tagpu_mark::VS",          "tagpu_mark::FS"),
    # the marker lines -- the selection rect, order lines, build squares --
    # as bands whose fragment stage keeps the engine's Bresenham per game pixel
    ("mark_line",    "tagpu_mark::LVS",         "tagpu_mark::LFS"),
    ("scaffold",     "tagpu_scaffold::VS",      "tagpu_scaffold::FS"),
    ("fx",           "tagpu_fx::VS",            "tagpu_fx::FS"),
    # ...and the effects lines (lasers, lightning) the same way
    ("fx_line",      "tagpu_fx::LVS",           "tagpu_fx::LFS"),
    # ...and the nano spray, computed from its emitter events (inc/tagpu_pevt.h)
    ("fx_evt",       "tagpu_fx::NVS",           "tagpu_fx::NFS"),
    # ...and their ordered editions, which read and write the pixel underneath inside the pixel
    # interlock (tagpu_vk_fx.c, *The ALP blend*)
    ("fx_o",         "tagpu_fx::VS",            "tagpu_fx::FSO"),
    ("fx_line_o",    "tagpu_fx::LVS",           "tagpu_fx::LFSO"),
    ("fx_evt_o",     "tagpu_fx::NVS",           "tagpu_fx::NFSO"),
    ("feat",         "tagpu_feat::VS",          "tagpu_feat::FS"),
    # tagpu_range.c (paired in tagpu_vk_range.c) -- the weapon range rings: the
    # union's discs and the rings' bands share one fragment stage; the sensor
    # outlines are paths, with stages of their own
    ("range_disc",   "tagpu_range::DVS",        "tagpu_range::FS"),
    ("range_line",   "tagpu_range::LVS",        "tagpu_range::FS"),
    ("range_sline",  "tagpu_range::SVS",        "tagpu_range::SFS"),
    # tagpu_wikiview.c (paired in tagpu_vk_wikiview.c) -- the tech tree's unit view: one model
    # under a perspective camera, into its own target
    ("wikiview",     "tagpu_wikiview::VS",      "tagpu_wikiview::FS"),
]

# ---------------------------------------------------------- the compute headers
#
# THE COMPUTE SHADERS, read out of HEADERS rather than a .c: each header holds
# its shaders as macros, `<PREFIX><NAME>_CS`, and no C file includes it -- this
# tool is its only reader. They are Vulkan GLSL as written, so they skip the
# GL-330 transform and its residual check entirely; what they share with the
# rest is the hash chain and the emitted header.
#
# A shader is assembled as `#version 450`, the variant's `#define` lines, the
# header's `<PREFIX>COMMON_CS` (the push constants, and whatever else every
# shader of that header declares), and then its own macro. glslang does the
# preprocessing.
#
# One row per header: its name under src/, its macro prefix, and the shaders it
# must hold. The restorer's (tagpu_vk_restore.c) generates one CONV variant per
# layer shape of the shipped models (`restore_shapes`); the mip chains' reducer
# (tagpu_vk_chain.c) has no variants.
COMPUTE_HDRS = [
    ("tagpu_restore_comp", "TAGPU_RESTORE_", {"FILL_CS", "CONV_CS", "OUT_CS", "MIP_CS"}),
    ("tagpu_chain_comp",   "TAGPU_CHAIN_",   {"REDUCE_CS"}),
    ("tagpu_range_comp",   "TAGPU_RANGE_",   {"REACH_CS"}),
]
COMPUTE_NAMES  = {h for h, _, _ in COMPUTE_HDRS}
RESTORE_MODELS = ("tiny", "full")


def restore_shapes():
    """Every conv LAYER SHAPE the shipped models have, as (CIN, COUT, LAST, TH),
    READ OUT OF THE WEIGHT BINARIES.

    IT IS READ AND NOT WRITTEN DOWN, AND THAT IS THE WHOLE POINT: a literal
    here would sit outside the freshness chain, so a retrained model with a
    new layer shape would keep `--check` green and fail on a device, where
    tagpu_vk_restore.c finds no pipeline for it. Reading the files makes the
    weights part of what the header is generated FROM.

    The format is `unditherer/weights.py`: u32 magic, then u32 depth, ch, ntex,
    then `depth` x {offset, jin, kout, kstride} in vec4 texels, where jin and
    kout count 4-channel tiles. CIN = 4 x jin. COUT = 4 x kout, except the LAST
    layer's, whose one tile of output is padded to 8 channels -- one
    invocation's share (tagpu_restore_comp.h CONV).

    TH, the rows one workgroup covers, is the largest of 32, 16 and 8 that
    keeps a workgroup (2 x TH x COUT/8 invocations) within the 128 Vulkan 1.0
    guarantees. All three divide 32, the grid's row granularity. It is in the
    symbol's name, so tagpu_vk_restore.c's table cannot disagree with it and
    still compile."""
    import struct
    shapes = set()
    for model in RESTORE_MODELS:
        path = REPO / "unditherer" / "models" / ("%s.w32.bin" % model)
        if not path.exists():
            die("%s is not there, and the restorer's conv variants are generated "
                "from its layer shapes" % path)
        raw = path.read_bytes()
        try:
            depth, ch, ntex = struct.unpack_from("<III", raw, 4)
            layers = [struct.unpack_from("<IIII", raw, 16 + 16 * l) for l in range(depth)]
        except struct.error:
            die("%s is truncated" % path)
        if not (2 <= depth <= 32):
            die("%s: depth %d is not a weight table" % (path, depth))
        for l, (_, jin, kout, _) in enumerate(layers):
            last = l == depth - 1
            cin, cout = 4 * jin, (8 if last else 4 * kout)
            if last and kout != 1:
                die("%s: the last layer has %d output tiles; the network's output "
                    "is one (RGB and a zero)" % (path, kout))
            if cout % 8 or cout > 64 or cin > 256:
                die("%s: layer %d is %d -> %d channels, which no conv variant can "
                    "take (COUT a multiple of 8, at most 64)" % (path, l, cin, cout))
            th = next(t for t in (32, 16, 8) if 2 * t * (cout // 8) <= 128)
            shapes.add((cin, cout, 1 if last else 0, th))
    return sorted(shapes)


def conv_key(cin, cout, last, th):
    return "CONV_CS_I%d_O%d_T%d%s" % (cin, cout, th, "_LAST" if last else "")


# Every C source a shader is read out of, in the order the headers are emitted.
SOURCES = ["tagpu_gui_surf", "tagpu_native", "tagpu_shadow", "tagpu_terr",
           "tagpu_posedraw", "tagpu_fps", "tagpu_mark", "tagpu_scaffold",
           "tagpu_fx", "tagpu_feat", "tagpu_huddraw", "tagpu_range", "tagpu_wikiview"]

# WHERE A VERTEX ATTRIBUTE'S LOCATION COMES FROM WHEN THE GLSL DOES NOT SAY.
# Our passes all write `layout(location = N) in ...` and need nothing here, so
# this table is empty. It stays because GLSL written for GL may leave the choice
# to the linker, and Vulkan has no linker to ask: whoever builds the pipeline
# chooses, so a shader without location qualifiers needs a row here, keyed by
# shader, giving each attribute's location.
ATTR_LOCATIONS = {}

# Sources that are not `src/<name>.c`. The compute headers are headers because
# their shaders are macros (see extract_compute).
HEADER_SOURCES = {# THE SHADOW SHADERS HAVE NO .c OF THEIR OWN. Their name
                  # stays `tagpu_shadow` in `SOURCES` and `PROGRAMS` on purpose
                  # -- the name is what generates the `inc/spirv/*.spv.h` that
                  # `tagpu_vk_shadow.c` includes.
                  "tagpu_shadow": "src/tagpu_shadow_glsl.h"}

# The compute headers are emitted last, one more source each; their shaders
# are not in PROGRAMS, since a compute pipeline has one stage.
SOURCES.extend(h for h, _, _ in COMPUTE_HDRS)

CC = os.environ.get("CC", "i686-w64-mingw32-gcc")

# ------------------------------------------------------------- the extraction


def preprocess(cfile):
    """The C source, macro-expanded, as the compiler would see it."""
    r = subprocess.run([CC, "-E", "-Iinc",
                        HEADER_SOURCES.get(cfile, "src/%s.c" % cfile)],
                       cwd=DDRAW, capture_output=True, text=True)
    if r.returncode != 0:
        die("%s: the preprocessor refused it\n%s" % (cfile, r.stderr))
    return r.stdout.split("\n")


# ONE SPELLING: `static const char* NAME =` alone on its line, with the
# `"#version` literal opening the next one. Every shader source here is written
# that way. A declaration that is not a shader is ignored -- the caller requires
# the `#version` literal on the next line -- and a shader written in any other
# shape is not skipped in silence: the census in `extract` counts every
# `"#version` literal and refuses a source whose count and extraction differ.
_DECL = re.compile(r'^static\s+const\s+char\s*\*\s*(\w+)\s*=$')
_LIT = re.compile(r'"((?:[^"\\]|\\.)*)"')
_VERSION_LIT = re.compile(r'"#version')


def unescape(s):
    out, i = [], 0
    while i < len(s):
        if s[i] == "\\" and i + 1 < len(s):
            out.append({"n": "\n", "t": "\t", "r": "\r", '"': '"',
                        "\\": "\\"}.get(s[i + 1], s[i + 1]))
            i += 2
        else:
            out.append(s[i])
            i += 1
    return "".join(out)


def extract_compute(hdr, prefix, want):
    """The compute shaders out of the header `src/<hdr>.h`, whose macros are
    `<prefix><NAME>_CS`, one entry per variant, each the whole text glslang
    compiles. `want` is the set of NAME_CS the header must hold, no more.

    READ OUT OF THE HEADER AND NOT OUT OF A PREPROCESSED .c, because these are
    macros that no translation unit expands. `#if LAST` in the restorer's CONV
    is left for glslang: the text is Vulkan GLSL, and nothing here parses its
    interface."""
    macro = re.compile(r'^#define\s+%s(\w+_CS)\b' % re.escape(prefix))
    path = DDRAW / "src" / ("%s.h" % hdr)
    if not path.exists():
        die("%s is not there" % path)
    lines = path.read_text().split("\n")
    bodies, i = {}, 0
    while i < len(lines):
        m = macro.match(lines[i])
        if not m:
            i += 1
            continue
        short, lits = m.group(1), []
        while i < len(lines):
            lits.extend(_LIT.findall(lines[i]))
            if not lines[i].rstrip().endswith("\\"):
                break
            i += 1
        bodies[short] = "".join(unescape(x) for x in lits)
        i += 1
    common = bodies.pop("COMMON_CS", None)
    if common is None:
        die("%s has no %sCOMMON_CS" % (path, prefix))
    if set(bodies) != want:
        die("%s: expected the shaders %s and found %s"
            % (path, sorted(want), sorted(bodies)))
    out = {}
    for short, body in bodies.items():
        if hdr == "tagpu_restore_comp" and short == "CONV_CS":
            for cin, cout, last, th in restore_shapes():
                pre = ("#version 450\n#define CIN %d\n#define COUT %d\n#define LAST %d\n"
                       "#define TH %d\n" % (cin, cout, last, th))
                out[conv_key(cin, cout, last, th)] = pre + common + body
        else:
            out[short] = "#version 450\n" + common + body
    return out


def extract(cfile):
    """Every `static const char* X = "#version ..."` in one C source.

    Line markers (`# 42 "src/foo.c"`) are skipped: the preprocessor emits them
    between the literals and their quoted FILE NAME would otherwise be spliced
    into the middle of a shader, which is exactly the kind of fault that would
    compile and then draw something wrong."""
    lines = preprocess(cfile)
    found, i = {}, 0
    while i < len(lines):
        m = _DECL.match(lines[i].strip())
        if m and i + 1 < len(lines) and "#version" in lines[i + 1]:
            name, lits = m.group(1), []
            i += 1
            while i < len(lines):
                if not lines[i].startswith("#"):
                    lits.extend(_LIT.findall(lines[i]))
                if lines[i].rstrip().endswith(";"):
                    break
                i += 1
            found[name] = "".join(unescape(x) for x in lits)
        i += 1

    # THE CENSUS, AND IT IS WHY THE ONE SHAPE ABOVE IS ENOUGH.
    # Every `"#version` in the preprocessed text is the start of a shader's first
    # literal (the preprocessor has already removed the comments, and none of
    # these files ASSEMBLES a version line at run time -- they all carry it in
    # the literal). So the count must equal the number
    # of shaders extracted, and a shader written in a shape this tool cannot read
    # is an ERROR rather than a silent omission.
    seen = sum(len(_VERSION_LIT.findall(l)) for l in lines if not l.startswith("#"))
    if seen != len(found):
        die("%s.c: the preprocessed source holds %d shader literals and %d were "
            "extracted (%s). A shader written in a shape extract() does not read "
            "would otherwise be skipped in silence -- and would escape the "
            "'a shader no program uses' guard as well."
            % (cfile, seen, len(found), ", ".join(sorted(found)) or "none"))
    return found


# -------------------------------------------------------------- the transform

OPAQUE = re.compile(r'^(sampler|isampler|usampler|image|iimage|uimage|texture|'
                    r'itexture|utexture|subpassInput)')
MEMORY = re.compile(r'\b(coherent|volatile|restrict|readonly|writeonly)\b')

# One declaration: qualifiers, storage qualifier, the qualifiers after it (a
# precision, or an opaque uniform's memory qualifiers: `uniform coherent
# image2D`), type, name, optional array.
#
# THE QUALIFIERS AFTER THE STORAGE ONE ARE CAPTURED SEPARATELY BECAUSE THEY SIT
# ON THE OTHER SIDE OF IT. GLSL takes it either way round: `flat out vec2`
# puts the qualifier first, `uniform highp sampler2DArray x` puts the precision
# after the storage qualifier. Folding the second into `quals` would put it back
# in the FIRST position, which is legal but is not what the shader said, and the
# rewriter below re-emits each group where it was read. Unmatched, the
# declaration would pass through untouched and reach glslang with no binding.
_VAR = re.compile(r'^\s*((?:(?:flat|smooth|noperspective|centroid|highp|mediump|lowp)\s+)*)'
                  r'(in|out|uniform)\s+'
                  r'((?:(?:highp|mediump|lowp|coherent|volatile|restrict|readonly|writeonly)\s+)*)'
                  r'([A-Za-z_]\w*)\s+'
                  r'([A-Za-z_]\w*)\s*'
                  r'((?:\[[^\]]*\])?)\s*$')

_LAYOUT_LOC = re.compile(r'layout\s*\(\s*location\s*=\s*(\d+)\s*\)')
# group 1 the layout, 2 the storage qualifier (`uniform` or `readonly buffer`),
# 3 the block's name
_BLOCK_QUAL = r'(uniform|readonly\s+buffer)'
_BLOCK_OPEN = re.compile(r'^\s*layout\s*\(\s*(std140|std430)\s*\)\s*' + _BLOCK_QUAL +
                         r'\s+(\w+)\s*\{\s*$')


def block_qual(q):
    """The qualifier as the transform writes it -- single-spaced whatever the
    source had, so `residual()` compares like with like."""
    return " ".join(q.split())

# The same block written on ONE line, `{ members } ;` and all. Split rather than
# parsed in place: every reader below already handles the multi-line spelling, and
# one normalisation is a smaller thing to get right than a second code path in the
# parser, the transform and the emitter. `layout(std140) uniform W { mat4 w[4]; };`
# is one; unsplit, the block would never be seen and would never get its
# set/binding.
_BLOCK_1LINE = re.compile(
    r'^(\s*layout\s*\(\s*(?:std140|std430)\s*\)\s*(?:uniform|readonly\s+buffer)\s+\w+\s*\{)'
    r'(.+?)'
    r'(\}\s*;)\s*$')

# The same thing with an INSTANCE name -- `... { mat4 w[N]; } wb;`. No shader here
# writes one, and the point of matching it is to REFUSE it: without this it slips
# past `_BLOCK_1LINE`, past `_BLOCK_OPEN`, and out to glslang with no set/binding.
_BLOCK_1LINE_INST = re.compile(
    r'^\s*layout\s*\(\s*(?:std140|std430)\s*\)\s*(?:uniform|readonly\s+buffer)\s+\w+\s*\{.+?\}\s*\w+\s*;\s*$')


def normalise_blocks(src):
    """A one-line named uniform block, spread over three lines.

    THE SHADER TEXT IS NOT EDITED ON DISK: a shader is written the way its
    author wrote it, and reflowing it to suit a generator is not this tool's
    call. The normalisation happens on the way IN, before the source is parsed
    or translated, so `residual()` still compares like with like."""
    out = []
    for ln in src.split("\n"):
        if _BLOCK_1LINE_INST.match(ln):
            die("a one-line uniform block with an instance name is not handled: "
                "%s" % ln.strip())
        m = _BLOCK_1LINE.match(ln)
        if not m:
            out.append(ln)
            continue
        out.append(m.group(1))
        for st in m.group(2).split(";"):
            if st.strip():
                out.append("  %s;" % st.strip())
        out.append(m.group(3))
    return "\n".join(out)

# std140: (size, alignment) for every type the fork's shaders use.
_STD140 = {
    "float": (4, 4), "int": (4, 4), "uint": (4, 4), "bool": (4, 4),
    "vec2": (8, 8), "ivec2": (8, 8), "uvec2": (8, 8),
    "vec3": (12, 16), "ivec3": (12, 16), "uvec3": (12, 16),
    "vec4": (16, 16), "ivec4": (16, 16), "uvec4": (16, 16),
    "mat2": (32, 16), "mat3": (48, 16), "mat4": (64, 16),
}

# how many interface LOCATIONS one variable of this type consumes
_LOCS = {"mat2": 2, "mat3": 3, "mat4": 4}


def locs_of(ty, arr):
    n = _LOCS.get(ty, 1)
    return n * arr if arr else n


def std140_place(offset, ty, arr):
    """(offset of this member, offset after it). Arrays and matrices take a
    16-byte stride per element, which is the rule that bites a `float u[4]`."""
    if ty not in _STD140:
        die("std140: no rule for type '%s'" % ty)
    size, align = _STD140[ty]
    if arr:
        align = max(align, 16)
        size = align_up(size, 16) * arr
    offset = align_up(offset, align)
    return offset, offset + size


def align_up(v, a):
    return (v + a - 1) // a * a


def split_statements(line):
    """A global-scope line into its `;`-separated statements, `;` kept."""
    out, cur = [], ""
    for ch in line:
        cur += ch
        if ch == ";":
            out.append(cur)
            cur = ""
    if cur.strip():
        out.append(cur)
    return out


class Shader(object):
    def __init__(self, key, stage, src):
        self.key = key            # "tagpu_fps::VS"
        self.stage = stage        # "vert" | "frag" | "comp"
        self.src = src
        self.globals = []         # (type, name, arrsize) in declaration order
        self.samplers = []        # (type, name)
        self.blocks = []          # named block names, in declaration order
        self.block_qual = {}      # name -> "uniform" | "readonly buffer"
        self.outs = {}            # name -> (type, arr) for a vertex stage
        self.out_order = []
        self.ins = []             # (name, type, arr) for a fragment stage
        self.vk = None            # the transformed source
        self.offsets = []         # (name, type, arr, offset) in the block
        self.block_size = 0


def parse(sh):
    """Collect what the transform needs, at global scope only."""
    depth = 0
    for raw in sh.src.split("\n"):
        line = raw
        if depth == 0 and not line.lstrip().startswith("#"):
            for st in split_statements(line):
                body = st.rstrip().rstrip(";")
                if _BLOCK_OPEN.match(body + "\n") or _BLOCK_OPEN.match(st):
                    continue
                m = _VAR.match(strip_layout(body))
                if not m:
                    continue
                quals, kind, _prec, ty, name, arr = m.groups()
                if MEMORY.search(_prec) and not (kind == "uniform" and OPAQUE.match(ty)):
                    die("%s: `%s`: a memory qualifier on anything but an opaque uniform; "
                        "the transform would drop it" % (sh.key, body.strip()))
                n = arr_size(arr)
                if kind == "uniform":
                    if OPAQUE.match(ty):
                        sh.samplers.append((ty, name))
                    else:
                        sh.globals.append((ty, name, n))
                elif kind == "out" and sh.stage == "vert":
                    sh.outs[name] = (ty, n, norm_quals(quals))
                    sh.out_order.append(name)
                elif kind == "in" and sh.stage == "frag":
                    sh.ins.append((name, ty, n, norm_quals(quals)))
        m = _BLOCK_OPEN.match(raw)
        if m:
            sh.blocks.append(m.group(3))
            sh.block_qual[m.group(3)] = block_qual(m.group(2))
        depth += raw.count("{") - raw.count("}")


def norm_quals(q):
    """The interpolation qualifier, order- and whitespace-independent. It has to
    MATCH between the two stages: `flat out vec2` against a plain `in vec2` is a
    link failure in a driver, and the generator can say so instead."""
    return " ".join(sorted(q.split()))


def strip_layout(s):
    return re.sub(r'^\s*layout\s*\([^)]*\)\s*', "", s)


def arr_size(arr):
    if not arr:
        return 0
    inner = arr.strip()[1:-1].strip()
    if not inner:
        die("an unsized array is not supported here: %s" % arr)
    try:
        return int(eval(inner, {"__builtins__": {}}, {}))    # constants only
    except Exception:
        die("array size '%s' is not a constant expression" % inner)


_VKBLOCK = re.compile(r'^layout\(set = 0, binding = \d+, (std140|std430)\) ' + _BLOCK_QUAL +
                      r' (\w+) \{$')
_GLOBALS_OPEN = "uniform _Globals {"


def residual(text):
    """Everything in a shader that is NOT a global-scope in/out/uniform
    declaration and not the inserted globals block.

    THIS IS WHAT MAKES "THE TRANSFORM CANNOT CHANGE WHAT A SHADER COMPUTES" A
    FACT RATHER THAN A CLAIM. The transform is allowed to touch exactly those
    declarations and nothing else, so a shader and its translation must have
    byte-identical residuals -- every statement, every constant, every line of
    every function body, unchanged. `build_all` asserts it for every one of them
    on every run, including `--check`, so a future edit to the transform that
    started rewriting a body would fail the build rather than draw something
    subtly wrong.

    The one exception is item 7 of the transform (gl_VertexID/gl_InstanceID),
    which is applied to both sides before comparing -- it IS a body edit, it is
    the only one, and naming it here is the point."""
    out, depth, skip = [], 0, False
    for raw in text.split("\n"):
        if raw.startswith("#version"):
            continue
        if _GLOBALS_OPEN in raw:
            skip = True
            continue
        if skip:
            if raw.strip() == "};":
                skip = False
            continue
        m = _BLOCK_OPEN.match(raw) or _VKBLOCK.match(raw)
        if m:
            out.append("%s %s {" % (block_qual(m.group(2)), m.group(3)))
            depth += 1
            continue
        if depth == 0 and not raw.lstrip().startswith("#"):
            keep = []
            for st in split_statements(raw):
                m = _VAR.match(strip_layout(st.rstrip().rstrip(";")))
                if m:
                    continue
                keep.append(st)
            joined = " ".join(x.strip() for x in keep if x.strip())
            depth += raw.count("{") - raw.count("}")
            if joined:
                out.append(joined)
            continue
        depth += raw.count("{") - raw.count("}")
        out.append(raw)
    return "\n".join(out)


def builtins_renamed(text):
    text = re.sub(r'\bgl_VertexID\b', "gl_VertexIndex", text)
    return re.sub(r'\bgl_InstanceID\b', "gl_InstanceIndex", text)


VERT_BASE, FRAG_BASE = 0, 32


def transform(sh, varying_loc):
    """The GL-330 source into Vulkan GLSL. `varying_loc` maps a varying's name
    to the location its vertex stage gave it."""
    base = VERT_BASE if sh.stage == "vert" else FRAG_BASE
    smp_base = base + 8
    # THE GAPS IN THE ALLOCATION ARE BOUNDS, SO THEY ARE CHECKED. Named blocks
    # run from base+1 and samplers from base+8, and a stage with seven named
    # blocks is the last one that cannot collide; the stages run 32 apart, so a
    # stage with twenty-four samplers is the last one that stays in its half.
    # Neither is close today (one named block, four samplers at most) and
    # neither would announce itself: two descriptors at one binding is a
    # validation error nobody here is running a layer to see.
    if len(sh.blocks) > 7:
        die("%s: %d named uniform blocks would run into this stage's sampler "
            "bindings at %d -- the allocation in this file's header needs "
            "widening" % (sh.key, len(sh.blocks), smp_base))
    if len(sh.samplers) > 24:
        die("%s: %d samplers would run past this stage's half of the binding "
            "space" % (sh.key, len(sh.samplers)))
    blk = {n: base + 1 + i for i, n in enumerate(sh.blocks)}
    smp = {n: smp_base + i for i, (_, n) in enumerate(sh.samplers)}

    # the globals block, and its std140 offsets -- the C side's contract
    off = 0
    for ty, name, arr in sh.globals:
        at, off = std140_place(off, ty, arr)
        sh.offsets.append((name, ty, arr, at))
    sh.block_size = align_up(off, 16)

    out, depth, frag_loc, emitted = [], 0, 0, False
    for raw in sh.src.split("\n"):
        line = raw

        if line.strip().startswith("#version"):
            out.append("#version 450")
            continue

        # the globals block goes in as soon as the version line is behind us,
        # before anything can refer to a uniform
        if not emitted and depth == 0 and not line.lstrip().startswith("#") \
                and line.strip():
            if sh.globals:
                out.append("layout(set = 0, binding = %d, std140) uniform _Globals {" % base)
                for name, ty, arr, at in sh.offsets:
                    out.append("  %s %s%s;  // offset %d" %
                               (ty, name, "[%d]" % arr if arr else "", at))
                out.append("};")
            emitted = True

        m = _BLOCK_OPEN.match(line)
        if m:
            out.append("layout(set = 0, binding = %d, %s) %s %s {"
                       % (blk[m.group(3)], m.group(1), block_qual(m.group(2)),
                          m.group(3)))
            depth += 1
            continue

        if depth == 0 and not line.lstrip().startswith("#"):
            pieces, changed = [], False
            for st in split_statements(line):
                body = st.rstrip()
                semi = body.endswith(";")
                body = body.rstrip(";")
                m = _VAR.match(strip_layout(body))
                if not m:
                    pieces.append(st)
                    continue
                quals, kind, prec, ty, name, arr = m.groups()
                n = arr_size(arr)
                # THE QUALIFIER ORDER IS NOT FREE: an interpolation qualifier
                # comes before the storage one (`flat out vec2`) and a precision
                # qualifier after it (`uniform highp sampler2DArray`), so the
                # pieces are kept apart rather than pasted back together as they
                # were read, and each goes back where it came from.
                tail = "%s%s %s%s%s" % (prec, ty, name, arr, ";" if semi else "")
                if kind == "uniform" and OPAQUE.match(ty):
                    pieces.append("layout(set = 0, binding = %d) uniform %s%s"
                                  % (smp[name], quals, tail))
                    changed = True
                elif kind == "uniform":
                    changed = True            # it moved into the block above
                elif kind == "out" and sh.stage == "vert":
                    pieces.append("layout(location = %d) %sout %s"
                                  % (varying_loc[name], quals, tail))
                    changed = True
                elif kind == "in" and sh.stage == "frag":
                    if name not in varying_loc:
                        die("%s: fragment input '%s' has no matching vertex output"
                            % (sh.key, name))
                    pieces.append("layout(location = %d) %sin %s"
                                  % (varying_loc[name], quals, tail))
                    changed = True
                elif kind == "out" and sh.stage == "frag":
                    have = _LAYOUT_LOC.search(st)
                    loc = int(have.group(1)) if have else frag_loc
                    frag_loc = loc + locs_of(ty, n)
                    pieces.append("layout(location = %d) %sout %s"
                                  % (loc, quals, tail))
                    changed = True
                elif kind == "in" and sh.stage == "vert":
                    if not _LAYOUT_LOC.search(st):
                        loc = ATTR_LOCATIONS.get(sh.key, {}).get(name)
                        if loc is None:
                            die("%s: vertex attribute '%s' has no layout(location=)"
                                " and ATTR_LOCATIONS does not give it one"
                                % (sh.key, name))
                        pieces.append("layout(location = %d) %s" % (loc, st))
                        changed = True
                    else:
                        pieces.append(st)
                else:
                    pieces.append(st)
            if changed:
                joined = " ".join(p.strip() for p in pieces if p.strip())
                # THE DEPTH IS UPDATED ON THIS PATH TOO, though it is a
                # `continue`: skipping the count would let a line carrying both
                # a declaration and a brace leave every later line looking like
                # global scope. No shader does that today; the failure would be
                # silent and would rewrite something inside a function body.
                depth += line.count("{") - line.count("}")
                if joined.strip():
                    out.append(joined)
                continue

        depth += line.count("{") - line.count("}")
        out.append(line)

    text = "\n".join(out)
    text = re.sub(r'\bgl_VertexID\b', "gl_VertexIndex", text)
    text = re.sub(r'\bgl_InstanceID\b', "gl_InstanceIndex", text)
    sh.vk = text
    return text


# ------------------------------------------------------------------- the build


def die(msg):
    sys.stderr.write("spirv-gen: %s\n" % msg)
    sys.exit(2)


def tool_hash():
    """This file's own hash, so a change to the TRANSFORM invalidates every
    committed header and not only the shaders whose text moved."""
    return hashlib.sha256(pathlib.Path(__file__).read_bytes()).hexdigest()[:16]


# The rule -- a shader with no program fails the gate -- exists so a shader and
# its consumer cannot drift apart while one of them is unwritten. A shader read
# here that is deliberately never a program goes in this set, and the reason
# goes beside it.
# SHADERS DERIVED FROM ANOTHER BY ONE DEFINE, inserted after its version line:
# one text in the C source, so tools/tascene's copy of it is the same string,
# and a second SPIR-V where a pass needs what the define turns on.
# tagpu_native::WFS writes gl_FragDepth, which a body must not pay for: a
# fragment stage that writes its depth loses the early depth test.
VARIANTS = {"tagpu_native::WFS": ("tagpu_native::FS", "TAGPU_HEIGHT_DEPTH")}

NOT_PROGRAMS = frozenset({
    # the unposed unit vertex stage: no pass draws it, and it stays in the
    # source because tools/tascene extracts it (with tagpu_native::FS) as the
    # browser lab's unit program.
    "tagpu_native::VS",
})


def build_all():
    """Every shader, parsed, paired and transformed. Returns an ordered list of
    Shader with `.vk` filled in."""
    texts = {}
    for cfile in SOURCES:
        if cfile in COMPUTE_NAMES:
            continue
        for name, src in extract(cfile).items():
            texts["%s::%s" % (cfile, name)] = normalise_blocks(src)
    for key, (base, define) in VARIANTS.items():
        head = "#version 330 core\n"
        if not texts.get(base, "").startswith(head):
            die("the variant %s needs %s, which does not open with %r" % (key, base, head))
        texts[key] = head + "#define %s 1\n" % define + texts[base][len(head):]

    stage = {}
    for _, vs, fs in PROGRAMS:
        for key, st in ((vs, "vert"), (fs, "frag")):
            if key not in texts:
                die("the manifest names %s and the source does not have it" % key)
            if stage.get(key, st) != st:
                die("%s is used as both a vertex and a fragment stage" % key)
            stage[key] = st
    for key in texts:
        if key not in stage and key not in NOT_PROGRAMS:
            die("%s is a shader no program in the manifest uses -- add it, or "
                "say here why it is not a program" % key)

    shaders = {}
    for key, st in stage.items():
        sh = Shader(key, st, texts[key])
        parse(sh)
        shaders[key] = sh

    # locations, decided by each vertex stage and inherited by its fragments
    vloc = {}
    for key, sh in shaders.items():
        if sh.stage != "vert":
            continue
        at, m = 0, {}
        for name in sh.out_order:
            ty, arr, _ = sh.outs[name]
            m[name] = at
            at += locs_of(ty, arr)
        vloc[key] = m

    floc = {}
    for prog, vs, fs in PROGRAMS:
        m = vloc[vs]
        if fs in floc and floc[fs] != m:
            die("%s takes its varyings from two vertex stages that disagree "
                "(%s); one of them has to change" % (fs, vs))
        floc[fs] = m
        # THE STAGES ARE MATCHED BY NAME, SO THE REST OF THE DECLARATION IS
        # CHECKED. A fragment input whose type, array size or interpolation
        # qualifier differs from the vertex output of the same name links
        # against nothing -- and under Vulkan that is a pipeline-creation
        # failure at run time, on a device, rather than an error here.
        for name, ty, arr, q in shaders[fs].ins:
            if name not in shaders[vs].outs:
                die("%s (program %s): fragment input '%s' has no matching "
                    "output in %s" % (fs, prog, name, vs))
            vty, varr, vq = shaders[vs].outs[name]
            if (vty, varr, vq) != (ty, arr, q):
                die("%s (program %s): '%s' is `%s%s%s` in %s and `%s%s%s` here "
                    % (fs, prog, name, vq + " " if vq else "", vty,
                       "[%d]" % varr if varr else "", vs,
                       q + " " if q else "", ty, "[%d]" % arr if arr else ""))

    for key, sh in shaders.items():
        transform(sh, vloc[key] if sh.stage == "vert" else floc[key])
        a, b = residual(builtins_renamed(sh.src)), residual(sh.vk)
        if a != b:
            import difflib
            sys.stderr.write("\n".join(difflib.unified_diff(
                a.split("\n"), b.split("\n"), "gl", "vulkan", lineterm="")) + "\n")
            die("%s: the transform changed something that is not a declaration "
                "-- see the diff above" % key)

    # THE COMPUTE SHADERS, untranslated: each is compiled as written, so its
    # Vulkan text IS its source and the residual check has nothing to compare.
    for hdr, prefix, want in COMPUTE_HDRS:
        for name, src in extract_compute(hdr, prefix, want).items():
            key = "%s::%s" % (hdr, name)
            sh = Shader(key, "comp", src)
            sh.vk = src
            shaders[key] = sh

    return [shaders[k] for k in sorted(shaders)]


def compile_spv(sh):
    if not GLSLANG.exists():
        die("glslang is not here (%s).\nRun tools/glslang-fetch.sh first -- it "
            "is a dev-loop tool, gitignored like tools/ghidra/, and no build "
            "needs it." % GLSLANG)
    import tempfile
    with tempfile.TemporaryDirectory() as d:
        src = pathlib.Path(d) / ("s." + sh.stage)
        spv = pathlib.Path(d) / "s.spv"
        src.write_text(sh.vk)
        r = subprocess.run([str(GLSLANG), "-V", "--target-env", "vulkan1.0",
                            "-o", str(spv), str(src)],
                           capture_output=True, text=True)
        if r.returncode != 0:
            sys.stderr.write("---- %s (%s) ----\n%s\n" % (sh.key, sh.stage, sh.vk))
            die("%s: glslang refused it\n%s%s" % (sh.key, r.stdout, r.stderr))
        data = spv.read_bytes()
    if len(data) % 4:
        die("%s: SPIR-V is not a whole number of words" % sh.key)
    import struct
    return list(struct.unpack("<%dI" % (len(data) // 4), data))


def nprog(shaders):
    """The pipelines these shaders make: the paired graphics programs, and one
    per compute shader."""
    return len(PROGRAMS) + sum(1 for s in shaders if s.stage == "comp")


def sym(key):
    return key.replace("::", "_")


def sym_key(name):
    """`tagpu_fps_VS` back to `tagpu_fps::VS` -- the inverse of `sym`. The C
    file names are fixed in SOURCES, and the LONGEST one the symbol starts with
    is its file: `tagpu_range` is a prefix of `tagpu_range_comp`, so
    `tagpu_range_comp_REACH_CS` would otherwise split after `tagpu_range`."""
    for cfile in sorted(SOURCES, key=len, reverse=True):
        if name.startswith(cfile + "_"):
            return "%s::%s" % (cfile, name[len(cfile) + 1:])
    return name


def emit(cfile, shaders, words):
    """One header per C source, so a shader edit moves one file and its diff is
    readable."""
    guard = "TAGPU_SPIRV_%s_H" % cfile.upper()
    L = ["/* GENERATED by tools/spirv-gen.py -- do not edit.",
         " *",
         " * The Vulkan (SPIR-V) edition of %s's shaders. The source of"
         % (HEADER_SOURCES.get(cfile,
                               "%s%s" % (cfile, ".h" if cfile in COMPUTE_NAMES else ".c"))),
         " * truth is the GLSL string in that file; this is its translation, and",
         " * `make` fails if the two have drifted (tools/spirv-check.sh).",
         " *",
         " * transform " + tool_hash(),
         " */",
         "#ifndef %s" % guard,
         "#define %s" % guard,
         "",
         "#include <stdint.h>",
         ""]
    for sh in shaders:
        w = words[sh.key]
        L.append("/* %s -- %s stage, %d words" % (sh.key, sh.stage, len(w)))
        if sh.globals:
            L.append(" *")
            L.append(" * set 0 binding %d, std140, %d bytes:"
                     % (VERT_BASE if sh.stage == "vert" else FRAG_BASE,
                        sh.block_size))
            for name, ty, arr, at in sh.offsets:
                L.append(" *   %4d  %-6s %s%s" % (at, ty, name,
                                                  "[%d]" % arr if arr else ""))
        # NAMED BLOCKS ARE REPORTED TOO. The header is the CONTRACT for the C
        # side (that is what the offsets above are for), and without this line a
        # named block's binding is written down nowhere: the allocation rule is
        # in this file's own header comment, so the only way to learn it would be
        # to read the generator or to decode the module by hand.
        # The block's SIZE is not reported: a storage block's last member is
        # usually unsized, and the C side sizes its own buffer.
        for i, bn in enumerate(sh.blocks):
            L.append(" * set 0 binding %d: %s block %s"
                     % ((VERT_BASE if sh.stage == "vert" else FRAG_BASE) + 1 + i,
                        "storage (readonly)" if sh.block_qual.get(bn) == "readonly buffer"
                        else "uniform", bn))
        for i, (ty, name) in enumerate(sh.samplers):
            L.append(" * set 0 binding %d: %s %s"
                     % ((VERT_BASE if sh.stage == "vert" else FRAG_BASE) + 8 + i,
                        ty, name))
        L.append(" * glsl %s" % glsl_hash(sh))
        L.append(" * words %s" % words_hash(w))
        L.append(" */")
        L.append("static const uint32_t tagpu_spv_%s[] = {" % sym(sh.key))
        for i in range(0, len(w), 6):
            L.append("    " + " ".join("0x%08Xu," % x for x in w[i:i + 6]))
        L.append("};")
        L.append("")
    L.append("#endif")
    (OUTDIR / ("%s.spv.h" % cfile)).write_text("\n".join(L) + "\n")


def glsl_hash(sh):
    return hashlib.sha256(sh.vk.encode()).hexdigest()[:32]


def words_hash(w):
    """The SPIR-V itself. The GLSL hash says the INPUT has not moved; this says
    the OUTPUT in the file is the output that was generated from it -- which is
    the half a hand edit, a truncation or a bad merge lands in, and the half
    `-fsyntax-only` happily accepts."""
    import struct
    return hashlib.sha256(struct.pack("<%dI" % len(w), *w)).hexdigest()[:32]


_HASHLINE = re.compile(r'^ \* glsl ([0-9a-f]{32})$')
_WORDLINE = re.compile(r'^ \* words ([0-9a-f]{32})$')
_TOOLLINE = re.compile(r'^ \* transform ([0-9a-f]{16})$')
_ARRAY = re.compile(r'^static const uint32_t tagpu_spv_(\w+)\[\] = \{$')
_WORD = re.compile(r'0x([0-9A-F]{8})u')


def committed_hashes():
    """What the committed headers say, and what they actually CONTAIN. Read with
    a regex rather than by compiling anything, because `--check` must run in a
    build that has no glslang -- which is every build. Returns
    (glsl hash by key, words hash CLAIMED by key, words hash MEASURED by key,
    transform hash by file)."""
    claim, said, got, tool = {}, {}, {}, {}
    for cfile in SOURCES:
        p = OUTDIR / ("%s.spv.h" % cfile)
        if not p.exists():
            return None, None, None, None
        key, arr, words = None, None, []
        for line in p.read_text().split("\n"):
            m = _TOOLLINE.match(line)
            if m:
                tool[cfile] = m.group(1)
                continue
            # THE SHADER'S OWN COMMENT LINE, `/* <file>::<NAME> -- <stage>...`.
            # Matched by its shape, not by a `tagpu_` prefix: a prefix test is
            # blind to any source not named that way -- every hash in its header
            # would be attributed to no key, and the shader reported as "has no
            # `words` hash -- regenerate" however freshly it had been generated.
            if line.startswith("/* ") and "::" in line and " -- " in line:
                key = line[3:].split(" --")[0]
                continue
            m = _HASHLINE.match(line)
            if m and key:
                claim[key] = m.group(1)
                continue
            m = _WORDLINE.match(line)
            if m and key:
                said[key] = m.group(1)
                continue
            m = _ARRAY.match(line)
            if m:
                # KEYED BY THE ARRAY'S OWN SYMBOL, cross-checked against the
                # comment above it. Keying purely off the comment would let a
                # header whose comment and array had drifted apart -- a bad
                # merge is exactly how that happens -- hash one shader's words
                # under another shader's name and pass.
                arr, words = sym_key(m.group(1)), []
                if key is not None and key != arr:
                    die("%s.spv.h: the comment names %s and the array under it "
                        "is %s" % (cfile, key, arr))
                key = arr
                continue
            if arr is not None:
                if line.startswith("};"):
                    got[arr] = words_hash(words)
                    arr, key = None, None
                else:
                    words.extend(int(x, 16) for x in _WORD.findall(line))
    return claim, said, got, tool


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--dump")
    a = ap.parse_args()

    shaders = build_all()

    if a.dump:
        d = pathlib.Path(a.dump)
        d.mkdir(parents=True, exist_ok=True)
        for sh in shaders:
            (d / ("%s.%s" % (sym(sh.key), sh.stage))).write_text(sh.vk)
        print("dumped %d shaders to %s" % (len(shaders), d))
        return 0

    if a.check:
        have, said, got, tool = committed_hashes()
        if have is None:
            die("tagpu/ddraw/inc/spirv/ is not generated -- run tools/spirv-gen.py")
        bad = []
        for cfile, t in tool.items():
            if t != tool_hash():
                bad.append("%s.spv.h was generated by a different spirv-gen.py "
                           "(%s, now %s)" % (cfile, t, tool_hash()))
        for sh in shaders:
            if have.get(sh.key) != glsl_hash(sh):
                bad.append("%s has changed since its SPIR-V was generated" % sh.key)
            if sh.key not in said:
                bad.append("%s has no `words` hash -- regenerate" % sh.key)
            elif said[sh.key] != got.get(sh.key):
                bad.append("%s's SPIR-V does not match the hash beside it -- the "
                           "words in the header have been edited or truncated" % sh.key)
        for key in have:
            if key not in {s.key for s in shaders}:
                bad.append("%s is in the headers and not in the source" % key)
        if bad:
            sys.stderr.write(
                "spirv-gen --check: the committed SPIR-V is stale.\n"
                "  " + "\n  ".join(bad) + "\n"
                "Run tools/spirv-gen.py and commit tagpu/ddraw/inc/spirv/.\n")
            return 1
        print("spirv: %d shaders, %d programs, headers current"
              % (len(shaders), nprog(shaders)))
        return 0

    OUTDIR.mkdir(parents=True, exist_ok=True)
    words = {}
    total = 0
    for sh in shaders:
        words[sh.key] = compile_spv(sh)
        total += len(words[sh.key])
    for cfile in SOURCES:
        mine = [s for s in shaders if s.key.startswith(cfile + "::")]
        emit(cfile, mine, words)
    print("spirv: %d shaders in %d programs -> %d words (%d KB) in %d headers"
          % (len(shaders), nprog(shaders), total, total * 4 // 1024, len(SOURCES)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
