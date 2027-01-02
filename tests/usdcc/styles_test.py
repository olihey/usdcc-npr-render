"""What the Line Styles panel does to a stage, without usdcc.

    python -m unittest discover -s tests/usdcc -p "*_test.py"

Run with OpenUSD's Python bindings importable (PYTHONPATH). The schemas of this checkout are used, unless
LINE_STYLES_SCHEMALESS is set: usdcc may have none.
"""

import os
import sys
import unittest

from pxr import Gf, Plug, Sdf, Usd, Vt

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
STYLES_DIR = os.path.join(ROOT, "styles")

# Before the first stage: USD reads schemas once.
SCHEMALESS = bool(os.environ.get("LINE_STYLES_SCHEMALESS"))
if not SCHEMALESS:
    Plug.Registry().RegisterPlugins(os.path.join(ROOT, "schemas"))

# The package asks for usdcc and Qt only when usdcc activates it.
sys.path.insert(0, os.path.join(ROOT, "usdcc", "line_styles", "python"))
from usdcc_line_styles import styles  # noqa: E402


def make_stage(default_prim=True):
    stage = Usd.Stage.CreateInMemory()
    world = stage.DefinePrim("/World", "Xform")
    stage.DefinePrim("/World/Group", "Xform")
    stage.DefinePrim("/World/Group/Ball", "Sphere")
    stage.DefinePrim("/World/Box", "Cube")
    if default_prim:
        stage.SetDefaultPrim(world)
    return stage


class BindingTest(unittest.TestCase):
    def test_nothing_set(self):
        stage = make_stage()
        self.assertEqual(styles.binding(stage.GetPrimAtPath("/World/Box"), "npr:style"), styles.Binding(None, None))

    def test_own_and_inherited(self):
        stage = make_stage()
        thin = styles.create_style(stage, "Thin")
        thick = styles.create_style(stage, "Thick")
        styles.set_style([stage.GetPrimAtPath("/World")], "npr:style", thin)
        styles.set_style([stage.GetPrimAtPath("/World/Group")], "npr:style", thick)
        ball = stage.GetPrimAtPath("/World/Group/Ball")
        box = stage.GetPrimAtPath("/World/Box")
        self.assertEqual(styles.binding(ball, "npr:style"), styles.Binding(thick, Sdf.Path("/World/Group")))
        self.assertEqual(styles.binding(box, "npr:style"), styles.Binding(thin, Sdf.Path("/World")))
        # Each kind of line by itself.
        self.assertEqual(styles.binding(ball, "npr:outline:style"), styles.Binding(None, None))

    def test_no_style_stops_what_is_above(self):
        stage = make_stage()
        thin = styles.create_style(stage, "Thin")
        styles.set_style([stage.GetPrimAtPath("/World")], "npr:style", thin)
        box = stage.GetPrimAtPath("/World/Box")
        styles.set_style([box], "npr:style", None)
        self.assertEqual(styles.binding(box, "npr:style"), styles.Binding(None, box.GetPath()))
        self.assertTrue(box.HasRelationship("npr:style"))

    def test_clear_gives_way_to_the_prim_above(self):
        stage = make_stage()
        thin = styles.create_style(stage, "Thin")
        box = stage.GetPrimAtPath("/World/Box")
        styles.set_style([stage.GetPrimAtPath("/World")], "npr:style", thin)
        styles.set_style([box], "npr:style", None)
        styles.clear_style([box], "npr:style")
        self.assertFalse(box.HasRelationship("npr:style"))
        self.assertEqual(styles.binding(box, "npr:style"), styles.Binding(thin, Sdf.Path("/World")))


