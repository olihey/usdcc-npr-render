"""Line styles on a stage: what the panel does, without a window and without usdcc.

The renderer's rules are in the README under "Line styles". A prim asks for a LineStyle prim
with a relationship, one for each kind of line. That goes for everything below the prim, until
a prim there has the same relationship. A relationship without a target asks for no style.

Where the schemas of usdcc NPR are installed, a style has every attribute with a default, and a
prim with LineStyleBindingAPI every relationship. As in the renderer, only what is authored counts.
"""

from __future__ import annotations

import os
from dataclasses import dataclass

from pxr import Sdf, Tf, Usd

STYLE_TYPE = "LineStyle"
SCOPE_NAME = "LineStyles"

# The relationships of a prim, in the order the panel shows them.
SLOTS = (
    ("npr:style", "All lines"),
    ("npr:outline:style", "Outline"),
    ("npr:authored:style", "Authored edges"),
    ("npr:border:style", "Border"),
    ("npr:crease:style", "Crease"),
    ("npr:intersection:style", "Intersection"),
    ("npr:motion:style", "Motion"),
    ("npr:hidden:style", "Hidden lines"),
    ("npr:under:style", "Under the lines"),
    ("npr:reflection:style", "In mirrors"),
    ("npr:through:style", "Through glass"),
)

# The values the panel has fields for. A style has many more: the Attribute Editor shows them.
FIELDS = {
    "npr:show": Sdf.ValueTypeNames.Bool,
    "npr:width": Sdf.ValueTypeNames.Float,
    "npr:color": Sdf.ValueTypeNames.Color3f,
    "npr:opacity": Sdf.ValueTypeNames.Float,
    "npr:dashes": Sdf.ValueTypeNames.FloatArray,
}

# What shows that a prim moves, as the panel names it. "none" is one too: it stops what the prims above say.
MOTION = "npr:motion"
MOTIONS = (("lines", "Lines"), ("multiples", "Multiples"), ("smear", "Smear"))
JOINTS = "npr:motion:joints"

# What goes with a motion. A smear reads all of it from the prim that says so, and from no other.
MOTION_FIELDS = {
    JOINTS: Sdf.ValueTypeNames.TokenArray,
    "npr:motion:length": Sdf.ValueTypeNames.Float,
    "npr:motion:lead": Sdf.ValueTypeNames.Float,
    "npr:motion:smearThreshold": Sdf.ValueTypeNames.Float,
}

# How smoke is painted. Each value goes for all volumes below the prim that says it, by itself.
VOLUME_TYPE = "Volume"
VOLUME = "npr:volume:"
FILL = "npr:volume:fill"
FILLS = (("none", "Only its lines"), ("shapes", "Flat shapes"), ("strokes", "Strokes"), ("layers", "Layers of paper"),
         ("facets", "Facets"), ("mist", "Mist"))
