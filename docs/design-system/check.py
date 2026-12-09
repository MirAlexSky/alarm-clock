"""Check tokens, contrast, and generated catalog CSS."""

import argparse
import json
import re
from pathlib import Path


ROOT = Path(__file__).resolve().parent
THEMES = ("light", "dark", "contrast")
TEXT_PAIRS = {
    "text": ("surface", "canvas", "subtle", "signalBg", "hover", "pressed",
             "createBg", "createHover", "createPressed", "entryHighlight"),
    "muted": ("surface", "canvas", "subtle", "signalBg", "hover", "entryHighlight"),
    "accent": ("surface", "canvas", "hover"),
    "accentHover": ("pressed",),
    "onAccent": ("accent", "accentHover", "accentPressed"),
    "onSuccess": ("success", "successHover", "successPressed"),
    "danger": ("surface", "canvas", "hover"),
    "onDanger": ("danger", "dangerHover", "dangerPressed"),
    "signal": ("signalBg",),
    "disabledText": ("disabledBg",),
}
CONTROL_PAIRS = {
    "control": ("surface", "canvas", "subtle", "signalBg"),
    "focus": ("surface", "canvas", "subtle", "signalBg", "entryHighlight"),
    "accent": ("surface", "canvas", "subtle"),
    "signal": ("signalBg", "subtle"),
    "success": ("signalBg",),
    "successHover": ("signalBg",),
    "successPressed": ("signalBg",),
    "createBorder": ("canvas", "createBg", "createHover", "createPressed"),
}


def css_name(name):
    return re.sub(r"[A-Z]", lambda match: "-" + match[0].lower(), name)


def declaration(prefix, name, value):
    return f"  --{prefix}-{css_name(name)}: {value};"


def color_declarations(palette):
    return "\n".join(declaration("color", name, value) for name, value in palette.items())


def make_css(tokens):
    definitions = []
    for group in ("space", "size", "layout"):
        definitions.extend(declaration(group, name, f"{value}px") for name, value in tokens[group].items())
    for name, style in tokens["type"].items():
        if isinstance(style, str):
            definitions.append(declaration("type", name, json.dumps(style, ensure_ascii=False)))
            continue
        for attribute, value in style.items():
            unit = "" if attribute == "weight" else "px"
            definitions.append(declaration("type", f"{name}-{attribute}", f"{value}{unit}"))
    definitions.extend(declaration("motion", name, f"{value}ms") for name, value in tokens["motion"].items())
    definitions.extend(declaration("opacity", name, f"{value}%") for name, value in tokens["opacity"].items())
    palettes = {name: color_declarations(tokens["colors"][name]) for name in THEMES}
    system = {}
    for theme in ("dark", "contrast"):
        system[theme] = "\n".join("  " + line for line in palettes[theme].splitlines())
    return (
        "/* Generated from tokens.json by python3 check.py --write-css. */\n"
        ":root {\n  color-scheme: light;\n" + "\n".join(definitions) + "\n" + palettes["light"] + "\n}\n"
        '\n@media (prefers-color-scheme: dark) {\n  :root:not([data-theme]), :root[data-theme="system"] {\n'
        "    color-scheme: dark;\n" + system["dark"] + "\n  }\n}\n"
        '\n@media (prefers-contrast: more) {\n  :root:not([data-theme]), :root[data-theme="system"] {\n'
        "    color-scheme: dark;\n    --size-focus-width: var(--size-focus-width-contrast);\n"
        + system["contrast"] + "\n  }\n}\n"
        '\n:root[data-theme="dark"] {\n  color-scheme: dark;\n' + palettes["dark"] + "\n}\n"
        '\n:root[data-theme="contrast"] {\n  color-scheme: dark;\n  --size-focus-width: var(--size-focus-width-contrast);\n' + palettes["contrast"] + "\n}\n"
    )


def sync_breakpoints(styles, tokens):
    layout = tokens["layout"]
    compact = layout["compactBelow"]
    wide = layout["wideFrom"]
    form = layout["formTwoColumnsFrom"]
    form_em = form / tokens["type"]["body"]["size"]
    queries = (
        (r"^@container sample-window \(width >= [\d.]+px\) \{$", f"@container sample-window (width >= {wide}px) {{"),
        (r"^@container sample-window \(width < [\d.]+px\) \{$", f"@container sample-window (width < {compact}px) {{"),
        (
            r"^@container sample-form \(width < [\d.]+px\) or \(width < [\d.]+em\) \{$",
            f"@container sample-form (width < {form}px) or (width < {form_em:.5f}em) {{",
        ),
        (r"^@media \(width < [\d.]+px\) \{$", f"@media (width < {compact}px) {{"),
    )
    for pattern, replacement in queries:
        styles, matches = re.subn(pattern, replacement, styles, flags=re.MULTILINE)
        if matches != 1:
            raise SystemExit(f"Expected one layout rule: {replacement}")
    return styles


def luminance(rgb):
    channels = (int(rgb[index:index + 2], 16) / 255 for index in (1, 3, 5))
    linear = [value / 12.92 if value <= 0.04045 else ((value + 0.055) / 1.055) ** 2.4 for value in channels]
    return sum(weight * value for weight, value in zip((0.2126, 0.7152, 0.0722), linear))


def contrast(first, second):
    dark, light = sorted((luminance(first), luminance(second)))
    return (light + 0.05) / (dark + 0.05)


def check_palettes(palettes):
    if set(palettes) != set(THEMES):
        raise SystemExit("Unexpected theme set.")
    ranges = {}
    for name, palette in palettes.items():
        if set(palette) != set(palettes["light"]):
            raise SystemExit(f"Theme {name} has an unexpected set of color roles.")
        for role, value in palette.items():
            pattern = r"#[0-9A-F]{8}" if role in ("overlay", "shadow") else r"#[0-9A-F]{6}"
            if not re.fullmatch(pattern, value):
                raise SystemExit(f"Invalid color {name}.{role}: {value}")
        ratios = []
        for pairs, minimum in ((TEXT_PAIRS, 4.5), (CONTROL_PAIRS, 3.0)):
            for foreground, backgrounds in pairs.items():
                for background in backgrounds:
                    ratio = contrast(palette[foreground], palette[background])
                    if ratio < minimum:
                        raise SystemExit(f"{name}: {foreground}/{background} = {ratio:.2f}:1, requires ≥ {minimum}:1")
                    ratios.append(ratio)
        ranges[name] = min(ratios), len(ratios)
    return ranges


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--write-css", action="store_true", help="regenerate variables and layout thresholds from tokens.json")
    args = parser.parse_args()
    tokens = json.loads((ROOT / "tokens.json").read_text(encoding="utf-8"))
    ranges = check_palettes(tokens["colors"])
    expected_css = make_css(tokens)
    css_path = ROOT / "tokens.css"
    preview_path = ROOT / "preview.css"
    preview = preview_path.read_text(encoding="utf-8")
    expected_preview = sync_breakpoints(preview, tokens)
    for path, expected in ((css_path, expected_css), (preview_path, expected_preview)):
        if path.exists() and path.read_text(encoding="utf-8") == expected:
            continue
        if not args.write_css:
            raise SystemExit(f"{path.name} differs from tokens.json. Run python3 check.py --write-css.")
        path.write_text(expected, encoding="utf-8")
    for name, (minimum, count) in ranges.items():
        print(f"{name}: {count} pairs, minimum {minimum:.2f}:1")
    print("Tokens and CSS match.")


if __name__ == "__main__":
    main()