class StylesTest(unittest.TestCase):
    def test_create_below_the_default_prim(self):
        stage = make_stage()
        first = styles.create_style(stage, "Thin")
        second = styles.create_style(stage, "Thin")
        self.assertEqual(first, Sdf.Path("/World/LineStyles/Thin"))
        self.assertEqual(second, Sdf.Path("/World/LineStyles/Thin2"))
        self.assertEqual(stage.GetPrimAtPath("/World/LineStyles").GetTypeName(), "Scope")
        self.assertTrue(styles.is_style(stage.GetPrimAtPath(first)))
        self.assertEqual(styles.styles(stage), [first, second])
        self.assertEqual(styles.label(stage, first), "Thin")

    def test_create_without_a_default_prim(self):
        stage = make_stage(default_prim=False)
        self.assertEqual(styles.create_style(stage, "my style"), Sdf.Path("/LineStyles/my_style"))

    def test_values(self):
        stage = make_stage()
        style = stage.GetPrimAtPath(styles.create_style(stage))
        self.assertIsNone(styles.value(style, "npr:width"))
        styles.set_value(style, "npr:width", 2.5)
        styles.set_value(style, "npr:color", Gf.Vec3f(0.5, 0, 0))
        styles.set_value(style, "npr:dashes", [6, 4])
        styles.set_value(style, "npr:show", False)
        self.assertEqual(styles.value(style, "npr:width"), 2.5)
        self.assertEqual(styles.value(style, "npr:color"), Gf.Vec3f(0.5, 0, 0))
        self.assertEqual(list(styles.value(style, "npr:dashes")), [6, 4])
        self.assertIs(styles.value(style, "npr:show"), False)
        self.assertEqual(style.GetAttribute("npr:width").GetTypeName(), Sdf.ValueTypeNames.Float)
        self.assertFalse(style.GetAttribute("npr:width").IsCustom())
        styles.clear_value(style, "npr:width")
        self.assertIsNone(styles.value(style, "npr:width"))

    def test_dashes_as_text(self):
        self.assertEqual(styles.parse_dashes("6 4"), [6, 4])
        self.assertEqual(styles.parse_dashes("10, 3, 0,3"), [10, 3, 0, 3])
        self.assertEqual(styles.parse_dashes(""), [])
        self.assertIsNone(styles.parse_dashes("6 x"))
        self.assertIsNone(styles.parse_dashes("6 -4"))
        self.assertEqual(styles.format_dashes([6, 4.5]), "6 4.5")
        self.assertEqual(styles.format_dashes(None), "")

    def test_colors_for_the_screen(self):
        for linear in (0.0, 0.001, 0.02, 0.18, 0.5, 1.0):
            self.assertAlmostEqual(styles.to_linear(styles.to_display(linear)), linear, places=6)
        self.assertAlmostEqual(styles.to_display(0.18), 0.4614, places=3)
        self.assertAlmostEqual(styles.to_display(2.0), 1.0)


    def test_animated_values(self):
        stage = make_stage()
        style = stage.GetPrimAtPath(styles.create_style(stage))
        self.assertFalse(styles.is_animated(style, "npr:width"))
        styles.set_value(style, "npr:width", 1.5)
        self.assertFalse(styles.is_animated(style, "npr:width"))
        style.GetAttribute("npr:width").Set(2.0, 10)
        self.assertTrue(styles.is_animated(style, "npr:width"))
        self.assertEqual(styles.value(style, "npr:width", 10), 2.0)


