# Changelog

## 0.94.0-beta

The first beta. Everything since 0.91.1. One DLL runs on Magelight UI 1.5 or later, or on PrismaUI.

### Other mods in DovahHub
- Other SKSE plugins can add their own tabs, settings and outfit calls through `DovahHub_API.h`. Their tabs go under one Integrations group, in title order.
- A mod's tab gets a DovahMenu entry only when the mod has no entry of its own.
- Modules can register, unregister and add settings from any thread. DovahMenu entries are still made on the game thread.
- No duplicate suite rows or DovahMenu entries.
- DovahHub opens a module's tab only once a game is loaded. Before that, `OpenTab` answers `NoSave`.

### Wheels
- New Wheels tab under Integrations, shown while DovahWheel (or Wheeler) is installed.
- You can rename a wheel, draw it as a square or a circle, add, clear and remove slots, and put a carried item or another mod's action in a slot. "Try the wheel" opens it.
- Wheels that another mod manages are read-only.

### Companions
- Dismiss and Force kick on the Companions tab.
- Dovah Follower Control comes first. Its party members leave through its own dismiss. Followers it leaves to their own AI (Serana, Inigo and the like) are not touched, and you part ways with them in their dialogue.
- Force kick is never offered to DFC's members or own-AI followers.
- Then NFF, then the game's own follower system.
- The log says which route was taken, and why when nobody had them.

### Portraits and people
- Hoods off the head no longer leave it bald. Serana's hood is handled.
- People wearing headgear get their saved heads made again, once, under the new head rules.
- People are named as the game shows them.

### Museum
- The museum list is sent page by page as the page asks for it, so Magelight no longer drops part of it.

### Magelight
- Magelight cuts the hole for the 3D view.
- Built against Magelight UI 1.7.1's API header. DovahHub's page is not a main-menu page.
- DovahHub does not open at the main menu or during a load, from any of its openers. If the main menu or a load screen opens while it is up, it closes.

### Startup
- Pictures and maps carried over from the old Wayframe folders are checked before copying. Under MO2 this ends thousands of failed copies on every start. One summary line in the log.
