# Embed QuickJS and bind LVGL directly

Embed QuickJS in the native LVGL process so the host can own event scheduling and library lifetimes on desktop and Kindle. Generate the typed binding subset from the pinned LVGL API metadata where practical, and link native extensions for callbacks and custom resources. The upstream JavaScript binding couples applications to a React renderer and txiki.js, which would add a second application and event model to the first slice.