class MotionTest(unittest.TestCase):
    def test_nothing_set(self):
        self.assertEqual(styles.motion(make_stage().GetPrimAtPath("/World/Box")), styles.Motion(None, None))

    def test_the_nearest_prim_says_it(self):
        stage = make_stage()
        world, group = stage.GetPrimAtPath("/World"), stage.GetPrimAtPath("/World/Group")
        ball, box = stage.GetPrimAtPath("/World/Group/Ball"), stage.GetPrimAtPath("/World/Box")
        styles.set_motion([world], "smear")
        styles.set_motion([group], "none")
        self.assertEqual(styles.motion(box), styles.Motion("smear", world.GetPath()))
        self.assertEqual(styles.motion(ball), styles.Motion("none", group.GetPath()))
        attribute = world.GetAttribute("npr:motion")
        self.assertEqual(attribute.GetTypeName(), Sdf.ValueTypeNames.Token)
        self.assertFalse(attribute.IsCustom())

    def test_clear_takes_all_of_it_back(self):
        stage = make_stage()
        world, box = stage.GetPrimAtPath("/World"), stage.GetPrimAtPath("/World/Box")
        styles.set_motion([world], "lines")
        styles.set_motion([box], "smear")
        styles.set_value(box, "npr:motion:length", 2.0)
        styles.set_value(box, styles.JOINTS, ["LeftHand", "RightHand"])
        self.assertEqual(styles.value(box, "npr:motion:length"), 2.0)
        self.assertEqual(list(styles.value(box, styles.JOINTS)), ["LeftHand", "RightHand"])
        styles.clear_motion([box])
        self.assertEqual(box.GetAuthoredPropertiesInNamespace("npr:motion"), [])
        self.assertFalse(box.GetAttribute("npr:motion").HasAuthoredValue())
        self.assertEqual(styles.motion(box), styles.Motion("lines", world.GetPath()))

    def test_it_may_change_with_the_frame(self):
        stage = make_stage()
        world, box = stage.GetPrimAtPath("/World"), stage.GetPrimAtPath("/World/Box")
        styles.set_motion([world], "none")
        attribute = world.GetAttribute("npr:motion")
        attribute.Set("smear", 1)
        attribute.Set("none", 18)
        self.assertTrue(styles.is_animated(world, styles.MOTION))
        self.assertEqual(styles.motion(box, 12).kind, "smear")
        self.assertEqual(styles.motion(box, 18).kind, "none")

    def test_not_on_the_settings_of_a_picture(self):
        stage = make_stage()
        self.assertTrue(styles.can_move(stage.GetPrimAtPath("/World/Box")))
        self.assertFalse(styles.can_move(stage.DefinePrim("/Render", "RenderSettings")))

    def test_joints_as_text(self):
        self.assertEqual(styles.parse_joints("LeftHand, RightHand"), ["LeftHand", "RightHand"])
        self.assertEqual(styles.parse_joints("Hips/Spine/LeftHand  LeftHand /"), ["LeftHand"])
        self.assertEqual(styles.parse_joints(" "), [])
        self.assertEqual(styles.format_joints(["LeftHand", "RightHand"]), "LeftHand RightHand")
        self.assertEqual(styles.format_joints(None), "")


def make_smoke():
    stage = make_stage()
    stage.DefinePrim("/World/Group/Smoke", "Volume")
    stage.DefinePrim("/World/Steam", "Volume")
    return stage


