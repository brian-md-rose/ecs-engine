# Camera effects

Shake, a follow dead zone, and a screen flash. All pure (no SDL) and driven from the fixed update.

## Screen shake (`graphics/camerashake.hpp`)

```cpp
graphics::CameraShake shake;      // keep one beside the Camera; CameraShake(seed) for a repeatable shake
shake.Add(0.4f);                  // on a hit: adds trauma, 0 to 1
shake.Update(dt);                 // each fixed update: trauma dies away (options.decayPerSecond, 1.5 by default)
FollowCamera(camera, followState, target, bounds, {}, dt);
shake.Apply(camera);              // after following: sets camera.offset
```

The size is `options.maxOffset * trauma * trauma` screen pixels (6 at full trauma by default), so a big hit is far
bigger than a small one. It moves `Camera::offset`, which is in screen pixels, so the shake is the same size at any
zoom and never changes `Camera::position`. Offsets are whole pixels. Call `Stop()` to end it at once.

## Dead zone (`CameraFollowOptions::deadZone`)

A box around the middle of the view, in world pixels (full width and height). The target can move inside it without
the view following; when it pushes against an edge, the view moves just far enough to keep it there. The default
{0, 0} follows exactly as before. With a dead zone the view depends on where it was, so keep the `CameraFollowState`
between frames (the first call starts centred on the target).

## Flash (`ScreenFade::Flash`)

`fade.Flash({255, 255, 255}, 0.2f)` covers the screen in that colour at once and fades it out over the time given.
It uses the same `ScreenFade` resource the renderer already draws, so a game that has the fade has the flash. It
replaces whatever fade was running.