FILL_STYLE = "npr:volume:fill:style"
COLORS, CUTS, HOT_COLOR = "npr:volume:colors", "npr:volume:cuts", "npr:volume:hotColor"
HEAT_COLORS, HEAT_CUTS = "npr:volume:heatColors", "npr:volume:heatCuts"
COLORS_FROM = "npr:volume:colorsFrom"
SOURCES = (("auto", "What is set, or the material"), ("material", "The material"), ("colors", "The colors below"))
STRENGTH, HOTTEST = "npr:volume:strength", "npr:volume:hottest"
SMOOTH, CALM = "npr:volume:smooth", "npr:volume:calm"
FACET_SIZE, SHADOW = "npr:volume:facetSize", "npr:volume:shadow"
MARKS, MARKS_STYLE = "npr:volume:marks", "npr:volume:marks:style"
MARKS_PATTERN, MARKS_TONE = "npr:volume:marks:pattern", "npr:volume:marks:tone"
MARKS_LIGHT_COLOR, MARKS_SPACING = "npr:volume:marks:lightColor", "npr:volume:marks:spacing"
MARKS_ANGLE, MARKS_BEND = "npr:volume:marks:angle", "npr:volume:marks:bend"
EDGE, EDGE_SIZE, EDGE_AMOUNT = "npr:volume:edge", "npr:volume:edge:size", "npr:volume:edge:amount"
LOST = "npr:volume:lost"
# The words that a value may be, and a title for each.
VOLUME_WORDS = {
    COLORS_FROM: SOURCES,
    MARKS: (("none", "None"), ("contours", "Contour lines"), ("engraving", "Engraved lines"), ("hatching", "Hatching"),
            ("dots", "Dots"), ("ribbons", "Ribbons")),
    MARKS_PATTERN: (("plain", "Plain"), ("crossed", "Crossed"), ("spiral", "Spiral"), ("loose", "Loose")),
    MARKS_TONE: (("shadow", "The shadow"), ("light", "The light")),
    EDGE: (("smooth", "Smooth"), ("broken", "Torn"), ("scalloped", "Round lobes"), ("jagged", "Spikes"),
           ("tongues", "Tongues of flame")),
}
# With what the renderer has where nobody says anything.
VOLUME_FIELDS = {
    FILL: (Sdf.ValueTypeNames.Token, "none"),
    COLORS: (Sdf.ValueTypeNames.Color3fArray, [(0.045, 0.06, 0.11), (0.25, 0.29, 0.38), (0.8, 0.78, 0.72)]),
    CUTS: (Sdf.ValueTypeNames.FloatArray, [0.3, 0.5]),
    COLORS_FROM: (Sdf.ValueTypeNames.Token, "auto"),
    HOT_COLOR: (Sdf.ValueTypeNames.Color3f, (1.0, 0.75, 0.35)),
    HEAT_COLORS: (Sdf.ValueTypeNames.Color3fArray, [(1.0, 0.75, 0.35)]),
    HEAT_CUTS: (Sdf.ValueTypeNames.FloatArray, [0.42]),
    STRENGTH: (Sdf.ValueTypeNames.Float, 0.0),
    HOTTEST: (Sdf.ValueTypeNames.Float, 0.0),
    SMOOTH: (Sdf.ValueTypeNames.Float, 2.2),
    CALM: (Sdf.ValueTypeNames.Float, 0.0),
    FACET_SIZE: (Sdf.ValueTypeNames.Float, 45.0),
    SHADOW: (Sdf.ValueTypeNames.Float, 0.0),
    MARKS: (Sdf.ValueTypeNames.Token, "none"),
    MARKS_PATTERN: (Sdf.ValueTypeNames.Token, "plain"),
    MARKS_TONE: (Sdf.ValueTypeNames.Token, "shadow"),
    MARKS_LIGHT_COLOR: (Sdf.ValueTypeNames.Color3f, None),
    MARKS_SPACING: (Sdf.ValueTypeNames.Float, 9.0),
    MARKS_ANGLE: (Sdf.ValueTypeNames.Float, 14.0),
    MARKS_BEND: (Sdf.ValueTypeNames.Float, 0.35),
    EDGE: (Sdf.ValueTypeNames.Token, "smooth"),
    EDGE_SIZE: (Sdf.ValueTypeNames.Float, 30.0),
    EDGE_AMOUNT: (Sdf.ValueTypeNames.Float, 0.5),
    LOST: (Sdf.ValueTypeNames.Float, 0.0),
}
# What is of the smoke and not of the look, so a preset leaves it.
_OF_THE_SMOKE = {STRENGTH, HOTTEST, "npr:volume:places", "npr:volume:resolution"}

