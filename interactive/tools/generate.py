"""Generate a small, reviewed LVGL C API subset from the pinned headers."""
import pathlib
import re
import sys

root, output = map(pathlib.Path, sys.argv[1:])
headers = "\n".join(p.read_text() for p in (root / "src").rglob("*.h"))
functions = """
lv_screen_active lv_obj_create lv_label_create lv_obj_clean lv_obj_set_size
lv_obj_set_pos lv_obj_remove_flag lv_obj_add_flag lv_obj_set_style_bg_color
lv_obj_set_style_bg_opa lv_obj_set_style_border_width lv_obj_set_style_border_color
lv_obj_set_style_radius lv_obj_set_style_pad_top lv_obj_set_style_text_color
lv_obj_set_style_text_align lv_label_set_text lv_label_set_long_mode
lv_obj_remove_style_all lv_obj_set_flex_flow lv_obj_set_style_pad_row
""".split()
types = {
    "lv_obj_t*": ("LvObject", "object", "wrap"),
    "int32_t": ("number", "integer", ""),
    "const char*": ("string", "string", ""),
    "lv_color_t": ("number", "color", ""),
}
for name in (
    "lv_obj_flag_t", "lv_style_selector_t", "lv_opa_t", "lv_text_align_t",
    "lv_label_long_mode_t", "lv_flex_flow_t",
):
    types[name] = ("number", "integer", "")

def identify(declaration):
    match = re.fullmatch(r"(.+?[ *])(\w+)", declaration.strip())
    if not match:
        raise ValueError(declaration)
    return match[1].strip().replace(" *", "*"), match[2]

cpp, ts, registrations = [], [], []
for name in functions:
    match = re.search(rf"^(void|lv_obj_t \*) +{name}\(([^)]*)\);", headers, re.M)
    if not match:
        raise ValueError(f"Missing declaration for {name}")
    result = match[1].strip().replace(" *", "*")
    parameters = [] if match[2] == "void" else [
        identify(param) for param in match[2].split(",")
    ]
    signature, setup, arguments = [], [], []
    for i, (ctype, param) in enumerate(parameters):
        ts_type, conversion, _ = types[ctype]
        signature.append(f"{param}: {ts_type}")
        setup.append(f"    auto arg{i} = args.{conversion}({i});")
        value = f"arg{i}.get()" if conversion == "string" else f"arg{i}"
        arguments.append(f"static_cast<{ctype}>({value})")
    call = f"{name}({', '.join(arguments)})"
    expression = f"{call}; return JS_UNDEFINED;" if result == "void" else f"return wrap({call});"
    cpp.append(
        f"JSValue bind_{name}(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {{\n"
        f"    Arguments args(ctx, argc, argv, {len(parameters)});\n"
        + "\n".join(setup)
        + f"\n    if (!args.ok) return JS_EXCEPTION;\n    {expression}\n}}"
    )
    ts.append(f"  {name}({', '.join(signature)}): {types[result][0] if result != 'void' else 'void'};")
    registrations.append(f'    add(api, "{name}", bind_{name}, {len(parameters)});')

output.mkdir(parents=True, exist_ok=True)
(output / "lvgl-bindings.inc").write_text("\n\n".join(cpp) + "\nvoid register_generated(JSValue api) {\n"
                                         + "\n".join(registrations) + "\n}\n")
(output / "lvgl.d.ts").write_text(
    "declare const lvObjectBrand: unique symbol;\n"
    "type LvObject = { readonly [lvObjectBrand]: true };\n"
    "declare const lv: {\n" + "\n".join(ts) + "\n};\n"
)