class VolumeTest(unittest.TestCase):
    def test_volumes_of_a_selection(self):
        stage = make_smoke()
        world, smoke = stage.GetPrimAtPath("/World"), stage.GetPrimAtPath("/World/Group/Smoke")
        steam = stage.GetPrimAtPath("/World/Steam")
        self.assertEqual(styles.volumes([world, smoke]), [smoke, steam])
        self.assertEqual(styles.volumes([smoke]), [smoke])
        self.assertEqual(styles.volumes([stage.GetPrimAtPath("/World/Box")]), [])
        self.assertEqual(styles.volumes([world], 4), [smoke])  # World, Group, Ball and Smoke

    def test_each_value_comes_from_the_nearest_prim(self):
        stage = make_smoke()
        world, smoke = stage.GetPrimAtPath("/World"), stage.GetPrimAtPath("/World/Group/Smoke")
        self.assertEqual(styles.inherited(smoke, styles.FILL), ("none", None))
        styles.set_value(world, styles.FILL, "shapes")
        styles.set_value(smoke, styles.STRENGTH, 2.0)
        self.assertEqual(styles.inherited(smoke, styles.FILL), ("shapes", world.GetPath()))
        self.assertEqual(styles.inherited(smoke, styles.STRENGTH), (2.0, smoke.GetPath()))
        self.assertFalse(world.GetAttribute(styles.FILL).IsCustom())

    def test_hold(self):
        stage = make_smoke()
        world, smoke = stage.GetPrimAtPath("/World"), stage.GetPrimAtPath("/World/Group/Smoke")
        steam = stage.GetPrimAtPath("/World/Steam")
        numbers = {"volumes": {"/World/Group/Smoke": {"strength": 8.75, "hottest": 1200.0},
                               "/World/Steam": {"strength": 0.0}, "/Other": {"strength": 3.0}}}
        self.assertEqual(set(styles.held([world], numbers)), {smoke.GetPath()})
        styles.hold([world], numbers)
        self.assertEqual(styles.value(smoke, styles.STRENGTH), 8.75)
        self.assertEqual(styles.value(smoke, styles.HOTTEST), 1200.0)
        self.assertIsNone(styles.value(steam, styles.STRENGTH))  # None of it is in the picture
        self.assertEqual(styles.held([steam], numbers), {})
        numbers["volumes"]["/World/Steam"] = {"strength": 0.5}
        styles.hold([steam], numbers)
        self.assertEqual(styles.value(steam, styles.STRENGTH), 0.5)
        self.assertIsNone(styles.value(steam, styles.HOTTEST))  # Nothing is hot
        self.assertEqual(styles.held([steam], {}), {})

    def test_the_hot_color_is_a_list_of_one(self):
        stage = make_smoke()
        world, smoke = stage.GetPrimAtPath("/World"), stage.GetPrimAtPath("/World/Group/Smoke")
        self.assertEqual(styles.painted(smoke, styles.HEAT_COLORS), ([(1.0, 0.75, 0.35)], None))
        styles.set_value(smoke, styles.HOT_COLOR, (1, 0, 0))
        self.assertEqual(styles.painted(smoke, styles.HEAT_COLORS), ([(1, 0, 0)], smoke.GetPath()))
        # The renderer looks for the colors first, on all prims.
        styles.set_value(world, styles.HEAT_COLORS, [(0, 1, 0), (0, 0, 1)])
        colors, source = styles.painted(smoke, styles.HEAT_COLORS)
        self.assertEqual((list(colors), source), ([(0, 1, 0), (0, 0, 1)], world.GetPath()))

    def test_a_preset_for_smoke_leaves_the_material_its_colors(self):
        found = {preset.name: preset for preset in styles.presets(STYLES_DIR)}
        stage = make_smoke()
        smoke = stage.GetPrimAtPath("/World/Group/Smoke")
        of_colors = (styles.COLORS, styles.HOT_COLOR, styles.HEAT_COLORS, styles.COLORS_FROM)
        styles.apply_preset(stage, [smoke], found["Fire"])
        self.assertIsNotNone(styles.value(smoke, styles.COLORS))
        for name in ("OilSmoke", "FlatSmoke"):
            styles.set_value(smoke, styles.COLORS_FROM, "colors")
            styles.apply_preset(stage, [smoke], found[name])
            self.assertEqual([styles.value(smoke, one) for one in of_colors], [None] * 4, name)

    def test_a_preset_for_smoke_goes_to_volumes_only(self):
        found = {preset.name: preset for preset in styles.presets(STYLES_DIR)}
        stage = make_smoke()
        group, ball = stage.GetPrimAtPath("/World/Group"), stage.GetPrimAtPath("/World/Group/Ball")
        smoke = stage.GetPrimAtPath("/World/Group/Smoke")
        styles.set_value(smoke, styles.STRENGTH, 8.75)
        styles.set_value(smoke, styles.CUTS, [0.2, 0.6])
        styles.apply_preset(stage, [group], found["OilSmoke"])
        self.assertEqual(styles.value(smoke, styles.FILL), "strokes")
        self.assertEqual(styles.binding(smoke, styles.FILL_STYLE).style, Sdf.Path("/World/LineStyles/OilSmoke/Paint"))
        for prim in (group, ball):
            self.assertEqual(prim.GetAuthoredPropertyNames(lambda name: name.startswith("npr:")), [])
        # What is of the smoke stays, and what is of the look before goes.
        self.assertEqual(styles.value(smoke, styles.STRENGTH), 8.75)
        self.assertIsNone(styles.value(smoke, styles.CUTS))
        styles.apply_preset(stage, [smoke], found["InkedSmoke"])
        self.assertIsNone(styles.value(smoke, styles.COLORS))
        self.assertIsNone(styles.binding(smoke, styles.FILL_STYLE).source)
        # One for lines leaves how it is painted.
        styles.apply_preset(stage, [smoke], found["Fire"])
        styles.apply_preset(stage, [smoke], found["TechnicalPen"])
        self.assertEqual(styles.value(smoke, styles.FILL), "strokes")
        with self.assertRaises(ValueError):
            styles.apply_preset(stage, [stage.GetPrimAtPath("/World/Box")], found["Fire"])

    def test_cuts_fit_the_colors(self):
        stage = make_smoke()
        smoke = stage.GetPrimAtPath("/World/Group/Smoke")
        self.assertEqual(styles.painted(smoke, styles.CUTS), ([0.3, 0.5], None))
        styles.set_value(smoke, styles.CUTS, [0.25, 0.5])
        self.assertEqual(styles.painted(smoke, styles.CUTS), (Vt.FloatArray([0.25, 0.5]), smoke.GetPath()))
        # As the renderer has them.
        for tones, wanted in ((1, []), (2, [0.4]), (4, [0.2, 0.4, 0.6]), (5, [0.16, 0.32, 0.48, 0.64])):
            styles.set_value(smoke, styles.COLORS, [(0.5, 0.5, 0.5)] * tones)
            found, source = styles.painted(smoke, styles.CUTS)
            self.assertIsNone(source)
            self.assertEqual([round(cut, 6) for cut in found], wanted)

    def test_cuts_as_text(self):
        self.assertEqual(styles.parse_cuts("0.3, 0.5", 3), [0.3, 0.5])
        self.assertEqual(styles.parse_cuts("", 1), [])
        for text in ("0.3", "0.5 0.3", "0.3 0.3", "0.3 1.5", "a b"):
            self.assertIsNone(styles.parse_cuts(text, 3), text)


