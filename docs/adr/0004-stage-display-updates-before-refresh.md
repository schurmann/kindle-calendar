# Stage display updates before refreshing E Ink

Copy LVGL's RGB565 flushes into a host-owned grayscale surface and release each LVGL buffer immediately. The backend batches changed pixels and owns panel update completion. This lets desktop, headless and Kindle share rendering and keeps FBInk's physical update policy independent of LVGL buffer lifetime.
