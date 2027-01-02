"""The Line Styles panel: presets, styles, marks and motion for the selected prims, how smoke among them is painted, and
the main values of a style.

Every change is one undo step in the stage's edit target. The panel shows the current stage and
follows its selection.
"""

from __future__ import annotations

import json
import os
import tempfile

from pxr import Gf, Plug
from PySide6 import QtCore, QtGui, QtWidgets

import usdcc.app
import usdcc.usd

from . import styles

INHERIT, NO_STYLE, STYLE, NEW = "inherit", "none", "style", "new"

# What a value starts with when it is turned on.
DEFAULTS = {
    "npr:show": True,
    "npr:width": 1.5,
    "npr:color": Gf.Vec3f(0, 0, 0),
    "npr:opacity": 1.0,
    "npr:dashes": [6.0, 4.0],
}
FIELD_TIP = "Off: the style leaves this to the style for all lines, and then to the renderer's settings."
ANIMATED_TIP = "It has time samples. Select the style to change them in the Attribute Editor."
ANIMATED_MOTION_TIP = "It has time samples. Change them in the Attribute Editor."
FIELD_TITLES = {
    "npr:width": "Width",
    "npr:color": "Color",
    "npr:opacity": "Opacity",
    "npr:dashes": "Dashes",
    "npr:show": "Show",
}
# What goes with a motion: its title, what it starts with when it is turned on, and a tip.
MOTION_NUMBERS = {
    "npr:motion:length": ("Length", 3.0, " frames", "Frames that the rear lags behind. Off: 3."),
    "npr:motion:lead": ("Lead", 0.5, " frames", "Frames that the front runs ahead. Off: 0.5."),
    "npr:motion:smearThreshold": ("Threshold", 0.0, "",
                                   "Units of the scene a frame. What is slower is not smeared. Off: 0."),
}
MOTION_TIPS = {
    "none": "No motion, whatever the prims above say.",
    "lines": "Lines behind what moves.",
    "multiples": "Its outline again where it was before.",
    "smear": "Every renderer draws it long, along the way it came.",
}
MOTION_TIP = "What shows that the selected prims move, and what is below them."
JOINTS_TIP = ("Names of joints, such as LeftHand RightHand. What follows one of them goes as one piece, and the rest "
              "stays as it is. A character needs them: without any, a smear tears a body that bends.")
# The plugin that smears. Without it every renderer draws the short shape and says nothing.
SMEAR_PLUGIN = "usdccSmear"
FILL_TIPS = {
    "none": "Lines around the smoke, and between its light and its shadow.",
    "shapes": "Each tone is an area of one color.",
    "strokes": "Strokes of a brush that go with the smoke. Without a paint they are oil.",
    "layers": "Shapes that go by how near the smoke is and not by its light, as cut paper.",
    "facets": "Shapes with straight sides, as of something cut.",
    "mist": "Nothing, but lines behind it get thinner bit by bit.",
}
FILL_TIP = "What is between the lines of the volumes that are selected, and of those below the selection."
VOLUME_TITLES = {styles.COLORS_FROM: "Colors from", styles.COLORS: "Colors", styles.CUTS: "Cuts",
                 styles.HEAT_COLORS: "Hot colors", styles.STRENGTH: "Strength", styles.HOTTEST: "Hottest",
                 styles.SMOOTH: "Smooth", styles.CALM: "Calm", styles.FACET_SIZE: "Facet size", styles.SHADOW: "Shadow"}
MARK_TITLES = {styles.MARKS: "Marks", styles.MARKS_PATTERN: "Pattern", styles.MARKS_TONE: "Widest in",
               styles.MARKS_SPACING: "Spacing", styles.MARKS_ANGLE: "Angle", styles.MARKS_BEND: "Bend",
               styles.MARKS_LIGHT_COLOR: "Light side"}
EDGE_TITLES = {styles.EDGE: "Edge", styles.EDGE_SIZE: "Size", styles.EDGE_AMOUNT: "Amount", styles.LOST: "Lost outline"}
ALL_VOLUME_TITLES = {**VOLUME_TITLES, **MARK_TITLES, **EDGE_TITLES}
SURFACE_TITLES = {styles.SURFACE_MARKS: "Marks", styles.SURFACE_MARKS_PATTERN: "Pattern",
                  styles.SURFACE_MARKS_TONE: "Widest in", styles.SURFACE_MARKS_SPACING: "Spacing",
                  styles.SURFACE_MARKS_FILL: "Fill", styles.SURFACE_MARKS_GAP: "Gap",
                  styles.SURFACE_MARKS_ALONG: "Along", styles.SURFACE_MARKS_AXIS: "Axis",
                  styles.SURFACE_MARKS_MATERIAL: "Material", styles.SURFACE_MARKS_DETAIL: "Detail",
                  styles.SURFACE_MARKS_BRUSH: "Brush", styles.SURFACE_MARKS_VARIETY: "Variety",
                  styles.SURFACE_MARKS_COLORS: "Colors", styles.SURFACE_MARKS_PIGMENTS: "Pigments",
                  styles.SURFACE_MARKS_SHEETS: "Sheets", styles.SURFACE_MARKS_SHADOW: "Sheet shadow",
                  styles.SURFACE_MARKS_CURL: "Curl",
                  styles.SURFACE_MARKS_SHADES: "Shadows"}
# Of a number: from, to, a step and digits after the point.
VALUE_NUMBERS = {
    styles.STRENGTH: (0, 1e9, None, 5), styles.HOTTEST: (0, 1e9, None, 5),
    styles.SMOOTH: (0, 100, 0.5, 2), styles.CALM: (0, 100, 1, 2),
    styles.FACET_SIZE: (2, 400, 5, 1), styles.SHADOW: (0, 100, 1, 1),
    styles.MARKS_SPACING: (2, 400, 1, 2), styles.MARKS_ANGLE: (-360, 360, 5, 1), styles.MARKS_BEND: (-4, 4, 0.05, 2),
    styles.EDGE_SIZE: (2, 400, 5, 1), styles.EDGE_AMOUNT: (0, 1, 0.1, 2), styles.LOST: (0, 1, 0.1, 2),
    styles.SURFACE_MARKS_SPACING: (2, 400, 1, 2), styles.SURFACE_MARKS_MATERIAL: (0, 1, 0.1, 2),
    styles.SURFACE_MARKS_FILL: (0, 1, 0.05, 2), styles.SURFACE_MARKS_GAP: (0, 50, 0.5, 2),
    styles.SURFACE_MARKS_DETAIL: (0, 1, 0.1, 2), styles.SURFACE_MARKS_SHEETS: (1, 8, 1, 0),
    styles.SURFACE_MARKS_VARIETY: (0, 2, 0.1, 2),
    styles.SURFACE_MARKS_SHADOW: (0, 100, 1, 1), styles.SURFACE_MARKS_CURL: (0, 1, 0.1, 2),
}
# What a value starts with when it is turned on, if the renderer has none, or one that does nothing.
VALUE_STARTS = {styles.CALM: 9.0, styles.SHADOW: 6.0, styles.LOST: 0.5, styles.MARKS: "engraving", styles.EDGE: "scalloped",
                 styles.MARKS_LIGHT_COLOR: Gf.Vec3f(0.93, 0.92, 0.88), styles.SURFACE_MARKS: "engraving",
                styles.SURFACE_MARKS_SHADES: False, styles.SURFACE_MARKS_FILL: 0.4,
                styles.SURFACE_MARKS_GAP: 3.0, styles.SURFACE_MARKS_ALONG: "curvature",
                styles.SURFACE_MARKS_COLORS: [(0.03, 0.05, 0.13), (0.45, 0.11, 0.08), (0.85, 0.48, 0.14), (0.95, 0.86, 0.62)],
                styles.SURFACE_MARKS_BRUSH: "knife",
                styles.SURFACE_MARKS_PIGMENTS: [(0.9, 0.88, 0.8), (0.57, 0.3, 0.05), (0.5, 0.035, 0.02), (0.012, 0.012, 0.016)]}