# What a pen draws on surfaces for light and form. Each value goes for all meshes below the prim that says it, by itself.
SURFACE_MARKS, SURFACE_MARKS_STYLE = "npr:marks", "npr:marks:style"
SURFACE_MARKS_PATTERN, SURFACE_MARKS_TONE = "npr:marks:pattern", "npr:marks:tone"
SURFACE_MARKS_SPACING, SURFACE_MARKS_AXIS = "npr:marks:spacing", "npr:marks:axis"
SURFACE_MARKS_MATERIAL, SURFACE_MARKS_SHADES = "npr:marks:material", "npr:marks:shades"
SURFACE_MARKS_FILL, SURFACE_MARKS_GAP = "npr:marks:fill", "npr:marks:gap"
SURFACE_MARKS_ALONG, SURFACE_MARKS_DETAIL = "npr:marks:along", "npr:marks:detail"
SURFACE_MARKS_COLORS = "npr:marks:colors"
SURFACE_MARKS_SHEETS, SURFACE_MARKS_SHADOW = "npr:marks:sheets", "npr:marks:shadow"
SURFACE_MARKS_CURL = "npr:marks:curl"
SURFACE_MARKS_BRUSH, SURFACE_MARKS_VARIETY = "npr:marks:brush", "npr:marks:variety"
SURFACE_MARKS_PIGMENTS = "npr:marks:pigments"
SURFACE_WORDS = {
    SURFACE_MARKS: (("none", "None"), ("engraving", "Engraved lines"), ("hatching", "Hatching"), ("dots", "Dots"),
                    ("paint", "Paint"), ("paper", "Cut paper")),
    SURFACE_MARKS_PATTERN: (("plain", "Plain"), ("crossed", "Crossed")),
    SURFACE_MARKS_TONE: (("shadow", "The shadow"), ("light", "The light")),
    SURFACE_MARKS_ALONG: (("planes", "Planes"), ("curvature", "Around the form"), ("across", "Along the form")),
    SURFACE_MARKS_BRUSH: (("strokes", "Strokes"), ("touches", "Touches of pure color"), ("knife", "Palette knife")),
}
SURFACE_FIELDS = {
    SURFACE_MARKS: (Sdf.ValueTypeNames.Token, "none"),
    SURFACE_MARKS_PATTERN: (Sdf.ValueTypeNames.Token, "plain"),
    SURFACE_MARKS_TONE: (Sdf.ValueTypeNames.Token, "shadow"),
    SURFACE_MARKS_SPACING: (Sdf.ValueTypeNames.Float, 9.0),
    SURFACE_MARKS_FILL: (Sdf.ValueTypeNames.Float, 0.0),
    SURFACE_MARKS_GAP: (Sdf.ValueTypeNames.Float, 0.0),
    SURFACE_MARKS_ALONG: (Sdf.ValueTypeNames.Token, "planes"),
    SURFACE_MARKS_AXIS: (Sdf.ValueTypeNames.Vector3f, (0.28, 0.9, 0.33)),
    SURFACE_MARKS_MATERIAL: (Sdf.ValueTypeNames.Float, 0.5),
    SURFACE_MARKS_DETAIL: (Sdf.ValueTypeNames.Float, 0.5),
    SURFACE_MARKS_COLORS: (Sdf.ValueTypeNames.Color3fArray, []),
    SURFACE_MARKS_BRUSH: (Sdf.ValueTypeNames.Token, "strokes"),
    SURFACE_MARKS_VARIETY: (Sdf.ValueTypeNames.Float, 1.0),
    SURFACE_MARKS_PIGMENTS: (Sdf.ValueTypeNames.Color3fArray, []),
    SURFACE_MARKS_SHEETS: (Sdf.ValueTypeNames.Int, 3),
    SURFACE_MARKS_SHADOW: (Sdf.ValueTypeNames.Float, 6.0),
    SURFACE_MARKS_CURL: (Sdf.ValueTypeNames.Float, 0.3),
    SURFACE_MARKS_SHADES: (Sdf.ValueTypeNames.Bool, True),
}
# What is of the object and not of the look, so a preset leaves it.
_OF_THE_OBJECT = {SURFACE_MARKS_AXIS, SURFACE_MARKS_SHADES}

WORDS = {**VOLUME_WORDS, **SURFACE_WORDS}
_INHERITED = {**VOLUME_FIELDS, **SURFACE_FIELDS}

_TYPES = {**FIELDS, **MOTION_FIELDS, MOTION: Sdf.ValueTypeNames.Token,
          **{name: kind for name, (kind, _) in _INHERITED.items()}}

_GROUPS = {"drymedia": "Dry media", "linewash": "Line and wash", "marks": "Marks on surfaces", "painting": "Painted surfaces", "paper": "Cut paper", "spray": "Airbrush", "volumes": "Smoke and fire"}


@dataclass(frozen=True)
class Binding:
    """What a prim's lines of one kind are drawn with."""

    style: Sdf.Path | None  # None: no style
    source: Sdf.Path | None  # The prim that says so: the prim itself or one above. None: nothing says anything


