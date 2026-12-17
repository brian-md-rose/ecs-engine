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

## Camera zones and room transitions (`graphics/camerazones.hpp`, Provisional)

Split the world into rooms; the camera stays inside the room the target is in, and when the target walks into
another room the limits glide (or cut) to it. It only produces the bounds for `FollowCamera`, so the dead zone,
smoothing and shake all still work.

```cpp
graphics::CameraZones zones;                    // keep one beside the Camera
zones.Add({{0, 0}, {640, 360}});                // a room: top-left and size in world pixels
zones.Add({{640, 0}, {640, 360}, 0.0f});        // optional third value: seconds to glide in (0 cuts)
zones.Update(targetPos, dt);                    // each fixed update
FollowCamera(camera, followState, targetPos, zones.Bounds(), options, dt);
if (zones.InTransition()) { /* e.g. ignore input */ }
if (const auto change = zones.Update(targetPos, dt)) { /* change->from / change->to: load the next room, switch music */ }
```

- Where zones overlap, the smallest holder wins, so a small zone can sit inside a big one.
- A target outside every zone keeps the current room. `Snap(target)` jumps with no glide (map load, teleport).
- `defaultTransition` (0.5 s) applies to zones that do not set their own; the glide is eased.
- A room smaller than the view is centred, as `CameraPositionFor` already does.
- `Bounds()` is empty until a zone is found, so the camera is unlimited until then.

### Rooms as scene data (`graphics/roomzone.hpp`, Provisional)

Instead of calling `zones.Add` in code, put a `RoomZone` (width, height, optional transition) on an entity with a
`Transform`; the Transform position is the room's top-left corner. The component is registered for scenes, so
the room's camera limits are authored with the room and go with it when its entities are despawned (give the
entity a `MapOwner`).

```cpp
std::vector<ecs::Entity> rooms;
graphics::BuildCameraZones(registry, zones, &rooms);   // after a room loads or unloads
if (const auto change = zones.Snap(playerPos)) { /* rooms[change->to] is the room entered */ }
```

`BuildCameraZones` clears the zones first and drops the current room, so `Snap` the target afterwards. See also
the room change result of `Update` above.
