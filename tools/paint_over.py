"""Renders one frame of a stage to paint over, and writes a stage whose other frames follow the painting.

    python tools/paint_over.py shot.usda --frame 12 [--camera /Camera] [--width 1920] [--out FOLDER]

FOLDER, which is shot_paint beside the stage if nothing says another one, gets three files:

    frame.png   the frame as usdcc NPR draws it. Paint over this one, and keep its size
    frame.key   what is seen at each of its pixels
    over.usda   the stage with the painting laid over every frame. Render this one

Files that are there already are kept unless --again is given: a painting must not get lost. Run with OpenUSD's Python
bindings importable (PYTHONPATH), its usdrecord found (PATH) and the plugin registered (PXR_PLUGINPATH_NAME).
"""

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

NAMES = PICTURE, KEY, STAGE = "frame.png", "frame.key", "over.usda"


def settings_path(stage):
    """Where the settings are that count, or where new ones can go."""
    from pxr import Sdf, UsdRender

    active = UsdRender.Settings.GetStageRenderSettings(stage)
    return active.GetPath() if active else Sdf.Path("/Render/PaintOver")


def write_stage(path, source, settings, values):
    """A stage with all that `source` has, and these values for the active settings."""
    from pxr import Sdf, Usd, UsdGeom

    layer = Sdf.Layer.CreateNew(str(path))
    layer.subLayerPaths.append(os.path.relpath(source, path.parent).replace(os.sep, "/"))
    stage = Usd.Stage.Open(layer)
    original = Usd.Stage.Open(str(source), Usd.Stage.LoadNone)
    # These are only read from the strongest layer.
    UsdGeom.SetStageUpAxis(stage, UsdGeom.GetStageUpAxis(original))
    UsdGeom.SetStageMetersPerUnit(stage, UsdGeom.GetStageMetersPerUnit(original))
    for name in "startTimeCode", "endTimeCode", "timeCodesPerSecond", "framesPerSecond", "defaultPrim":
        if original.HasAuthoredMetadata(name):
            stage.SetMetadata(name, original.GetMetadata(name))
    prim = stage.GetPrimAtPath(settings) or stage.DefinePrim(settings, "RenderSettings")
    stage.SetMetadata("renderSettingsPrimPath", str(settings))
    for name, value in values.items():
        kind = Sdf.ValueTypeNames.String if isinstance(value, str) else Sdf.ValueTypeNames.Asset
        prim.CreateAttribute(name, kind, custom=False).Set(value)
    layer.Save()


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("stage", type=Path)
    parser.add_argument("--frame", type=float, required=True, help="the one to paint over")
    parser.add_argument("--camera", help="the one to look through; without it usdrecord chooses")
    parser.add_argument("--width", type=int, default=1920, help="of the picture, in pixels")
    parser.add_argument("--out", type=Path, help="the folder for the files")
    parser.add_argument("--again", action="store_true", help="write over files that are there")
    options = parser.parse_args()

    from pxr import Sdf, Usd

    source = options.stage.resolve()
    if not source.is_file():
        sys.exit(f"there is no stage {options.stage}")
    usdrecord = shutil.which("usdrecord")
    if not usdrecord:
        sys.exit("usdrecord is not on the PATH")
    folder = (options.out or source.with_name(source.stem + "_paint")).resolve()
    there = [name for name in NAMES if (folder / name).exists()]
    if there and not options.again:
        sys.exit(f"{folder} has {' and '.join(there)} already; --again writes over them")
    folder.mkdir(parents=True, exist_ok=True)

    settings = settings_path(Usd.Stage.Open(str(source), Usd.Stage.LoadNone))
    with tempfile.TemporaryDirectory(dir=folder) as scratch:
        scratch = Path(scratch)
        write_stage(scratch / "key.usda", source, settings, {"npr:paintOver:writeKey": str(scratch / KEY)})
        command = [usdrecord, "--renderer", "usdcc NPR", "--imageWidth", str(options.width),
                   "--frames", f"{options.frame:g}:{options.frame:g}"]
        if options.camera:
            command += ["--camera", options.camera]
        run = subprocess.run(command + [str(scratch / "key.usda"), str(scratch / "picture.#.png")], capture_output=True, text=True)
        pictures = sorted(scratch.glob("picture.*.png"))
        if run.returncode or len(pictures) != 1 or not (scratch / KEY).is_file():
            sys.exit(f"{run.stdout}{run.stderr}\nthe frame could not be rendered; is the plugin of usdcc NPR registered?")
        os.replace(pictures[0], folder / PICTURE)
        os.replace(scratch / KEY, folder / KEY)
    (folder / STAGE).unlink(missing_ok=True)
    write_stage(folder / STAGE, source, settings,
                {"npr:paintOver:image": Sdf.AssetPath("./" + PICTURE), "npr:paintOver:key": Sdf.AssetPath("./" + KEY)})
    print(f"Paint over {folder / PICTURE}, then render {folder / STAGE}")


if __name__ == "__main__":
    main()
