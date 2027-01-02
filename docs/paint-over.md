# Painting over one frame

A plan. All of it is built but what is [left](#what-is-left), and the [README](../README.md#painting-over-a-frame) says how to use it.

Someone paints over one frame of a shot, in any program, and the other frames follow: what is painted on an object stays on it.

## How it works

1. **A key** is written with the frame that is to be painted over. For each pixel it says which object is seen, where on it that is while the object
   is at rest, which way it faces there, how much of the light it gets, and how far away it is.
2. **In another frame** each pixel is looked up by the same things. The nearest place on the same object that faces the same way is a pixel of the key,
   and the steps to the pixels beside it say where between them the paint is. No frame in between has to be drawn, so nothing drifts, and frames
   can be drawn in any order.
3. **What has not changed comes back as it was painted**, to the bit: a pixel whose place and light, and those of the pixels around it, are the same.
4. **Borders.** The pixels where two objects meet show some of both, and lines and strokes go over the border. So no paint is taken from
   three pixels beside something that is before it. Close to such a gap the paint beside it goes on as in a mirror.
5. **What the painted frame does not show** gets patches from elsewhere on the same object, with paint for the same light and a surface that faces
   about the same way. They are fixed to the object, and their borders are torn. What is painted only once, such as a flower in a meadow, is avoided.
6. **Light.** Where a shadow gets to there are patches from a shadow, and where one has been from the light. Strokes go over the border of a shadow,
   so the paint up to nine pixels beside one that is gone is replaced as well.
7. **Behind everything** the painting goes by the direction from the camera. Where an object was before it, it goes on as in a mirror.
8. An object that is not in the painted frame at all stays as it is drawn without the painting, with its own look.

## What is left

- More than one painted frame. Each object would take the one that shows it best, and change from one to the next where that shows least.
- Strokes that go beyond an object stay behind, as there is nothing there that carries them.
- Hair, smoke and lines of curves are not in the key: they are painted as part of what is behind them.
