# Embed QuickJS and bind LVGL directly

Embed QuickJS in the native LVGL process so the host can own event scheduling and library lifetimes on desktop and Kindle. Generate the typed binding subset from an allowlist of declarations in the pinned LVGL C headers. Link native extensions for callbacks and custom resources. See [bindings and extensions](../development.md#bindings-and-extensions). The upstream JavaScript binding couples applications to a React renderer and txiki.js, which would add a second application and event model to the first slice.
