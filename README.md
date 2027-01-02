# usdcc NPR

A Hydra render delegate for OpenUSD that draws the lines of a stage and nothing else: technical
drawings, building instructions, comics. Surfaces hide lines but are never drawn, and only
[smoke](#volumes) can be filled. The image is transparent everywhere else, so it can lie over the
picture of another renderer, unless a [setting](#paper) asks for the sheet of paper too.

The renderer is young: every stage of the pipeline is there in a simple form. The design and the
roadmap are in [the research report](reports/USD%20Hydra%20line%20render%20delegate.md).

## Styles

![One scene in each of the 29 styles that come with the renderer](docs/styles.jpg)

These come with the renderer, in [styles](styles), and an object asks for one by a reference. See
[Lines by hand](#lines-by-hand) for the ink, and [Pencil](#pencil), [Pastel and smudging](#pastel-and-smudging),
[Wax crayon](#wax-crayon), [Paint](#paint), [Watercolor](#watercolor), [Line and wash](#line-and-wash) and
[Airbrush](#airbrush) for the others, with the [paper](#paper) that suits them. The picture shows
[tests/scenes/ink.usda](tests/scenes/ink.usda) with `npr:paper:show`. Seventeen more are for smoke, see [Volumes](#volumes),
seven have [marks on surfaces](#marks-on-surfaces), seven [paint](#paint) them, and three make them [cut paper](#cut-paper).

## What works

- Lines from meshes, and from cubes, spheres, cones, cylinders, capsules and planes: borders,
  creases, subdivision creases, contours, and the edges between face subsets.
- Lines where surfaces run through each other, of two objects or of one: a post in the ground, a handle
  on a cup.
- Smooth curves: spheres, cones, cylinders and capsules are drawn from their real dimensions, and
  subdivision surfaces on the surface itself, with their creases, corners, borders and holes. Both
  get as many pieces as their size in the picture asks for.
- Authored edges on a mesh, each a constant `int[]` of point pairs with `elementSize = 2`:
  - `primvars:npr:forcedEdges`: always drawn, also between points that no face joins.
  - `primvars:npr:conditionalEdges`: drawn only as a contour.
  - `primvars:npr:suppressedEdges`: never drawn, whatever else applies.
- [Styles](#line-styles) by the type of a line and by object: width, color, opacity and dashes, also
  for hidden lines.
- [Line and wash](#line-and-wash): two media over each other from one line.
- [Lines by hand](#lines-by-hand), as pen, brush or marker draws them, with seven ink styles to start from,
  one of them with ink that [runs into the paper](#ink-that-bleeds).
- [A pencil](#pencil) on paper with grain, with three styles, and more for charcoal, chalk, colored pencil,
  [pastel](#pastel-and-smudging), which a finger can smudge, and [wax crayon](#wax-crayon).
- [Oil paint](#paint) from a brush with hairs, which stands on the picture and is lit, with three styles,
  and a flat one for gouache.
- [Watercolor](#watercolor) that flows before it dries: dark borders, pigment in the hollows of the paper, and
  colors that run into each other, with three styles, and two for ink washes and sumi-e.
- [An airbrush and a spray can](#airbrush), with soft borders and drops.
- [Full-frame styles](#full-frame-styles) (opt-in, on Metal, CUDA or the CPU): 13 styles (`watercolor`, `painterly`, `comic`,
  `cel`, `ligneClaire`, `gouache`, `oil`, `sumie`, `hatching`, `woodblock`, `pastel`, `pixel`, `stylit`) driven at
  runtime by `usdcc Render` (`hdUcr`) G-buffers and Light Path Expressions, composited under usdcc NPR's lines.
- [Volumes](#volumes) from OpenVDB files: smoke as outlines, or painted in a few flat tones or with strokes that go with it.
- [Marks on surfaces](#marks-on-surfaces): engraved lines, hatching, dots, and strokes of [paint](#paint), that show light and form, and stay on the object when the camera moves.
- [Cut paper](#cut-paper): each object and each tone is a sheet that throws a shadow on those below it, also as a file for a plotter or a laser.
- [Strands](#strands): curves as lines. Each wire is drawn, and of the many strands of hair or fur a few that stand for all.
  [Long hair](#long-hair) gets a border, the edges of its locks and lines along its flow.
- [Fur without a groom](#fur-without-a-groom): tufts that are made up on a mesh, at its rim and in its shadow, or [painted fur](#painted-fur): strokes of a brush all over it, in its colors.
- [Paper](#paper) of five kinds, canvas among them, that pencil and paint feel, and that can be drawn too.
- Hidden line removal with Embree, and anti-aliased lines from a deterministic CPU rasterizer.
- [Depth of field](#depth-of-field): lines as blurred as the camera's lens makes what they are on.
- [Motion](#motion) as comics draw it: lines behind what moves, along the way it came, or its outline again
  where it was before. Or [smeared](#smear-frames): long, in every renderer.
- [Lines in flat mirrors](#lines-in-mirrors), such as a polished floor, where a renderer that traces rays has the reflection.
- [Lines behind clear surfaces](#lines-behind-clear-surfaces), such as a pane of glass: paler the less it lets through.
- [SVG files](#svg-files) with the same lines as strokes, to enlarge, print and edit.
- Point instancers, nested ones included.
- Meshes that are the same, point for point, are worked out once, also where a stage has each as a prim of its own
  and not as an instance.
- Meshes and [curves](#strands) that a skeleton or blend shapes pose (UsdSkel), native instances of them included. Their points
  are worked out on the CPU, again for every frame.
- The AOVs `color` (premultiplied), `depth`, `primId`, `instanceId` and `elementId`. In a viewport a click
  [picks](#picking) a line, or between the lines the surface that is seen there. The depth of a line is that of 4
  pixels before its place, so that a grid or a surface it lies on does not cut it into dots. `npr:reflection` and `npr:direct`
  are [two parts of the color](#over-a-floor-that-shines).
- Renders on a thread of its own, and starts again after an edit.

## Settings

A host sets them, or the stage's active `RenderSettings` prim does, with attributes of the same names. What
a host has changed from the default wins over the prim. Styles of objects win over both.

| Setting | Default | |
|---|---|---|
| `npr:width` | 1.5 | Pixels, in a picture as high as `npr:referenceHeight` |
| `npr:referenceHeight` | 1080 | The height of the picture, in pixels, in which widths and the other lengths in pixels are right. 0: they are pixels of any picture. See [Picture size](#picture-size) |
| `npr:color` | `0 0 0` | Linear red, green and blue: a text, or a color |
| `npr:opacity` | 1 | |
| `npr:dashes` | | See below. Empty is solid |
| `npr:<type>:show` | true | `<type>` is `outline`, `authored`, `border`, `crease` or `intersection` |
| `npr:taper`, `npr:wobble` and others | | See [Lines by hand](#lines-by-hand). For one type or for hidden lines too |
| `npr:<type>:width`, `:color`, `:opacity`, `:dashes` | | As the line's own, for one type. A width of 0 is the line's |
| `npr:hidden:show` | false | Draws hidden lines too |
| `npr:hidden:width` | 0 | Pixels. 0 is half of `npr:width` |
| `npr:hidden:color`, `:opacity`, `:dashes` | | As the visible line's, but dashed |
| `npr:under:show` | false | Draws another line under each visible one. See [Line and wash](#line-and-wash) |
| `npr:under:width`, `:color`, `:medium` and others | | As the visible line's |
| `npr:reflection:show` | false | Draws lines in flat mirrors too. See [Lines in mirrors](#lines-in-mirrors) |
| `npr:reflection:width` | 0 | Pixels. 0 is as wide as the visible line |
| `npr:reflection:opacity` | 0.5 | 0.5 is for lines that are laid over a picture. In an [AOV of their own](#over-a-floor-that-shines) they are whole |
| `npr:reflection:color`, `:dashes`, `:medium` and others | | As the visible line's |
| `npr:reflection:mirrors` | 8 | The most mirrors that show lines: the largest ones of the scene. Up to 64 |
| `npr:through:show` | false | Draws lines behind clear surfaces too. See [Lines behind clear surfaces](#lines-behind-clear-surfaces) |
| `npr:through:width` | 0 | Pixels. 0 is as wide as the visible line |
| `npr:through:fade` | 1 | How much paler a line is behind a clear surface. 1: by what the surface holds back. 0: not at all |
| `npr:through:color`, `:opacity`, `:dashes`, `:medium` and others | | As the visible line's |
| `npr:outline:minLength` | 0 | Pixels at the [reference height](#picture-size). An outline that stands alone and is shorter is not drawn. See [Specks](#specks) |
| `npr:creaseAngle` | 30 | Degrees between two faces' normals |
| `npr:medium`, `npr:touch`, `npr:darkness` | | See [Pencil](#pencil). For one type or for hidden lines too |
| `npr:smudge`, `npr:smudgeLength` | | See [Pastel](#pastel-and-smudging). For one type or for hidden lines too |
| `npr:load`, `npr:runOut`, `npr:bristles`, `npr:relief`, `npr:gloss`, `npr:mix`, `npr:mixColor` | | See [Paint](#paint). For one type or for hidden lines too |
| `npr:granulation`, `npr:wetInWet` | | See [Watercolor](#watercolor). For one type or for hidden lines too |
| `npr:bleed` | 0 | See [Ink that bleeds](#ink-that-bleeds). For one type or for hidden lines too |
| `npr:softness`, `npr:speckle` | | See [Airbrush](#airbrush). For one type or for hidden lines too |
| `npr:paper:kind` | `plain` | What pencil and paint lie on: `plain`, `coldPressed`, `rough`, `laid` or `canvas`. See [Paper](#paper) |
| `npr:paper:show` | false | Draws the sheet under the lines. The picture is opaque then |
| `npr:paper:color` | `0.93 0.92 0.87` | Of the sheet, linear |
| `npr:grain:size` | 1.5 | Pixels at the reference height from a bump of the paper to the next hollow, or from one thread or rib to the next |
| `npr:grain:anchor` | `paper` | Whether the grain stays in its place in the picture, or moves with the lines: `line` |
| `npr:grain:seed` | 0 | Another number gives another sheet |
| `npr:curveTolerance` | 0.1 | Pixels of the picture, whatever its height, that a curved surface may be off, where straight pieces stand for it |
| `npr:roundMeshes` | `svg` | Where lines are round that a coarse mesh stands for: `svg` files only, `always` or `never`. See [Coarse meshes](#coarse-meshes) |
| `npr:hideOccluded` | true | Hidden line removal. Without it every line counts as visible |
| `npr:visibility` | `rounding` | `rounding`, or `clip`: slower, and the same at any resolution |
| `npr:depthOfField` | false | Blurs lines as the camera's lens does. See [Depth of field](#depth-of-field) |
| `npr:preview` | false | Draws faster, with coarser curves and no depth of field. See [Preview](#preview) |
| `npr:preview:curveTolerance` | 3 | Pixels that a curved surface may be off in a preview, if `npr:curveTolerance` does not allow more |
| `npr:paint:roughAfter` | 80 | Milliseconds that a picture with [paint](#paint) or [cut paper](#cut-paper) may take before a viewport shows a rough one first. 0 is always, and -1 never |
| `npr:paint:unfinished` | 0 | How much of a picture is left [without paint](#left-unfinished), from 0 to 1 |
| `npr:paint:focus` | (0.5, 0.5) | Around which place it is finished then: how far across and up it is, from 0 to 1 |
| `npr:paintOver:image`, `:key`, `:writeKey` | | One [painted frame](#painting-over-a-frame) that the others follow |
| `npr:pickSurfaces` | true | In a viewport, the depth and the ids are those of the surfaces where there is no line. See [Picking](#picking) |
| `npr:motion` | `none` | What shows that something moves: `none`, `lines` or `multiples`, and on a prim also `smear`. See [Motion](#motion) |
| `npr:motion:length`, `:subframes`, `:threshold` and others | | See [Motion](#motion) |
| `npr:marks:light` | | The direction towards the light of [marks on surfaces](#marks-on-surfaces), in the world. Without it the light comes from the upper left of the picture |
| `npr:style:mode` | `off` | Full-frame stylization mode (`off`, `watercolor`, `painterly`, `comic`, `cel`, `ligneClaire`, `gouache`, `oil`, `sumie`, `hatching`, `woodblock`, `pastel`, `pixel`). See [Full-frame styles](#full-frame-styles) |
| `npr:style:baseSamples`, `:baseDenoise`, `:lineMix`, `:pixel:*`, `:hatching:*` and others | | See [Full-frame styles](#full-frame-styles) |
| `npr:svg:cuts` | false | [SVG files](#svg-files) have nothing but the lines along which [cut paper](#cut-paper) is cut |
| `npr:svgFile` | | Where the command `writeSvg` writes to |

A color, an opacity or dashes for one type only have a setting once a host sets it: they are not in the
list a host shows in its UI.

On a prim, with every type written out, and values that may change with the frame:

```usda
def RenderSettings "Settings"
{
    float npr:width = 2
    float npr:outline:width = 4
    bool npr:hidden:show = true
    float[] npr:hidden:dashes = [6, 4]
    float npr:curveTolerance = 0.02
}
```

The active prim is the one in the stage's metadata `renderSettingsPrimPath`, or the one a host chooses, such
as `usdrecord` with `--renderSettingsPrimPath`. `npr:svgFile` is a setting for hosts only.

With the [schemas](#schemas) a host can list these attributes, so that nobody has to know their names.

### In usdcc

A render delegate can only give a host a flat list of settings. [rendererHints.json](src/hydra/rendererHints.json) says how
usdcc lays it out: which group a setting is in, a short label, a text for its tooltip, a range for a number and a list to pick from
where there are only a few choices. The pack has the file beside the delegate's `plugInfo.json`, where usdcc finds it. Other
hosts show the list as it is, and nothing else depends on the file.

| Group | What is in it |
|---|---|
| Line | Width, color, opacity and dashes of all lines |
| Line Types | Which types are drawn, how wide each is, and the crease angle |
| Hidden Lines | Whether surfaces hide lines, and whether the hidden ones show |
| Mirrors, Clear Surfaces | The lines in mirrors, and those behind glass |
| Motion | Motion lines and multiples, with a folded group for what only one of them has |
| Paper | The sheet and its grain |
| Quality | Preview, depth of field, and how round curves are |
| Viewport | Surface picking between lines |
| Full-Frame Style | Opt-in full-frame stylization mode and look controls (requires `usdcc Render`) |
| SVG File | Where Write SVG writes to. Only in a usdcc that does not ask for the file yet |

The file also says how usdcc asks for the file of the command [Write SVG](#svg-files), under `commands`. A usdcc that
knows this opens a dialog for it and leaves out the group SVG File; an older one ignores it.

A new setting in `HdUsdccNprSettingDescriptors()` or a new command needs a place in the file: the test `hints` fails without one.

## Picture size

A picture looks the same at any size, so a preview of 720 rows shows what the picture of 2160 rows will look like.

- Lengths in pixels are those of a picture `npr:referenceHeight` pixels high, which is 1080 unless a setting
  says otherwise. In a picture of another height each of them is as much longer or shorter: a width of 1.5 covers
  3 pixels of 2160 rows, and 1 pixel of 720. These lengths are the widths, `npr:grain:size`, and of the
  [motion](#motion) `npr:motion:threshold`, `npr:motion:spacing` and `npr:motion:offset`. Everything else is a
  multiple of a width, or has no length.
- `npr:referenceHeight = 0` makes them pixels of whatever picture is drawn.
- A `LineStyle` may have a `npr:referenceHeight` of its own, which goes for its width. So a style from a library
  that was made for 1080 rows is right in a stage whose settings say 2160. 0 there is a width in pixels of any
  picture, such as a hairline. If the settings say 0, every width is in pixels, whatever a style says. The
  [styles](#styles) that come with the renderer say 1080.
- The height is that of the whole picture, which is what the camera sees: Hydra's display window. A host may
  draw a tile of it, show more around it, or draw it with fewer pixels to be faster, and the lines fit the whole
  picture each time. A host that says nothing about it has the height of its buffer, and a `RenderProduct` for an
  [SVG file](#svg-files) has its own resolution.
- `npr:curveTolerance` stays in pixels of the picture that is drawn: it says how exact that one is.

Some things still differ with the size:

- A line thinner than a pixel is paler, not thinner, and bumps of the paper finer than a pixel are lost. The
  tone stays the same.
- The water of a [watercolor](#watercolor) flows from pixel to pixel, so the dark border of a stroke is thinner
  in a larger picture.
- The [paper](#paper) begins in the lower left corner of the buffer. A host that shows the picture in a part of
  its window has the same grain, but other bumps under each line. A sheet is no larger than 4096 pixels: in a
  picture where it would be, it repeats sooner.
- `rounding` looks at a line every 3 pixels of the picture that is drawn.

## Preview

`npr:preview` draws pictures faster, for playing an animation or turning the camera in a viewport. It is one setting
for the whole renderer, and nothing changes on prims or line styles.

- Curves may be `npr:preview:curveTolerance` pixels off, 3 unless a setting says otherwise, or more if
  `npr:curveTolerance` says so. Without a preview the setting changes nothing. Now and then a line that lies close behind
  a curved surface shows through it.
- [Marks on surfaces](#marks-on-surfaces) go by a shadow that is found with fewer rays, so where they are faint they break off
  more often.
- No line is blurred, even if the stage asks for `npr:depthOfField`.
- All types of lines are drawn, with their own styles, and anti-aliased: that costs next to nothing.
- [SVG files](#svg-files) are the same as without it.

At 1920 by 1080 on an Apple M5 Pro, a kitchen took about 30 ms a frame instead of 66, and a dancer on a stage with
depth of field about 80 ms instead of 330. Both previews had a `npr:preview:curveTolerance` of 1.

A larger tolerance helps most close to a mesh that bends, as its surface is made anew for each frame, and finer the
closer the camera is. Half a meter from the dancer a preview took about 570 ms a frame with a tolerance of 1, and 270
with 3. From 20 meters away there was hardly a difference.

It is meant for a host to set. A stage's `RenderSettings` prim can turn it on too, but then a host can't turn it off:
to the renderer, a setting at its default is one that the host leaves alone.

## Picking

A host picks in the ids and the depth of the last picture. A line has those of its prim, its instance and the face it
is named after. In a viewport the pixels between the lines have those of the surface that is seen there, so a click
anywhere on something picks it, and it hides a grid or a gizmo that a host draws behind it. The picture itself is the
same: surfaces are still not drawn.

- A line keeps its pixels, with its own depth and ids.
- Under a [clear surface](#lines-behind-clear-surfaces) it is what shows through, and the clear one itself where nothing
  does. Its own lines pick it everywhere. Where a texture cuts a surface out, there is nothing to pick.
- A [mirror](#lines-in-mirrors) is picked, not what it reflects.
- Surfaces are looked at in squares of 4 pixels, and pixel by pixel only where a square has a line or its corners see
  different faces. What has no lines of its own and is smaller than that can be missed.
- It costs a ray for about a quarter of the pixels of a kitchen at 1920 by 1080, and far fewer where much of the
  picture is empty.
- In a [preview](#preview), a frame that is outdated before it is done, as in playback or while the camera moves, has a
  ray for every fourth pixel of every fourth row alone. Its ids and depth can be some pixels off at the edge of
  something. Its lines are the same, and the frame that stays has all of it.
- The depth is that of the surface as its lines are drawn: a subdivision surface is smooth, however coarsely a host
  shows it. A host that compares this depth with its own of a coarser one can find parts of it hidden: in usdcc at a
  low complexity, the outline of a selected ball is faint in places.
- A picture that is rendered for good has the depth and the ids of the lines alone, whatever the setting says.

`npr:pickSurfaces = false` turns it off: then only lines are picked, and what a host draws behind something shows
between its lines.

## Schemas

The plugin `usdccNpr` beside the delegate has codeless schemas for all of this. Where a host finds it, its editor can
list the attributes with their types, defaults, choices and a text for each. The delegate does not need it, and files are the
same with and without it.

| Schema | For | |
|---|---|---|
| `LineStyle` | a prim type | All attributes of a [style](#line-styles) |
| `LineStyleBindingAPI` | any prim | `npr:style`, `npr:outline:style` and the other relationships |
| `LineMotionAPI` | any prim | `npr:motion`, `npr:motion:joints` and the numbers of a [smear](#smear-frames) |
| `LineVolumeAPI` | any prim | `npr:volume:*` for the [volumes](#volumes) in it |
| `LineMarksAPI` | any prim | `npr:marks` and `npr:marks:*` for [marks on surfaces](#marks-on-surfaces) |
| `LineStrandsAPI` | any prim | `npr:strands` and `npr:strands:*` for the [curves](#strands) in it |
| `LineFurAPI` | any prim | `npr:fur` and `npr:fur:*` for [fur](#fur-without-a-groom) on the surfaces in it, as tufts or as [paint](#painted-fur) |
| `LineSettingsAPI` | `RenderSettings` | Which lines there are, how wide each type is, and how they are found |
| `LineLookAPI`, `LineHandAPI`, `LineDryMediaAPI`, `LinePaintAPI` | `RenderSettings` | The look of all lines. A `LineStyle` has these built in |
| `LineTypeAPI:<type>` | `RenderSettings` | The look of one type: `outline`, `hidden`, `under` and so on |
| `LinePaperAPI` | `RenderSettings` | `npr:paper:*` and `npr:grain:*` |
| `LineMotionSettingsAPI` | `RenderSettings` | `npr:motion` and `npr:motion:*` |
| `LineFrameStyleAPI` | `RenderSettings` | `npr:style:mode` and `npr:style:*` for [full-frame stylization](#full-frame-styles). It has `FrameLookAPI` built in |
| `FrameStyle` | a prim type | A full-frame style [for some objects](#styles-for-objects): the attributes of `FrameLookAPI` |
| `FrameLookAPI` | `RenderSettings` | `npr:style:*` but for the base render and the lines |
| `FrameStyleBindingAPI` | any prim | `npr:frame:style` |

- An editor shows the default of an attribute that nobody set. That is what applies if nothing else says otherwise: a style
  without a `npr:width` shows 1.5, and still takes its width from the [styles and settings](#line-styles) further up.
- Some defaults depend on the medium, such as `npr:darkness`. The text of the attribute says so.
- A value of another type than the schema's still counts, such as a `double` for a width.
- There are none for the `primvars:npr:*` of a mesh and for `npr:productType`.
- USD reads schemas when it starts, so a host has to be started again after they are installed.

[schemas/usdccNpr/schema.usda](schemas/usdccNpr/schema.usda) is the source. After an edit, this writes the other two files
of the folder. It needs OpenUSD's Python and the package `jinja2`:

```bash
PYTHONPATH=$HOME/deps/usd-26.11/lib/python3.13/site-packages python3 tools/generate_schemas.py
```

## Full-frame styles

By default `npr:style:mode` is `off` and `usdcc NPR` draws only lines over a transparent background. Turning on any
other mode attaches `usdcc Render` (`hdUcr`) lazily at runtime via OpenUSD's Hydra plugin registry — with zero
compile-time dependency on `hdUcr` — renders the shaded base frame, G-buffers (`albedo`, `Neye`, `depth`, `primId`),
and Light Path Expressions (`lpe:C<RD>L`, `lpe:C<RD>.+L`, `lpe:C<RS>.*L`), stylizes the frame, and composites
`usdcc NPR`'s geometric lines on top.

| Mode | Look |
|---|---|
| `watercolor` | Separable bilateral wash, curl-noise wet-in-wet bleed, pigment edge pooling, cold-press paper granulation |
| `painterly` | Arcane-inspired LPE light stepping, warm/cool shadow scripting, 8-sector Anisotropic Kuwahara brushwork |
| `comic` | Ben-Day halftone dots in midtones/highlights, tangent-aligned shadow hatching, specular pops, CMYK print offset |
| `cel` | Crisp anime stepped lighting with warm terminator glow, luminous GI, clipped specular and Fresnel rim highlights |
| `ligneClaire` | Flat albedo with clean binary cast-shadow shapes and crisp uniform contours |
| `gouache` | `primId`-locked matte opaque brushwork, lifted blacks, chalky dry-brush paper tooth |
| `oil` | Thick Anisotropic Kuwahara strokes with 3D directional impasto brush-ridge relief and raking highlights |
| `sumie` | Five-tone sumi charcoal ink wash on long-fiber rice paper with wet bleed and dry-brush streaks |
| `hatching` | 4-tier copperplate engraving and cross-hatching aligned to 3D surface flow over antique paper |
| `woodblock` | Quantized ukiyo-e color plates, subtle per-object/channel plate misregistration, horizontal wood grain |
| `pastel` | Heavy laid/charcoal paper tooth, chalky value lift, diagonal smudge and powdery edges |
| `pixel` | `primId`-aware pixel grid snapping with 4×4 Bayer ordered dithering, and [as few colors](#pixel) as you like or those of an old machine |

| Setting | Default | |
|---|---|---|
| `npr:style:mode` | `off` | Any mode from the table above |
| `npr:style:baseSamples` | 32 | Path-traced samples per pixel requested from `hdUcr`, whatever the stage says for `ucr:maxSamples`. 1 or 2 play an animation fastest |
| `npr:style:baseDenoise` | true | Denoise the final beauty buffer with Open Image Denoise (LPEs are pre-filtered on GPU) |
| `npr:style:lineMix` | 0.7 | Opacity of `usdcc NPR`'s lines composited over the stylized frame (0 skips line rendering) |
| `npr:style:seed` | 0 | Deterministic seed for grain, brushwork and halftone/hatch patterns |
| `npr:style:brushSize` | 5 | Stroke radius (wash, painterly, gouache, oil) |
| `npr:style:granulation` | 0.45 | Strength of paper/canvas/wood grain (that of the paper for hatching), halftone dots, or pastel tooth |
| `npr:style:edgeDarkening` | 0.55 | Pigment pooling, ink rims, key-block outlines, or palette-knife edge contrast |
| `npr:style:wetness` | 0.35 | Wet bleed, CMYK/woodblock plate offset, impasto relief, pastel smudge, or cel bloom |
| `npr:style:paperScale` | 4 | Scale in pixels for paper/canvas/wood grain, or halftone pitch |
| `npr:style:lightSteps` | 4 | Quantized light or tonal bands (0 for smooth lighting) |
| `npr:style:shadowCoolness` | 0.35 | Warm-highlight / cool-shadow color shift (or subtle mineral accent in `sumie`) |
| `npr:style:overhang` | 6 | How many pixels the style of an object goes on beyond its edge, see [Beyond the edge](#beyond-the-edge) |

### Pixel

| Setting | Default | |
|---|---|---|
| `npr:style:pixel:size` | 5 | Pixels of the picture along one side of a block, 1 to 64 |
| `npr:style:pixel:palette` | `even` | Where the colors come from, see below |
| `npr:style:pixel:colors` | 343 | The most colors there are, 2 to 512, for the palettes `even`, `picture` and `grays` |
| `npr:style:pixel:paletteColors` | | The colors of the palette `custom`, as a screen shows them: `#0f380f #306230 #8bac0f #9bbc0f` |
| `npr:style:pixel:dither` | 0.5 | How much a pattern of blocks mixes two colors where the one between them is missing. 0 is none |
| `npr:style:pixel:outline` | 0.5 | How dark the blocks at the boundary of an object are. 0 is none |

| Palette | |
|---|---|
| `even` | As many shades of red as of green and of blue: 343 colors are 7 of each, 64 are 4, 27 are 3, and 8 are the fewest |
| `picture` | The colors that stand for this picture best. 16 are enough for many. They may change from frame to frame, so an animation is better off with another palette |
| `grays` | From black to white |
| `gameBoy`, `pico8`, `commodore64` | The 4, 16 and 16 colors of the machine |
| `custom` | Up to 512 of your own |

Lines of `usdcc NPR` are drawn over the blocks and have their own colors. `npr:style:lineMix = 0` leaves them out.

### Hatching

| Setting | Default | |
|---|---|---|
| `npr:style:hatching:angle` | 45 | Degrees from the horizontal, counterclockwise, of the first lines on a flat surface. The other layers are at 90, 45 and 135 degrees to them |
| `npr:style:hatching:flow` | 1 | How much lines turn with a curved surface. With 0 they have the same angle everywhere, and are cleaner at edges |
| `npr:style:hatching:spacing` | 5.8 | Pixels of the picture from one line to the next, 2 to 128 |
| `npr:style:hatching:width` | 2.2 | Pixels of the picture |
| `npr:style:hatching:layers` | 4 | In how many directions there may be lines, 1 to 4. The darker a place is, the more it has |
| `npr:style:hatching:tint` | 0.12 | How much of the color of a surface the paper takes. 0 is ink and paper only |
| `npr:style:hatching:outline` | 0.5 | How strong the ink is at silhouettes and creases |
| `npr:style:hatching:inkColor`, `:paperColor` | sepia on cream | Linear red, green and blue |

### Styles for objects

A `FrameStyle` prim is a style for some objects only. A prim asks for it with the relationship `npr:frame:style`, which
goes for everything below that prim, until another one there says otherwise.

```usda
def Xform "World"
{
    def Sphere "Ball"
    {
        rel npr:frame:style = </Styles/Blocks>
    }
    def Cube "Box"
    {
        rel npr:frame:style = </Styles/Engraving>
    }
}

def Scope "Styles"
{
    def FrameStyle "Blocks"
    {
        token npr:style:mode = "pixel"
        int npr:style:pixel:size = 12
    }
    def FrameStyle "Engraving"
    {
        token npr:style:mode = "hatching"
        float npr:style:hatching:spacing = 8
    }
}
```

- All other objects, and the background, have the style of the render settings. If that is `off`, there is nothing but
  their lines, on a transparent background or on [paper](#paper).
- The attributes are those of the tables above. What a `FrameStyle` leaves out comes from the render settings.
  `npr:style:baseSamples`, `:baseDenoise` and `:lineMix` are for the whole frame and count there only. If the style of the
  frame is `off`, lines are at full strength everywhere.
- A `FrameStyle` with the mode `off` leaves its objects out of the style of the frame: they have lines only. A
  relationship without a target asks for the style of the frame again.
- A block of `pixel` belongs to the object in its middle, so blocks stay whole at edges. The palette `picture` has the
  colors of the objects with that style.
- Each instance has the style of the place where it is. An instance inside another one that says nothing itself has the
  style of the outer one only if all the outer ones have the same.
- A style does not mix the colors of its objects with those of what is around them.
- The scene is traced once, whatever the number of styles, so shadows and reflections of an object look like the
  surface they are on. Each style in the picture then takes 10 to 30 ms at 1920 by 1080 pixels.

#### Beyond the edge

Paint does not stop where an object does. `npr:style:overhang` says about how many pixels it goes on, and some of it gets
half as far again. 0 cuts it off at the edge.

| Modes | |
|---|---|
| `watercolor`, `sumie` | Wet paint runs out, further in some places than in others. It is clear, so what is below shows |
| `comic`, `woodblock` | Each color is printed a little beside the others, and the paper shows where one is missing |
| `pastel` | Chalk is smudged, mostly along one diagonal |
| `painterly`, `gouache`, `oil`, `stylit` | Strokes overshoot |
| `cel` | What is bright glows |
| `pixel`, `hatching`, `ligneClaire` | Nothing, as these end at an edge |

Something that is well in front of the object covers this, and so does a block of `pixel` next to it. The style of the
render settings has no overhang: it goes around the objects that have their own. A `FrameStyle` that says nothing about it
has the overhang of the render settings.

### Notes

- **Interactive viewport:** Renders a fast half-resolution 1-spp stylized preview first, then refines progressively to
  `npr:style:baseSamples`. Base buffers and lines are cached independently so adjusting look sliders re-runs only the
  style: a few milliseconds on a GPU, and longer on the CPU (see below).
- **While something moves:** A viewport that plays an animation or turns the camera asks for the next frame before
  the last one is whole. That one then ends with what it has: the preview, or the samples so far, and its lines only
  if they are there already. So every frame that is begun is shown, and the whole picture comes when the viewport
  rests. Fewer `npr:style:baseSamples` and no `npr:style:baseDenoise` make each of these frames shorter, and
  `npr:style:lineMix` 0 leaves the lines out altogether, which is faster than hiding every type of line.
- **The stage's settings for `usdcc Render`:** The base render follows the `ucr:` settings of the stage's
  `RenderSettings` (bounces, clamping and so on), but for the samples, the noise threshold, the denoiser and the
  seed, which the settings above say. The render stats have the samples of the last base render as `baseSamples`.
- **The map of a dome light:** A host that hides it behind the scene (Hydra's `domeLightCameraVisibility`, usdcc's
  option to show the dome light) hides it in the base render too. The dome lights the scene either way.
- **Smoke and fire:** Volumes get no ink of their own from a style: they fade into what is around and behind them. Only
  an object clearly in front of smoke keeps its edge against it. Lines on a volume are those of `usdcc NPR`.
- **Requirements:** `hdUcr` (`usdcc Render`) must be discoverable on `PXR_PLUGINPATH_NAME` (no fallback if missing).
  It has to be one that knows the command `ucr:readScene`, with which the scene is read on the application's thread
  before each frame. An older one reads it while it renders: that works, with a warning, but a scene that changes or
  plays meanwhile can crash the application.
- **Where the styles are made:** With Metal on macOS, with CUDA on an NVIDIA GPU (Turing or newer, and a driver for the
  CUDA version of the build or a later one), and everywhere else on the CPU, whatever `usdcc Render` itself runs on. All
  have the same kernels ([styleKernels.metal](src/core/styleKernels.metal) and
  [stylitKernels.metal](src/core/stylitKernels.metal)), which CUDA and the CPU have as C++, and the same order of them
  ([styleProgram.cpp](src/core/styleProgram.cpp)). The environment variable `USDCC_NPR_STYLE_BACKEND` (`auto`, `metal`,
  `cuda` or `cpu`) chooses one. Times for a new base render at 1920x1080:

  | Style | RTX 4090 | CPU, 32 threads |
  |---|---|---|
  | Most | 11 to 21 ms | 20 to 150 ms |
  | `painterly` | 24 ms | 0.8 s |
  | `oil` | 26 ms | 1.1 s |
  | `stylit` | 150 ms | 1.9 s |

## Coarse meshes

A stud with 16 sides stands for a round one, and an SVG file has it round. Pictures keep the lines on the mesh
unless `npr:roundMeshes` is `always`: its faces stay as they are, and where another renderer shades them under
the lines, a round line is beside their border, by several pixels where few sides make a large circle. With
`never` files have the lines of the mesh too.

A line goes round where the surface beside it bends without a crease, so `npr:creaseAngle` decides: at 30
degrees a cylinder with 16 sides gets round rims, and a hexagonal nut keeps its corners. The rim of a hole in a
flat sheet has nothing beside it that bends, and is round if it has 11 sides or more.

A curve goes through the points of the mesh, and those of an outline move by a fraction of a pixel to make it
bend evenly. A line that ends at such a curve, as it goes on behind it, ends where the curve is.

## Line styles

A line has one type, the first of these that applies. Where lines overlap, that is also the order from
the top one down, with lines in mirrors below all of them, and hidden lines at the bottom. A style can
[say otherwise](#which-line-is-on-top).

| Type | |
|---|---|
| `outline` | Where a surface turns away from the camera |
| `authored` | An edge of `primvars:npr:forcedEdges` |
| `border` | The open edge of a surface |
| `crease` | A sharp edge, or one between two parts of a mesh |
| `intersection` | Where two surfaces run through each other |
| `motion` | Behind what moves, and where it was. See [Motion](#motion) |

A `LineStyle` prim says what lines look like, and any prim asks for one by a relationship. It then goes
for everything below that prim, until another one there says otherwise. No schema has to be installed, but there are [some](#schemas).

```usda
def Xform "World"
{
    rel npr:style = </Styles/Thin>
    rel npr:outline:style = </Styles/Thick>
    rel npr:hidden:style = </Styles/Hidden>
}

def Scope "Styles"
{
    def LineStyle "Thin"
    {
        float npr:width = 1
    }
    def LineStyle "Thick"
    {
        float npr:width = 4
    }
    def LineStyle "Hidden"
    {
        color3f npr:color = (0.2, 0.2, 0.2)
        float[] npr:dashes = [6, 4]
    }
}
```

- The attributes are `npr:show`, `npr:width`, `npr:referenceHeight` (see [Picture size](#picture-size)),
  `npr:color`, `npr:opacity`, `npr:dashes`, `npr:order` and those for [lines by
  hand](#lines-by-hand), for the [pencil](#pencil) and for [paint](#paint). What a style leaves out comes from the
  next one of these: the style for the type, `npr:style`, the setting for the type, the setting for all lines.
- `npr:dashes` has the lengths of dashes and gaps in turn, as multiples of the line's width. A dash
  of length 0 is a round dot, so `[10, 3, 0, 3]` is a center line. In a setting it may also be a
  text, such as `"6 4"`.
- A relationship without a target asks for no style, whatever the prims above say.
- A style on a native instance, or above it, goes for the prims inside it too, unless those have
  one of their own. A point instancer hands nothing to prototypes that are elsewhere in the stage.
- A style for hidden lines shows them, whatever `npr:hidden:show` says. The same goes for `npr:under:style`,
  `npr:reflection:style` and `npr:through:style`.
- An `intersection` line belongs to both objects. The wider of their two styles is drawn, or nothing if
  one of them shows none.
- Edges that meet are joined into strokes, and dashes run on around their corners.

[tests/scenes/styles.usda](tests/scenes/styles.usda) uses all of this.

### Specks

Where a curved surface is almost edge-on, such as at the tip of a nose, a few of its triangles may turn away from the
camera and back. That is an outline too, but all there is to see of it is a dot, which comes and goes from frame to frame.
`npr:outline:minLength` leaves out outlines that are shorter than it. 4 is enough for most dots, and 0 draws them all:

```usda
def RenderSettings "Render"
{
    float npr:outline:minLength = 4
}
```

- It counts pixels at the [reference height](#picture-size), all the way round for an outline that is a ring.
- It measures all of an outline, with what is hidden of it. So a short piece of a longer one stays, whatever is before the
  rest. So does an outline that ends at a line of another type, or leaves the picture: without it there would be a gap.
- Small things have short outlines. A ball 1 pixel wide goes too with 4.
- It is for the whole picture, and only for lines of the type `outline`.

### Which line is on top

Lines of one type that overlap lie over each other by their colors, the one with less red at the bottom: always the same,
but nothing to rely on. `npr:order` of a `LineStyle` is a whole number, 0 unless something says otherwise, and lines with a
higher one are drawn over those with a lower one, whatever their types and colors. So a picture can be painted in coats:

```usda
def LineStyle "Ground"
{
    token npr:medium = "oil"
    float npr:width = 60
    int npr:order = -1
}
def LineStyle "Lights"
{
    token npr:medium = "oil"
    float npr:width = 8
    int npr:order = 1
}
```

- With the same order, the type decides and then the color.
- It is not depth: what a surface hides stays hidden, and a line that is further away can lie over a closer one.
- Hidden lines, those in mirrors, those behind clear surfaces and what is [under](#line-and-wash) lines stay below all visible
  lines, in this order. Each of these has an order among its own, but behind clear surfaces the paler ones come first.
- [Watercolor](#watercolor) lies under all other media, whatever its order. With another order it is another coat, unless
  that has `npr:wetInWet`.
- The setting `npr:<type>:order` is for lines that have no style.
- An [SVG file](#svg-files) has its lines in the same order.

## Styles in usdcc

![The Line Styles panel beside a viewport that draws a smeared ball and crate with a brush pen](docs/panel.jpg)

[usdcc/line_styles](usdcc/line_styles) is a plugin for [usdcc](https://github.com/olihey/usdcc) with a side
panel, Line Styles, that writes all of the above for the selected prims. Every change is one undo step
in the layer that is edited.

- **Preset** draws the selection, and what is below it, in one of the [styles](#styles) that come with the
  renderer. Its `LineStyle` prims are copied into the stage, to `LineStyles/<preset>` below the default
  prim, so the stage needs no other file. A preset that is in the stage already is used as it is there. The ones under
  Smoke and fire go to the volumes of the selection only, and leave their strength and heat.
- **Lines** has a row for each relationship, from `npr:style` to `npr:through:style`. A row says
  what the prims above ask for, and sets a style of the stage, a new one, or no style.
- **Marks on Surfaces** has the [marks](#marks-on-surfaces) of the selection and what is below it. A value that is off is left to the
  prims above, and shows what they say. Where there are no marks, only whether something throws shadows is left to set. The presets
  under Marks on surfaces, Painted surfaces and Cut paper replace the marks that are there, but for their axis and shadows, which are of the object. One for lines
  alone leaves all marks. The direction of the light is an attribute of the `RenderSettings`, for the Attribute Editor.
- **Motion** says what shows that the selection moves: [lines, multiples](#motion) or a [smear](#smear-frames), none,
  or what the prims above say. Joints, and the length, lead and threshold of a smear, are there on the prim that
  says so, as they count nowhere else. If the plugin `usdccSmear` is not loaded, the panel says that nothing is
  smeared. To have motion for some frames only, set keys in the Attribute Editor: the panel then only shows it.
- **Volume** shows if there is a [volume](#volumes) in the selection or below it: how its smoke is painted, with which
  style, and the colors and cuts of its tones. **Volume Marks and Edge** has the [marks](#marks-on-smoke) that are drawn
  over that, their pen, and how the smoke ends. **Hold for Animation** takes the strength and the heat that the renderer
  found for the picture in the viewport, and writes them to each volume, so that every frame has the same. Go to a
  frame with much smoke first. The button needs a usdcc whose renderer commands take a file. With an older one the
  panel says so, and the numbers can be typed in.
- **Style** has the width, color, opacity and dashes of one style, and whether its lines show. A value
  that is off is left to the next style. Colors show as on a screen and are written linear. A value with
  time samples only shows. Select sends the style's prim to the Attribute Editor, which has all of its other values.
- Only what is authored counts, as for the renderer: the defaults of the [schemas](#schemas) are not values. The
  panel works without them too.
- The Attribute Editor's dialog for a target of these relationships offers `LineStyle` prims only.

It is installed in `plugin/usdcc/line_styles`. A usdcc that knows of such a folder loads it with the pack, as a part of
the plugin usdcc NPR. Any other loads it from a checkout, see [Run](#run).

## Line and wash

A line can have another one under it, at the same place but with a look of its own. `npr:under:style` asks for it:

```usda
def Xform "World"
{
    rel npr:style = </Styles/Pen>
    rel npr:under:style = </Styles/Wash>
}
```

[styles/linewash.usda](styles/linewash.usda) has `LineAndWash`, a pen over watercolor, and `PencilAndWash`. They want
[paper](#paper) that is `coldPressed` with a `npr:grain:size` of 5 to 6.

- Any two media go together, and two inks too: a wide pale line under a thin dark one is a halo.
- What the style leaves out comes from the settings `npr:under:*` and then from the visible line. So a wash
  under a line that tapers does the same unless its style says otherwise. Mind that lengths are multiples of
  its own width.
- One style goes for all types of lines of a prim. Hidden lines have nothing under them.
- What lies under lines is drawn before all visible lines, so no wash covers the pen of another object.
- A wobble is by width, so a wash strays from its line in its own way. That is how it looks by hand.
- Picking finds a line in all of the width of what lies under it.
- In an [SVG file](#svg-files) these lines have groups of their own, such as `under-outline`.

## Lines by hand

[styles/ink.usda](styles/ink.usda) has seven styles: `TechnicalPen`, `GPen`, `CalligraphyNib`, `BrushPen`,
`ArchitectSketch`, `FeltMarker` and `BleedingInk`. It is installed in `plugin/usd/hdUsdccNpr/resources/styles`. Reference
one on the prim whose lines it is for:

```usda
def Xform "World" (
    prepend references = @ink.usda@</BrushPen>
)
{
    over "LineStyles"
    {
        over "Outline"
        {
            float npr:width = 5
        }
    }
}
```

A style is nothing but values, so your own takes a `LineStyle` prim with some of these attributes. All
lengths are multiples of the line's width: one number scales the whole look.

| Attribute | Default | |
|---|---|---|
| `npr:taper` | 0 | The length on which an end runs out. An end that something hides stays wide |
| `npr:tip` | 0 | How wide a line is at such an end, as a part of its width |
| `npr:gap` | 0 | What stays free where a line goes behind another one |
| `npr:extend` | 0 | How far a line goes past a corner. A negative one stops before it |
| `npr:breakAngle` | 180 | Degrees. A sharper turn ends one stroke and starts another |
| `npr:pressure` | 0 | How much the width goes up and down, from 0 to 1 |
| `npr:wobble` | 0 | How far a line strays to each side |
| `npr:wobbleLength` | 50 | From one bulge of the wobble, or of the pressure, to the next |
| `npr:nibContrast` | 0 | 0 for a round nib, 1 for a flat one without a thickness |
| `npr:nibAngle` | 40 | Degrees from the horizontal, of the nib's long side |
| `npr:distanceWeight` | 0 | How much lines get thinner with distance. With 1, one twice as far is half as wide |
| `npr:fullDistance` | 0 | Where a line has its own width then, in the scene's unit. 0 is as far as the scene's middle |
| `npr:shapeWeight` | 0 | From -1 to 1: how much of the width a line loses by the shape of the surface |
| `npr:copies` | 1 | How often a line is drawn, up to 16 times. Without a wobble the copies lie on each other |
| `npr:seed` | 0 | Another number gives another wobble. One that changes with the frame makes lines boil |
| `npr:flatEnds` | false | Ends are cut off square |
| `npr:buildup` | false | Strokes that are not opaque get darker where they overlap |

- Wobble and pressure belong to the object and not to the frame. A line keeps its shape when the camera
  moves or a part of it gets hidden, lines that meet at a corner stay together, and each frame can be
  rendered by itself. Only outlines of round shapes change slowly while they slide over the surface.
- Gaps and ends still come and go when a line appears from behind something. A gap and what goes past a corner
  take at most a quarter of the line's length each, so a gap opens bit by bit.
- With `npr:distanceWeight`, a line close to the camera gets at most twice its width. Without a perspective
  nothing changes. If the scene grows or moves, so does its middle: `npr:fullDistance` keeps widths the same.
- `npr:shapeWeight` looks at how a surface turns away at its outline, and at the angle of a crease. Above 0, lines
  are thin where that is gentle: small details and sharp edges stand out, and shallow creases step back. Below 0,
  outlines are thin where a surface turns sharply, as if light came from the camera: large round forms get the
  weight, and edges keep theirs. Each [type](#line-styles) of line can have its own value.
- What counts as gentle depends on the picture: half of the effect is at a radius of 8 widths of the line. So
  the outline of a thing that is further away has less weight below 0.
- `GPen`, `BrushPen` and the three pencils use both weights: lines get lighter with distance, outlines have more
  weight on large forms, and shallow creases have less. For the same look at any distance set both to 0.
- Where lines of two objects lie on each other or go on into each other they are one stroke, in the picture
  as in an [SVG file](#svg-files).

## Ink that bleeds

`npr:bleed` lets ink run out of a line, as a fountain pen does on cheap paper. It is how far at most, as a multiple
of `npr:width`, up to 4. The border frays: wide bulges with thin threads that run out of them, paler further out.
`BleedingInk` in [styles/ink.usda](styles/ink.usda) has it.

- The line itself stays as it is, so picking finds it where it was.
- Nothing is simulated, and the [paper](#paper) makes no difference. The fraying belongs to a stroke and to the place
  in the picture, so it changes when an object moves.
- It is for the medium `ink` only. Watercolor has its own way to [flow](#watercolor).
- A line with `npr:flatEnds` runs out at its sides, but not at its ends.
- An [SVG file](#svg-files) has the line without it.

## Pencil

[styles/pencil.usda](styles/pencil.usda) has `Pencil`, `SoftPencil` and `PencilSketch`. They are used like the ink
styles above, and lie in the same folder. A style of your own needs one attribute, and goes well with those for
lines by hand:

| Attribute | Default | |
|---|---|---|
| `npr:medium` | `ink` | `pencil` |
| `npr:touch` | 0.6 | How hard the pencil is pressed: the part of the paper it touches in the middle of a line |
| `npr:darkness` | 0.88 | How dark one stroke gets at most. Less is a harder lead |

[styles/drymedia.usda](styles/drymedia.usda) has `Charcoal`, `Chalk` and `ColoredPencil`: the same medium with wider
lines, more pressure and other colors. It has `SmudgedCharcoal`, `Pastel` and `WaxCrayon` too, see
[below](#pastel-and-smudging). They want these [settings](#settings), and `npr:paper:show` draws the ground too:

| Style | `npr:paper:kind` | `npr:grain:size` | `npr:paper:color` |
|---|---|---|---|
| `Charcoal`, `SmudgedCharcoal` | `rough` | 3.5 | |
| `Chalk` | `plain` | 2.5 | `0.045 0.085 0.065`, or another dark one |
| `ColoredPencil` | `coldPressed` | 2.5 | |
| `Pastel` | `coldPressed` | 3.5 | `0.42 0.36 0.3`, or another in the middle |
| `WaxCrayon` | `plain` | 3.5 | |

- No texture lies over a line. The paper has a height, and the lead leaves something wherever that is high enough
  for the pressure. So light lines are grainy and heavy ones nearly solid, and the hollows stay white.
- Where a hand makes a line thinner, it is lighter too. Strokes that overlap get darker, up to a limit.
- The paper is one for the whole picture, so its values are [settings](#settings) and not part of a style. Like widths
  they are in pixels of a picture as high as the [reference](#picture-size), so a larger picture has the same
  grain under the same lines. The tone stays the same at any size.
- A line of 3 pixels is mostly grey. The grain begins to show at about 5 pixels, and is clear at 8.
- For a still, grain belongs on the paper. In motion, lines slide through it then. With `npr:grain:anchor = "line"`
  it moves with the lines, but more of the picture changes from frame to frame.
- An [SVG file](#svg-files) has no grain. A line by a pencil has its mean tone there.
- How fast the lead gets dark, and how its pressure falls to the sides, are not measured from real pencils yet.
  [spikes/pencil](spikes/pencil/README.md) has the tool for that.

## Pastel and smudging

A pastel is a soft stick of nearly pure pigment. It works as a [pencil](#pencil) does, with these differences:

- `npr:medium = "pastel"`. `npr:touch` is 0.75 and `npr:darkness` 0.97 unless a style says otherwise.
- It hides what it covers: a light color shows on a dark one, where a pencil finds no place any more.
- It presses as hard at its sides as in the middle, and grains in the stick leave streaks along a stroke.

What a pencil or a pastel left can be rubbed with a finger:

| Attribute | Default | |
|---|---|---|
| `npr:smudge` | 0 | How much of the dust is loose and spreads, from 0 to 1 |
| `npr:smudgeLength` | 1 | How far most of it gets, as a multiple of the line's width |

- What spreads is dust and not opacity. A line that looks solid holds more than it needs to, so it stays dark while a
  haze appears beside it. The haze fills hollows that the stick did not reach.
- Lines that are rubbed as much as each other, and are drawn after each other, are rubbed at once: their colors run
  into each other. What lies under them stays as it is.
- The haze has no depth and no id: picking finds the line.
- It spreads evenly to all sides. There is no finger that goes one way.
- An [SVG file](#svg-files) has no haze.

## Wax crayon

`npr:medium = "crayon"` is a hard stick that leaves a layer of wax:

| Attribute | Default | |
|---|---|---|
| `npr:touch` | 0.6 | How hard it is pressed: the part of the paper it touches |
| `npr:darkness` | 0.97 | How much of the paper the wax hides where it touches |
| `npr:relief` | 1 | How high the wax stands, up to 4. 0 lies flat, and no light falls on it |
| `npr:gloss` | 0.3 | How much it shines where it faces the light |

- It touches the bumps of the paper and nothing else, so a line is bright wax with holes in it. Their borders
  are sharper than the grain of a pencil.
- Wax fills the hollows. Where strokes cross, the next one finds more to stick to and leaves fewer holes.
- A color over another lets a little of it through. It takes the wax under it for that, not the paper: on a dark
  sheet a crayon has the color it has on a white one.
- Wax stands in lumps, which are lit as [paint](#paint) is.
- A finger does not smudge it, and a crayon does not push the wax that is there around or pick it up.

## Paint

[styles/paint.usda](styles/paint.usda) has `Oil`, `OilDryBrush`, `Impasto` and `Gouache`, which is the same paint
without a relief, a shine or streaks. They are used like the ink styles above, and lie in the same folder. A style of your own needs one attribute, and goes well with those for lines by
hand:

| Attribute | Default | |
|---|---|---|
| `npr:medium` | `ink` | Or `oil`. For `watercolor` see [below](#watercolor) |
| `npr:load` | 1 | How much paint the brush holds, up to 4. Below about 0.8 it leaves the hollows of the ground open |
| `npr:runOut` | 0 | How much of the paint is gone at the end of a stroke. At 1 most hairs give out before it |
| `npr:bristles` | 0.5 (0 for watercolor) | How unevenly the hairs hold paint, which makes the streaks along a stroke. 0 is an even coat |
| `npr:relief` | 1 | How high the paint stands, up to 4. 0 lies flat, and no light falls on it |
| `npr:gloss` | 0.15 | How much it shines where it faces the light |
| `npr:mixColor`, `npr:mix` | white, 0 | A second color on the brush that is not mixed through, and how much of it |

- No texture lies over a line. A brush is a row of 4 to 14 hairs, one for every 2.6 pixels of its width at the
  [reference height](#picture-size). How much paint a
  hair holds, and where it gives out, follows from where a pixel is on its stroke. Nothing flows and nothing is
  remembered, so a picture takes about as long as one by a pencil.
- A stroke is what [lines by hand](#lines-by-hand) make of a line: `npr:breakAngle`, `npr:extend` and the others
  apply. The brush is set down where a stroke begins and leaves more paint there. Each stroke is a coat that covers
  the ones before it.
- Paint has a body. What the brush pushes aside stands as a ridge along both borders of a stroke, and a wide brush
  leaves higher paint than a narrow one. Light falls on it from the upper left. Ink and pencil over it are not lit.
- Thin paint stays on what stands up of the ground and leaves the hollows open. That shows best on `canvas` with
  threads 5 to 8 pixels apart: see [Paper](#paper).
- Hairs show from a width of about 10 pixels.
- The hairs of a stroke are the same in the next picture if it begins on the same edge of the same shape. Where
  something in front cuts a stroke at another place, its streaks change: paint is for stills so far.
- An [SVG file](#svg-files) has no hairs and no light. A line has one color there, the mean of its two.
- A stroke does not take up the paint under it: oil paint does not flow here.
- Nothing here is measured from real paint.

## Watercolor

[styles/watercolor.usda](styles/watercolor.usda) has `Watercolor`, `WatercolorWet`, `WatercolorDryBrush`,
`InkWash`, black ink from a pointed brush, and `SumiE`, black ink from a round brush whose hairs part as it gets dry.
A style of your own:

| Attribute | Default | |
|---|---|---|
| `npr:medium` | `ink` | `watercolor` |
| `npr:color` | black | What an even wash of the pigment looks like on white paper |
| `npr:opacity` | 1 | How much pigment is in the water. Less is a paler wash, not a clearer one |
| `npr:load` | 1 | How wet the brush is. Below 1 it skips the hollows of the paper, the more the drier it is |
| `npr:runOut` | 0 | How much of the water is gone at the end of a stroke |
| `npr:bristles` | 0 | How much the hairs of the brush part where it gets dry, and how unevenly they hold pigment |
| `npr:granulation` | 0.5 | How much of the pigment sinks into the hollows of the paper. 0 stains it evenly |
| `npr:wetInWet` | false | Laid while the watercolor before it is still wet, so that the two run into each other |

- A brush leaves water with pigment in it. The water then flows, soaks into the paper and dries, in up to 320
  steps, and the pigment goes with it. Water dries first at the border of a wash and draws more water there, which
  leaves the dark line along a stroke's borders. Pigment settles more in the hollows of the paper.
- A coat is what is wet at one time: the lines of one style, which do not build up where they cross, and of the
  styles after it that have `npr:wetInWet`. A coat dries before the next one is laid, and the next one does not move
  it. Up to 8 pigments can be wet at one time; a ninth starts a new coat.
- With `npr:bristles` the brush leaves streaks of bare paper along a stroke, the more the drier it is: so it goes
  with a `npr:load` below 1 or with `npr:runOut`. The lines of such a style do build up where they cross, or the
  bare streaks of one would show in another. `SumiE` wants `plain` paper with a `npr:grain:size` of about 2.
- Dry pigment is a filter over the paper, not a cover: two coats give the color that both let through, yellow over
  blue a green. Each pigment absorbs and scatters light after Kubelka and Munk, with numbers that follow from
  `npr:color`.
- Watercolor lies under ink, pencil and oil paint, whichever is drawn first, and under them the sheet. With
  `npr:paper:show` the wash filters the light of the sheet as it is lit. Without it the picture stays clear, and a
  wash has the colors and the opacity that are right over `npr:paper:color`: over another ground it is a little
  off.
- It wants paper: `coldPressed` or `rough` with bumps 5 to 8 pixels apart ([Paper](#paper)), and lines from about
  10 pixels of width on. Watercolor always feels the sheet, also with `npr:grain:anchor = "line"`.
- It is slower than everything else here, and takes as long as the paper is wet. 60 lines of 1300 by 16 pixels
  take 1.8 s, where oil takes 0.03 s, and a sheet that is wet all over about 5 s for a coat at 1400 by 1400.
  A viewport stops a coat when the scene changes.
- It takes memory: 68 bytes for every pixel of the picture with one pigment, and 16 more for each further pigment
  that is wet at the same time. That is 130 MB at 1400 by 1400.
- All lengths in the water are pixels, so the same scene at twice the resolution has borders half as wide for its
  strokes.
- The same picture comes out each time, with any number of threads. Like paint it is for stills: where something
  in front cuts a stroke at another place, the wash changes.
- An [SVG file](#svg-files) has no water. A line there has its color, with `npr:opacity` as its opacity.
- A coat does not lift the dry ones under it, there are no back-runs to speak of, and nothing is measured from
  real pigments.

## Airbrush

[styles/spray.usda](styles/spray.usda) has `Airbrush` and `SprayCan`. A style of your own:

| Attribute | Default | |
|---|---|---|
| `npr:medium` | `ink` | `airbrush` |
| `npr:load` | 1 | How much paint arrives, up to 4 |
| `npr:softness` | 0.8 | The part of the width on which it gets thinner to the sides. 0 is a sharp border |
| `npr:speckle` | 0.1 | How much of the paint comes in drops |

- Nothing touches the [paper](#paper), so its grain does not show. The sheet is drawn under it all the same.
- No paint gets further than half of `npr:width` from the middle of a line, and little gets that far: lines look
  thinner than they are. Give them about twice the width they would have in ink.
- Each stroke adds to the ones before it, so corners and crossings are denser.
- Drops are about 2 pixels apart at the [reference height](#picture-size), or 9 % of a wide line's width. They belong to a stroke, not to an object: paint
  is for stills.
- Picking finds a line in all of its width.
- An [SVG file](#svg-files) has no soft border. A line has its mean tone there, in all of its width.

## Marks on surfaces

`npr:marks = "engraving"` on a prim draws parallel lines on it that get wider in the shadow, as on a copper plate. With `"hatching"`
there are short strokes, and more of them in the shadow, as in a drawing with a pen. With `"dots"` there are dots, and more and larger
ones in the shadow, as in a stippled drawing. With `"paint"` strokes of a brush [fill the surface](#paint), and with `"paper"` it is [cut out of paper](#cut-paper). It goes for all meshes below the prim, unless one says otherwise:

```usda
def Xform "Statue"
{
    token npr:marks = "engraving"
    token npr:marks:pattern = "crossed"
    rel npr:marks:style = </Styles/Burin>

    def Mesh "Base"
    {
        token npr:marks = "none"
    }
}
```

Seven looks come with the renderer, in [styles/marks.usda](styles/marks.usda), with lines that go with the marks: `Engraved`,
`Woodcut`, `Inked`, `PenHatched`, `CharcoalHatched`, `Stippled` and `Scratchboard`. Reference one, or pick it
[in usdcc](#styles-in-usdcc):

```usda
def Xform "Statue" (
    prepend references = @marks.usda@</Engraved>
)
```

![A small scene in the seven looks: fine crossed lines, bold ones with black, a brush with black, strokes of a pen, strokes of charcoal, dots, and pale lines on black](docs/looks.jpg)

`Scratchboard` needs a dark ground: that of a host, or `npr:paper:show` with `npr:paper:color = (0.01, 0.011, 0.014)`.

`npr:marks:fill` fills the darkest places with the ink of the marks, as the large areas of black in a comic or a woodcut:

![The same scene with black shadows and a line of paper between them: engraved lines, a brush, dots, and charcoal](docs/black.jpg)

`npr:marks:gap = 3` leaves the light lines in there, where one dark thing covers another.

![A small scene with engraved lines, crossed ones, wide ones in charcoal, and pale ones on a dark ground](docs/marks.jpg)

![The same scene with hatching: plain, crossed, in charcoal, and pale on a dark ground](docs/hatching.jpg)

![The same scene with dots, dark ones on paper and pale ones on a dark ground](docs/dots.jpg)

![Nine balls of different materials, from white to nearly black, with lines and with dots](docs/materials.jpg)

`npr:marks:along = "curvature"` lets lines and strokes go around a form, whichever way it turns:

![A ring, a bent tube, a twisted band, a vase, a cloth, an egg and a cube: with lines along planes, with lines around their forms, and with strokes around them](docs/form.jpg)

![A figure at three moments of its walk, with lines and with dots that stay where they are on it](docs/walk.jpg)

| Attribute | Default | |
|---|---|---|
| `npr:marks` | `none` | `none`, `engraving`, `hatching`, `dots`, `paint` or `paper` |
| `npr:marks:style` | | A relationship to the `LineStyle` of the pen, in any medium. Its width is that of a mark at its widest. Without a style it is dark ink, as wide as suits the spacing |
| `npr:marks:pattern` | `plain` | `crossed` adds a second layer of lines or strokes in the shadow |
| `npr:marks:tone` | `shadow` | With `light` marks are widest in the light: for a pale pen on a dark ground |
| `npr:marks:spacing` | 9 | Pixels at the [reference height](#picture-size) from one line to the next. Where it is darkest strokes are 0.62 times as far apart, and dots half as far |
| `npr:marks:axis` | (0.28, 0.9, 0.33) | The direction across the lines, in the space of the object: each is where a plane cuts through it |
| `npr:marks:along` | `planes` | With `curvature` engraved lines and strokes go the way that a surface is bent the most, as rings around a limb. With `across` they go at a right angle to that, along the limb. Dots always go by the planes |
| `npr:marks:material` | 0.5 | How much a dark material makes the tone darker: from 0, where all objects look like plaster, to 1. For paint and paper it is how much of its color there is, and all if nobody says it |
| `npr:marks:fill` | 0 | How much of all tones is filled, from 0 for none to 1 for all. With 0.4 what is darker than 0.6 is solid ink, or what is as light as that if `npr:marks:tone` is `light` |
| `npr:marks:gap` | 0 | Where something filled covers something else that is filled: pixels at the reference height that stay paper beside its outline, 50 at most |
| `npr:marks:detail` | 0.5 | For [paint](#paint): how much the smaller brushes do, from 0 to 1 |
| `npr:marks:sheets` | 3 | For [cut paper](#cut-paper): how many tones there are, 1 to 8, if there are no colors for them |
| `npr:marks:shadow` | 6 | For cut paper: how far a shadow falls, in pixels at the reference height. 0 for none |
| `npr:marks:curl` | 0.3 | For cut paper: how much edges bend up, from 0 to 1 |
| `npr:marks:colors` | | For [paint](#paint) and [cut paper](#cut-paper): the colors from shadow to light in place of that of the material, 8 at most. With an empty list it is the material's again |
| `npr:marks:brush` | `strokes` | For [paint](#paint): `strokes` of a brush, small `touches` of purer colors, or broad slabs from a palette `knife` |
| `npr:marks:variety` | 1 | For paint: how much the color of one stroke differs from the next, from 0 to 2. For touches it is how pure their colors are |
| `npr:marks:pigments` | | For paint: what is on the palette, 8 colors at most. All others are mixed from up to three of them. With an empty list there is any color |
| `npr:marks:shades` | true | Whether the prim throws shadows on what has marks. Turn it off for the dome of a sky |

- Marks are fixed to the object, so they stay where they are when the camera moves. When it gets closer, others come in between.
- Dots are spread evenly over the object. On a ground that is seen from low down the picture squeezes that, so they stand in short
  chains there. Where something round turns from one axis of the object to another, two may touch.
- Lines and strokes get wider towards what is filled and run into it. Objects with the same pen are filled as one, so where two
  dark ones meet only a line of another color shows between them. `npr:marks:gap` leaves a line of paper there, around the one in
  front. An object has none in itself, such as at the edge between two dark walls of a house.
- Dots suit ink. The grain of a soft medium such as charcoal is as large as they are, and needs a larger `npr:marks:spacing`.
- There is one light, from the upper left of the picture. For a moving camera give it a direction in the world with
  `npr:marks:light` on the `RenderSettings`, or shadows move over the objects. The lights of the stage do nothing.
- Everything throws shadows, also what has no marks itself, but for what is clear.
- What has a dark material is darker, by the color of its `UsdPreviewSurface`, `standard_surface`, OpenPBR or `surface_unlit`, or of a
  mix of them. A texture counts with the mean of its light, so a pattern on it does not show. Without a material a mesh is white, and
  so is one whose material can't be read, with a warning.
- Marks lie under all lines, and under smoke. A click on one [picks](#picking) its object.
- There are none in mirrors, on what is seen through a clear surface, or on hidden parts.
- A mesh that changes its shape keeps its marks in place, as they go by where its points are at rest: what its primvar `Pref` or
  `rest` says, or else the points that its skeleton or its blend shapes start from, or else where its points are first in the file.
  If its faces change with time they need such a primvar. Without one there is a warning, and marks swim over it.
- So a figure whose arms are stretched out at rest has the lines on them that suit them there: with the usual axis, along its arms.
- Where a round surface only touches a plane, engraved lines are rings. Another `npr:marks:axis` moves them elsewhere. Strokes turn
  there and go straight on, so a flat side that faces along the axis has strokes, too, and no engraved lines.
- With `npr:marks:along = "curvature"` lines model a form: they go around an arm, a neck or a branch. Where nothing is bent, and on a
  ball, they are those of the planes. A small ball beside something larger, such as an eye, has the lines of what is around it. Finding
  them takes time once for each mesh: about 1 s for 100,000 points. Those of a subdivision surface come from its cage, so they stay as
  they are when it gets finer. A part with more than 300,000 points has the lines of the planes.
- A stroke is as dark as the mean of its place, so a shadow has a looser border than with engraved lines, but none goes over a sharp edge.
- They take time. The picture above is drawn in 0.06 s at 1200 by 800, and in half of that as a [preview](#preview). A scene of
  283 meshes takes 0.44 s at 1600 by 588 instead of 0.19, and about 0.4 as a preview.
  Dots take as long as lines, and 0.05 s more in the first picture. Hatching takes 0.05 s more in each.
- An [SVG file](#svg-files) has them in a group `marks`.
- The render stats have their number as `surfaceMarks`.

[The plan](docs/marks-on-surfaces.md) says how they are found and what is to come.

### Paint

`npr:marks = "paint"` fills a surface with strokes of a brush, in the color of its material and in the light. Shadows are cool and light is
warm, and each stroke is mixed a bit differently:

```usda
def Xform "Still life"
{
    token npr:marks = "paint"
    token npr:marks:along = "curvature"
    float npr:marks:spacing = 7
}
```

![A ring, a bent tube, a twisted band, a vase, a cloth, an egg and a cube painted: in oil, with the widest brush alone, in chalk, and in flat paint with ink lines](docs/paint.jpg)

Seven looks come with the renderer, in [styles/painting.usda](styles/painting.usda): `OilPainting`, `GouachePainting`, `PosterPaint`,
`TintedDrawing`, and [three more](#touches-knife-and-pigments) with another brush or fewer colors. Reference one, or pick it [in usdcc](#styles-in-usdcc):

```usda
def Xform "Still life" (
    prepend references = @painting.usda@</PosterPaint>
)
```

![A small scene in the first four looks: thick oil paint, broad flat strokes, four colors with a dark outline, and flat tones below the lines of a pen](docs/painting.jpg)

`PosterPaint` says four `npr:marks:colors` from shadow to light, which take the place of those of all materials:

```usda
color3f[] npr:marks:colors = [(0.022, 0.035, 0.1), (0.42, 0.075, 0.07), (0.88, 0.4, 0.09), (0.94, 0.83, 0.58)]
```

Each has as much of the light as the others, and strokes are only a bit lighter or darker than it. The side away from the light still gets a
third of it, so the darkest color is where things are close to each other. A prim below can have other colors, so that objects stay apart.

There are three brushes. The smallest is as wide as `npr:marks:spacing`, and the others are twice and four times as wide. The widest covers
all. The others work where the light changes, beside edges, and here and there: `npr:marks:detail` says how much. The smallest goes along
the border of an object, so that it is clean. With 0 there is only the widest brush, which leaves the border torn.

- Without a style it is oil. `npr:marks:style` takes any other medium, with its numbers: `npr:oil:relief = 0` looks like gouache. Chalk
  and crayon leave some of the paper between strokes. In watercolor there are only flat tones, as strokes would get darker where they overlap.
- A color that the style says is used in place of that of the material. Its width is not used.
- `npr:marks:pattern`, `tone`, `fill` and `gap` do nothing to paint. All else goes for it as for other marks: strokes are fixed to the
  object, bend with it, and go by the same light.
- A [texture](#textures-in-paint) is painted from place to place.
- While the camera or the light moves, or a mesh bends, strokes stay in their places on the object. New ones grow from a dab, and others shrink
  until they are gone. For a moving camera give the [light](#marks-on-surfaces) a direction with `npr:marks:light`, or all shadows move with it.
- Lines lie over it. Objects that are painted without them need a style with `npr:show = false`.
  [Fur](#fur-without-a-groom) on such an object needs `npr:show = true` in its own style.
- The grain of the paper, which paint feels, begins at the corner of a picture. For one that is drawn in tiles use `npr:grain:anchor = "line"`.
- It takes more time than other marks. The first picture above is drawn in 0.33 s at 1100 by 1100, and a scene of 283 meshes in 1 s at
  1600 by 588. A [preview](#preview) takes about two
  thirds of that, as it looks for strokes on every second pixel, unless there are other marks as well.

- So a viewport shows a rough picture first, if the last whole one took longer than `npr:paint:roughAfter`: half as fine, and without the
  smallest brush. While the camera moves, or an animation plays, there are only rough ones, and the whole one is drawn once it rests.
  Lines and other marks are as rough in them. Files and final renders have none, nor have pictures with a full-frame style.

#### Textures in paint

![A vase, a picture of hills, a face on a ball, a checkered floor and a cloth, all with textures: in oil on the left and in watercolor on the right](docs/paint-texture.jpg)

Each stroke takes the color of the texture from where it begins, mixed from about half the width of its brush. It ends where the color
changes much, and smaller brushes come to such places. So a small `npr:marks:spacing` shows more of a pattern, and what is finer than the
brushes becomes one color. The ground below, which is all there is in watercolor, has up to eight colors of each texture.

- Materials say their color as for [other marks](#marks-on-surfaces), which count a texture with its mean. Where they multiply or mix
  textures, paint does so at each place, if all of them lie on the object in the same way. Otherwise each counts with its mean.
- A mesh without the texture coordinates has the color at the `fallback` of their reader, and a round `Sphere`, `Cylinder` or the like the mean.
- Images are read with up to 1024 pixels along a side. Larger ones are made smaller.
- It takes longer the busier a texture is.

[The plan for it](docs/paint-on-surfaces.md) says how strokes are found.

#### Touches, knife and pigments

![A house, a ball, a tank and a ring: in small touches of pure colors, with a palette knife, mixed from four pigments, and the same left unfinished](docs/paint-looks.jpg)

- `DivisionistPainting` has `npr:marks:brush = "touches"`: small ones, each of one of four hues around the color of the material. Together they
  are that color, so from far away the picture looks as with any other brush. `npr:marks:detail` does nothing to them.
- `KnifePainting` has `"knife"`: straight slabs with square ends, scratches in place of hairs, and a ridge where the knife was pushed and lifted.
- `FourPigments` has four `npr:marks:pigments`: white, ochre, vermilion and black. Colors are mixed as paint is, not as light: a little black
  darkens much white, and where nothing blue is on the palette, a cool gray stands for blue.

These go with each other, with `npr:marks:colors`, which are mixed from the pigments as well, and with any medium of a style.

#### Left unfinished

`npr:paint:unfinished` on the `RenderSettings` leaves that much of a picture open, around `npr:paint:focus`. Toward the outside the small brushes
stop first, and then the wide one. What is left is the paper, and the lines of objects that have some, as an underdrawing. So
give it a [paper](#paper) in the color of bare canvas.

It goes by the picture and not by the objects: they move in and out of the finished part. In tiles that have a projection of their own, each tile
has its own finished part.

### Painting over a frame

![A painted frame with a star, a face, flowers and stripes, and three frames that follow it](docs/paint-over.jpg)

Paint over one frame of a shot by hand, and the others follow. What you paint on an object stays on it, also while it bends:

```
python tools/paint_over.py shot.usda --frame 12 --camera /Camera
```

That makes a folder `shot_paint` with the picture `frame.png`, its key `frame.key` and a stage `over.usda`. Paint over the picture in any program,
save it in the same size, and render the stage. The stage only adds two settings:

```usda
def RenderSettings "Settings"
{
    asset npr:paintOver:image = @frame.png@
    asset npr:paintOver:key = @frame.key@
}
```

- The painted frame comes back as it was painted.
- What it does not show is filled with patches of the paint of the same object. Shadows move: where one was there is paint from the light, and where
  one gets to there is paint from a shadow. Give the [light](#marks-on-surfaces) a direction with `npr:marks:light`, which the key keeps.
- Choose a frame that shows as much as possible. An object that is not in it stays as it is drawn, with its own look.
- The painting lies over all lines and marks: those it needs are in it. Where it is clear, the picture is.
- A mesh that bends needs the same points in the same order in all frames, or a primvar `Pref` or `rest`, as for
  [marks](#marks-on-surfaces). Motion, hair and smoke in the painted frame are part of what is behind them.
- Strokes beyond the border of an object do not go along with it.
- Paint a key again when the model has changed. A file that can't be used gives a warning, and the picture is drawn without it.
- SVG files have no painting, and a [full-frame style](#full-frame-styles) takes it for lines.

[The plan for it](docs/paint-over.md) says how places are found.

### Cut paper

`npr:marks = "paper"` cuts what is seen out of colored paper. Each object is a sheet, and each tone of its light another one on top of that. They
throw shadows on what is below, show the white core of the paper where they are cut, and bend up a little at their edges:

```usda
def Xform "Still life"
{
    token npr:marks = "paper"
    float npr:marks:spacing = 9
    int npr:marks:sheets = 3
}
```

![A vase, a picture of hills, a face on a ball, a checkered floor and a cloth out of paper: in three tones, in one with large shadows, in five blues and yellows, and as the lines along which it is cut](docs/cut-paper.jpg)

Three looks come with the renderer, in [styles/paper.usda](styles/paper.usda): `CutPaper`, `PaperCollage` and `PaperTheatre`.

- `npr:marks:spacing` is the smallest thing that the scissors cut. Borders get simpler the larger it is, but what is thin as a whole, such as a
  pole, stays.
- The nearer one of two objects lies over the other as a whole, as most of the places where they meet have it. A part of an object that is seen by itself,
  such as a leg before the other one, is a sheet of its own. An arm that is joined to what it covers is not: an outline shows it.
- Each color of a [texture](#textures-in-paint) is a sheet, too, with up to eight of them, and specks go to the color around them.
- `npr:marks:colors` takes the place of the materials' colors, with one sheet for each. Objects of the same colors only stand apart by their shadows, so
  give some of them others.
- A color that `npr:marks:style` says is that of the paper. The [paper](#paper) of the picture is the one that sheets are cut from, with its grain.
- There are no lines unless a style has them. They lie on the paper. `npr:marks:pattern`, `tone`, `along`, `axis`, `detail`, `fill` and `gap` do nothing.
- The lowest sheets throw their shadows on what the picture is laid on, which is clear without `npr:paper:show`.
- Sheets are calm in motion. Give the [light](#marks-on-surfaces) a direction with `npr:marks:light`, or their tones move with the camera.
- A picture that is drawn in tiles can have another order of sheets in each, and no lens blurs them.

In an [SVG file](#svg-files) every sheet is a filled shape, in a group for its object and color. With `npr:svg:cuts` on the `RenderSettings` the file is for a
plotter or a laser. It has a layer for each sheet, from the lowest to the highest, with one thin path in its color and nothing else. Sheets go on below those
over them, to be glued there, and have no hole that nobody would see.

[The plan for it](docs/cut-paper.md) says how sheets are found.

## Strands

A `BasisCurves` prim is drawn as lines: each curve is one, in the [style](#line-styles) of its prim, and surfaces hide it as they
hide other lines. That suits wires, ropes and whiskers. A groom of hair or fur has many thousands of curves, and all of them
together are a black shape. So of a prim with more than 2,000 curves a few are drawn that stand for all: more where the surface
they grow on turns away from the camera and where it is in the shadow, and hardly any in the light.

![An animal whose fur is 30,000 curves, all of them drawn, and drawn with a choice of them](docs/strands.jpg)

Above, the same 30,000 strands: every one on the left, and a choice on the right.

```usda
def BasisCurves "Fur"
{
    rel npr:style = </Styles/Hair>
    token npr:strands = "chosen"
    float npr:strands:spacing = 4
}
```

What a prim says goes for all curves below it, unless one says otherwise.

| Attribute | Default | |
|---|---|---|
| `npr:strands` | `auto` | `all` draws every curve, `chosen` a few of them, `flow` and `locks` are for [long hair](#long-hair), and `none` draws nothing. `auto` is `all` for a prim with 2,000 curves or fewer, and `chosen` for one with more |
| `npr:strands:spacing` | 6 | Pixels from one chosen strand to the next where all of them are wanted, in a picture as high as the [reference height](#picture-size). Smaller is more strands |
| `npr:strands:shadow` | 0.8 | How many strands are chosen where it is dark, against those at the rim. With 0 there are only those at the rim |
| `npr:strands:coat` | 0.25 | How far behind the nearest strand the end of one from the far side still shows, as a part of its own length. With 0 only surfaces hide strands |
| `npr:strands:lockSize` | 0.018 | For [locks](#locks), how far strands are from the middle of theirs, in the mean, as a part of their length. Smaller is more locks |
| `npr:strands:color` | `style` | The color of the lines: that of their style, or with `own` [that of the strands](#the-color-of-the-strands) |
| `npr:strands:shade` | 0.3 | With `own`, how much of the strands' light lines have. With 1 they are as light as the strands, and with 0 black |

- They are authored lines: `npr:style` on the prim or above it is their style, `npr:authored:style` goes before it, and the settings
  for authored lines count. A style [by hand](#lines-by-hand), a pencil or a brush draws them as it draws other lines.
- A strand is as wide as its curve's `widths` are in the picture. Where it starts it is at least as wide as its style, and from
  there it gets thin as the curve does, so fur that is far away is still seen. Curves without `widths` are as wide as their style.
- How many strands are chosen goes by how large the fur is in the picture, and not by how many the groom has: about 2,800
  above, of which 1,700 are seen, from 30,000 strands or from 300,000.
- Every strand has a number of its own, and is drawn if that is below the part of the strands that are wanted where it starts. So
  the next picture has the same ones, and when the animal turns by 2 degrees, nine of ten stay. The others come and go at once.
- Nothing says which surface a strand grows on. How much of it is a strand's own is found from how close together the strands
  start, and which way it faces from the surface that the strand starts on, or from the strand itself if there is none.
- A strand that starts beside the picture or behind the camera is chosen in the same way, for where it comes into the picture.
- The light is that of [marks](#marks-on-surfaces), `npr:marks:light`, and what has `npr:marks:shades = false` throws no shadow on fur.
- The coat is how far away the nearest strand is at each pixel, from all strands and not only the chosen ones. It hides the strands
  that start on the far side, which would show where the skin is thin or where there is none, as on a tail. A strand of the near
  side is drawn down to where it starts, under the tips of the others. Wires have no coat.
- The surface below keeps its own lines. A style with `npr:show = false` on it leaves the strands alone.
- Curves may be `linear` or `cubic`, with the bases `bezier`, `bspline` and `catmullRom`, and `nonperiodic`, `periodic` or `pinned`.
  A smooth one is straight pieces, one for every 12 degrees that it turns.
- They work in point instancers and native instances. A click [picks](#picking) the prim, and `elementId` is the number of the curve.
- An [SVG file](#svg-files) has them with its other lines.
- A picture of the animal at 1000 by 1000 takes 0.12 s with a choice, of 30,000 strands or of 300,000, and 0.53 s with every
  one of 300,000. Of that the choice and the coat are 0.06 s for 300,000 strands, and 0.19 s for a million.
- The render stats have `strands`, `strandsDrawn` for those that were chosen, and `strandStrokes` for what is seen of them.
- Some grooms are written as short pieces, one curve each. Of a prim with more than 2,000 curves these are strands again if at least
  half of the curves start at a point of the curve before them. `elementId` is the number of a strand's first curve then.

A mesh that has no groom can have [tufts](#fur-without-a-groom) instead. [The spike](spikes/fur/README.md) compares the two.

### Long hair

`chosen` goes by the skin below a strand, which suits short fur. Long hair hangs far from its skin. With `npr:strands = "flow"` its
lines come from a picture of all strands: a border around the hair, a line where a lock hangs before deeper hair, and thin lines along
the strands where it is dark:

![Five tresses, from straight to ringlets, and three furry creatures: as lines alone, and with the lines over a render](docs/hair.jpg)

```usda
def BasisCurves "Hair"
{
    rel npr:style = </Styles/Hair>
    token npr:strands = "flow"
}
```

The lines lie on the strands that a render shows, so they go well over a picture of another renderer, as in the lower row. Black is
hard on light hair there. Lines in [the color of the strands](#the-color-of-the-strands), and a bit thinner, look better.

- `npr:strands:spacing` is how much room lines have, and `npr:strands:shadow` how many there are along the flow where it is dark. With
  0 there are only the border and the edges of locks. `npr:strands:coat` does nothing.
- Hair hides the lines of what is behind it, such as the ears, the neck and [marks](#marks-on-surfaces). A click on hair
  [picks](#picking) its prim also where there is no line.
- Lines are drawn on up to 2,000 strands of a prim, which are spread over the hair by how it is at rest. They are the same ones in
  every frame, and from far away the first few of them. So lines stay on the hair while it swings: of those on our test hair 1 to 5 % of
  the ink is gone in the next frame. No frame depends on another, so a farm can draw them in any order.
- Where hair is at rest is what the primvar `Pref` or `rest` says, or else the points that its skeleton starts from, or else
  where its points are first in the file.
- The light is that of marks, `npr:marks:light`. It shades hair by the way the strands go. Shadows that something throws on the
  hair add no lines.
- A gap in the hair has a border unless it is small, less than about 100 pixels around.
- A close-up shows fewer lines for its size, as there are no more than 2,000 strands to draw them on.
- It takes about as long as `chosen`, up to twice as long where hair fills the picture: 0.14 s at 1920 by 1080 for 11,652 strands. The
  strands to draw on are found once, in the first picture.
- `auto` never takes `flow` or `locks`. It is worth a try for fur as well: the creatures above have it.

[Another spike](spikes/hair/README.md) compares this look with one from whole locks.

### Locks

`npr:strands = "locks"` draws long hair as an artist would block it in: the outlines of whole locks, and a few lines along them where
it is dark. This suits lines alone best, and curls and shaggy fur:

![Five tresses, from straight to ringlets, and three furry creatures, drawn by their locks: as lines alone, and in the color of the hair over a render](docs/hair_locks.jpg)

```usda
def BasisCurves "Hair"
{
    token npr:strands = "locks"
    float npr:strands:lockSize = 0.018
}
```

- Strands that lie close together all along their way are a lock. That is found once, where the [hair is at rest](#long-hair), so locks
  stay the same while the hair moves. Short hair has smaller locks than long hair, so a fringe has its own. No prim has more than 400.
- In every frame a lock is a tube around its strands, as wide and as flat as they are spread, with a point at its end. Its outline is
  drawn where what is beside it lies deeper. The border of the hair goes only where no such outline is near, as at the crown.
- It is about as steady as `flow`: of the ink on our test hair 1 to 4 % is gone in the next frame.
- `npr:strands:spacing` is the room of the lines along locks, and with an `npr:strands:shadow` of 0 there are only outlines.
  The rest is as with `flow`: what the hair hides, [picking](#picking) and the light.
- A lock that the wind tears apart becomes a wide tube, and a braid loses its weave, which `flow` shows. Over a render `flow` is often
  the better look, as its lines lie on the strands that are seen there.
- It takes more time than `flow`: for 11,652 strands some 0.3 s a picture at 1920×1080.

### The color of the strands

With `npr:strands:color = "own"` lines have the color of their strands in place of that of their style, however strands are drawn.
It may be said on any prim above them, so that each groom below gets its own:

![Three tresses and a striped creature: lines in a dark tone of each over a render, and in its full color alone](docs/hair_color.jpg)

```usda
over "Grooms"
{
    token npr:strands = "flow"
    token npr:strands:color = "own"
    float npr:strands:shade = 0.3
}
```

The left side has a shade of 0.3, and the right side 1.

- The color is what the material says: that of its surface, or of a mix of surfaces. Hair of MaterialX (`chiang_hair_bsdf`) says how
  much light it takes away instead, and the color is what it lets through.
- A material may mix it from what the curves have for each strand, such as a random number or how far along the strand it is. It is
  worked out for each strand then, also along it. That goes for the nodes of MaterialX that do math, change or mix colors, or read
  primvars and textures. Noise is not among them.
- Else, as with a node that is not known or where the curves have none of what the material asks for, it is the `displayColor` of the
  curves, which may also change from strand to strand and along them. Without it a texture of the material counts with its mean. If
  there is nothing, lines keep the color of their style.
- A line of long hair changes its color on the way, as its strands do. So does the border. A line of the other looks has a single
  color, that of the middle of its strand.
- The light of the scene changes nothing: it is the color of the hair, not of the render.

## Fur without a groom

`npr:fur = "tufts"` on a prim draws fur on the meshes below it that have no strands of their own. Short strokes are made up on the
skin: many where it turns away from the camera and where it is dark, and hardly any in the light.

![An animal without hair as plain lines, then with tufts at its rim, then with tufts at its rim and in its shadow](docs/tufts.jpg)

The same meshes three times: with no fur, with `npr:fur:shadow = 0`, and as it is by itself.

```usda
def Xform "Bear"
{
    token npr:fur = "tufts"
    rel npr:fur:style = </Styles/Pen>
    float npr:fur:length = 0.08

    def Mesh "Body"
    {
        vector3f[] primvars:npr:fur:direction = [...] (interpolation = "vertex")
        float[] primvars:npr:fur:length = [...] (interpolation = "vertex")
    }
    def Mesh "Nose"
    {
        token npr:fur = "none"
    }
}
```

What a prim says goes for all below it, unless one says otherwise.

| Attribute | Default | |
|---|---|---|
| `npr:fur` | `none` | `tufts` draws them, and `paint` [paints the fur](#painted-fur) |
| `npr:fur:style` | | A relationship to the [style](#line-styles) of the tufts. Its width is that where a tuft starts. Without it they are authored lines in the style of their mesh |
| `npr:fur:length` | 0 | How long the fur is, in the units of the mesh. A tuft is never shorter than 9 pixels of a picture as high as the [reference height](#picture-size), so with 0 all are that short |
| `npr:fur:direction` | (0, -1, 0) | The way the fur is combed, in the space of the mesh. It is laid along the surface at each place |
| `npr:fur:lift` | 0.35 | How much a tuft stands off the skin where it starts: 0 lies flat, and 1 stands straight up |
| `npr:fur:spacing` | 6 | Pixels from one tuft to the next where all of them are wanted, at the reference height. Smaller is more tufts |
| `npr:fur:shadow` | 0.8 | How many tufts there are where it is dark, against those at the rim. With 0 there are only those at the rim |
| `npr:fur:skin` | `false` | Whether a mesh with fur keeps its outline and its other lines |

- A mesh can say the length, the direction and the lift for each of its points, as primvars with the same names. They go before the
  attributes. Where the length of the primvar is 0 the skin is bare. Values for each face or each corner become their mean at
  each point.
- A tuft bends towards the direction as it was given, and that need not lie along the surface. Nothing says which way is down on a
  stage, so fur does not hang by itself: a little of "down" in the direction makes it.
- How many tufts there are goes by how large the fur is in the picture, and not by how fine the mesh is. The animal above has 1,417
  strokes at its rim, and 2,997 with those in the shadow.
- Places are fixed to the object at rest, and not to its triangles. So they stay when the camera turns, when a curved surface gets
  finer triangles, and when a mesh bends. Closer up more come between them. On a ball in the tests 98 % are the same
  after a turn of 2 degrees, and all stay when the camera comes closer.
- Where the points of a mesh are at rest is found as for [marks](#marks-on-surfaces): from its primvar `Pref` or `rest`, its skeleton or
  its blend shapes, or else from where they are first in the file.
- The light is that of marks, `npr:marks:light`, and what has `npr:marks:shades = false` throws no shadow on fur.
- It works on polygon meshes, on subdivision surfaces, whose primvars are refined with them, and on the round shapes of USD, such as
  `Sphere`. Those have no points of their own, so the attributes alone count for them.
- It works in point instancers and native instances. A click [picks](#picking) the mesh, and `elementId` is the face that a tuft is on.
- An [SVG file](#svg-files) has tufts with its other lines.
- While the camera turns, a picture of the animal at 1200 by 1200 takes 13 ms on a Mac with 18 cores. One of a ball with 10,800
  strokes takes 13 ms if the ball has 10,000 triangles, and 60 ms if it has two million, which are 12 ms without fur. So a curved
  surface that is made very fine costs more with fur, and a [preview](#preview), which makes it coarser, helps there.
- The render stats have `tufts` for those that were chosen, and `tuftStrokes` for what is seen of them.

### Painted fur

`npr:fur = "paint"` paints the fur: strokes of a brush all over the skin, each in the color that the skin has where the stroke starts,
and in the light there. A stroke lies over the start of the next one, as the hairs of a coat do:

![An animal as paint on its skin, then with painted fur on it, then its head from close by](docs/fur_paint.jpg)

```usda
def Xform "Raccoon"
{
    token npr:marks = "paint"
    token npr:fur = "paint"
    float npr:fur:length = 0.2
    float npr:fur:widest = 0.09
}
```

The length, the direction and the lift are as for tufts, also as primvars. `npr:fur:spacing` and `npr:fur:shadow` do not count. These
are for paint alone:

| Attribute | Default | |
|---|---|---|
| `npr:fur:cover` | 2.5 | How many strokes lie over a place of the skin, up to 8. More of them close the gaps between them |
| `npr:fur:width` | 0.42 | How wide a stroke is, as a part of its length, from 0.05 to 2 |
| `npr:fur:widest` | 0 | A stroke is at most this wide, in the units of the mesh, so that long fur is locks and not leaves. With 0 its length alone says how wide it is |
| `npr:fur:variety` | 1 | How much one stroke differs from the next in its color and its tone, up to 2. With 0 each has just the color of the skin and the light at its place |
| `npr:fur:shade` | 1 | How dark the shadow is that something throws on the fur. With 0 there is none, and the fur is dark only where it is turned away from the light |
| `npr:fur:shade:soft` | 1 | How soft the border of such a shadow is, up to 8: a stroke has the shadow of so many times its own size of skin. With 0 it is that at its root, and a stroke is in the shadow or it is not |
| `npr:fur:overlap` | 0.3 | How much of half its width a stroke may lie over something else that is in front of it. With 0 it stops where it touches that, and with 1 only its middle is asked |

- Paint the skin as well, with [`npr:marks = "paint"`](#paint-1). The fur alone leaves small gaps, and the skin shows in them.
- The color is that of the material, or of its texture at the place, as for paint on surfaces. The light is that of marks,
  `npr:marks:light`. Shadows are cool and light is warm, and no two strokes are mixed quite alike. `npr:fur:variety = 0` mixes them all
  alike, so that a coat of one color is smooth.
- What is between the fur and the light throws a shadow on it, unless it has `npr:marks:shades = false`. A stroke is as dark as the skin
  around it is in that shadow, so the border of the shadow is soft. `npr:fur:shade:soft` says how soft, and `npr:fur:shade` how dark the
  shadow is.
- There are as many strokes as cover the skin that often, so larger ones are fewer. The animal above has 2,308 on a skin of 2,139
  strokes. A stroke is never shorter than 16 pixels of a picture as high as the [reference height](#picture-size): far away an animal has
  fewer strokes, which are larger for its size, and it still looks like fur.
- Long fur on a thin part, such as a tail, is a few large leaves. `npr:fur:widest` makes them narrower and more.
- Painted fur lies over the marks and the paint on surfaces, and under all lines. With `npr:fur:skin` the skin keeps its outline.
- `npr:fur:style` says the medium and its numbers, and a color in place of that of the skin. Its width does not count. Without a style it
  is oil paint that lies flat, like gouache. A stroke is laid in three pieces: paint that stands up (`npr:oil:relief`) or a brush that runs
  out shows them.
- All skins with the same style are laid together, the farthest piece first, so that a head lies over the body behind it. Skins with
  different styles are laid one after the other.
- Places are those of tufts, so they stay on the object: of the strokes above 98.7 % are the same after a turn of 2 degrees, and those
  that go are small.
- A stroke stops where another object hides it, and also where it would lie over one with more of its width than
  `npr:fur:overlap` lets it. So something small in front of the fur, such as an eye or a strap, stays free of it. The skin of the fur
  itself does not count: strokes reach over its own rim as before. Fur that grows right beside such an object still starts there, and a
  primvar `npr:fur:length` of 0 around it leaves the skin bare.
- Strokes have clean borders, and the light is the one light of marks, not the lights of the scene.
- An [SVG file](#svg-files) has them as filled shapes, each in its mean color.
- Finding the 2,308 strokes takes 0.018 s on a Mac with 18 cores. Of that 0.007 s is asking what lies before their sides, which
  `npr:fur:overlap = 1` leaves out. The picture above at 1200 by 900 takes 0.08 s, of which the paint on the skin is 0.06 s.

[A spike](spikes/painted_fur/README.md) shows how this came about, and what the order of the strokes does.

## Volumes

A `Volume` prim with an `OpenVDBAsset` is drawn as smoke is in a comic. By itself it gets lines: its border is an `outline`,
and the borders between its light, its middle tone and its shadow are `crease`s. They have the [styles](#line-styles)
of those. With `npr:volume:fill = "shapes"` each tone is also an area of one color, and with `"strokes"` it is painted
with [strokes of a brush](#strokes-of-smoke). There are [layers, facets and mist](#layers-facets-and-mist) too. Over any of
that go [marks of a pen](#marks-on-smoke), and the smoke can [end in other ways](#edges-of-smoke). All of it can be combined:

```usda
def Volume "Smoke" (prepend apiSchemas = ["LineVolumeAPI"])
{
    token npr:volume:fill = "shapes"
    rel npr:volume:fill:style = </Styles/Gouache>
    rel field:density = </Smoke/density>
    rel field:temperature = </Smoke/temperature>
    def OpenVDBAsset "density"
    {
        asset filePath = @smoke.vdb@
        token fieldName = "density"
    }
    def OpenVDBAsset "temperature"
    {
        asset filePath = @smoke.vdb@
        token fieldName = "temperature"
    }
}
```

![One plume of smoke in six of the looks that come with the renderer](docs/volumes.jpg)

![The same plume in the eleven other looks, and one of them in watercolor](docs/volume_styles.jpg)

Seventeen looks come with the renderer, in [styles/volumes.usda](styles/volumes.usda). A volume asks for one by a
reference: `InkedSmoke`, `FlatSmoke` and `OilSmoke` in the upper row, and `Fire`, `Shimmer` and `WashedSmoke` below. These
are the others: `ReliefSmoke`, `EngravedSmoke`, `HatchedSmoke`, `DottedSmoke`, `RibbonSmoke` and `PaperSmoke`, then
`CrystalSmoke`, `CloudSmoke`, `TornSmoke`, `FlameTongues` and `Mist`, which is before some boxes. The last one is
`PaperSmoke` again, with `npr:medium = "watercolor"` for its paint.

| Attribute | Default | |
|---|---|---|
| `npr:volume:fill` | `none` | `none`, `shapes`, `strokes`, `layers`, `facets` or `mist` |
| `npr:volume:fill:style` | | A relationship to the `LineStyle` of the paint: its medium with the numbers of that, its opacity, and its width for the brush. Areas are filled with one of 4 pixels at least, however thin it is. Without a style shapes are ink and strokes are oil |
| `npr:volume:colorsFrom` | `auto` | Where the [colors](#colors-of-smoke-and-fire) come from: `material`, `colors` for those below, or `auto` for those that are set and the material for the rest |
| `npr:volume:colors` | three | One for each tone, from shadow to light |
| `npr:volume:heatColors` | yellow | Of what is hot, from cool to hot. `npr:volume:hotColor` is the same for one color |
| `npr:volume:heatCuts` | 0.42 | How hot it is, from 0 to 1, where each of the heat colors begins: as many as there are colors. Without them they are spread evenly |
| `npr:volume:cuts` | 0.3, 0.5 | How lit smoke is, from 0 to 1, where one tone ends and the next one begins. Without them they are spread evenly |
| `npr:volume:strength` | 0 | How much smoke hides: all but exp(-strength) of what is behind it, for a density of 1 over one unit of the scene. With 0 each picture finds its own |
| `npr:volume:hottest` | 0 | The heat that counts as hot as can be, in the unit of the file. With 0 that is the hottest place of each picture. For the colors of a material it is the heat with the last of them, and need not be set |
| `npr:volume:smooth` | 2.2 | Pixels at the [reference height](#picture-size) by which the tones are blurred before they are cut |
| `npr:volume:calm` | 0 | The same for the light and the form alone, if it is more. They get quiet and the border stays sharp |
| `npr:volume:frames` | 1 | With 3 the tones are a mix of this frame and those before and after it |
| `npr:volume:resolution` | 256 | The most voxels along a side that are read, up to 512. A finer file is read in larger steps |
| `npr:volume:strokes` | 8 | How many strokes lie over each other, on average |
| `npr:volume:places` | | A file that keeps where the strokes of each frame begin |

What a prim says goes for all volumes below it, unless one says otherwise.

- The smoke is the field `density`, or the only one there is. What is hot is the field its material has light from, or
  else `temperature`, `heat`, `flame` or `flames`. Fire without a `density` is there where it is hot. A level set is as
  good as smoke. Grids need one `float` for each voxel.
- The light comes from the upper left, as it does for [paint](#paint). Lights of the stage do nothing.
- Smoke hides a line where it hides more than half of it. Surfaces hide smoke, and get their own outline there.
- Areas lie under all lines, those of the far volume first. [Watercolor](#watercolor) lies under everything, so smoke in
  watercolor is under smoke in ink whichever is nearer.
- For an animation, set `npr:volume:strength`, and `npr:volume:hottest` for fire without a material. Without them the
  shapes swell and shrink with what each picture finds. [In usdcc](#styles-in-usdcc) a button takes those of one frame for all. Elsewhere
  the render stats have them as `volumeStrengths` and `volumeHottest`, by the path of the volume, and the renderer's
  command `writeVolumes` writes them to its `file`:
  `{"volumes": {"/World/Smoke": {"strength": 8.8, "hottest": 1200}}}`.
- Smoke that is rough and changes with every frame flickers all the same, and `npr:volume:frames = 3` takes most of that
  away. What is there for one frame only is not drawn. It reads the files of the frames before and after, one new file for
  each frame of a sequence that is played, and looks at the smoke three times. Smoke that moves smoothly does not need it.
- Volumes are not in [SVG files](#svg-files), and not seen in [mirrors](#lines-in-mirrors).
- There are no Field3D files.
- It needs an OpenUSD that was [built with OpenVDB](#build).

### Marks on smoke

`npr:volume:marks` says what a pen draws over the paint, or on bare paper with `npr:volume:fill = "none"`:

| | |
|---|---|
| `contours` | Lines of the same depth, as on a map |
| `engraving` | Parallel lines through all of the smoke that swell where it is dark, as on a copper plate |
| `hatching` | Short strokes where it is dark |
| `dots` | Dots in rows that grow where it is dark |
| `ribbons` | Long strokes that go where the smoke goes, or along its forms if it has no velocities. They have the colors of the tones beside theirs |

| Attribute | Default | |
|---|---|---|
| `npr:volume:marks:style` | | A relationship to the `LineStyle` of the pen. Its width is that of a mark at its widest, and its color wins over those of ribbons. Without a style it is dark ink, as wide as suits the spacing |
| `npr:volume:marks:pattern` | `plain` | `crossed` for engraved lines and hatching with a second layer in the shadow, `spiral` for engraved lines around one point, `loose` for hatching and dots without an order |
| `npr:volume:marks:tone` | `shadow` | With `light` marks are widest in the light: for a pale pen on a dark ground |
| `npr:volume:marks:lightColor` | | The color of contour lines that face the light. With it they look like a relief |
| `npr:volume:marks:spacing` | 9 | Pixels from one mark to the next, or of depth between two contour lines |
| `npr:volume:marks:angle` | 14 | Degrees from the horizontal |
| `npr:volume:marks:bend` | 0.35 | How far engraved lines and hatching move up where the smoke comes nearer. 0 for straight ones |

- Marks keep their place on the volume, not on the smoke. They go with the volume when that moves, and only swell and
  shrink when its smoke does. So they flicker little: engraved lines least of all.
- They go by a light and a form that are blurred by 6 pixels at least. More `npr:volume:calm` makes them quieter still.
- Any medium will do, but a pencil presses less where a mark is thin, so it is pale. Give it more `npr:darkness`.
- A ribbon is 13 times as long as the spacing, but 600 pixels at most.
- The render stats have their number as `volumeMarks`.

### Edges of smoke

`npr:volume:edge` changes how the smoke ends, and what is hot in it: `broken` tears it, `scalloped` makes it of round lobes
as a cloud in a comic, `jagged` of spikes, and `tongues` lets it lick upwards, the way the smoke goes if it has velocities.
`npr:volume:edge:size` (30) is the size of one of those in pixels, and `npr:volume:edge:amount` (0.5) how far they get out of
the smoke, from 0 to 1. It is for `shapes`, `layers` and `facets`, and for the lines around smoke. Strokes have edges of their
own.

`npr:volume:lost` leaves out the outline from the side of the light on, from 0 for all of it to 1 for none. It gets thin
before it ends.

### Layers, facets and mist

- `npr:volume:fill = "layers"` cuts the smoke by how near it is and not by its light, as sheets of paper that lie on each
  other. The first of the `npr:volume:colors` is the farthest sheet. `npr:volume:cuts` are from 0 at the middle of the smoke,
  or behind it, to 1 where it is nearest. `npr:volume:shadow` is how many pixels of shadow each throws on those below.
  Watercolor has no such shadows.
- `"facets"` gives the shapes straight sides, of about `npr:volume:facetSize` pixels (45).
- `"mist"` paints nothing. The lines behind it get thinner bit by bit until they are gone, where other smoke cuts them off.

### Colors of smoke and fire

An explosion begins yellow, breaks up into fire between dark smoke and ends gray. A file has no colors for that, only
numbers such as `density` and `flames`, and it is the material that makes colors of them. So smoke and fire are painted in
those of their material, if it has a volume in MaterialX:

![An explosion as Storm draws it, in strokes and in flat shapes](docs/volume_colors.jpg)

- **Smoke** is as light as its material scatters light: `scattering` against `absorption`, in as many tones as there are
  `npr:volume:cuts`, and one more.
- **Fire** has the color of the light that comes out of the volume, and is where enough of it gets through the smoke before
  it. The paint of a fire is never dark. That does not depend on the picture, so nothing has to be held in an animation.
- The light has to come from one field, by nodes that do arithmetic: `add`, `subtract`, `multiply`, `divide`, `power`,
  `sqrt`, `min`, `max`, `clamp`, `mix`, `remap`, `smoothstep`, `invert`, `combine3`, `convert` and `blackbody`. The volume
  is a `volume` with a `uniform_edf` and an `anisotropic_vdf` or `absorption_vdf`, or sums, mixes and multiples of those.
  With `npr:volume:colorsFrom = "material"` there is a warning about what can't be read.
- A shader in `glslfx`, which is Storm's own, can't be read, and neither can noise or textures in a volume.

Without such a material, or to paint it otherwise, say the colors of the heat, from cool to hot. All of them are there at
the same time, each where it is that hot:

```usda
color3f[] npr:volume:colors = [(0.02, 0.02, 0.022), (0.09, 0.08, 0.075), (0.3, 0.27, 0.24)]
color3f[] npr:volume:heatColors = [(0.5, 0.05, 0.01), (1, 0.3, 0.03), (1, 0.8, 0.3)]
float npr:volume:hottest = 5
```

- What is set wins over the material, the smoke and the fire each for itself. The looks `Fire`, `Shimmer` and
  `WashedSmoke` set both. `FlatSmoke` and `OilSmoke` set none.
- Strokes have the colors in between two of the heat colors, too. Shapes have an area for each.
- [Watercolor](#watercolor) has a wash for each heat color, and leaves the paper bare if there is only one.

### Strokes of smoke

With `npr:volume:fill = "strokes"` each stroke belongs to a place in the smoke. It has the tone of the picture there, goes
along the forms, and keeps its brush for as long as it is there. If the volume has a field `vel`, `velocity` or `v` its
places go with that:

```usda
def Volume "Smoke" (prepend apiSchemas = ["LineVolumeAPI"])
{
    token npr:volume:fill = "strokes"
    asset npr:volume:places = @./smoke.places@
    rel field:density = </Smoke/density>
    rel field:vel = </Smoke/vel>
}
```

- **A frame goes on from the one before it.** So a frame that is drawn by itself has other strokes than the same one in a
  sequence. For frames that are drawn out of order, or on several machines, name a file with `npr:volume:places` and draw
  them once in order: from then on each has the strokes it had, whichever is drawn first.
- That file is written by a host that renders for good, such as `usdrecord`, and not by a viewport, which only reads it.
  Its path goes from the layer that names it. Frames that are drawn in order again bring it up to date. Delete it if the
  smoke has become another one.
- A viewport remembers the frames it has drawn, so going back to one shows it as it was. It skips up to a second when it
  plays too slowly. The render stats have the number of strokes as `volumeStrokes`, how many of them are new as
  `volumeStrokesNew`, and as `volumesAnew` how many volumes had no frame to go on from.
- Velocities are three numbers for each voxel, in units of the volume a second. The stage says how many frames that is with
  `timeCodesPerSecond`. Without them the strokes stay where they are in the volume, which is calm too.
- Strokes change more from frame to frame than flat shapes. When the camera moves they go with the smoke, and what comes
  into view gets new ones. Around still smoke that changes the paint no more than smoke that moves does by itself: about
  4 % a frame at 2.5 degrees a frame. In a fast move it is more.
- The lightest strokes take on some of the first of the `npr:volume:heatColors` near what is hot, unless the style of the paint has a
  `npr:mixColor`.
- There are no lines between the tones, and strokes go a little beyond the outline. A style with `npr:show = false` for the
  `outline` takes that away.
- [Watercolor](#watercolor) has no strokes, as it gets darker where they lie over each other. It has shapes.

## Paper

Ink does not feel what it lies on. A pencil, paint and watercolor do, and what that is are [settings](#settings),
one for the whole picture:

| Setting | Default | |
|---|---|---|
| `npr:paper:kind` | `plain` | `plain`: even grain. `coldPressed`: rounded bumps with creases between them. `rough`: the same with deep pits. `laid`: fine ribs, and a wider line across them every 24. `canvas`: threads that go over and under each other |
| `npr:grain:size` | 1.5 | Pixels at the [reference height](#picture-size) from a bump to the next hollow, from one rib to the next, or from one thread to the next |
| `npr:grain:seed` | 0 | Another number gives another sheet |
| `npr:paper:show` | false | Draws the sheet under the lines |
| `npr:paper:color` | `0.93 0.92 0.87` | Linear red, green and blue, as numbers or as a text |

- On every kind the same part of the sheet is high: a pencil has the same tone on each, in another pattern.
- With `npr:paper:show` the picture is opaque: it can't lie over the picture of another renderer any more. The
  sheet is lit from the upper left, as paint is. Depth and ids stay those of the lines, so picking is the same.
- A sheet repeats after about 1024 pixels at the reference height, without a seam.
- With `npr:grain:anchor = "line"` pencil and paint feel the plain grain whatever the kind: threads can't move with
  a line. The sheet that is drawn keeps its kind.
- A sheet is made once and kept. Of the kinds other than `plain` that takes up to a second for a fine grain.
- An [SVG file](#svg-files) has no sheet.
- The kinds are made up to look right, not measured from real paper.

## Depth of field

With `npr:depthOfField` a line is as blurred as what it is on. That is for lines over the picture of a renderer that
has depth of field itself: sharp lines on a blurred ground look pasted on.

- The camera says how much: its `fStop`, `focusDistance` and `focalLength`, with the lens that usdcc Render has too.
  Without an f-stop or a focus distance, or without a perspective, everything is sharp. So it is if the
  `RenderSettings` prim has USD's own `disableDepthOfField`.
- A line that is spread gets wider and paler, and is as heavy as before. Lines of all media are blurred, after they are
  drawn, and the grain of a pencil with them. The [sheet](#paper) is not: the drawing is blurred, and then lies on it.
  Watercolor has the colors then that it has without a sheet.
- A surface in front of a line and less blurred than it cuts the blur off: the lines of a blurred background do not
  run into a sharp figure. With hidden lines shown, or without `npr:hideOccluded`, surfaces hide nothing here either.
- Depth and ids stay those of the sharp line, so picking finds it where it was.
- Nothing is spread by more than an eighth of the picture's height.
- What is beyond the picture's borders is not known: the picture counts as mirrored there.
- One pixel has one distance, that of the nearest line in it. Lines of different distances that lie on each other in a
  pixel are blurred alike.
- A surface that has no lines of its own and is smaller than about 16 pixels may not cut off the blur behind it.
- It takes the longer the more lines there are, and the more pixels. A picture full of blurred lines took up to 0.07 s more
  at 1280 by 720, and 0.3 s at 3840 by 2160.
- An [SVG file](#svg-files) has all lines sharp.

## Motion

With `npr:motion` a picture shows that something moves, in one of the two ways that drawn films and comics have
for it. Nothing is blurred.

- `lines`: lines behind what moves, from its rear outline back along the way it came. They bend with that way,
  so a hand that swings leaves arcs.
- `multiples`: its outline again at the places where it was before, the fainter the longer ago. Only outlines are
  drawn again, and they hide nothing: what is behind them shows through. What they belong to lies over them.

The setting goes for the whole picture. A prim may say otherwise for itself and all below it, with the attribute
`npr:motion`, and both may change with the frame, so a shot has motion for the frames that need it:

```usda
def RenderSettings "Settings"
{
    float npr:motion:length = 2
    bool npr:motion:whole = true
}

def Xform "Dancer"
{
    token npr:motion.timeSamples = { 4720: "lines", 4765: "none" }
    rel npr:motion:style = </Styles/Motion>
}

def Xform "Drummer"
{
    token npr:motion = "multiples"
    token[] npr:motion:joints = ["LeftHand", "RightHand"]
}
```

| Setting | Default | |
|---|---|---|
| `npr:motion` | `none` | `none`, `lines` or `multiples`. On a prim also `smear`, see [below](#smear-frames). As a setting that is `none` |
| `npr:motion:length` | 3 | Frames to look back. The lines are as long as the way of that time, and the furthest copy is that old |
| `npr:motion:subframes` | 1 | Times that are looked at in each frame. More follow a fast turn better |
| `npr:motion:threshold` | 4 | Pixels a frame, at the [reference height](#picture-size). What is slower has no lines and no copies, and lines get shorter towards it |
| `npr:motion:spacing` | 7 | Pixels at the reference height from one line to the next, along the outline |
| `npr:motion:spacingDisarray` | 0.6 | How uneven that is, from 0 to 1 |
| `npr:motion:group`, `:groupSpacing` | 3, 3 | Lines come in groups of this many, with this many spacings between two groups |
| `npr:motion:lengthDisarray` | 0.6 | How much shorter a line may be than the longest, from 0 to 1 |
| `npr:motion:offset` | 3 | Pixels at the reference height between the outline and where a line starts |
| `npr:motion:widthDisarray` | 0.5 | How much thinner a line may be than the style says, from 0 to 1 |
| `npr:motion:replace` | false | Leaves out the rear outline where lines stand for it |
| `npr:motion:whole` | false | See below |
| `npr:motion:count` | 3 | How many copies `multiples` draws, up to 16 |

- Motion lines and copies are lines of the type `motion`, with a [style](#line-styles) like any other type:
  `npr:motion:width`, `:color`, `:opacity` and `:show` as settings, and `npr:motion:style` on a prim. A motion line
  is as wide as its style says a little behind its start and thins out to its end. A copy has the opacity of the
  style times 3/4, 1/2 and 1/4 for three copies. Both are drawn below all other visible lines.
- Where something was comes from the stage: transforms at the times before the frame, and the points of meshes
  that a skeleton, blend shapes or time samples move. The lines are the same in every run.
- A line starts where the outline has nothing of the same object behind it. With `npr:motion:whole` that is nothing
  of the whole figure, which is the prim that has `npr:motion` with all below it: a hand before the chest has no
  lines then. What is in front of a motion line hides it, like any line.
- `multiples` draws a mesh again that moves as a whole. Of one that bends, only the faces that are faster than the
  threshold are drawn again, cut off where the rest begins. `npr:motion:joints` on a prim names joints of its
  skeleton instead: what follows one of them by half or more is drawn again whole when it is fast, and nothing else
  is. A name is one part of a joint's path, so a hand has its fingers with it.
- The figure hides its own copies, and so does anything in front of them. Nothing else does.
- They may be drawn [by hand](#lines-by-hand) or with a [pencil](#pencil) like other lines, and
  [depth of field](#depth-of-field) blurs them as much as what they are behind.
- An [SVG file](#svg-files) has them in groups `motion`, one for each opacity.

[tests/scenes/motion.usda](tests/scenes/motion.usda) has both, with lines that are off for three frames.

What it does not do:

- The camera counts as standing still. One that follows a figure leaves that figure its lines.
- A point instancer counts as standing still too: only what its prototypes do in themselves is seen. A
  `npr:motion` on one native instance does not go for that instance alone.
- Between two keys of a skeleton, points go straight. `npr:motion:subframes` helps only as far as the stage
  has keys.
- Spheres and the other round shapes move but do not bend.
- The lines of each copy are found in a pass of their own over the whole scene, so `multiples` takes longer the
  more copies there are.
- A [mirror](#lines-in-mirrors) shows what moves without its motion lines and copies.

### Smear frames

`npr:motion = "smear"` on a prim draws the meshes below it long: their rear lags behind, and their front runs a
little ahead, along the way they came. That changes the shape and not the lines, so it is not the delegate that does
it. The plugin `usdccSmear` beside it is a Hydra filter in front of every renderer: Storm, or whichever renderer
draws the surfaces, gets the same long mesh as usdcc NPR, and the lines lie on it.

```usda
def Xform "Ball"
{
    token npr:motion.timeSamples = { 1: "smear", 18: "none" }
    float npr:motion:length = 2
}

def SkelRoot "Dancer"
{
    token npr:motion.timeSamples = { 4720: "smear", 4765: "none" }
    token[] npr:motion:joints = ["LeftHand", "RightHand"]
}
```

| Attribute of the prim that says `smear` | Default | |
|---|---|---|
| `npr:motion:joints` | | Joints whose parts go long, by one part of their path each. Without any, each mesh does |
| `npr:motion:length` | 3 | Frames that the rear lags behind |
| `npr:motion:lead` | 0.5 | Frames that the front runs ahead |
| `npr:motion:smearThreshold` | 0 | Units of the scene a frame. What is slower is not smeared, and the smear grows from there |

- A prim has lines, copies or a smear, and never two of them. A part may say otherwise than its figure.
- Without joints, how far a point goes depends on where the surface looks there: straight back is the whole length, and
  to the side is nothing. That suits a ball or a crate. A body that bends is torn by it.
- With joints, what follows a joint goes as one piece, whichever meshes below that prim it is in, so a hand stays a hand
  and keeps its glove on. A point goes as far as the joint holds it. The rest of the figure stays as it is.
- The plugin has to be there wherever a picture of the stage is made. A renderer without it draws the short shape, and
  usdcc NPR does so too. It does not need the delegate, so a machine that only renders surfaces can have it alone.
- Nothing says so when it is missing on one of several machines: a peer of usdcc without it sends short shapes between
  the long ones of the others.
- The `extent` of a file grows with the shape. Its `normals`, `velocities` and `accelerations` are left out while a mesh
  is long, as they are those of the short one: a mesh without subdivision that has smooth normals shows its faces then.
- Only meshes: no spheres, cubes and other shapes, no native instances and no point instancers.
- It is as long as the way was, so it is longer at 12 frames a second than at 24. The camera is not looked at.

[spikes/smear_filter/test_stage.usda](spikes/smear_filter/test_stage.usda) has a ball and a crate that are smeared.
In usdcc, the [Line Styles panel](#styles-in-usdcc) sets all of this but the frames.

## Lines in mirrors

With `npr:reflection:show`, flat mirrors show the lines of what they reflect. Those lines are where a renderer that
traces rays has the reflection. They end at the border of the mirror, and go behind what stands in front of it.

Materials are only read while a frame draws these lines, the [lines behind clear surfaces](#lines-behind-clear-surfaces) or
[marks on surfaces](#marks-on-surfaces), by a setting, the style of an object or its marks. A stage with thousands of materials starts no slower for them.

A flat part of a mesh is a mirror if its material makes it one:

- Its roughness is at most 0.05.
- It reflects at least 5 % of the light that falls straight on it. A floor with an index of refraction of 1.6 does, and
  plain plastic or glass, with 4 %, does not. Metal and a clear coat count too.
- The surface is a `UsdPreviewSurface`, or a MaterialX `standard_surface` or OpenPBR surface. Its values are numbers. Where a
  texture or another node gives one that matters, there is no mirror.

`primvars:npr:mirror`, a constant `bool`, decides instead of the material for a whole mesh:

```usda
def Mesh "Floor"
{
    uniform bool primvars:npr:mirror = true
}
```

An object can look different in mirrors, or stay out of them with a style that has `npr:show = false`:

```usda
def Xform "Dancer"
{
    rel npr:style = </Styles/Pen>
    rel npr:reflection:style = </Styles/PenInFloor>
}
```

What that style leaves out comes from `npr:reflection:*`, and then from the visible line of the same type. Such a style
shows the lines of its object in mirrors, whatever `npr:reflection:show` says.

- The right opacity depends on the ground. On a dark floor a black line in the reflection is as black as a real one, so 1 is
  right there. On a light one it would be far too strong.
- All mirrors in one plane count as one, so a floor of tiles is one mirror. If there are more than
  `npr:reflection:mirrors`, a warning says so and names the first one that is left out.
- The front of a face mirrors, and the back too if the mesh is `doubleSided`.
- Curved surfaces are no mirrors, even if they are made of flat faces. The flat ends of a cylinder or a cone are, and so
  are flat parts of a subdivision surface, but for the faces next to a bend.
- Mirrors in mirrors are blank. There are no hidden lines in mirrors, and none [under](#line-and-wash) the others.
- What lies on a mirror has no second line there, such as the foot of a post.
- Normal maps and bumps do not bend the lines.
- Depth and ids at a line in a mirror are those of the mirror, so a click there picks the mirror. With
  [depth of field](#depth-of-field) the line is as blurred as the mirror, and not as what it reflects.
- Each mirror in view can take as long as finding the lines of the picture does.

- Clear surfaces hide nothing in a mirror, if [lines behind them](#lines-behind-clear-surfaces) are drawn.

### Over a floor that shines

Lines that are simply laid over a renderer's picture darken all that is there. That is wrong for a line in a mirror that
has a color or a light of its own, such as a floor with glowing stripes: the line should only take away what the mirror
reflects, and nearly vanish where the floor itself is bright. For that there are two more AOVs, which a host can ask for
beside `color`:

| AOV | |
|---|---|
| `npr:reflection` | The lines in mirrors, whole where others lie over them |
| `npr:direct` | All the others, the hidden ones too if they are shown |

Both are premultiplied like `color`, and never have the [sheet](#paper) in them. With the light that came by the mirror
as a picture of its own, which many renderers can write, black lines go over a picture like this:

```
result = npr:direct + (1 - alpha of npr:direct) * (picture - alpha of npr:reflection * reflected light)
```

In usdcc Render the reflected light is the AOV `lpe:C<R[SG]>.*[LO]`. All of it has to be in linear light, before bloom and
tone mapping.

- `npr:reflection` has the lines as strong as the visible ones of their type, and not half as strong, unless
  `npr:reflection:opacity` or a style gives them an opacity. What the mirror reflects is what makes them pale.
- Asking for them does not change `color`. The lines are drawn once more for them, but not found again.
- The render stats have the number of `mirrors` that show lines. While it is 0 there is nothing to take away, and a host
  need not ask another renderer for its reflected light.
- With an opacity that is given, one laid over the other gives `color`, but for pixels where a reflected line and another
  one of the same color and opacity both cover a part, for paint, whose light depends on what lies beside it, and for
  hidden lines, which are below those in mirrors.
- `usdrecord` writes the color only, so they are for hosts that ask Hydra for AOVs.

## Lines behind clear surfaces

With `npr:through:show`, a surface that lets light through does not hide the lines behind it. They are paler by what
all such surfaces on the way hold back: half as strong behind a pane that lets through half, a quarter behind two.

[tests/scenes/glass.usda](tests/scenes/glass.usda) has a case of glass, a tinted pane and a ball of glass, and
[tests/scenes/leaves.usda](tests/scenes/leaves.usda) leaves that a texture cuts out of square cards.

What a part of a mesh lets through comes from its material:

| Surface | Lets through |
|---|---|
| `UsdPreviewSurface` | `1 - opacity`. With an `opacityThreshold` above 0: all, if `opacity` is below it, and nothing if not |
| MaterialX `standard_surface` | `1 - opacity`, and of the rest `transmission`, times how bright `transmission_color` is, times `1 - metalness` |
| OpenPBR surface | The same with `geometry_opacity`, `transmission_weight`, `transmission_color` and `base_metalness` |
| MaterialX `mix` of two of these, or of other mixes | So much of what each lets through as the mix has of it |

Its values, and how much a mix has of each surface, are numbers or come from a texture, by a `UsdUVTexture` or a MaterialX `image` or `tiledimage`:

- The texture lies on the mesh by a primvar with any interpolation, with a `UsdTransform2d` or a `place2d` in between
  if there is one. Its wrapping, scale, bias and color space count.
- Between a MaterialX image and the surface there may be nodes that pick a channel, convert, invert or multiply.
- With an `opacityThreshold`, or if nearly all of the texture is either a hole or not, it is a **cut-out**: each place is
  there or it is a hole, with a sharp border. Any other texture counts in eighths from place to place.
- Only an opacity of 0 makes a hole. Glass that holds back nothing is still there: it keeps its lines, and a print
  on it has no outline.
- The outline of a cut-out is a line of the type `border`: a leaf on a square card is drawn as a leaf. The card's own
  lines end where it is cut away, except for [`authored`](#line-styles) ones.
- A hole is as clear glass. What is behind it is drawn only with `npr:through:show` or such a style, and looks as
  `npr:through:*` says. Without these the whole card hides, and has its square border.
- A texture that a pixel has many values of is read in a smaller size, so that a tree far away is not noise.
- A mesh that has no primvar with the name the texture asks for is all at one place of it, as a renderer shows it:
  the `default` of a `geompropvalue`, the `fallback` of a `UsdPrimvarReader_float2`, or (0, 0).

Where any other node gives a value, or the texture is missing or its coordinates can't be read, the surface lets
nothing through. So does any other surface, also as one of the two in a mix.
There is a warning for it if a frame asks for lines behind clear surfaces. The same goes for tiles (`<UDIM>`), for
several textures that do not lie on the mesh in the same way, and for a texture that changes with time.

`primvars:npr:transmission`, a constant `float` from 0 to 1, decides instead of the materials for a whole mesh:

```usda
def Mesh "Pane"
{
    uniform float primvars:npr:transmission = 0.5
}
```

An object can look different behind clear surfaces, or be hidden there with a style that has `npr:show = false`:

```usda
def Xform "Engine"
{
    rel npr:style = </Styles/Pen>
    rel npr:through:style = </Styles/PenBehindGlass>
}
```

What that style leaves out comes from `npr:through:*`, and then from the visible line of the same type. Such a style
shows the lines of its object behind clear surfaces, whatever `npr:through:show` says.

- The opacity of the line is multiplied by what the surfaces let through, rounded to eighths. Less than a sixteenth
  hides the line. `npr:through:fade` makes the lines less pale, and with 0 they are as strong as all others.
- Every surface on the way counts. A solid of glass has two, so what is behind it is as pale as behind two panes.
- Nothing is bent. That is right for a thin sheet. Behind a solid of glass, a renderer that traces rays has the lines
  elsewhere.
- The roughness is not read, so frosted glass shows sharp lines, nor is `displayOpacity`.
- Glass at a flat angle lets through as much as seen from the front.
- Hidden lines are the same behind clear surfaces as elsewhere, and no lines are [under](#line-and-wash) the others
  there.
- Depth and ids at such a line are its own, so a click picks what is behind the glass. So does a click
  [between the lines](#picking) there.

[docs/lines-through-glass.md](docs/lines-through-glass.md) has the design and what is to come.

## SVG files

An SVG file has the visible lines, those in mirrors, those behind clear surfaces and the hidden ones if they are shown, in their colors, widths and
dashes, over nothing. One unit is one pixel. There are two ways to get one:

- A `RenderProduct` with `npr:productType = "svg"`, for a host that renders files, such as `usdrecord`.
  The product's `productName` is the file. It has its own camera, resolution and data window, and
  its name may change with the frame. A viewport writes no products.

  ```usda
  def Scope "Render"
  {
      def RenderSettings "Settings"
      {
          rel camera = </World/Camera>
          rel products = </Render/Drawing>
          uniform int2 resolution = (900, 675)
      }
      def RenderProduct "Drawing"
      {
          token productName = "drawing.svg"
          token npr:productType = "svg"
      }
  }
  ```

- The renderer's command `writeSvg` ("Write SVG" in a host's menu) writes what a viewport shows, to its
  argument `file`, or without one to the file in the setting `npr:svgFile`. usdcc asks for the file; the
  setting is for hosts that run a command without arguments.

An existing file is replaced, and a folder that is not there is made.

Round lines are smooth: the file has Bézier curves in place of the straight pieces of a picture, for
outlines and for edges alike. Corners stay sharp and straight lines straight.

In the file every type of line has a group with a name, such as `outline`, `hidden-crease`,
`reflection-outline` or `through-outline`, and `marks` for those on surfaces, and [cut paper](#cut-paper) is in `paper`. It is split
further only where colors or widths differ. A line is one path. If its width changes it is a filled path
along its border, as SVG has no other way, and its middle is not in the file. A dashed one has a second path
for its round ends and its dots.

Where lines lie on each other, such as the edge two objects share, the file has one. A line goes where
another one covers it: one that is drawn over it or has the same color, and is at least as wide. So a thin
line on a wide one of another color stays. Of two equal lines the longer one stays whole. Lines count as
lying on each other when they are no more than `npr:curveTolerance` apart, for at least 20 times that and
at least their width.

Lines that meet end to end, as close as that, are one path if they look the same and are of one type, also
when they belong to different objects. Where more than two meet, the straightest pairs go on into each
other. Dashes run on along the whole path, so they can be elsewhere than in the picture.

The lines are always found with `clip`, whatever `npr:visibility` says, so the file does not depend on
how fine the pixels are. With a [reference height](#picture-size) widths and dashes do not either: the file of a
larger picture is the same one, larger. What counts as a curve still does. For a large print, ask for a high
resolution or a small tolerance.

## What is missing

- No `LineSet` prims that choose lines by a collection.
- No washes over faces: only lines and [marks](#marks-on-surfaces) are drawn, also in [watercolor](#watercolor), and the smoke of [volumes](#volumes).
- A thin line is not cut back beside a thick one, only drawn below it. In a picture, dashed lines
  of two objects at the same place fill each other's gaps. In an SVG file they do not.
- A `RenderProduct` has no line settings of its own: all products look like their `RenderSettings` prim
  says.
- No PDF and no DXF.
- `usdrecord` leaves out the picture when it has written a product.
- A mesh with the subdivision scheme `none` stays as it is: nothing tells what curve its faces stand for.
- The part of a curved surface closest to the camera, over all its instances in view, sets how fine it is
  everywhere. A subdivision surface has fewer triangles where it bends little. The host's own setting for
  refinement does nothing. Subdivision stops at the level that would have more than 4 million triangles
  if all of it were that fine, which can show in a close view of a detailed surface. One that changes its
  shape is built again for every picture.
- Close to where the outline of a curved surface ends on the surface, it zigzags by a fraction of a
  pixel, so dashes come out shorter there.
- No points, clipping planes or displacement. No motion blur: [motion](#motion)
  is drawn with lines, or as a [smear](#smear-frames).
- [Strands](#strands) have no motion lines and are not smeared. There are none in mirrors. Behind a clear surface they are as
  strong as before it. They have the color of their style and not of the fur. A strand that enters or leaves the choice does so
  at once, and a thin part with long hair, such as a tail, gets few strokes for its size.
- [Tufts](#fur-without-a-groom) come and go at once too, and are in no mirrors. They do not stand in wisps, and have the color of
  their style and not of the coat. A mesh with fur has no motion lines unless its skin keeps its own lines, and tufts are not
  smeared. A tail gets few tufts for its size: a smaller `npr:fur:spacing` on it helps.
- Surfaces that only touch get no line for it: a box on a floor has its own edges there, but a ball has
  none. Two that lie nearly in one plane, by more than rounding, may cross many times, with a line for
  each.
- Two objects that lie to each other as two others do, with the same meshes, are compared once. So are two that
  move, turn or grow as one from picture to picture. For that the place of one is taken as seen from the other, in
  steps finer than rounding, and what goes into each other by less than two and a half times the rounding only touches.
- A mesh that changes its shape is compared with its neighbours and itself again for every picture. For
  one of half a million triangles that takes half as long again as without, and
  `npr:intersection:show` turns it off.
- Points of a mesh that differ only by rounding count as one, but wider gaps do not. A row of points
  along one side of a gap and none along the other gives border lines, also where the file closes it
  with triangles that have no area.
- `rounding` looks at a line every 3 pixels, and can miss what is shorter. `clip` does not. The
  [corpus of difficult scenes](tests/corpus/README.md) compares the two.
- Refraction, and reflections in curved mirrors.

## Build

Needs CMake 3.24, OpenUSD 26.11 or later with imaging, and Embree 4. `USDCC_NPR_PXR_ROOT` is the folder
that holds `pxrConfig.cmake`. If that OpenUSD was built with `--openvdb`, the renderer draws [volumes](#volumes).

On x64 Windows and Linux, full-frame styles are also built for NVIDIA GPUs where CMake finds the CUDA toolkit and Python 3.
`USDCC_NPR_ENABLE_CUDA` says so by hand, and `CUDAToolkit_ROOT` is the toolkit's folder. Running them takes only the driver.

```bash
cmake -S . -B build -G Ninja -DUSDCC_NPR_PXR_ROOT=$HOME/deps/usd-26.11
```

```bash
cmake --build build
```

```bash
ctest --test-dir build -j 4 --output-on-failure
```

[CI](.github/workflows/release.yml) builds and tests every pull request on macOS arm64, and on Windows
and Linux on x64 and arm64, against the OpenUSD that [usdcc](https://github.com/olihey/usdcc) pins. Off
macOS the tests run without a graphics device, and picking is not tested. On x64 the CUDA kernels are built too, but
there is no GPU to test them on. The macOS build runs on
`macos-26`, or on the runner the repository variable `MACOS_RUNNER` names, such as a self-hosted Mac,
except for pull requests from forks.

The tests of full-frame styles that need [usdcc Render](https://github.com/olihey/usdcc-render) are skipped where there
is none. On Linux x64, CI builds one for the CPU and runs them with it, among them `scene_race`, which plays a stage
while usdcc Render reads it, and looks for a crash. `USDCC_NPR_TEST_UCR` is the full path of its plugin folder:

```bash
cmake -B build -DUSDCC_NPR_TEST_UCR=$HOME/usdcc-render/build/plugin/usd
```

```bash
ctest --test-dir build --output-on-failure -R 'scene_race|style_frame.hydra_'
```

### Speed

`tools/compare_speed.py` compares how long builds of the renderer take to draw, and whether their pictures are the same.
Build the other version in a folder of its own, and close what else is running:

```bash
python3 tools/compare_speed.py before=../before/build/plugin/usd now=build/plugin/usd
```

It draws scenes with many meshes, one dense mesh, many prims, many instances and smoke, of 1000 by 1000 pixels: the first
picture, then the camera moves, then an object, then a setting changes. The first build runs twice, and a difference no
larger than that between these two is noise. Full-frame styles need usdcc Render, which `--also` leads to. Without it
they are left out. CI only sees that the benchmark runs, as its machines are not steady enough to time anything.

## Release

usdcc offers the delegate as an optional pack, pinned to a commit in its
`deps/usd-plugins/usdcc-npr-render.json`. Publishing a GitHub release here, such as `26.12.1`, builds
and tests it on all platforms, and then opens a pull request in usdcc that moves the pin. That needs
the secret `USDCC_BUMP_TOKEN` in this repository: a fine-grained token with read and write access to
contents and pull requests of `olihey/usdcc`.

## Run

The build tree is a plugin folder already. Put it on `PXR_PLUGINPATH_NAME` and choose the renderer
"usdcc NPR" in the host. Without a window, from the repository's root:

```bash
PXR_PLUGINPATH_NAME=$PWD/build/plugin/usd PYTHONPATH=$HOME/deps/usd-26.11/lib/python3.13/site-packages $HOME/deps/usd-26.11/bin/usdrecord -r "usdcc NPR" --camera /World/Camera --imageWidth 900 tests/scenes/bricks.usda bricks.png
```

Shapes in oil paint on canvas, with the canvas drawn too:

```bash
PXR_PLUGINPATH_NAME=$PWD/build/plugin/usd PYTHONPATH=$HOME/deps/usd-26.11/lib/python3.13/site-packages $HOME/deps/usd-26.11/bin/usdrecord -r "usdcc NPR" --camera /Camera --imageWidth 1400 --renderSettingsPrimPath /Render/Settings tests/scenes/paint.usda paint.png
```

The same shapes in watercolor on cold pressed paper:

```bash
PXR_PLUGINPATH_NAME=$PWD/build/plugin/usd PYTHONPATH=$HOME/deps/usd-26.11/lib/python3.13/site-packages $HOME/deps/usd-26.11/bin/usdrecord -r "usdcc NPR" --camera /Camera --imageWidth 1400 --renderSettingsPrimPath /Render/Settings tests/scenes/watercolor.usda watercolor.png
```

The first scene with its styles, as an SVG file. `usdrecord` still wants a name for a picture, but writes
only `styles.svg`:

```bash
PXR_PLUGINPATH_NAME=$PWD/build/plugin/usd PYTHONPATH=$HOME/deps/usd-26.11/lib/python3.13/site-packages $HOME/deps/usd-26.11/bin/usdrecord -r "usdcc NPR" --camera /World/Camera --renderSettingsPrimPath /Render/Settings tests/scenes/styles.usda unused.png
```

In [usdcc](https://github.com/olihey/usdcc) 26.12.10 on macOS it draws in viewports, with settings, styles,
picking, edits, undo, playback and `writeSvg`, and in final renders. These do not write SVG files: usdcc
renders a product with `npr:productType = "svg"` as one more picture.

The [Line Styles panel](#styles-in-usdcc) loads from this checkout, also beside a pack without it.
It is then in View > Side Panels. Tried in usdcc 26.12.11 on macOS:

```bash
usdcc --plugin-path $PWD/usdcc tests/scenes/bricks.usda
```

What it does to a stage has tests of its own, which need OpenUSD's Python only:

```bash
PYTHONPATH=$HOME/deps/usd-26.11/lib/python3.13/site-packages python3.13 -m unittest discover -s tests/usdcc -p "*_test.py"
```

## Layout

- `src/core`: the line pipeline, without Hydra. `polygon` cuts faces into triangles, `mesh` finds the
  edges, `scene` holds the ray tracing structure, `intersection` finds where surfaces run through
  each other, with a tree of boxes from `boxtree`, `mirror` finds the flat mirrors and what the camera sees in them, `surface` and `subdivision` make triangles of curved
  surfaces, `visibility` turns edges into visible and hidden segments, `shadows` is its variant without
  rays, and both say what clear surfaces are before a line, `clearMap` is what a texture says of a surface, `cutOut` finds the borders of what one cuts out, `outline` closes the gaps that triangles leave in the outline of a curved surface, `stroke` joins
  the segments and cuts the dashes, `round` bends them where a coarse mesh stands for something round, `style` says how they look and `rasterizer` draws them, with the paper and
  the sticks from `pencil`, the finger from `smudge`, the drops from `spray`, the frayed borders from `feather`, the
  brush from `paint` and the water from `wash`. For a file, `overlap` makes one line of those that lie on each
  other or meet, `curve` makes them smooth and `svg` writes them.
  `surfaceTone` finds how dark surfaces are, and `surfaceMarks` the [lines, strokes and dots on them](#marks-on-surfaces) that show it,
  the dots with `dotPattern`, which spreads them over a plane.
  `volume` is smoke, `toneMap` finds how much of it a pixel sees and how lit that is, `shapes` finds the borders of
  its tones, `volumeForms` tears, rounds or facets those, `volumeMarks` finds the lines and dots that go over them,
  `volumePaint` draws all that and takes out the lines that smoke hides, and `places` remembers where strokes were.
  `strands` is curves, and `strandLines` chooses which of them are [drawn](#strands) and finds what is seen of those.
  `tufts` makes up [fur](#fur-without-a-groom) on a mesh, and `hair` is what both share: how many are wanted at a place, and how one is drawn.
- `src/hydra`: the render delegate around it, with `rendererHints.json` for [usdcc](#in-usdcc). `vdb` reads OpenVDB
  files, and nothing else knows that library.
- `schemas`: the codeless [schemas](#schemas), and `tools/generate_schemas.py` for them.
- `usdcc/line_styles`: the Line Styles panel for usdcc, in Python. `styles` is what it does to a stage,
  with OpenUSD alone, and `panel` is the window. `tests/usdcc` tests the first.
- `tests`: renders small scenes through `UsdImagingGLEngine`, as a host does.
- `tests/render_benchmark.cpp`, `tools/compare_speed.py`: how long pictures take, see [Speed](#speed).
- `tools/ci`: what the release workflow runs.
- `tests/corpus`: CAD and LEGO scenes that are hard to hide lines in, checked against an exact answer.

## License

BSD 3-Clause, see [LICENSE](LICENSE).
