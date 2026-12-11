# Own person previews: design (DHUB-222)

Written 11 Dec 2026. Route chosen by the player: "Our own, lighter". DovahHub draws person previews itself, with the
game's own renderer, into textures it owns, and hands them to Magelight as GPU images. Phantasm is not a dependency and
none of its code is used; its design was read to understand the technique (views, budget, frame skipping, closing a
view before its page hides).

## 1. What changes, in one paragraph

Today a person preview is a copy of the actor's 3D hung under a hidden coin in the game's item renderer
(`Inventory3DManager`). The game draws it in the frame under the page and it shows through a see-through hole the page
cuts (`PersonSurface.inc`, `ItemPreview.inc`). With GPU images, the same copy is drawn by the same engine call, but
into a scratch rectangle that is copied straight into a texture DovahHub owns and then put back as it was. The page
shows that texture in an ordinary `<img>`. Nothing is drawn under the page any more, so the hole and the menu depth
tricks are not needed for people, and several views can be drawn one after another in the same frame.

## 2. Engine pieces used

| Piece | What it is | Why |
|---|---|---|
| Carrier menu | `DovahHubItem3DMenu` (`ItemPreview.inc`), an invisible menu with `kDisablePauseMenu`; its `PostDisplay` runs once a frame on the main thread in the UI pass | The UI 3D scene only draws while such a menu is open. Unchanged. |
| Scene, camera, accumulator, culler | `UI3DSceneManager` (its `NiCamera`, `BSShaderAccumulator`s and `BSCullingProcess`) driven by `Inventory3DManager::Render()` | The engine's own shaders, lights and materials: the true game look, as items have today. DovahHub builds no camera or accumulator of its own. |
| Carrier model | Gold001 loaded into `Inventory3DManager`, hidden; the person's copy is attached beside it | Unchanged. |
| Render target | One texture per view (`R8G8B8A8_UNORM`, render target and shader resource), plus one scratch copy in the frame's own format | The texture is the image Magelight shows and what portraits are read from. |
| The draw | Per view, inside `PostDisplay`: copy the scratch rectangle of the bound target aside, clear it to the view's key colour, place the copy in it, `Render()`, copy the rectangle into the view's scratch texture, put the saved pixels back. A small pass then writes the view texture with premultiplied alpha (key colour becomes transparent). | `Render()` draws into whatever target the UI pass has bound; there is no verified way to point it at another target, so the bound target is borrowed for a rectangle and restored on the GPU before Magelight draws the page. |
| Bones | At copy time the copy's nodes are paired with the live actor's by walking both trees (names, types and child counts must match, as `RebindBodySkin` already does). Each frame the live nodes' local transforms are copied onto the copy's (all but the copy's root, which holds the preview's placement), then the copy is updated. | The copy follows the live actor: breathing, idles and head turns show while the game runs. While a paused page holds the game the actor does not animate, so the copy holds its current pose (see Later ideas). |

Formats the scratch copy reads: `R8G8B8A8`, `B8G8R8A8` (UNORM or SRGB) and `R10G10B10A2_UNORM`, not multisampled. Any
other frame format, or a failed GPU object, falls back for the session (section 4).

## 3. Magelight GPU images

- At each page open (and each time a view starts), DovahHub asks the host: Magelight, `IsGpuAccelerated()` true and
  `QueryCapability("textureImage") == 1`. The answer can change after start-up (Magelight creates its renderer at the
  first in-game frame), so it is never cached from kInputLoaded. The log line `UI host is Magelight x (GPU off)` at
  kInputLoaded is replaced by one that says GPU images are checked per page open, and a line at each open whose answer
  differs from the last.