class MarksTest(unittest.TestCase):
    def test_each_value_comes_from_the_nearest_prim(self):
        stage = make_stage()
        world, ball = stage.GetPrimAtPath("/World"), stage.GetPrimAtPath("/World/Group/Ball")
        self.assertEqual(styles.inherited(ball, styles.SURFACE_MARKS), ("none", None))
        self.assertEqual(styles.inherited(ball, styles.SURFACE_MARKS_SHADES), (True, None))
        styles.set_value(world, styles.SURFACE_MARKS, "dots")
        styles.set_value(world, styles.SURFACE_MARKS_SHADES, False)
        styles.set_value(ball, styles.SURFACE_MARKS, "none")
        self.assertEqual(styles.inherited(ball, styles.SURFACE_MARKS), ("none", ball.GetPath()))
        self.assertEqual(styles.inherited(ball, styles.SURFACE_MARKS_SHADES), (False, world.GetPath()))
        styles.clear_value(ball, styles.SURFACE_MARKS)
        self.assertEqual(styles.inherited(ball, styles.SURFACE_MARKS), ("dots", world.GetPath()))

    def test_a_preset_leaves_what_is_of_the_object(self):
        found = {preset.name: preset for preset in styles.presets(STYLES_DIR)}
        stage = make_stage()
        box = stage.GetPrimAtPath("/World/Box")
        styles.set_value(box, styles.SURFACE_MARKS_AXIS, Gf.Vec3f(1, 0, 0))
        styles.set_value(box, styles.SURFACE_MARKS_SHADES, False)
        styles.set_value(box, styles.SURFACE_MARKS_MATERIAL, 1.0)
        styles.apply_preset(stage, [box], found["Scratchboard"])
        self.assertEqual(styles.value(box, styles.SURFACE_MARKS), "engraving")
        self.assertEqual(styles.value(box, styles.SURFACE_MARKS_TONE), "light")
        self.assertIsNone(styles.value(box, styles.SURFACE_MARKS_MATERIAL))
        self.assertEqual(styles.value(box, styles.SURFACE_MARKS_AXIS), Gf.Vec3f(1, 0, 0))
        self.assertIs(styles.value(box, styles.SURFACE_MARKS_SHADES), False)
        self.assertEqual(styles.binding(box, styles.SURFACE_MARKS_STYLE).style,
                         Sdf.Path("/World/LineStyles/Scratchboard/Scratch"))
        # Another one takes the place of all of its look.
        styles.apply_preset(stage, [box], found["Stippled"])
        self.assertEqual(styles.value(box, styles.SURFACE_MARKS), "dots")
        self.assertIsNone(styles.value(box, styles.SURFACE_MARKS_TONE))
        self.assertEqual(styles.binding(box, styles.SURFACE_MARKS_STYLE).style, Sdf.Path("/World/LineStyles/Stippled/Dots"))
        # One for lines leaves the marks, and so does one for smoke, which goes to volumes only.
        styles.apply_preset(stage, [box], found["TechnicalPen"])
        self.assertEqual(styles.value(box, styles.SURFACE_MARKS), "dots")
        self.assertEqual(styles.binding(box, styles.SURFACE_MARKS_STYLE).style, Sdf.Path("/World/LineStyles/Stippled/Dots"))
        self.assertEqual(styles.binding(box, "npr:style").style, Sdf.Path("/World/LineStyles/TechnicalPen/Line"))


