# DigitEdit Bugs — Analysis and Fixes

## Bug 1: Cursor Position Misalignment

### Symptom

Visual cursor (blue right-border highlight) is intermittently displayed at the wrong character position. Once misaligned, the error offset persists across:
- `<<` / `>>` / `Page>` / `Page<` navigation
- Closing and reopening the edit window
- `[min]` / `[def]` / `[max]` button presses

The offset was only cleared by closing and reopening the sensor entirely.

## Root Cause Analysis

Three distinct issues were identified through iterative testing:

### Issue 1: uint32_t Underflow

`highlightDigit()` clamps `charIdx` against `txtLen`:

```cpp
if (charIdx >= txtLen) {
  charIdx = txtLen - 1;  // ← underflows to 0xFFFFFFFF if txtLen == 0
}
```

When the textarea label is momentarily empty, `txtLen` is 0. The clamp underflows `uint32_t` to `0xFFFFFFFF`, corrupting LVGL's internal cursor state on the `lvobj`.

### Issue 2: Hidden/Unfocused lvobj Corruption

`openEdit()` calls `highlightDigit()` (via `edit->update()`) while the DigitArea lvobj is still **hidden and unfocused**. Calling `lv_textarea_set_cursor_pos()` on a hidden lvobj corrupts LVGL's internal cursor geometry. The corruption persists through `show()` + focus because the `DigitArea` is reused across edit close/reopen (only hidden, never destroyed).

Additionally, `openEdit()` positioned the cursor BEFORE `lv_group_focus_obj()`. LVGL's focus handler could override our cursor position afterward. Hardware encoder path fixed this via `directEdit()`, but touchscreen path (`openKeyboard()`) did not.

### Issue 3: Stale LVGL Char-Position Geometry (final root cause)

**Key observation**: `+`/`-` (value change) always positioned cursor correctly. `<<`/`>>` (navigation) did not.

The `+`/`-` path calls `lv_label_set_text(ta->label, ...)` before `update()` → `highlightDigit()`. This refreshes LVGL's internal char-position geometry cache. The navigation path skips this step — only `update()` → `highlightDigit()` runs.

Without a fresh geometry cache, `lv_textarea_set_cursor_pos()` maps character index to wrong pixel offset. The stale cache is the result of LVGL deferring label layout updates until a text change triggers a redraw cycle.