VALUE_TIPS = {
    styles.COLORS_FROM: "Whether smoke and fire have the colors of the volume's material. Those below are for what it "
                        "does not say, and win over it unless this says The material. Off: they win.",
    styles.COLORS: "One for each tone, from shadow to light. Off: what the prims above say, or else the renderer's.",
    styles.CUTS: "How lit smoke is, from 0 to 1, where one tone ends and the next begins: one less than there are "
                 "colors, such as 0.3 0.5. Off: spread evenly.",
    styles.HEAT_COLORS: "Of what is hot, from cool to hot, if the volume has a field for that.",
    styles.STRENGTH: "How much smoke hides. Off: each picture finds its own, and in an animation the shapes swell and "
                     "shrink with that.",
    styles.HOTTEST: "The heat that counts as hot as can be, in the unit of the file. Off: that is the hottest place of "
                    "each picture, and in an animation the border of a fire moves with that.",
    styles.SMOOTH: "Pixels by which the smoke is blurred before its shapes are found.",
    styles.CALM: "The same for light and form alone, if it is more. They get quiet and the border stays sharp, which also "
                 "takes flicker out of an animation.",
    styles.FACET_SIZE: "Of facets, in pixels.",
    styles.SHADOW: "Of layers of paper: how far each throws a shadow on those below it, in pixels.",
    styles.MARKS: "What a pen draws over the paint for light and form.",
    styles.MARKS_PATTERN: "Crossed is for engraved lines and hatching, a spiral for engraved lines, and loose for "
                          "hatching and dots.",
    styles.MARKS_TONE: "Where marks are widest. The light is for a pale pen on a dark ground.",
    styles.MARKS_SPACING: "Pixels from one mark to the next, or of depth from one contour line to the next.",
    styles.MARKS_ANGLE: "Degrees from the horizontal.",
    styles.MARKS_BEND: "How far lines move up where the smoke comes nearer. 0 for straight ones.",
    styles.MARKS_LIGHT_COLOR: "The color of contour lines that face the light. With it the lines look like a relief.",
    styles.EDGE: "How the smoke ends, and what is hot in it.",
    styles.EDGE_SIZE: "Of a lobe, a spike, a tongue or a tear, in pixels.",
    styles.EDGE_AMOUNT: "How far they get out of the smoke.",
    styles.LOST: "How much of the outline is left out, from the side of the light on.",
    styles.SURFACE_MARKS: "What a pen draws on the selected meshes, and on those below the selection, for light and form. "
                          "Paint fills them with strokes of a brush in the color of the material, and cut paper makes sheets of them, one for each tone. None is for one that is to "
                          "have no marks when the prims above ask for them.",
    styles.SURFACE_MARKS_PATTERN: "Crossed has a second set of engraved lines or strokes where it is dark.",
    styles.SURFACE_MARKS_TONE: "Where marks are widest. The light is for a pale pen on a dark ground.",
    styles.SURFACE_MARKS_SPACING: "Pixels from one line to the next. Strokes and dots are closer where it is darkest. Of paint it is "
                                  "the width of the smallest brush, and of paper the smallest thing that is cut.",
    styles.SURFACE_MARKS_FILL: "How much of all tones is filled with ink, from the darkest on. Lines get wider towards it.",
    styles.SURFACE_MARKS_GAP: "Pixels of paper around something filled where it covers something else that is filled.",
    styles.SURFACE_MARKS_ALONG: "Which way engraved lines, strokes and paint go: where planes cut through the object, around its "
                                "form as rings around an arm, or along that arm.",
    styles.SURFACE_MARKS_AXIS: "The direction across the lines, in the space of the object: each is where a plane cuts "
                               "through it.",
    styles.SURFACE_MARKS_MATERIAL: "How much a dark material makes the tone darker, or how much of its color paint and paper have. With 0 all "
                                   "looks like plaster.",
    styles.SURFACE_MARKS_DETAIL: "Of paint: how much the smaller brushes do. With 0 there is only the widest one.",
    styles.SURFACE_MARKS_COLORS: "Of paint and paper: the colors from shadow to light, in place of that of the material. Off: what the prims "
                                 "above say, or else the material's.",
    styles.SURFACE_MARKS_BRUSH: "Of paint: strokes along the form, touches of pure colors that mix in the eye, or the broad slabs "
                                "of a palette knife.",
    styles.SURFACE_MARKS_VARIETY: "Of paint: how much one stroke differs from the next in its color, or how pure the colors of touches are.",
    styles.SURFACE_MARKS_PIGMENTS: "Of paint: the colors on the palette. All others are mixed from them. Off: what the prims above say, or else "
                                   "any color.",
    styles.SURFACE_MARKS_SHEETS: "Of paper: how many tones an object has, one sheet for each. Colors have their own number of them.",
    styles.SURFACE_MARKS_SHADOW: "Of paper: how far each sheet throws a shadow on those below it, in pixels.",
    styles.SURFACE_MARKS_CURL: "Of paper: how much the edges bend up.",
    styles.SURFACE_MARKS_SHADES: "Whether it throws shadows on what has marks. Turn it off for the dome of a sky.",
}
HOLD_TIP = ("Takes the strength and the heat that the renderer found for the picture in the viewport, and gives them "
            "to the volumes, so that all frames have the same. Go to a frame with much smoke first.")
MOST_TONES = 8
# The cuts between colors no longer fit if there are more or fewer of these.
CUTS_OF = {styles.COLORS: styles.CUTS, styles.HEAT_COLORS: styles.HEAT_CUTS}
RENDERER = "HdUsdccNprRendererPlugin"
WRITE_VOLUMES = "writeVolumes"  # The renderer's command that writes what it found
# The state of the rows is read from this many prims of a large selection. Changes go to all of them.
MOST_PRIMS_READ = 200
# Among so many prims below the selection a volume is looked for. The panel fills itself after every edit.
MOST_PRIMS_SEARCHED = 5000


def _to_qcolor(linear) -> QtGui.QColor:
    return QtGui.QColor.fromRgbF(*(styles.to_display(part) for part in linear))


def _to_linear(color: QtGui.QColor) -> Gf.Vec3f:
    return Gf.Vec3f(*(styles.to_linear(part) for part in (color.redF(), color.greenF(), color.blueF())))


def _show_color(button: QtWidgets.QAbstractButton, linear) -> None:
    swatch = QtGui.QPixmap(button.iconSize())
    swatch.fill(_to_qcolor(linear))
    button.setIcon(QtGui.QIcon(swatch))


