# LazerUI integration design

## Neomod hook and frame lifecycle

The LazerUI root is a `UIOverlay` owned by `UI::pushOverlay()`. `UIScreen` already extends
`CBaseUIContainer`, while `UIOverlay` is its overlay subtype (`neomod/src/App/Neomod/UIScreen.h:10,47`).
The overlay stack is the narrowest integration point: `UI::pushOverlay()` keeps the new layer visible and
`UI::popOverlay()` removes and destroys it (`neomod/src/App/Neomod/UI.cpp:472-505`). This leaves the
current base screen and unrelated overlays intact.

Neomod calls `UI::update()` from `Osu::update()` (`neomod/src/App/Neomod/Osu.cpp:617,715`). The UI tick
pass ticks all registered screens and extra overlays; its input pass then visits overlays top-to-bottom,
before dispatching events (`neomod/src/App/Neomod/UI.cpp:130-179`). LazerUI advances from the root overlay's
tick using `engine->getTime()` converted from seconds to milliseconds (`neomod/src/Engine/Engine.h:109-110`).
Every drawable in that root samples the same root clock value; children do not maintain independent elapsed
timers. `Osu::draw()` delegates to `UI::draw()` (`neomod/src/App/Neomod/Osu.cpp:602-615`), and the pushed
overlay is drawn with the other extra overlays (`neomod/src/App/Neomod/UI.cpp:200-215`). `Box` and
`SpriteText` draw through the existing global `g` graphics interface, following neomod's `fillRect()` and
`drawString()` usage (`neomod/src/GUI/CBaseUILabel.cpp:15-84`).

## Input routing and consumption

The root reads the app-space cursor from `mouse->getPos()` and maps it into LazerUI coordinates. Mouse
button edges arrive through `UIOverlay::onButtonChange()` and wheel deltas through the claimed wheel surface
(`neomod/src/App/Neomod/UIScreen.h:47`, `neomod/src/Engine/Input/Mouse.h:48-112`). Keyboard events arrive through `UIScreen`'s inherited
keyboard handlers and can be consumed with `KeyboardEvent::consume()` (`neomod/src/Engine/Input/KeyboardEvent.h:14-27`).
The root traverses children in reverse paint order (larger depth first, later insertion first). The first
positional handler that returns `true` owns that event; when it handles mouse input, the overlay calls
`CBaseUIEventCtx::consume_mouse()` so lower UI layers cannot claim it. A handler returning `false` leaves the
walk open to the next child and then to neomod's underlying screens. Hover is recomputed from the same
front-to-back hit walk, with `OnHover` and `OnHoverLost` emitted when the hovered set changes.

For repeatable visual checks, `ui_lazer_testscene` toggles the overlay, `ui_lazer_testscene_hover 1`
routes a synthetic cursor over the hover box through that same hit walk (`0` places the synthetic cursor
outside the scene), and
`ui_lazer_testscene_capture <absolute-png-path>` queues a framebuffer capture after 360 frames and shuts
down after the capture has had three frames to complete. `Osu` loads `osu.cfg` after constructing `UI`
(`neomod/src/App/Neomod/Osu.cpp:264-267`), so an isolated `-datadir` with those commands in its `cfg/osu.cfg`
opens and captures the scene without desktop input.

## Scaling and DPI

LazerUI uses osu!'s default `OsuGame.DEFAULT_TARGET_DRAW_SIZE` of 1024x768
(`osu/osu.Game/OsuGame.cs:111-113`). `DrawSizePreservingFillContainer` uses the minimum of the two ratios
between the available parent size and that target, then sets its content size to the reciprocal of the
scale (`osu-framework/osu.Framework/Graphics/Containers/DrawSizePreservingFillContainer.cs:24-68`).
This is the same "minimum" strategy used by the default scaling container; `ScalingContainer` supplies the
game's target size and applies UI scale to the content (`osu/osu.Game/Graphics/Containers/ScalingContainer.cs:90-121`).
For a 1920x1080 window, `min(1920/1024, 1080/768) = 1.40625`, giving a logical draw area of
`(1920/1.40625, 1080/1.40625) = (1365.3333, 768)`. For 1280x720, `min(1280/1024, 720/768) = 0.9375`,
which gives the same `(1365.3333, 768)` logical area. The root draws into that logical area and scales by
the selected ratio; cursor coordinates use the inverse transform. Neomod's graphics resolution and mouse
app viewport perform the host-window/DPI conversion before this mapping, so LazerUI layout values remain
in osu-framework logical units.

Within the tree, `DrawPosition` subtracts the parent's relative child offset for relative axes before
converting to absolute coordinates (`osu-framework/osu.Framework/Graphics/Drawable.cs:677-695`). `DrawSize`
uses the parent's `ChildSize`, and non-stretch fill modes preserve `FillAspectRatio`
(`Drawable.cs:830,905-930`). `AnchorPosition` is the relative anchor multiplied by the parent's child size;
origin offsets use the drawable's layout size, including margins (`Drawable.cs:1159-1261`). Containers
subtract padding to obtain child size and add the padding's left/top as child offset
(`CompositeDrawable.cs:1692-1698`). These are the rules the layout implementation and resolution tests follow.

## Limits of this stage

Masking is an axis-aligned scissor rectangle, not lazer's rounded SDF mask. Fonts use neomod's current
font renderer; Torus and Inter assets are a later port. Rotation and shear affect draw quads, but scissor
rectangles remain axis-aligned, matching the current graphics API limitation.