@unittest.skipIf(SCHEMALESS, "without the schemas")
class SchemaTest(unittest.TestCase):
    """The schemas give prims attributes and relationships that nobody authored."""

    def test_a_default_is_no_value(self):
        stage = make_stage()
        style = stage.GetPrimAtPath(styles.create_style(stage))
        self.assertIn("LineLookAPI", style.GetAppliedSchemas())
        for name in styles.FIELDS:
            self.assertTrue(style.HasAttribute(name), name)
            self.assertIsNone(styles.value(style, name), name)
            self.assertFalse(styles.is_animated(style, name), name)

    def test_a_relationship_nobody_authored_asks_for_nothing(self):
        stage = make_stage()
        thin = styles.create_style(stage, "Thin")
        world, box = stage.GetPrimAtPath("/World"), stage.GetPrimAtPath("/World/Box")
        styles.set_style([world], "npr:style", thin)
        box.AddAppliedSchema("LineStyleBindingAPI")
        self.assertTrue(box.HasRelationship("npr:style"))
        self.assertEqual(styles.binding(box, "npr:style"), styles.Binding(thin, world.GetPath()))
        styles.set_style([box], "npr:style", None)
        self.assertEqual(styles.binding(box, "npr:style"), styles.Binding(None, box.GetPath()))
        styles.clear_style([box], "npr:style")
        self.assertEqual(styles.binding(box, "npr:style"), styles.Binding(thin, world.GetPath()))

    def test_the_panel_knows_what_the_schemas_have(self):
        registry = Usd.SchemaRegistry()
        relationships = registry.FindAppliedAPIPrimDefinition("LineStyleBindingAPI").GetPropertyNames()
        self.assertEqual({name for name, _ in styles.SLOTS}, set(relationships))
        style = registry.FindConcretePrimDefinition("LineStyle")
        for name, kind in styles.FIELDS.items():
            self.assertEqual(style.GetAttributeDefinition(name).GetTypeName(), kind, name)
        motion = registry.FindAppliedAPIPrimDefinition("LineMotionAPI")
        self.assertEqual({styles.MOTION, *styles.MOTION_FIELDS}, set(motion.GetPropertyNames()))
        for name, kind in styles.MOTION_FIELDS.items():
            self.assertEqual(motion.GetAttributeDefinition(name).GetTypeName(), kind, name)
        words = motion.GetAttributeDefinition(styles.MOTION).GetMetadata("allowedTokens")
        self.assertEqual({"none", *(kind for kind, _ in styles.MOTIONS)}, set(words))

    def test_volumes(self):
        registry = Usd.SchemaRegistry()
        volume = registry.FindAppliedAPIPrimDefinition("LineVolumeAPI")
        for name, (kind, default) in styles.VOLUME_FIELDS.items():
            attribute = volume.GetAttributeDefinition(name)
            self.assertEqual(attribute.GetTypeName(), kind, name)
            if default is None:
                self.assertIsNone(attribute.GetFallbackValue(), name)
                continue
            stage = Usd.Stage.CreateInMemory()
            made = stage.DefinePrim("/Made").CreateAttribute(name, kind)
            made.Set(default)
            self.assertEqual(attribute.GetFallbackValue(), made.Get(), name)
        self.assertIn(styles.FILL_STYLE, volume.GetPropertyNames())
        words = volume.GetAttributeDefinition(styles.FILL).GetMetadata("allowedTokens")
        self.assertEqual([fill for fill, _ in styles.FILLS], list(words))
        self.assertIn(styles.MARKS_STYLE, volume.GetPropertyNames())
        for name, words in styles.VOLUME_WORDS.items():
            known = volume.GetAttributeDefinition(name).GetMetadata("allowedTokens")
            self.assertEqual([word for word, _ in words], list(known), name)
        for name in styles._OF_THE_SMOKE:
            self.assertIn(name, volume.GetPropertyNames())
        # A default is no value here either.
        stage = make_smoke()
        smoke = stage.GetPrimAtPath("/World/Group/Smoke")
        styles.set_value(stage.GetPrimAtPath("/World"), styles.FILL, "strokes")
        smoke.AddAppliedSchema("LineVolumeAPI")
        self.assertEqual(styles.inherited(smoke, styles.FILL), ("strokes", Sdf.Path("/World")))

    def test_marks(self):
        marks = Usd.SchemaRegistry().FindAppliedAPIPrimDefinition("LineMarksAPI")
        # The panel has all of them.
        self.assertEqual({styles.SURFACE_MARKS_STYLE, *styles.SURFACE_FIELDS}, set(marks.GetPropertyNames()))
        for name, (kind, default) in styles.SURFACE_FIELDS.items():
            attribute = marks.GetAttributeDefinition(name)
            self.assertEqual(attribute.GetTypeName(), kind, name)
            stage = Usd.Stage.CreateInMemory()
            made = stage.DefinePrim("/Made").CreateAttribute(name, kind)
            made.Set(default)
            self.assertEqual(attribute.GetFallbackValue(), made.Get(), name)
        for name, words in styles.SURFACE_WORDS.items():
            known = marks.GetAttributeDefinition(name).GetMetadata("allowedTokens")
            self.assertEqual([word for word, _ in words], list(known), name)
        # A default is no value here either.
        stage = make_stage()
        box = stage.GetPrimAtPath("/World/Box")
        styles.set_value(stage.GetPrimAtPath("/World"), styles.SURFACE_MARKS, "hatching")
        box.AddAppliedSchema("LineMarksAPI")
        self.assertEqual(styles.inherited(box, styles.SURFACE_MARKS), ("hatching", Sdf.Path("/World")))

    def test_a_motion_nobody_authored_says_nothing(self):
        stage = make_stage()
        world, box = stage.GetPrimAtPath("/World"), stage.GetPrimAtPath("/World/Box")
        styles.set_motion([world], "smear")
        box.AddAppliedSchema("LineMotionAPI")
        self.assertTrue(box.HasAttribute("npr:motion"))
        self.assertEqual(styles.motion(box), styles.Motion("smear", world.GetPath()))
        self.assertIsNone(styles.value(box, "npr:motion:length"))