class _Swatches(QtWidgets.QWidget):
    """A list of colors: a click changes one, and there can be more or fewer. `changed` gets the new ones."""

    def __init__(self, kind: str, title: str, more_tip: str, fewer_tip: str, changed, has_cuts: bool = True):
        super().__init__()
        self.colors = []
        self._title, self._changed = title, changed
        # In two rows, so that many colors do not make the panel wider.
        cells = QtWidgets.QGridLayout(self)
        cells.setContentsMargins(0, 0, 0, 0)
        cells.setSpacing(2)
        in_a_row = MOST_TONES // 2
        cells.setColumnStretch(in_a_row + 2, 1)
        self.buttons = []
        for i in range(MOST_TONES):
            button = QtWidgets.QToolButton()
            button.setObjectName("lineStyles%s%d" % (kind, i))
            button.setIconSize(QtCore.QSize(18, 14))
            button.clicked.connect(lambda _=False, i=i: self._pick(i))
            cells.addWidget(button, i // in_a_row, i % in_a_row)
            self.buttons.append(button)
        self.more, self.fewer = QtWidgets.QToolButton(), QtWidgets.QToolButton()
        for column, (button, name, text, tip, step) in enumerate((
                (self.more, "More", "+", more_tip, 1), (self.fewer, "Fewer", "\u2212", fewer_tip, -1)), in_a_row):
            button.setObjectName("lineStyles%s%ss" % (name, kind))
            button.setText(text)
            button.setToolTip(tip + (" Cuts that are set go, as they no longer fit: the colors are spread evenly." if has_cuts else ""))
            button.clicked.connect(lambda _=False, step=step: self._change(step))
            cells.addWidget(button, 0, column)

    def show_colors(self, colors) -> None:
        self.colors = [Gf.Vec3f(*color) for color in colors]
        for i, button in enumerate(self.buttons):
            button.setVisible(i < len(self.colors))
            if i < len(self.colors):
                _show_color(button, self.colors[i])
        self.more.setEnabled(len(self.colors) < MOST_TONES)
        self.fewer.setEnabled(len(self.colors) > 1)

    def _change(self, step: int) -> None:
        last = self.colors[-1] if self.colors else Gf.Vec3f(0)
        self._changed(self.colors[:-1] if step < 0 else self.colors + [(last + Gf.Vec3f(1)) / 2])

    def _pick(self, i: int) -> None:
        color = QtWidgets.QColorDialog.getColor(_to_qcolor(self.colors[i]), self, self._title)
        if color.isValid():
            self._changed([*self.colors[:i], _to_linear(color), *self.colors[i + 1:]])


class _Direction(QtWidgets.QWidget):
    """Three numbers. `changed` gets all of them when one is another."""

    def __init__(self, changed):
        super().__init__()
        row = QtWidgets.QHBoxLayout(self)
        row.setContentsMargins(0, 0, 0, 0)
        row.setSpacing(2)
        self.boxes = []
        for axis in "XYZ":
            box = QtWidgets.QDoubleSpinBox()
            box.setObjectName("lineStylesDirection" + axis)
            box.setRange(-1000, 1000)
            box.setDecimals(3)
            box.setSingleStep(0.1)
            box.setMinimumWidth(48)
            box.setButtonSymbols(QtWidgets.QAbstractSpinBox.ButtonSymbols.NoButtons)
            box.setKeyboardTracking(False)  # One undo step for a number that is typed
            box.valueChanged.connect(lambda _: changed(Gf.Vec3f(*(box.value() for box in self.boxes))))
            row.addWidget(box, 1)
            self.boxes.append(box)

    def show_direction(self, direction) -> None:
        for box, number in zip(self.boxes, direction):
            box.setValue(number)


def _numbers_of_volumes(stage) -> dict:
    """What usdcc NPR found for the volumes in the viewport that shows the stage, the one worked in first. Raises
    RuntimeError with what to do if there is none, or if it isn't done."""
    active = usdcc.app.active_viewport()
    viewports = ([active] if active else []) + usdcc.app.viewports()
    for viewport in viewports:
        if viewport.stage() != stage:
            continue
        renderers = [viewport] if viewport.renderer() == RENDERER else []
        renderers += [layer for layer in viewport.layers() if layer.renderer == RENDERER and layer.enabled]
        for renderer in renderers:
            if not viewport.is_converged():
                raise RuntimeError("The viewport is still drawing. Try again when it is done.")
            with tempfile.TemporaryDirectory() as folder:
                file = os.path.join(folder, "volumes.json")
                try:
                    is_written = renderer.run_renderer_command(WRITE_VOLUMES, file=file)
                except (AttributeError, TypeError):  # Before commands took arguments, and layers had some
                    raise RuntimeError("This needs a newer usdcc. Until then type the numbers in.") from None
                if is_written:
                    with open(file, encoding="utf-8") as written:
                        return json.load(written)
    raise RuntimeError("Show the volume in a viewport with usdcc NPR first.")


class StylePanel(QtWidgets.QWidget):
    def __init__(self, presets, log) -> None:
        super().__init__()
        self._log = log
        self._stage = None
        self._prims = []  # The selected prims that can ask for a style
        self._styles = None  # The stage's style prims; None: to be read again
        self._edited = None  # The path of the style whose values show
        self._follow = True  # The selection changed, so the values show its style
        self._filling = False
        self._stale = True
        self.boxes = {}  # relationship: its box, and the button that shows the style's values
        self.edit_buttons = {}
        self._choices = {}  # relationship: what each entry of its box stands for
        self._moving = []  # The selected prims that can say something about their motion
        self._motion_choices = []  # What each entry of the box for the motion stands for
        self._motion_animated = False  # What shows of it changes with the frame
        self._color = DEFAULTS["npr:color"]
        self._fill_choices = []  # What each entry of the box for how smoke is painted stands for
        self._values_animated = False

        content = QtWidgets.QWidget()
        layout = QtWidgets.QVBoxLayout(content)
        self.selection = QtWidgets.QLabel()
        self.selection.setObjectName("lineStylesSelection")
        self.selection.setWordWrap(True)
        layout.addWidget(self.selection)
        layout.addWidget(self._preset_row(presets))
        layout.addWidget(self._volume_group())
        layout.addWidget(self._marks_group())
        layout.addWidget(self._lines_group())
        layout.addWidget(self._surface_group())
        layout.addWidget(self._motion_group())
        layout.addWidget(self._style_group())
        self.status = QtWidgets.QLabel()
        self.status.setObjectName("lineStylesStatus")
        self.status.setWordWrap(True)
        layout.addWidget(self.status)
        layout.addStretch(1)

        scroll = QtWidgets.QScrollArea()
        scroll.setWidgetResizable(True)
        scroll.setFrameShape(QtWidgets.QFrame.Shape.NoFrame)
        scroll.setWidget(content)
        outer = QtWidgets.QVBoxLayout(self)
        outer.setContentsMargins(0, 0, 0, 0)
        outer.addWidget(scroll)

        self._timer = QtCore.QTimer(self)
        self._timer.setSingleShot(True)
        self._timer.setInterval(0)
        self._timer.timeout.connect(self.refresh)
        connections = [
            usdcc.app.connect("selection_changed", self._selection_changed),
            usdcc.app.connect("current_stage_changed", self._stage_changed),
            usdcc.app.connect("stage_edited", self._stage_edited),
            usdcc.app.connect("stage_closed", self._stage_changed),
            usdcc.app.connect("time_changed", self._time_changed),
        ]
        self.destroyed.connect(lambda: [connection.disconnect() for connection in connections])
        self.refresh()

    # What it is made of.

    def _preset_row(self, presets) -> QtWidgets.QWidget:
        row = QtWidgets.QWidget()
        layout = QtWidgets.QHBoxLayout(row)
        layout.setContentsMargins(0, 0, 0, 0)
        self.preset_box = QtWidgets.QComboBox()
        self.preset_box.setObjectName("lineStylesPreset")
        self._presets = []  # By entry; None for a heading
        group = None
        for preset in presets:
            if preset.group != group:
                group = preset.group
                self.preset_box.addItem(group)
                self.preset_box.model().item(self.preset_box.count() - 1).setEnabled(False)
                self._presets.append(None)
            self.preset_box.addItem("    " + preset.name)
            self.preset_box.setItemData(self.preset_box.count() - 1, preset.doc, QtCore.Qt.ItemDataRole.ToolTipRole)
            self._presets.append(preset)
        if presets:
            self.preset_box.setCurrentIndex(1)
        self.apply_button = QtWidgets.QPushButton("Apply")
        self.apply_button.setObjectName("lineStylesApply")
        self.apply_button.setToolTip("Draws the selected prims, and what is below them, in this look. "
                                     "Its styles are copied into the stage.")
        self.apply_button.clicked.connect(self._apply_preset)
        layout.addWidget(QtWidgets.QLabel("Preset"))
        layout.addWidget(self.preset_box, 1)
        layout.addWidget(self.apply_button)
        return row

    def _lines_group(self) -> QtWidgets.QWidget:
        self.lines_group = QtWidgets.QGroupBox("Lines")
        grid = QtWidgets.QGridLayout(self.lines_group)
        grid.setColumnStretch(1, 1)
        for row, (relationship, title) in enumerate(styles.SLOTS):
            self._add_style_row(grid, row, relationship, title)
        return self.lines_group

    def _add_style_row(self, grid: QtWidgets.QGridLayout, row: int, relationship: str, title: str) -> tuple:
        """Returns the widgets of the row."""
        box = QtWidgets.QComboBox()
        box.setObjectName("lineStyles." + relationship)
        box.setSizeAdjustPolicy(QtWidgets.QComboBox.SizeAdjustPolicy.AdjustToMinimumContentsLengthWithIcon)
        box.activated.connect(lambda index: self._style_picked(relationship, index))
        button = QtWidgets.QToolButton()
        button.setText("Edit")
        button.setToolTip("Shows this style's values below.")
        button.clicked.connect(lambda _=False: self._edit_row(relationship))
        label = QtWidgets.QLabel(title)
        grid.addWidget(label, row, 0)
        grid.addWidget(box, row, 1)
        grid.addWidget(button, row, 2)
        self.boxes[relationship] = box
        self.edit_buttons[relationship] = button
        return label, box, button

    def _motion_group(self) -> QtWidgets.QWidget:
        self.motion_group = QtWidgets.QGroupBox("Motion")
        grid = QtWidgets.QGridLayout(self.motion_group)
        grid.setColumnStretch(1, 1)
        self.motion_box = QtWidgets.QComboBox()
        self.motion_box.setObjectName("lineStyles." + styles.MOTION)
        self.motion_box.setSizeAdjustPolicy(QtWidgets.QComboBox.SizeAdjustPolicy.AdjustToMinimumContentsLengthWithIcon)
        self.motion_box.activated.connect(self._motion_picked)
        grid.addWidget(QtWidgets.QLabel("Shown as"), 0, 0)
        grid.addWidget(self.motion_box, 0, 1)
        self.joints_label = QtWidgets.QLabel("Joints")
        self.joints_edit = QtWidgets.QLineEdit()
        self.joints_edit.setObjectName("lineStylesValue." + styles.JOINTS)
        self.joints_edit.editingFinished.connect(self._joints_edited)
        grid.addWidget(self.joints_label, 1, 0)
        grid.addWidget(self.joints_edit, 1, 1)
        self.motion_checks = {}
        self.motion_numbers = {}
        for row, (name, (title, _, suffix, _)) in enumerate(MOTION_NUMBERS.items(), 2):
            check = QtWidgets.QCheckBox(title)
            check.setObjectName("lineStylesHas." + name)
            check.toggled.connect(lambda on, name=name: self._motion_number_toggled(name, on))
            box = QtWidgets.QDoubleSpinBox()
            box.setObjectName("lineStylesValue." + name)
            box.setRange(0, 1000000 if not suffix else 100)
            box.setDecimals(3 if not suffix else 2)
            box.setSingleStep(0.5 if suffix else 0.01)
            box.setSuffix(suffix)
            box.setKeyboardTracking(False)  # One undo step for a number that is typed
            box.valueChanged.connect(lambda number, name=name: self._set_motion_value(name, float(number)))
            grid.addWidget(check, row, 0)
            grid.addWidget(box, row, 1)
            self.motion_checks[name] = check
            self.motion_numbers[name] = box
        self.motion_note = QtWidgets.QLabel()
        self.motion_note.setObjectName("lineStylesMotionNote")
        self.motion_note.setWordWrap(True)
        grid.addWidget(self.motion_note, 2 + len(MOTION_NUMBERS), 0, 1, 2)
        return self.motion_group

    def _volume_group(self) -> QtWidgets.QWidget:
        self.volume_group = QtWidgets.QGroupBox("Volume")
        grid = QtWidgets.QGridLayout(self.volume_group)
        grid.setColumnStretch(1, 1)
        self.fill_box = QtWidgets.QComboBox()
        self.fill_box.setObjectName("lineStyles." + styles.FILL)
        self.fill_box.setSizeAdjustPolicy(QtWidgets.QComboBox.SizeAdjustPolicy.AdjustToMinimumContentsLengthWithIcon)
        self.fill_box.activated.connect(self._fill_picked)
        grid.addWidget(QtWidgets.QLabel("Painted as"), 0, 0)
        grid.addWidget(self.fill_box, 0, 1, 1, 2)
        self._add_style_row(grid, 1, styles.FILL_STYLE, "Paint")

        self.source_box = QtWidgets.QComboBox()
        for _, title in styles.SOURCES:
            self.source_box.addItem(title)
        self.source_box.activated.connect(
            lambda index: self._set_prim_value(styles.COLORS_FROM, styles.SOURCES[index][0]))
        self.tones = _Swatches("Tone", "Color of a Tone", "One more tone, lighter than the last.",
                               "Takes the lightest tone away.", lambda colors: self._set_colors(styles.COLORS, colors))
        self.heats = _Swatches("Heat", "Color of What Is Hot", "One more color for what is hotter than the last.",
                               "Takes the hottest color away.",
                               lambda colors: self._set_colors(styles.HEAT_COLORS, colors))
        self.cuts_edit = QtWidgets.QLineEdit()
        self.cuts_edit.editingFinished.connect(self._cuts_edited)
        self.value_editors = {styles.COLORS_FROM: self.source_box, styles.COLORS: self.tones,
                               styles.CUTS: self.cuts_edit, styles.HEAT_COLORS: self.heats}
        for name, (least, most, step, digits) in VALUE_NUMBERS.items():
            box = QtWidgets.QDoubleSpinBox()
            box.setRange(least, most)
            box.setDecimals(digits)
            if step is None:
                box.setSpecialValueText("From the picture")  # 0
                box.setStepType(QtWidgets.QAbstractSpinBox.StepType.AdaptiveDecimalStepType)
            else:
                box.setSingleStep(step)
            box.setKeyboardTracking(False)  # One undo step for a number that is typed
            box.valueChanged.connect(lambda number, name=name: self._set_prim_value(name, float(number)))
            self.value_editors[name] = box
        for name in (styles.MARKS, styles.MARKS_PATTERN, styles.MARKS_TONE, styles.EDGE, *styles.SURFACE_WORDS):
            words = QtWidgets.QComboBox()
            for _, title in styles.WORDS[name]:
                words.addItem(title)
            words.activated.connect(
                lambda index, name=name: self._set_prim_value(name, styles.WORDS[name][index][0]))
            self.value_editors[name] = words
        self.light_button = QtWidgets.QPushButton()
        self.light_button.clicked.connect(self._pick_light_color)
        self._light_color = VALUE_STARTS[styles.MARKS_LIGHT_COLOR]
        self.value_editors[styles.MARKS_LIGHT_COLOR] = self.light_button
        self.value_checks = {}
        self._add_value_rows(grid, 2, VOLUME_TITLES)
        self.hold_button = QtWidgets.QPushButton("Hold for Animation")
        self.hold_button.setObjectName("lineStylesHold")
        self.hold_button.setToolTip(HOLD_TIP)
        self.hold_button.clicked.connect(self._hold)
        grid.addWidget(self.hold_button, 2 + len(VOLUME_TITLES), 0, 1, 3)
        return self.volume_group

    def _marks_group(self) -> QtWidgets.QWidget:
        """What is drawn over the paint of volumes, and how they end. After _volume_group(), which makes the editors."""
        self.marks_group = QtWidgets.QGroupBox("Volume Marks and Edge")
        grid = QtWidgets.QGridLayout(self.marks_group)
        grid.setColumnStretch(1, 1)
        self._add_style_row(grid, 0, styles.MARKS_STYLE, "Pen")
        self._add_value_rows(grid, 1, MARK_TITLES)
        self._add_value_rows(grid, 1 + len(MARK_TITLES), EDGE_TITLES)
        return self.marks_group

    def _surface_group(self) -> QtWidgets.QWidget:
        """What is drawn on surfaces. After _volume_group(), too."""
        self.surface_group = QtWidgets.QGroupBox("Marks on Surfaces")
        grid = QtWidgets.QGridLayout(self.surface_group)
        grid.setColumnStretch(1, 1)
        self.axis_editor = _Direction(self._axis_edited)
        self.shades_box = QtWidgets.QCheckBox("Throws shadows")
        self.shades_box.toggled.connect(lambda on: self._set_prim_value(styles.SURFACE_MARKS_SHADES, bool(on)))
        self.value_editors[styles.SURFACE_MARKS_AXIS] = self.axis_editor
        self.paint_colors = _Swatches("Paint", "Color of Paint", "One more color, lighter than the last.", "Takes the lightest color away.",
                                      lambda colors: self._set_prim_value(styles.SURFACE_MARKS_COLORS, colors), False)
        self.value_editors[styles.SURFACE_MARKS_COLORS] = self.paint_colors
        self.pigments = _Swatches("Pigment", "Color of Pigment", "One more pigment.", "Takes the last pigment away.",
                                  lambda colors: self._set_prim_value(styles.SURFACE_MARKS_PIGMENTS, colors), False)
        self.value_editors[styles.SURFACE_MARKS_PIGMENTS] = self.pigments
        self.value_editors[styles.SURFACE_MARKS_SHADES] = self.shades_box
        self._add_value_rows(grid, 0, SURFACE_TITLES)
        # What counts only where there are marks. Whether something throws shadows also counts where there are none.
        self._of_marks = list(self._add_style_row(grid, len(SURFACE_TITLES), styles.SURFACE_MARKS_STYLE, "Pen"))
        for name in SURFACE_TITLES:
            if name not in (styles.SURFACE_MARKS, styles.SURFACE_MARKS_SHADES):
                self._of_marks += [self.value_checks[name], self.value_editors[name]]
        return self.surface_group

    def _add_value_rows(self, grid: QtWidgets.QGridLayout, first: int, titles: dict) -> None:
        for line, (name, title) in enumerate(titles.items(), first):
            check = QtWidgets.QCheckBox(title)
            check.setObjectName("lineStylesHas." + name)
            check.toggled.connect(lambda on, name=name: self._prim_value_toggled(name, on))
            self.value_editors[name].setObjectName("lineStylesValue." + name)
            grid.addWidget(check, line, 0)
            grid.addWidget(self.value_editors[name], line, 1, 1, 2)
            self.value_checks[name] = check

    def _style_group(self) -> QtWidgets.QWidget:
        self.style_group = QtWidgets.QGroupBox("Style")
        layout = QtWidgets.QVBoxLayout(self.style_group)
        top = QtWidgets.QHBoxLayout()
        self.style_box = QtWidgets.QComboBox()
        self.style_box.setObjectName("lineStylesStyle")
        self.style_box.setSizeAdjustPolicy(QtWidgets.QComboBox.SizeAdjustPolicy.AdjustToMinimumContentsLengthWithIcon)
        self.style_box.activated.connect(self._edited_picked)
        new_button = QtWidgets.QPushButton("New")
        new_button.setToolTip("A new style, which no prim asks for yet.")
        new_button.clicked.connect(self._new_style)
        self.select_button = QtWidgets.QPushButton("Select")
        self.select_button.setToolTip("Selects the style's prim. The Attribute Editor then shows all of its values.")
        self.select_button.clicked.connect(self._select_style)
        top.addWidget(self.style_box, 1)
        top.addWidget(new_button)
        top.addWidget(self.select_button)
        layout.addLayout(top)

        form = QtWidgets.QGridLayout()
        form.setColumnStretch(1, 1)
        self.checks = {}
        self.editors = {}
        self.width_box = QtWidgets.QDoubleSpinBox()
        self.width_box.setRange(0, 1000)
        self.width_box.setSingleStep(0.5)
        self.width_box.setSuffix(" px")
        self.width_box.setToolTip("Pixels in a picture as high as the reference height: the style's own "
                                  "npr:referenceHeight, or else the one in the renderer's settings.")
        self.opacity_box = QtWidgets.QDoubleSpinBox()
        self.opacity_box.setRange(0, 1)
        self.opacity_box.setSingleStep(0.05)
        for name, box in (("npr:width", self.width_box), ("npr:opacity", self.opacity_box)):
            box.setKeyboardTracking(False)  # One undo step for a number that is typed
            box.valueChanged.connect(lambda number, name=name: self._set_value(name, float(number)))
        self.color_button = QtWidgets.QPushButton()
        self.color_button.setIconSize(QtCore.QSize(48, 14))
        self.color_button.clicked.connect(self._pick_color)
        self.dashes_edit = QtWidgets.QLineEdit()
        self.dashes_edit.setPlaceholderText("Solid")
        self.dashes_edit.setToolTip("Lengths of dashes and gaps in turn, as multiples of the width. "
                                    "A dash of 0 is a dot. Empty is a solid line.")
        self.dashes_edit.editingFinished.connect(self._dashes_edited)
        self.show_box = QtWidgets.QCheckBox("Lines are drawn")
        self.show_box.toggled.connect(lambda on: self._set_value("npr:show", bool(on)))
        editors = {"npr:width": self.width_box, "npr:color": self.color_button, "npr:opacity": self.opacity_box,
                   "npr:dashes": self.dashes_edit, "npr:show": self.show_box}
        for row, (name, title) in enumerate(FIELD_TITLES.items()):
            check = QtWidgets.QCheckBox(title)
            check.setObjectName("lineStylesHas." + name)
            check.toggled.connect(lambda on, name=name: self._value_toggled(name, on))
            editors[name].setObjectName("lineStylesValue." + name)
            form.addWidget(check, row, 0)
            form.addWidget(editors[name], row, 1)
            self.checks[name] = check
            self.editors[name] = editors[name]
        layout.addLayout(form)
        hint = QtWidgets.QLabel("A style has many more values, for lines by hand, pencil and paint. "
                                "Select it to see them in the Attribute Editor.")
        hint.setWordWrap(True)
        hint.setEnabled(False)
        layout.addWidget(hint)
        return self.style_group

    # What the app tells.

    def _selection_changed(self, *_) -> None:
        self._follow = True
        self._schedule()

    def _stage_changed(self, *_) -> None:
        # Not kept until the panel shows again: a closed stage would stay in memory.
        self._stage = None
        self._prims = []
        self._moving = []
        self._styles = None
        self._follow = True
        self._schedule()

    def _stage_edited(self, stage, resynced, changed) -> None:
        # Inside USD's notice: only note it.
        if resynced:
            self._styles = None
        self._schedule()

    def _time_changed(self, *_) -> None:
        style = self._style_prim()
        is_animated = bool(style) and any(styles.is_animated(style, name) for name in styles.FIELDS)
        if self._motion_animated or self._values_animated or is_animated:
            self._schedule()

    def _schedule(self) -> None:
        self._stale = True
        if self.isVisible():
            self._timer.start()

    def showEvent(self, event: QtGui.QShowEvent) -> None:  # noqa: N802 (Qt's name)
        super().showEvent(event)
        if self._stale:
            self._timer.start()

    # Showing the stage.

    def refresh(self) -> None:
        self._stale = False
        self._filling = True
        try:
            self._fill()
        finally:
            self._filling = False

    def _fill(self) -> None:
        stage = usdcc.usd.current_stage()
        self._stage = stage
        selected = []
        if stage is not None:
            selected = [prim for prim in (stage.GetPrimAtPath(path) for path in usdcc.usd.selected_paths(stage)) if prim]
            if self._styles is None:
                self._styles = styles.styles(stage)
        self._prims = [prim for prim in selected if not styles.is_style(prim)]
        selected_styles = [prim.GetPath() for prim in selected if styles.is_style(prim)]

        if stage is None:
            self.selection.setText("No stage is open.")
        elif not self._prims and selected_styles:
            self.selection.setText("A line style. Its values are below.")
        elif not self._prims:
            self.selection.setText("Select prims to say what their lines look like.")
        elif len(self._prims) == 1:
            self.selection.setText(str(self._prims[0].GetPath()))
        else:
            self.selection.setText("%d prims" % len(self._prims))
        self.preset_box.setEnabled(bool(self._presets))
        self.apply_button.setEnabled(bool(self._prims) and bool(self._presets))
        self.lines_group.setEnabled(bool(self._prims))
        self.style_group.setEnabled(stage is not None)

        read = self._prims[:MOST_PRIMS_READ]
        for relationship, _ in styles.SLOTS:
            self._fill_row(relationship, read)
        self._moving = [prim for prim in self._prims if styles.can_move(prim)]
        self._fill_motion(self._moving[:MOST_PRIMS_READ])
        # Beside anything else it would only be in the way.
        has_volumes = bool(styles.volumes(self._prims, MOST_PRIMS_SEARCHED))
        self.volume_group.setVisible(has_volumes)
        self.marks_group.setVisible(has_volumes)
        self._values_animated = False
        if has_volumes:
            self._fill_volume(read)
        self._fill_surface(self._moving[:MOST_PRIMS_READ])

        known = self._styles or []
        if self._follow:
            self._follow = False
            first = styles.binding(read[0], "npr:style").style if read else None
            if selected_styles:
                self._edited = selected_styles[0]
            elif first is not None:
                self._edited = first
        if self._edited not in known:
            self._edited = known[0] if known else None
        self._fill_style(known)

    def _fill_row(self, relationship: str, prims) -> None:
        stage = self._stage
        box = self.boxes[relationship]
        box.clear()
        choices = []

        def add(text, choice, tip=""):
            box.addItem(text)
            if tip:
                box.setItemData(box.count() - 1, tip, QtCore.Qt.ItemDataRole.ToolTipRole)
            choices.append(choice)

        def separator():
            box.insertSeparator(box.count())
            choices.append(None)

        bindings = [styles.binding(prim, relationship) for prim in prims]
        states = set()
        for prim, found in zip(prims, bindings):
            if found.source != prim.GetPath():
                states.add((INHERIT, None))
            else:
                states.add((STYLE, found.style) if found.style else (NO_STYLE, None))
        above = {styles.binding(prim.GetParent(), relationship) for prim in prims}
        if len(above) != 1:
            add("As above", (INHERIT, None), "What the prims above ask for.")
        else:
            (found,) = above
            if found.source is None:
                add("Not set", (INHERIT, None), "No prim above asks for a style. The renderer's settings decide.")
            elif found.style is None:
                add("No style (above)", (INHERIT, None), "From %s" % found.source)
            else:
                add("%s (above)" % styles.label(stage, found.style), (INHERIT, None), "From %s" % found.source)
        add("No style", (NO_STYLE, None),
            "Ink for shapes and oil for strokes, whatever the prims above ask for." if relationship == styles.FILL_STYLE
            else "Dark ink, or the colors of the smoke for ribbons, whatever the prims above ask for."
            if relationship == styles.MARKS_STYLE
            else "Dark ink, as wide as suits the spacing, whatever the prims above ask for."
            if relationship == styles.SURFACE_MARKS_STYLE
            else "Only the renderer's settings, whatever the prims above ask for.")
        if self._styles:
            separator()
        for path in self._styles or ():
            add(styles.label(stage, path), (STYLE, path), str(path))
        separator()
        add("New Style...", (NEW, None))

        if len(states) == 1:
            box.setCurrentIndex(choices.index(next(iter(states))))
        elif states:
            box.insertItem(0, "Mixed")
            box.model().item(0).setEnabled(False)
            choices.insert(0, None)
            box.setCurrentIndex(0)
        self._choices[relationship] = choices
        effective = {found.style for found in bindings}
        self.edit_buttons[relationship].setEnabled(len(effective) == 1 and None not in effective)

    def _fill_motion(self, prims) -> None:
        self.motion_group.setEnabled(bool(prims))
        time = usdcc.usd.current_time(self._stage) if self._stage is not None else 0.0
        titles = {"none": "None", **dict(styles.MOTIONS)}
        found = [styles.motion(prim, time) for prim in prims]
        states = {motion.kind if motion.source == prim.GetPath() else INHERIT for prim, motion in zip(prims, found)}
        above = {styles.motion(prim.GetParent(), time) for prim in prims}
        self._motion_animated = any(styles.is_animated(self._stage.GetPrimAtPath(source), styles.MOTION)
                                    for source in {motion.source for motion in found} if source)

        if len(above) != 1:
            entries = [(INHERIT, "As above", "What the prims above say.")]
        else:
            (one,) = above
            if one.source is None:
                entries = [(INHERIT, "Not set", "No prim above says anything. The renderer's settings decide.")]
            else:
                entries = [(INHERIT, "%s (above)" % titles.get(one.kind, one.kind), "From %s" % one.source)]
        # Also a word that no renderer knows, if a prim has one.
        entries += [(kind, title, MOTION_TIPS[kind]) for kind, title in titles.items()]
        entries += [(kind, kind, "") for kind in sorted(states - {INHERIT, *titles})]
        if len(states) > 1:
            entries.insert(0, (None, "Mixed", ""))
        self.motion_box.clear()
        for kind, title, tip in entries:
            self.motion_box.addItem(title)
            self.motion_box.setItemData(self.motion_box.count() - 1, tip, QtCore.Qt.ItemDataRole.ToolTipRole)
        self._motion_choices = [kind for kind, _, _ in entries]
        if len(states) > 1:
            self.motion_box.model().item(0).setEnabled(False)
        self.motion_box.setCurrentIndex(self._motion_choices.index(next(iter(states))) if len(states) == 1 else 0)
        # With time samples a value without a time would do nothing.
        keyed = any(styles.is_animated(prim, styles.MOTION) for prim in prims)
        self.motion_box.setEnabled(not keyed)
        self.motion_box.setToolTip(ANIMATED_MOTION_TIP if keyed else MOTION_TIP)

        # What goes with it counts on the prim that says so. Shown elsewhere it would do nothing.
        own = next(iter(states)) if len(states) == 1 else None
        has_joints = own in ("multiples", "smear")
        self.joints_label.setVisible(has_joints)
        self.joints_edit.setVisible(has_joints)
        self._fill_motion_value(prims, styles.JOINTS, time)
        for name in MOTION_NUMBERS:
            self.motion_checks[name].setVisible(own == "smear")
            self.motion_numbers[name].setVisible(own == "smear")
            self._fill_motion_value(prims, name, time)

        notes = []
        if any(motion.kind == "smear" for motion in found):
            if not Plug.Registry().GetPluginWithName(SMEAR_PLUGIN):
                notes.append("The plugin %s is not loaded, so nothing is smeared here." % SMEAR_PLUGIN)
            sources = {motion.source for motion in found}
            if states == {INHERIT} and len(sources) == 1:
                notes.append("Its length and joints are those of %s." % next(iter(sources)))
        self.motion_note.setText(" ".join(notes))
        self.motion_note.setVisible(bool(notes))

    def _fill_motion_value(self, prims, name: str, time) -> None:
        animated = any(styles.is_animated(prim, name) for prim in prims)
        found = [styles.value(prim, name, time) for prim in prims]
        if name == styles.JOINTS:
            found = [None if joints is None else tuple(joints) for joints in found]
        first = found[0] if found else None
        is_mixed = any(value != first for value in found)
        if name == styles.JOINTS:
            self.joints_edit.setText("" if is_mixed else styles.format_joints(first))
            self.joints_edit.setPlaceholderText("Mixed" if is_mixed else "None")
            self.joints_edit.setEnabled(not animated)
            self.joints_edit.setToolTip(ANIMATED_MOTION_TIP if animated else JOINTS_TIP)
            return
        title, default, _, tip = MOTION_NUMBERS[name]
        check, box = self.motion_checks[name], self.motion_numbers[name]
        has_value = any(value is not None for value in found)
        check.setText(title + " (mixed)" if is_mixed else title)
        check.setChecked(has_value)
        check.setEnabled(not animated)
        check.setToolTip(ANIMATED_MOTION_TIP if animated else tip)
        box.setEnabled(has_value and not animated)
        box.setValue(next((value for value in found if value is not None), default))

    def _fill_volume(self, prims) -> None:
        self._fill_row(styles.FILL_STYLE, prims)
        self._fill_row(styles.MARKS_STYLE, prims)
        time = usdcc.usd.current_time(self._stage)
        titles = dict(styles.FILLS)
        own = [styles.value(prim, styles.FILL, time) for prim in prims]
        states = {INHERIT if fill is None else str(fill) for fill in own}
        above = {styles.inherited(prim.GetParent(), styles.FILL, time) for prim in prims}
        if len(above) != 1:
            entries = [(INHERIT, "As above", "What the prims above say.")]
        else:
            ((fill, source),) = above
            entries = [(INHERIT, "Not set", "No prim above says anything: only its lines.") if source is None else
                       (INHERIT, "%s (above)" % titles.get(str(fill), str(fill)), "From %s" % source)]
        entries += [(fill, title, FILL_TIPS[fill]) for fill, title in styles.FILLS]
        # Also a word that no renderer knows, if a prim has one.
        entries += [(fill, fill, "") for fill in sorted(states - {INHERIT, *titles})]
        if len(states) > 1:
            entries.insert(0, (None, "Mixed", ""))
        self.fill_box.clear()
        for _, title, tip in entries:
            self.fill_box.addItem(title)
            self.fill_box.setItemData(self.fill_box.count() - 1, tip, QtCore.Qt.ItemDataRole.ToolTipRole)
        self._fill_choices = [fill for fill, _, _ in entries]
        if len(states) > 1:
            self.fill_box.model().item(0).setEnabled(False)
        self.fill_box.setCurrentIndex(self._fill_choices.index(next(iter(states))) if len(states) == 1 else 0)
        keyed = any(styles.is_animated(prim, styles.FILL) for prim in prims)
        self.fill_box.setEnabled(not keyed)
        self.fill_box.setToolTip(ANIMATED_MOTION_TIP if keyed else FILL_TIP)

        self._fill_values(ALL_VOLUME_TITLES, prims, time)
        self._values_animated |= keyed

    def _fill_surface(self, prims) -> None:
        self.surface_group.setEnabled(bool(prims))
        time = usdcc.usd.current_time(self._stage) if self._stage is not None else 0.0
        self._fill_row(styles.SURFACE_MARKS_STYLE, prims)
        self._fill_values(SURFACE_TITLES, prims, time)
        has_marks = any(styles.inherited(prim, styles.SURFACE_MARKS, time)[0] != "none" for prim in prims)
        for widget in self._of_marks:
            widget.setVisible(has_marks)

    def _fill_values(self, titles: dict, prims, time) -> None:
        for name, title in titles.items():
            names = self._names_of(name)
            animated = any(styles.is_animated(prim, one) for prim in prims for one in names)
            has_value = any(styles.value(prim, one, time) is not None for prim in prims for one in names)
            # Also what a prim above says shows, to start from when it is turned on.
            found = [styles.painted(prim, name, time) for prim in prims] or [(styles.usual(name), None)]
            check, editor = self.value_checks[name], self.value_editors[name]
            is_mixed = any(value != found[0][0] for value, _ in found)
            check.setText(title + " (mixed)" if is_mixed else title)
            check.setChecked(has_value)
            check.setEnabled(not animated)
            source = found[0][1]
            from_above = "" if has_value or source is None or is_mixed else "\nFrom %s" % source
            check.setToolTip(ANIMATED_MOTION_TIP if animated else VALUE_TIPS[name] + from_above)
            editor.setEnabled(has_value and not animated)
            self._show_prim_value(name, found[0][0])
            self._values_animated |= animated

    def _show_prim_value(self, name: str, value) -> None:
        if name in CUTS_OF or name in (styles.SURFACE_MARKS_COLORS, styles.SURFACE_MARKS_PIGMENTS):
            self.value_editors[name].show_colors(value)
        elif name == styles.CUTS:
            self.cuts_edit.setText(styles.format_dashes(value))
        elif name in styles.WORDS:
            words = [word for word, _ in styles.WORDS[name]]
            self.value_editors[name].setCurrentIndex(words.index(value) if value in words else -1)
        elif name == styles.SURFACE_MARKS_AXIS:
            self.axis_editor.show_direction(value)
        elif name == styles.SURFACE_MARKS_SHADES:
            self.shades_box.setChecked(bool(value))
        elif name == styles.MARKS_LIGHT_COLOR:
            self._light_color = VALUE_STARTS[name] if value is None else Gf.Vec3f(*value)
            _show_color(self.light_button, self._light_color)
        else:
            self.value_editors[name].setValue(value)

    def _fill_style(self, known) -> None:
        stage = self._stage
        self.style_box.clear()
        for path in known:
            self.style_box.addItem(styles.label(stage, path))
            self.style_box.setItemData(self.style_box.count() - 1, str(path), QtCore.Qt.ItemDataRole.ToolTipRole)
        style = stage.GetPrimAtPath(self._edited) if stage is not None and self._edited else None
        if style:
            self.style_box.setCurrentIndex(known.index(self._edited))
        self.style_box.setEnabled(bool(known))
        self.select_button.setEnabled(bool(style))
        time = usdcc.usd.current_time(stage) if style else 0.0
        for name, check in self.checks.items():
            animated = bool(style) and styles.is_animated(style, name)
            found = None
            if style:
                found = styles.value(style, name, time) if animated else styles.value(style, name)
            check.setEnabled(bool(style) and not animated)
            check.setChecked(found is not None)
            check.setToolTip(ANIMATED_TIP if animated else FIELD_TIP)
            self.editors[name].setEnabled(found is not None and not animated)
            self._show_value(name, DEFAULTS[name] if found is None else found)

    def _show_value(self, name: str, value) -> None:
        if name == "npr:width":
            self.width_box.setValue(value)
        elif name == "npr:opacity":
            self.opacity_box.setValue(value)
        elif name == "npr:show":
            self.show_box.setChecked(bool(value))
        elif name == "npr:dashes":
            self.dashes_edit.setText(styles.format_dashes(value))
        else:
            self._color = Gf.Vec3f(*value)
            _show_color(self.color_button, self._color)

    # Changing the stage.

    def _edit(self, description: str, change) -> bool:
        """One undo step. What goes wrong shows at the bottom, such as a prim of an instance that can't be edited."""
        self.status.clear()
        try:
            with usdcc.usd.edit(description, self._stage):
                change()
        except Exception as error:  # noqa: BLE001 (USD raises many kinds)
            self._log.warning("%s: %s", description, error)
            self.status.setText("%s: %s" % (description, error))
            return False
        finally:
            self._styles = None
            self.refresh()
        return True

    def _ask_name(self) -> str | None:
        name, accepted = QtWidgets.QInputDialog.getText(self, "New Line Style", "Name:", text="Style")
        return name if accepted and name.strip() else None

    def _apply_preset(self) -> None:
        preset = self._presets[self.preset_box.currentIndex()] if self._presets else None
        if preset is None or not self._prims:
            return
        self._follow = True
        self._edit("Apply Line Preset %s" % preset.name, lambda: styles.apply_preset(self._stage, self._prims, preset))

    def _style_picked(self, relationship: str, index: int) -> None:
        if self._filling:
            return
        choice = self._choices[relationship][index]
        if choice is None:
            return
        kind, path = choice
        prims = self._prims
        if kind == INHERIT:
            self._edit("Clear Line Style", lambda: styles.clear_style(prims, relationship))
        elif kind == NO_STYLE:
            self._edit("Set No Line Style", lambda: styles.set_style(prims, relationship, None))
        elif kind == STYLE:
            self._edited = path
            self._edit("Set Line Style", lambda: styles.set_style(prims, relationship, path))
        else:
            name = self._ask_name()
            if name is None:
                self.refresh()  # Back to what it showed
                return

            def create():
                self._edited = styles.create_style(self._stage, name)
                styles.set_style(prims, relationship, self._edited)

            self._edit("New Line Style", create)

    def _motion_picked(self, index: int) -> None:
        if self._filling or not self._moving:
            return
        kind, prims = self._motion_choices[index], self._moving
        if kind == INHERIT:
            self._edit("Clear Motion", lambda: styles.clear_motion(prims))
        elif kind is not None:
            self._edit("Set Motion", lambda: styles.set_motion(prims, kind))

    def _set_motion_value(self, name: str, value) -> None:
        """Gives all selected prims a value that goes with their motion, or takes it away with None."""
        if self._filling or not self._moving:
            return
        prims = self._moving

        def change():
            for prim in prims:
                if value is None:
                    styles.clear_value(prim, name)
                else:
                    styles.set_value(prim, name, value)

        self._edit("Edit Motion", change)

    def _motion_number_toggled(self, name: str, on: bool) -> None:
        self._set_motion_value(name, MOTION_NUMBERS[name][1] if on else None)

    def _joints_edited(self) -> None:
        # Also when the field only loses the focus: then nothing changes, and a mixed one stays as it is.
        if self._filling or not self._moving or not self.joints_edit.isModified():
            return
        self._set_motion_value(styles.JOINTS, styles.parse_joints(self.joints_edit.text()) or None)

    def _fill_picked(self, index: int) -> None:
        if self._filling or not self._prims:
            return
        fill = self._fill_choices[index]
        if fill is not None:
            self._change_prims(lambda prim: styles.clear_value(prim, styles.FILL) if fill == INHERIT
                                else styles.set_value(prim, styles.FILL, fill))

    def _change_prims(self, change, what: str = "Volume") -> None:
        """One undo step, for each of the selected prims."""
        prims = self._prims

        def all_of_them():
            for prim in prims:
                change(prim)

        self._edit("Edit " + what, all_of_them)

    def _set_prim_value(self, name: str, value) -> None:
        if not self._filling and self._prims:
            self._change_prims(lambda prim: styles.set_value(prim, name, value), self._what_has(name))

    def _prim_value_toggled(self, name: str, on: bool) -> None:
        if self._filling or not self._prims:
            return
        if not on:
            def clear(prim):
                for one in self._names_of(name):
                    styles.clear_value(prim, one)

            self._change_prims(clear, self._what_has(name))
            return
        # What was found before, so nothing changes by that. One that does nothing gets another to begin with.
        time = usdcc.usd.current_time(self._stage)

        def start(prim):
            value, source = styles.painted(prim, name, time)
            if source is None and name in VALUE_STARTS:
                value = VALUE_STARTS[name]
            styles.set_value(prim, name, 1.0 if not value and name in (styles.STRENGTH, styles.HOTTEST) else value)

        self._change_prims(start, self._what_has(name))

    @staticmethod
    def _what_has(name: str) -> str:
        return "Marks" if name in styles.SURFACE_FIELDS else "Volume"

    def _axis_edited(self, axis) -> None:
        if self._filling or not self._prims:
            return
        if axis == Gf.Vec3f(0):
            self.refresh()  # Back to what it showed
            self.status.setText("An axis needs one number that is not 0.")
            return
        self._set_prim_value(styles.SURFACE_MARKS_AXIS, axis)

    def _pick_light_color(self) -> None:
        color = QtWidgets.QColorDialog.getColor(_to_qcolor(self._light_color), self, "Color of the Light Side")
        if color.isValid():
            self._set_prim_value(styles.MARKS_LIGHT_COLOR, _to_linear(color))

    @staticmethod
    def _names_of(name: str) -> tuple:
        """What says a row's value: for the hot colors also the one color that there was first."""
        return (name, styles.HOT_COLOR) if name == styles.HEAT_COLORS else (name,)

    def _set_colors(self, name: str, colors) -> None:
        def change(prim):
            styles.set_value(prim, name, colors)
            cuts = styles.value(prim, CUTS_OF[name])
            if cuts is not None and len(cuts) != len(colors) - (name == styles.COLORS):
                styles.clear_value(prim, CUTS_OF[name])

        if not self._filling and self._prims:
            self._change_prims(change)

    def _cuts_edited(self) -> None:
        # Also when the field only loses the focus.
        if self._filling or not self._prims or not self.cuts_edit.isModified():
            return
        tones = len(self.tones.colors)
        cuts = styles.parse_cuts(self.cuts_edit.text(), tones)
        if cuts is None:
            self.status.setText("%d tones have %d cuts between them, from 0 to 1 and each above the one before."
                                % (tones, tones - 1))
            return
        self._set_prim_value(styles.CUTS, cuts)

    def _hold(self) -> None:
        try:
            numbers = _numbers_of_volumes(self._stage)
            wanted = styles.volumes(self._prims)
            if not styles.held(wanted, numbers):
                raise RuntimeError("The picture has no smoke of the selected volumes.")
        except (OSError, RuntimeError, ValueError) as error:
            self.status.setText(str(error))
            return
        self._edit("Hold Volume", lambda: styles.hold(wanted, numbers))

    def _edit_row(self, relationship: str) -> None:
        found = {styles.binding(prim, relationship).style for prim in self._prims[:MOST_PRIMS_READ]}
        if len(found) == 1 and None not in found:
            (self._edited,) = found
            self.refresh()

    def _edited_picked(self, index: int) -> None:
        if not self._filling and self._styles and 0 <= index < len(self._styles):
            self._edited = self._styles[index]
            self.refresh()

    def _new_style(self) -> None:
        name = self._ask_name()
        if name is None or self._stage is None:
            return

        def create():
            self._edited = styles.create_style(self._stage, name)

        self._edit("New Line Style", create)

    def _select_style(self) -> None:
        if self._stage is not None and self._edited:
            usdcc.usd.select([self._edited], self._stage)

    def _style_prim(self):
        return self._stage.GetPrimAtPath(self._edited) if self._stage is not None and self._edited else None

    def _value_toggled(self, name: str, on: bool) -> None:
        style = self._style_prim()
        if self._filling or not style:
            return
        if on:
            self._edit("Edit Line Style", lambda: styles.set_value(style, name, DEFAULTS[name]))
        else:
            self._edit("Edit Line Style", lambda: styles.clear_value(style, name))

    def _set_value(self, name: str, value) -> None:
        style = self._style_prim()
        if self._filling or not style:
            return
        self._edit("Edit Line Style", lambda: styles.set_value(style, name, value))

    def _pick_color(self) -> None:
        color = QtWidgets.QColorDialog.getColor(_to_qcolor(self._color), self, "Line Color")
        if color.isValid():
            self._set_value("npr:color", _to_linear(color))

    def _dashes_edited(self) -> None:
        style = self._style_prim()
        if self._filling or not style:
            return
        dashes = styles.parse_dashes(self.dashes_edit.text())
        if dashes is None:
            self.status.setText("Dashes are lengths of dashes and gaps, such as 6 4.")
            return
        if dashes != list(styles.value(style, "npr:dashes") or ()):
            self._set_value("npr:dashes", dashes)