- `RegisterTextureImageEx(mod, "dovahhub-person-<slot>", srv, w, h)` once per view slot; `ImageUrl(id)` goes to the
  page; `InvalidateImage(id)` after each new picture; `UpdateTextureImage(id, srv)` when the size changes. A slot's
  image stays registered for the session (Magelight's rule: unregister only once no page references it); a closed
  view's slot is pointed at a 1 x 1 clear texture so its memory goes.
- Texture contents: sRGB-encoded bytes behind a UNORM view, premultiplied alpha, as the header asks.

## 4. Fallback

The clone path as it is today (the hole, the cutout, the depth tricks, the frame read-back for portraits) is kept and
unchanged. It is used when:

- the page runs on PrismaUI, or on a Magelight without GPU images at that page open;
- the frame's format can't be read, or the device refuses a texture (logged once; GPU views stay off for the session);
- `[Preview] OwnViews=0` in `DovahHub.ini` (default 1), so the player can rule the new path out in one step.

The page is told which path a view uses (`dovahhubPersonImage`); with no image it keeps the hole exactly as before.

## 5. Cost budget

- **Live views:** at most 4 at once. The newest draws every frame it needs to; the others take turns, longest-waited
  first, while the draws of that frame stay under the CPU budget; a view that has waited 6 frames draws regardless.
- **Per-frame CPU budget:** 4 ms while the game runs, 8 ms while a page pauses it (`[Preview] ViewBudgetMs` overrides,
  0.5 to 20).
- **Frame skipping:** a view draws only when its picture can have changed: a bone moved (a cheap sum over the copied
  locals), the camera, size or backdrop changed, or the copy was rebuilt. A paused page with a still person costs one
  draw, then nothing.
- **Measured, not guessed:** each view counts draws, skips, waits and CPU time per draw; a log line every 10 seconds
  while views draw gives the averages, so the player's log shows the real cost.

## 6. Portraits

With a GPU view, a portrait (`dovahhubSavePersonPortrait`, auto-portraits, the Character card picture, module
captures) is read from the view's scratch texture right after the next draw, on the GPU, mapped a frame later without
a stall, and written as a PNG on the disk worker, exactly as today's files: same names, same `portraits/` folder,
same `known.txt` and head stamps, so old saves keep their portraits. No waiting four frames, and the box doesn't have
to be on screen. Without a GPU view, the frame read-back stays as it is. The portrait page API is unchanged (the party
card team reads `portraits/` and `dovahhubPortraitSaved` as before).

## 7. Robustness

- **Leaked body copies.** Why freeing one crashed (0.95.2, recorded in `PreviewLifetime.h`): `Clone()` can leave a
  copied skin holding the live actor's own bone and bone-transform arrays (and a flattened bone tree its live
  entries). Destroying the copy freed arrays the actor still owned, and the actor freed them again: a double free in
  the game's allocator. Fix: when a copy is let go, every array pointer it still shares with a live skin (recorded
  when the copy was made, checked again before release) is cleared in the copy first, so its teardown frees only what
  it owns; then the last reference goes from a timer at least 500 ms after it left the screen, as file-built copies
  are already freed. Switch: `[Preview] FreeBodyCopies` (default 1; `0` keeps every copy for the session, as before).
- **Close before hide.** Every view stops drawing and lets its copy go before DovahHub hides or destroys its page, and
  when a load or a fade starts; the image is cleared on the page first.
- **SEH guards** around every engine and D3D call of a view's draw (`Render()`, the copies, the clone, the bone
  copy). A fault ends that view, turns GPU views off for the session and logs once; the page falls back.
- **Load or fade in the middle.** Views end at the load-screen close (`g_item3DYieldToLoad`), on `kPreLoadGame`,
  `kNewGame` and revert; a live node is only read while the actor's 3D is still the one the copy was made from.

## 8. Cut plan

| Cut | What | Size |
|---|---|---|
| **O1** (DHUB-224 to 228) | GPU-image check per page open and the log line; the view renderer (slots, scratch draw, alpha pass, budget, frame skipping, stats); the one existing person surface on it (People, Character, Companions, Wardrobe, Family, module previews) with the hole kept as fallback; portraits from the texture; bones followed; copies freed; close before hide; SEH guards. One RC. | L |
| **O2** (DHUB-229) | More than one person at once on a page: per-view loading (today's single `g_person` becomes one per slot), Companions cards live together, the party card faces for DHUB-221 (stills by default). | L |
| **O3** (DHUB-230) | Wardrobe before and after (a frozen copy beside the live one). New UI: mockup in `ui-mockups/dhub-222-previews` and the player's sign-off first. | M |
| **O4** | Items on the same path (the hole goes for items too). | M |

Later ideas, not planned: idles while paused (advancing the live actor's animation graph, or a clip player on the
copy), cloth and hair physics on the copy, expressions, spell art, and drawing straight into DovahHub's target without
the scratch rectangle once the engine's target switch is verified.
