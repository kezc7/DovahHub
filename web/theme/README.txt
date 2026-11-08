Dovah suite theme kit
=====================

dovah-theme.css and fonts/ are the suite's look, from DovahHub. Copy them into your mod unchanged:

  your-view/theme/dovah-theme.css
  your-view/theme/fonts/BarlowCondensed-Regular.ttf
  your-view/theme/fonts/BarlowCondensed-Medium.ttf
  your-view/theme/fonts/BarlowCondensed-SemiBold.ttf
  your-view/theme/fonts/OFL-BarlowCondensed.txt   (the font's licence: ship it)

Link it before your own stylesheet:

  <link rel="stylesheet" href="theme/dovah-theme.css">

Then use the classes (preview.html shows each one in each state):

  .dv-page                  the suite's type and colours on a page or block
  html.dv-scale             DovahHub's sizing (1rem follows the window)
  .dv-panel, .dv-panel--plain, .dv-rule
  .dv-heading, .dv-heading--small, .dv-kicker
  .dv-tabs, .dv-tab
  .dv-toggle, .dv-toggle__track
  .dv-select
  .dv-slider                input type=range; set --dv-value (a percentage) on input for the gold fill
  .dv-button, .dv-button--primary, .dv-button--danger
  .dv-chip, .dv-chip--muted
  .dv-stat, .dv-stat__label, .dv-stat__value, .dv-stat__bar, .dv-stat--health / --magicka / --stamina
  .dv-list, .dv-row
  .dv-setting-row, .dv-setting-row__label, .dv-setting-row__control, .dv-setting-row__value
  .dv-prompts, .dv-prompt, .dv-keycap
  the controller ring       on [data-meridian-focused] (or .dv-focused) while html has data-meridian-input="gamepad"

States: .is-active, .is-selected, .is-on (or aria-selected / aria-checked / aria-pressed), .is-muted, :disabled,
and .is-hover for a hover your page shows itself.

Change a token (--dv-*), never a rule. Don't edit the file: pin its SHA-256 (with LF line endings) in a test,
as DovahHub's tests/theme-kit-source.cjs does, so a copy that drifts fails your build. Keep git from changing
its line endings (in .gitattributes: dovah-theme.css -text). A new kit comes from DovahHub.