@dataclass(frozen=True)
class Motion:
    """What shows that a prim moves."""

    kind: str | None  # As in MOTIONS, or "none". None: nothing says anything
    source: Sdf.Path | None  # The prim that says so: the prim itself or one above


@dataclass(frozen=True)
class Preset:
    """One of the looks that come with the renderer."""

    name: str
    group: str
    file: str
    doc: str
    is_of_volumes: bool = False  # It paints smoke, and goes to volumes only
    has_marks: bool = False  # It has marks on surfaces


def is_style(prim) -> bool:
    return bool(prim) and prim.GetTypeName() == STYLE_TYPE


def binding(prim, relationship: str) -> Binding:
    """The style the renderer finds for `prim`, as its scene index does."""
    at = prim
    while at and not at.IsPseudoRoot():
        asked = at.GetRelationship(relationship)
        if asked and asked.IsAuthored():
            targets = asked.GetForwardedTargets()
            return Binding(targets[0] if targets else None, at.GetPath())
        at = at.GetParent()
    return Binding(None, None)


def set_style(prims, relationship: str, style: Sdf.Path | None) -> None:
    """Makes `prims` ask for `style`, or for no style with None."""
    for prim in prims:
        prim.CreateRelationship(relationship, custom=False).SetTargets([style] if style else [])


def clear_style(prims, relationship: str) -> None:
    """Takes back what `prims` ask for in the layer that is edited, so that the prims above decide."""
    for prim in prims:
        prim.RemoveProperty(relationship)


def can_move(prim) -> bool:
    """Whether a motion goes for a prim. On a RenderSettings prim it is a setting of the picture."""
    return bool(prim) and prim.GetTypeName() != "RenderSettings"


def motion(prim, time=Usd.TimeCode.Default()) -> Motion:
    """What the renderer and the smear filter find for `prim`: what the nearest prim says, itself or above."""
    at = prim
    while at and not at.IsPseudoRoot():
        kind = value(at, MOTION, time)
        if kind is not None:
            return Motion(str(kind), at.GetPath())
        at = at.GetParent()
    return Motion(None, None)


def set_motion(prims, kind: str) -> None:
    for prim in prims:
        set_value(prim, MOTION, kind)


def clear_motion(prims) -> None:
    """Takes back all that `prims` say about their motion in the layer that is edited, so that the prims above decide."""
    for prim in prims:
        for name in (MOTION, *MOTION_FIELDS):
            prim.RemoveProperty(name)


def is_volume(prim) -> bool:
    return bool(prim) and prim.GetTypeName() == VOLUME_TYPE


def volumes(prims, most: int | None = None) -> list[Usd.Prim]:
    """The volumes among `prims` and below them, each once. With `most` it looks at so many prims and no more."""
    found, looked = {}, 0
    for prim in prims:
        for at in Usd.PrimRange(prim, Usd.TraverseInstanceProxies()):
            looked += 1
            if most is not None and looked > most:
                return list(found.values())
            if is_volume(at):
                found[at.GetPath()] = at
    return list(found.values())


def inherited(prim, name: str, time=Usd.TimeCode.Default()):
    """What the renderer finds for a value of volumes or of marks on surfaces, and the prim that says so: the nearest one, itself or above.
    The renderer's own value and None if nobody does."""
    at = prim
    while at and not at.IsPseudoRoot():
        found = value(at, name, time)
        if found is not None:
            return found, at.GetPath()
        at = at.GetParent()
    return usual(name), None


def usual(name: str):
    """What the renderer has for a value of volumes or of marks where nobody says anything."""
    return _INHERITED[name][1]


def painted(prim, name: str, time=Usd.TimeCode.Default()):
    """As inherited(), but with the cuts that the renderer takes where those that are said do not fit the colors: as far
    from each other as its own ones, or closer if there are many. The hot color is a list of one if there is none."""
    found, source = inherited(prim, name, time)
    if name == HEAT_COLORS and source is None:
        one, source = inherited(prim, HOT_COLOR, time)
        return [one], source
    if name == CUTS:
        count = max(len(inherited(prim, COLORS, time)[0]) - 1, 0)
        if len(found) != count or (source is None and inherited(prim, FILL, time)[0] == "layers"):
            if inherited(prim, FILL, time)[0] == "layers":
                return [(i + 1) / (count + 1) for i in range(count)], None
            step = min(0.2, 0.8 / (count + 1))
            return [0.4 + step * (i - 0.5 * (count - 1)) for i in range(count)], None
    return found, source


