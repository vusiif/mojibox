# Mojibox UI Theme Authoring Guide (`.tbtheme` Schema v1)

Mojibox ships with **5 official built-in UI themes** powered by the exact same declarative engine available to community creators — each combining a distinct desktop shell skeleton, typography voice, button surface style, and Home dashboard layout:

| Theme ID | Display Name | Shell Layout | Default Home View | Typography / Buttons | Character |
|---|---|---|---|---|---|
| `classic` | Classic Default | `classic` | `cards` | `sans` / `fluent` | Original ElaWidgetTools Windows 11 Fluent baseline |
| `obsidian-workbench` | Precision Workbench | `workbench` | `workbench` | `mono` / `flat` | IDE-style filterable compact sidebar + 26px bottom status bar + dense telemetry launchpad |
| `editorial-paper` | Warm Craft & Paper | `top-nav` | `chapters` | `serif` / `flat` | Sidebar-free horizontal top navigation + centered ~1040px reading canvas + serif chapter headers |
| `braun-instrument` | Braun Precision Instrument | `rail-drawer` | `matrix` | `mono` / `industrial` | Swiss industrial 56px icon rail + 216px numbered drawer + sharp square matrix + Signal Orange |
| `zenith-inset` | Zenith Inset Canvas | `inset-canvas` | `bento` | `sans` / `pill` | Tinted 12px outer frame cradling a 14px rounded floating canvas + Bento Hero banner + 4 live accent dots |

---

## Quick Start with Built-in Theme Studio