class PresetTest(unittest.TestCase):
    def test_the_presets_that_come_with_the_renderer(self):
        found = styles.presets(STYLES_DIR)
        names = [preset.name for preset in found]
        self.assertEqual(len(names), 63)
        self.assertEqual(len(set(names)), 63)
        self.assertEqual({preset.name for preset in found if preset.is_of_volumes},
                         {"InkedSmoke", "FlatSmoke", "OilSmoke", "Fire", "Shimmer", "WashedSmoke", "ReliefSmoke",
                          "EngravedSmoke", "HatchedSmoke", "DottedSmoke", "RibbonSmoke", "PaperSmoke", "CrystalSmoke",
                          "CloudSmoke", "TornSmoke", "FlameTongues", "Mist"})
        marked = [preset for preset in found if preset.has_marks]
        self.assertEqual([preset.name for preset in marked],
                         ["Engraved", "Woodcut", "Inked", "PenHatched", "CharcoalHatched", "Stippled", "Scratchboard",
                          "OilPainting", "GouachePainting", "PosterPaint", "TintedDrawing",
                          "DivisionistPainting", "FourPigments", "KnifePainting",
                          "CutPaper", "PaperCollage", "PaperTheatre"])
        self.assertEqual({preset.group for preset in marked}, {"Marks on surfaces", "Painted surfaces", "Cut paper"})
        brush = next(preset for preset in found if preset.name == "BrushPen")
        self.assertEqual(brush.group, "Ink")
        self.assertTrue(brush.doc)
        self.assertEqual(next(preset for preset in found if preset.name == "Charcoal").group, "Dry media")
        self.assertEqual(styles.presets(os.path.join(STYLES_DIR, "none")), [])

    def test_every_preset_draws_as_a_reference_to_it_would(self):
        for preset in styles.presets(STYLES_DIR):
            with self.subTest(preset=preset.name):
                stage = make_stage()
                box = stage.GetPrimAtPath("/World/Box")
                if preset.is_of_volumes:
                    box.SetTypeName("Volume")
                scope = styles.apply_preset(stage, [box], preset)
                self.assertEqual(scope, Sdf.Path("/World/LineStyles").AppendChild(preset.name))

                wanted = Usd.Stage.CreateInMemory()
                reference = wanted.DefinePrim("/Box")
                reference.GetReferences().AddReference(preset.file, "/" + preset.name)
                relationships = [rel.GetName() for rel in reference.GetAuthoredRelationships()]
                self.assertTrue(relationships)
                self.assertEqual([rel.GetName() for rel in box.GetAuthoredRelationships()], relationships)
                painted, wanted_paint = ({attribute.GetName(): attribute.Get() for attribute in prim.GetAuthoredAttributes()}
                                         for prim in (box, reference))
                self.assertEqual(painted, wanted_paint)
                for relationship in relationships:
                    copied = stage.GetPrimAtPath(styles.binding(box, relationship).style)
                    original = wanted.GetPrimAtPath(reference.GetRelationship(relationship).GetTargets()[0])
                    self.assertTrue(styles.is_style(copied), relationship)
                    self.assertEqual(copied.GetName(), original.GetName())
                    # The values that reach the renderer, those from a style it inherits included.
                    values = {attribute.GetName(): attribute.Get() for attribute in original.GetAuthoredAttributes()}
                    self.assertTrue(values)
                    self.assertEqual({attribute.GetName(): attribute.Get() for attribute in copied.GetAuthoredAttributes()}, values)

    def test_a_preset_replaces_the_one_before(self):
        found = {preset.name: preset for preset in styles.presets(STYLES_DIR)}
        stage = make_stage()
        box = stage.GetPrimAtPath("/World/Box")
        styles.apply_preset(stage, [box], found["LineAndWash"])
        self.assertTrue(box.HasRelationship("npr:under:style"))
        styles.apply_preset(stage, [box], found["TechnicalPen"])
        self.assertFalse(box.HasRelationship("npr:under:style"))
        self.assertEqual(styles.binding(box, "npr:style").style, Sdf.Path("/World/LineStyles/TechnicalPen/Line"))

    def test_a_preset_in_the_stage_keeps_its_changes(self):
        found = {preset.name: preset for preset in styles.presets(STYLES_DIR)}
        stage = make_stage()
        box, ball = stage.GetPrimAtPath("/World/Box"), stage.GetPrimAtPath("/World/Group/Ball")
        styles.apply_preset(stage, [box], found["TechnicalPen"])
        line = stage.GetPrimAtPath("/World/LineStyles/TechnicalPen/Line")
        styles.set_value(line, "npr:width", 7)
        styles.apply_preset(stage, [ball], found["TechnicalPen"])
        self.assertEqual(styles.value(line, "npr:width"), 7)
        self.assertEqual(styles.binding(ball, "npr:style").style, line.GetPath())

    def test_the_stage_needs_no_other_file(self):
        found = {preset.name: preset for preset in styles.presets(STYLES_DIR)}
        stage = make_stage()
        styles.apply_preset(stage, [stage.GetPrimAtPath("/World/Box")], found["GPen"])
        text = stage.GetRootLayer().ExportToString()
        self.assertNotIn("ink.usda", text)
        self.assertNotIn("</GPen/", text)  # An inherited style is the one in the stage.
        outline = stage.GetPrimAtPath("/World/LineStyles/GPen/Outline")
        self.assertEqual(outline.GetInherits().GetAllDirectInherits(), [Sdf.Path("/World/LineStyles/GPen/Line")])


if __name__ == "__main__":
    unittest.main()