def held(prims, numbers: dict) -> dict:
    """Of the volumes among `prims` and below them, by path, the values with which each is the same in every frame:
    what the renderer found for a picture. `numbers` is what its command writeVolumes wrote."""
    found = {}
    for volume in volumes(prims):
        own = numbers.get("volumes", {}).get(str(volume.GetPath()), {})
        values = {name: own[key] for name, key in ((STRENGTH, "strength"), (HOTTEST, "hottest")) if own.get(key, 0) > 0}
        if STRENGTH in values:
            found[volume.GetPath()] = values
    return found


def hold(prims, numbers: dict) -> None:
    """Gives volumes what held() has for them."""
    values = held(prims, numbers)
    for volume in volumes(prims):
        for name, number in values.get(volume.GetPath(), {}).items():
            set_value(volume, name, number)


def styles(stage) -> list[Sdf.Path]:
    """Every LineStyle prim of the stage."""
    return [prim.GetPath() for prim in stage.Traverse() if prim.GetTypeName() == STYLE_TYPE]


def styles_scope(stage) -> Sdf.Path:
    """Where the panel puts styles: below the default prim, so that a reference to the stage has them too."""
    root = stage.GetDefaultPrim()
    return (root.GetPath() if root else Sdf.Path.absoluteRootPath).AppendChild(SCOPE_NAME)


def label(stage, style: Sdf.Path) -> str:
    """A short name for a style: without the scope, where it is in it."""
    scope = styles_scope(stage)
    return str(style.MakeRelativePath(scope)) if style.HasPrefix(scope) else str(style)


def _define_scope(stage) -> Sdf.Path:
    scope = styles_scope(stage)
    if not stage.GetPrimAtPath(scope):
        stage.DefinePrim(scope, "Scope")
    return scope


def create_style(stage, name: str = "Style") -> Sdf.Path:
    """A new, empty style in the scope, with a name no prim there has yet."""
    scope = _define_scope(stage)
    base = Tf.MakeValidIdentifier(name.strip() or "Style")
    path, number = scope.AppendChild(base), 1
    while stage.GetPrimAtPath(path):
        number += 1
        path = scope.AppendChild("%s%d" % (base, number))
    stage.DefinePrim(path, STYLE_TYPE)
    return path


def presets(folder: str) -> list[Preset]:
    """The presets of the style files in `folder`, by file and then as the file has them."""
    found = []
    if not folder or not os.path.isdir(folder):
        return found
    for name in sorted(os.listdir(folder)):
        stem, extension = os.path.splitext(name)
        if extension not in (".usda", ".usd", ".usdc"):
            continue
        layer = Sdf.Layer.FindOrOpen(os.path.join(folder, name))
        if not layer:
            continue
        for prim in layer.rootPrims:
            if SCOPE_NAME in prim.nameChildren and any(rel.name.startswith("npr:") for rel in prim.relationships):
                found.append(Preset(prim.name, _GROUPS.get(stem, stem.capitalize()), layer.realPath, prim.documentation,
                                    any(attribute.name.startswith(VOLUME) for attribute in prim.attributes),
                                    SURFACE_MARKS in prim.attributes))
    return found