**Attempted fixes**:
- `lv_textarea_set_text()` resync — worked most of the time, failed intermittently (cursor position reset side effect)
- `lv_obj_update_layout()` — did not work (layout update does not trigger label's char-position recomputation)

**Working fix**: `lv_label_set_text(ta->label, ...)` — matches exactly the LVGL refresh path used by `+`/`-`.

## Display Format

`getDisplayVal()` always produces 9-character strings: `+0000.00`

```
Position:  0 1 2 3 4 5 6 7 8
Content:   + 0 0 0 0 . 0 0
```

## Cursor Mapping Table

| cursorPos | Digit Place | charIdx | Char Position |
|-----------|------------|---------|---------------|
| -1        | hundredths | 7       | last decimal  |
| -2        | tenths     | 6       | first decimal |
| -3        | ones       | 4       | last integer  |
| -4        | tens       | 3       | 3rd integer   |
| -5        | hundreds   | 2       | 2nd integer   |
| -6        | thousands  | 1       | 1st integer   |

## Fixes Applied

### Commit c7ec7ee5ab — Core `highlightDigit()` Guards

| Guard | Purpose |
|-------|---------|
| `LV_OBJ_FLAG_HIDDEN` check | Skip cursor ops on hidden lvobj to prevent state corruption |
| `lv_group_get_focused()` check | Skip when not the active field |
| `txtLen == 0` check | Prevent uint32_t underflow |
| Post-focus `highlightDigit()` in `openEdit()` | Re-position cursor after LVGL focus handling |

### Commit ba400499df — Label Refresh + Cursor Reset

| Fix | Purpose |
|-----|---------|
| `lv_label_set_text(ta->label, ...)` in `highlightDigit()` | Force LVGL char-position geometry refresh before cursor positioning |
| Reset `m_cursorPos = -3` on `[min]`/`[def]`/`[max]` | Return cursor to ones position after value presets |

### Commit d761a3d9d2 — Focus Restore Guard

Add `hasFocus()` check before `lv_group_focus_obj()` in change handler (matches `NumberEdit` pattern).

### Commit 382b884b2c — Clear Stale LV_STATE_FOCUSED

Clear `LV_STATE_FOCUSED` from DigitEdit lvobj when DigitArea has lost focus during field transition.

## Final `highlightDigit()` Code

```cpp
void highlightDigit()
{
  if (lvobj != nullptr) {
    // Skip when hidden — LVGL cursor geometry unreliable on invisible objects
    if (lv_obj_has_flag(lvobj, LV_OBJ_FLAG_HIDDEN))
      return;
    // Skip when not focused — another field owns the cursor
    if (lv_group_get_focused(lv_group_get_default()) != lvobj)
      return;

    lv_textarea_t* ta = (lv_textarea_t*)lvobj;
    const char* txt = lv_label_get_text(ta->label);
    uint32_t txtLen = _lv_txt_get_encoded_length(txt);
    uint32_t charIdx = getCursorCharIndex();

    if (txtLen == 0)
      return;
    if (charIdx >= txtLen) {
      charIdx = txtLen - 1;
    }

    // Apply cursor styling
    lv_obj_set_style_border_width(lvobj, 4, LV_PART_CURSOR);
    lv_obj_set_style_border_side(lvobj, LV_BORDER_SIDE_RIGHT, LV_PART_CURSOR);
    lv_obj_set_style_border_color(lvobj, lv_color_hex(0x0000FF), LV_PART_CURSOR);
    lv_obj_set_style_anim_time(lvobj, DIGITEDIT_CURSOR_BLINK_TIME, LV_PART_CURSOR);

    // Refresh label to force LVGL char-position geometry update
    lv_label_set_text(ta->label, m_numEdit->getDisplayVal().c_str());
    lv_textarea_set_cursor_pos(lvobj, charIdx);
  }
}
```

## Bug 2: Dual Focus Outline on Field Transition

### Symptom

When switching between Scale and Offset by directly clicking the next edit field (WITHOUT clicking away first), both fields show the bold blue focus/selection box outline simultaneously.

Clicking away to a window first, then clicking the next field, works correctly.

### Root Cause

`openEdit()` calls `lv_obj_add_state(lvobj, LV_STATE_FOCUSED)` on the **DigitEdit's lvobj** (line 424). This state is never cleared.

During direct field-to-field transition:
1. Scale DigitEdit gets `LV_STATE_FOCUSED` added in `openEdit()`
2. User clicks Offset DigitEdit
3. `NumberKeyboard::open()` calls `Keyboard::hide(false)` for field cleanup
4. `hide()` fires Scale's change handler via `field->changeEnd()`
5. Change handler previously called `lv_group_focus_obj(lvobj)` unconditionally — set focus on Scale DigitEdit in the restored `fieldGroup`
6. `_assign_lv_group()` switches input devices to keyboard's group
7. `openEdit()` for Offset adds `LV_STATE_FOCUSED` to Offset DigitEdit
8. **Result**: Scale DigitEdit retains `LV_STATE_FOCUSED` from `fieldGroup`; Offset DigitEdit has it from `openEdit()` — both show focus outline

`NumberEdit` already handled this correctly with `if (edit->hasFocus())` guard. `DigitEdit` was missing it.

### Fix

Two-part fix in the change handler (`digitedit.cpp:381-386`):

1. **`hasFocus()` guard** — only call `lv_group_focus_obj(lvobj)` if DigitArea still has focus (normal close path)
2. **`LV_STATE_FOCUSED` clear** — when DigitArea has lost focus (field transition path), clear the stale `LV_STATE_FOCUSED` from the DigitEdit's lvobj

```cpp
if (edit->hasFocus())
  lv_group_focus_obj(lvobj);
else
  lv_obj_clear_state(lvobj, LV_STATE_FOCUSED);
```

### Commits

- `d761a3d9d2` — `hasFocus()` guard (initial attempt — insufficient alone)
- `382b884b2c` — add `LV_STATE_FOCUSED` clear for field transition path

## Files Modified

- `radio/src/gui/colorlcd/libui/digitedit.cpp`

## Date

2026-07-05