1. Open **Theme Studio** in the navigation (or **Open Theme Studio** in **Settings → Appearance**).
2. Click **Start from** and choose **Blank theme**, one of the 5 official themes, or a theme of your own.
3. **Layout**: set a unique Theme ID (`[a-z0-9][a-z0-9_-]{0,47}`), the names, shell, home view, density, typography, button style, corners and border width.
4. **Colors**: enter one brand color under **From one color** and click **Make all colors** to get balanced light and dark palettes, or change any of the 17 semantic colors one by one. Accent colors that users can choose from are at the end.
5. **Style sheet**: add your own rules if the settings are not enough (see [What a style sheet can reach](#what-a-style-sheet-can-reach)). The resulting `theme.json` is shown below them.
6. Watch the contrast line of the preview (WCAG 2.1); **Fix contrast** moves text colors to at least `4.5:1` (AA).
7. **Try on** shows the draft on the whole window. Leaving Theme Studio restores your saved theme.
8. **Save and use** installs the theme here; **Export...** writes a single `.tbtheme` file to share.

---

## `.tbtheme` Package Format

A `.tbtheme` file is a standard ZIP archive (Store or Deflate) containing:

```text
my-theme.tbtheme
├── theme.json          # Required, Schema v1 manifest (<= 256 KiB)
├── override.qss        # Optional tokenized Qt stylesheet (<= 128 KiB)
└── assets/             # Optional static .png / .webp images (total <= 4 MiB uncompressed)
```

### Security Sandbox Rules
- **Zero code execution**: No JavaScript, Lua, Python, DLLs, or external binaries.
- **Zero network access**: `override.qss` is statically scanned; `@import` and external `url(http://...)`, `url(https://...)`, `url(ftp://...)`, `url(file://...)`, or `url(//...)` references are rejected.
- **Zip Safety**: Zip Slip (`..` or absolute paths), symlinks, >64 entries, >2 MiB archive size, >4 MiB uncompressed total, CRC-32 mismatches, and non-whitelisted extensions are rejected on import.
- **Built-in protection**: Imported themes cannot collide with or overwrite the 5 official built-in IDs.

---

## `theme.json` Schema v1 Reference

### Supported `layout` Values
- `shell`: `"classic"` | `"workbench"` | `"top-nav"` | `"rail-drawer"` | `"inset-canvas"` (legacy `"sidebar"` remains accepted for backward compatibility)
- `home_layout`: `"cards"` | `"workbench"` | `"chapters"` | `"matrix"` | `"bento"` | `"list"`
- `sidebar_width`: integer in `[180, 320]`
- `density`: `"compact"` | `"comfortable"` | `"spacious"`

`density` sets the spacing of every tool page, in pixels:

| `density` | Page margin | Gap between parts | Control height |
|---|---|---|---|
| `compact` | 12 | 8 | 28 |
| `comfortable` | 16 | 12 | 32 |
| `spacious` | 24 | 16 | 36 |

### Supported `metrics` Values
- `radius_sm`, `radius_md`, `radius_lg`: integers in `[0, 20]`
- `border_width`: integer in `[0, 3]`
- `shadow_style`: `"none"` | `"subtle"` | `"soft"` | `"elevated"`
- `typography` *(optional, defaults to `"sans"`)*: `"sans"` | `"serif"` | `"mono"`
- `button_style` *(optional, defaults to `"fluent"`)*: `"fluent"` | `"flat"` | `"industrial"` | `"pill"`

### Semantic Palette Tokens (`palettes.light` and `palettes.dark`)
All 17 tokens are exposed to `override.qss` as `{{token_name}}`:
- Surfaces: `shell_bg`, `canvas_bg`, `surface_bg`, `well_bg`
- Borders: `border`, `border_strong`
- Typography: `text_primary`, `text_secondary`, `text_muted`
- Brand & Accent: `primary`, `primary_hover`, `primary_text`, `primary_tint`, `primary_tint_text`
- Semantic Status: `success`, `danger`, `warning`

Metrics tokens available in `override.qss`: `{{radius_sm}}`, `{{radius_md}}`, `{{radius_lg}}`, `{{border_width}}`.

Changing the metrics is usually enough:
- `radius_sm` shapes flat buttons and scroll bars, `radius_md` main buttons, tables, date fields and drop zones, `radius_lg` cards.
- `button_style` can replace these corners on buttons: `industrial` limits them to 2 px and `pill` rounds the ends fully.

---

## How a Tool Page Is Built

All tool pages share one frame, so a theme that looks right on one page looks right on the others:

1. **Title line**: page title, a help button, an optional mode switch and a few flat actions.
2. **Middle**: the only part that scrolls. Parts are separated by space and headings, not by boxes.
3. **Bottom bar**: status text and the page's one main button. It never scrolls.

Text uses four sizes only: 16 pt page titles, 11 pt section headings, 10 pt body, 9 pt notes. The font family comes from `typography`. The main button is filled with `primary` and labelled with `primary_text`; every other button is flat.

## What a Style Sheet Can Reach

`override.qss` is added after the application's own rules, so the same selector with your values wins. Prefer the tokens over fixed colors: one sheet serves light and dark mode.

| Selector | Part |
|---|---|
| `QPushButton[tbKind="quiet"]`, `QToolButton[tbKind="quiet"]` | Flat button without a border |
| `QPushButton[tbKind="outline"]` | Flat button with a border |
| `QPushButton[tbToggle="true"]:checked` | Flat button that is switched on |
| `QFrame[tbSegments="true"]`, `QPushButton[tbKind="segment"]:checked` | Mode switch and its active choice |
| `QFrame[tbFooter="true"]` | Bottom bar |
| `QFrame[tbDropZone="true"]` | Area that accepts dropped files |
| `QFrame[card="true"]` | Framed group, such as those in Settings |
| `QTableWidget`, `QTableView`, `QHeaderView::section`, `QDateTimeEdit`, `QScrollBar` | Standard Qt controls |

Notes:
- Main buttons, combo boxes, check boxes and other Ela controls are painted from the palette and the metrics; style sheet rules do not change their colors.
- Do not set `font-size`, `padding` or fixed heights on all widgets (`* { ... }`, `QWidget { ... }`). Pages are laid out for the sizes above, and larger ones cut labels off in small windows.
- Tool pages have no tab widgets any more. Rules for `QTabWidget` or `QTabBar` in older themes are harmless but have no effect; style the mode switch instead.

### Example `override.qss`
```css
QFrame[tbFooter="true"] {
    background: {{well_bg}};
    border-top: {{border_width}}px solid {{border_strong}};
}
QPushButton[tbKind="segment"]:checked {
    background: {{primary_tint}};
    color: {{primary_tint_text}};
}
```

---

## Check Before You Share

- Try the theme on in light and in dark mode, on Home, on a page with tables (Batch Rename) and on a page with a mode switch (Mojibake Recovery).
- Make the window small (about 640×480): labels must stay whole and the main button visible.
- Import the exported file once (**Settings → Appearance → Manage themes**) to see that nothing was rejected.

For themes that are contributed to the source tree (`resources/themes/`), render the pages and read the report as well:

```powershell
cmake-build-release/tests/UiGallery.exe <output-dir> --themes
cmake-build-release/tests/UiGallery.exe <output-dir> --pages encoding.mojibake,utility.batch_rename
```

`--themes` renders the shells and the Home page; `--pages` renders the named pages in every built-in theme, light and dark, at three window sizes. `report.json` (`themes-report.json` with `--themes`) lists clipped labels, horizontal scrolling and main buttons outside the window; it must list no issues.