def apply_preset(stage, prims, preset: Preset) -> Sdf.Path:
    """Draws `prims` and what is below them as `preset`, in place of what they asked for before.

    The preset's styles are copied into the stage, which then needs no other file. Those that are
    there already from an earlier time are used as they are, with what was changed in them.
    One for smoke goes to the volumes among `prims` and below them, and nothing else gets its lines.
    One with marks replaces those that `prims` have. One for lines alone leaves them, as it leaves how smoke is painted.
    Returns the scope of the preset's styles.
    """
    if preset.is_of_volumes:
        prims = volumes(prims)
        if not prims:
            raise ValueError("it is for volumes, and there is none in the selection")
    layer = Sdf.Layer.FindOrOpen(preset.file)
    source = Sdf.Path.absoluteRootPath.AppendChild(preset.name)
    spec = layer.GetPrimAtPath(source) if layer else None
    if not spec:
        raise ValueError("%s has no preset %s" % (preset.file, preset.name))
    source_styles = source.AppendChild(SCOPE_NAME)
    target = _define_scope(stage).AppendChild(preset.name)
    if not stage.GetPrimAtPath(target):
        edit = stage.GetEditTarget()
        into = edit.MapToSpecPath(target)
        Sdf.CreatePrimInLayer(edit.GetLayer(), into.GetParentPath())
        Sdf.CopySpec(layer, source_styles, edit.GetLayer(), into)
    for prim in prims:
        for relationship, _ in SLOTS:
            prim.RemoveProperty(relationship)
        if preset.is_of_volumes:
            for name in prim.GetAuthoredPropertyNames(lambda name: name.startswith(VOLUME)):
                if name not in _OF_THE_SMOKE:
                    prim.RemoveProperty(name)
        if preset.has_marks:
            for name in {SURFACE_MARKS_STYLE, *SURFACE_FIELDS} - _OF_THE_OBJECT:
                prim.RemoveProperty(name)
        for attribute in spec.attributes:
            prim.CreateAttribute(attribute.name, attribute.typeName, custom=False).Set(attribute.default)
        for rel in spec.relationships:
            targets = [path.ReplacePrefix(source_styles, target) for path in rel.targetPathList.GetAddedOrExplicitItems()]
            prim.CreateRelationship(rel.name, custom=False).SetTargets(targets)
    return target


def value(style, name: str, time=Usd.TimeCode.Default()):
    """A value of a prim, or None where nobody gave it one. A style leaves that to the next style."""
    attribute = style.GetAttribute(name)
    return attribute.Get(time) if attribute and attribute.HasAuthoredValue() else None


def is_animated(style, name: str) -> bool:
    """Whether a value has time samples. They win over a value without a time, so setting one would do nothing."""
    attribute = style.GetAttribute(name)
    return bool(attribute) and attribute.GetNumTimeSamples() > 0


def set_value(style, name: str, new) -> None:
    kind = _TYPES[name]
    style.CreateAttribute(name, kind, custom=False).Set(round(new) if kind == Sdf.ValueTypeNames.Int else new)


def clear_value(style, name: str) -> None:
    """Takes a value out of the layer that is edited."""
    style.RemoveProperty(name)


def parse_dashes(text: str) -> list[float] | None:
    """Lengths of dashes and gaps from a text such as "6 4" or "10, 3, 0, 3". None if it is not that."""
    try:
        numbers = [float(part) for part in text.replace(",", " ").split()]
    except ValueError:
        return None
    return numbers if all(number >= 0 for number in numbers) else None


def format_dashes(dashes) -> str:
    return " ".join("%g" % number for number in dashes or ())


def parse_cuts(text: str, tones: int) -> list[float] | None:
    """Where one of so many tones ends and the next begins, from a text such as "0.3 0.5". None if it is not that."""
    cuts = parse_dashes(text)
    fits = cuts is not None and len(cuts) == tones - 1 and all(cut <= 1 for cut in cuts) and cuts == sorted(set(cuts))
    return cuts if fits else None


def parse_joints(text: str) -> list[str]:
    """Names of joints from a text such as "LeftHand, RightHand". Of a joint's path only the last part is a name."""
    names = [part.strip("/").rsplit("/", 1)[-1] for part in text.replace(",", " ").split()]
    return list(dict.fromkeys(name for name in names if name))


def format_joints(joints) -> str:
    return " ".join(str(joint) for joint in joints or ())


def to_display(linear: float) -> float:
    """A linear value as sRGB, as a screen shows it."""
    linear = min(max(linear, 0.0), 1.0)
    return linear * 12.92 if linear <= 0.0031308 else 1.055 * linear ** (1 / 2.4) - 0.055


def to_linear(display: float) -> float:
    display = min(max(display, 0.0), 1.0)
    return display / 12.92 if display <= 0.04045 else ((display + 0.055) / 1.055) ** 2.4
