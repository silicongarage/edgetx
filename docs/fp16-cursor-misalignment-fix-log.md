# Cursor Misalignment Fix Log

**Bug:** Intermittent visual cursor misalignment in DigitArea. Blinking cursor appears ~1/2 to 1 character left of correct position. Digit inc/dec operates on correct position — purely visual.

**Trigger sequence:** Power cycle → open sensor → hardware click first field → close edit → hardware click second field → cursor misaligned.

**File:** `radio/src/gui/colorlcd/libui/digitedit.cpp`

---

## Attempt Log

### Attempt 1: `lv_label_set_text(ta->label, txt)` in `highlightDigit()`
- **Date:** 2025-07-06
- **Location:** `highlightDigit()` before `lv_textarea_set_cursor_pos()`
- **Theory:** Force LVGL geometry cache recomputation by re-setting the label text
- **Result:** ❌ Failed — intermittent misalignment persisted
- **Note:** This was originally the Bug #21 fix, lost during Bug #20 refactor

### Attempt 2: `lv_obj_update_layout(lvobj)` in `highlightDigit()`
- **Date:** 2025-07-06
- **Location:** `highlightDigit()` before `lv_textarea_set_cursor_pos()`
- **Theory:** `lv_label_set_text` was a no-op — LVGL compares string pointers and skips update when text hasn't changed. `lv_obj_update_layout` should force geometry recalc
- **Result:** ❌ Failed — intermittent misalignment persisted (~1/2 to 1 digit left)
- **Note:** `lv_obj_update_layout` only recomputes position/size geometry, not the label's character width cache

### Attempt 3: `lv_label_set_text(ta->label, ...)` + `lv_obj_update_layout(ta->label)` in `highlightDigit()`
- **Date:** 2025-07-06
- **Location:** `highlightDigit()`
- **Theory:** Update label directly, then force layout on the label itself
- **Result:** ❌ Failed — persisted

### Attempt 4: `lv_textarea_set_text()` in `update()` (always call, no skip)
- **Date:** 2025-07-06
- **Location:** `update()` — removed value-match skip, always call `lv_textarea_set_text()`
- **Theory:** `update()` was skipping `lv_textarea_set_text()` when values matched between fields, leaving char width cache stale after hide/show cycles
- **Result:** ❌ Failed — persisted

### Attempt 5: `lv_obj_update_layout(ta->label)` + `lv_obj_update_layout(lvobj)` in `update()`
- **Date:** 2025-07-06
- **Location:** `update()` after `lv_textarea_set_text()`
- **Theory:** `lv_obj_update_layout` on textarea doesn't propagate to internal label child. Need to update both label and parent textarea geometry
- **Result:** ❌ Failed — persisted

### Attempt 6: `lv_label_set_text(ta->label, ...)` in `update()` + layout updates
- **Date:** 2025-07-06
- **Location:** `update()` — direct label access + `lv_obj_update_layout(ta->label)` + `lv_obj_update_layout(lvobj)`
- **Theory:** Direct label access ensures char cache is current
- **Result:** ❌ Failed — persisted

### Attempt 7: `lv_textarea_set_text(lvobj, text.c_str())` in `update()` (replace direct label access)
- **Date:** 2025-07-06
- **Location:** `update()` at lines 271-284
- **Change:** Replaced `lv_label_set_text(ta->label, ...)` with `lv_textarea_set_text(lvobj, text.c_str())`. Removed redundant `lv_obj_update_layout(ta->label)`.
- **Theory:** `lv_label_set_text(ta->label, ...)` bypasses the textarea's `lv_textarea_set_text()` path which handles string copying, pointer comparison, placeholder state, LV_EVENT_VALUE_CHANGED events, and ext refresh. Direct label access leaves char width cache stale across show/hide cycles.
- **Result:** ❌ Failed — 3 out of 3 tests failed, visual cursor ~1 character left of correct position

### Attempt 8: Perturb `ta->cursor.pos` to bypass LVGL early return
- **Date:** 2025-07-06
- **Location:** `highlightDigit()` at lines 139-146
- **Change:** Set `taCur->cursor.pos = LV_TEXTAREA_CURSOR_LAST` before `lv_textarea_set_cursor_pos(lvobj, charIdx)`
- **Root cause:** `lv_textarea_set_cursor_pos()` has an early return at line 349: `if((uint32_t)ta->cursor.pos == (uint32_t)pos) return;`. When `lv_textarea_set_text()` in `update()` fires `LV_EVENT_VALUE_CHANGED`, it calls `lv_textarea_set_cursor_pos()` to preserve the cursor index — but this runs while the object may still be hidden, producing a stale `valid_x` from `lv_label_get_letter_pos()`. Later, when `highlightDigit()` calls `lv_textarea_set_cursor_pos()` again with the same `charIdx`, LVGL sees no change and early-returns, skipping the `valid_x` recalculation that would use current (visible) geometry.
- **Theory:** Perturbing `cursor.pos` to `LV_TEXTAREA_CURSOR_LAST` (0x7FFF) before the call forces LVGL past the early return, making it recompute `cur_pos.x` from `lv_label_get_letter_pos()` with current geometry.
- **Result:** ❌ Failed — cursor still ~1 digit left on second field. Bypass forces `refr_cursor_area` to run, but `ta->cursor.area` becomes stale when pending async operations (e.g. previous field's deferred hide) change geometry after `highlightDigit()` returns but before the next cursor draw.

### Attempt 9: `LV_EVENT_DRAW_POST_BEGIN` callback to refresh cursor area before each draw (CURRENT)
- **Date:** 2025-07-06
- **Location:** DigitArea constructor, event callback registered on `lvobj`
- **Change:** Added `LV_EVENT_DRAW_POST_BEGIN` callback that perturbs `ta->cursor.pos = LV_TEXTAREA_CURSOR_LAST` then calls `lv_textarea_set_cursor_pos(obj, cur)` to force `refr_cursor_area` recompute before `draw_cursor` reads `ta->cursor.area`.
- **Theory:** `ta->cursor.area` is computed correctly at `highlightDigit()` time, but becomes stale when async operations change geometry before the cursor is drawn. By re-triggering `refr_cursor_area` immediately before each draw (via `LV_EVENT_DRAW_POST_BEGIN`, which fires before the built-in `LV_EVENT_DRAW_POST` handler that calls `draw_cursor`), the area always uses current label geometry.
- **Result:** ❌ Failed — cursor still ~1 digit left on second field.

### Attempt 10: Re-enforce `LV_BORDER_SIDE_RIGHT` in draw callback
- **Date:** 2026-07-07
- **Location:** DigitArea constructor, `LV_EVENT_DRAW_POST_BEGIN` callback
- **Change:** Added `lv_obj_set_style_border_side(obj, LV_BORDER_SIDE_RIGHT, LV_PART_CURSOR)` and `lv_obj_set_style_border_width(obj, 4, LV_PART_CURSOR)` in the draw callback, after `lv_textarea_set_cursor_pos`.
- **Theory:** The cursor area's geometry may be correct, but the `border_side` style value could be corrupted (e.g., changed from RIGHT to LEFT or NONE) by some LVGL style cache interaction. Re-enforcing the border side before each draw ensures the vertical bar is drawn at the right edge of `ta->cursor.area`.
- **Result:** ❌ Failed — cursor through middle of character. Confirmed: `refr_cursor_area` computes wrong x in draw callback.

### Attempt 11: Direct cursor area computation in draw callback (no LVGL calls)
- **Date:** 2026-07-07
- **Location:** DigitArea constructor, `LV_EVENT_DRAW_POST_BEGIN` callback
- **Change:** Replaced `lv_textarea_set_cursor_pos` call with direct `ta->cursor.area` field assignment. Replicated `refr_cursor_area` logic inline: `lv_label_get_letter_pos()`, glyph width, padding.
- **Theory:** Calling `lv_textarea_set_cursor_pos` during draw invokes `lv_obj_update_layout` and `LV_ANIM_ON` scrolls, triggering nested layout invalidations mid-draw. This causes undefined geometry state for `refr_cursor_area`. By computing the area directly, no layout, scroll, or invalidation occurs.
- **Result:** ❌ Failed — cursor through middle of character. `lv_label_get_letter_pos` uses cached `content_coords` for alignment offsets with NO internal `lv_obj_update_layout`. For right-aligned text, stale content width produces wrong x offset.

### Attempt 12: Bypass `lv_label_get_letter_pos` — text width measurement
- **Date:** 2026-07-07
- **Location:** DigitArea constructor, `LV_EVENT_DRAW_POST_BEGIN` callback
- **Change:** Bypassed `lv_label_get_letter_pos` entirely. Cursor x computed from `lv_txt_get_width(txt, cur, ...)` + charW. Measures text width directly, independent of label geometry cache or alignment.
- **Theory:** `lv_label_get_letter_pos` depends on label's cached geometry. `lv_txt_get_width` measures text width directly from font metrics.
- **Result:** ❌ Failed — cursor ~2 characters LEFT of correct position. `lv_txt_get_width` measures from text start (x=0), but for right-aligned text the text doesn't start at x=0 within the label — there's an alignment offset = `contentWidth - textWidth`. This offset was missing.

### Attempt 13: Text width + alignment offset (CURRENT)
- **Date:** 2026-07-07
- **Location:** DigitArea constructor, `LV_EVENT_DRAW_POST_BEGIN` callback
- **Change:** Added alignment offset computation: `lv_obj_update_layout(ta->label)` for fresh geometry, then `alignOff = contentW - textW` (right-align) or `(contentW - textW) / 2` (center-align). Added to cursor x.
- **Theory:** Attempt 12 was missing the alignment offset. For right-aligned text, the text starts at `contentWidth - textWidth` within the label. Adding this offset to the cursor x positions it correctly.
- **Result:** ✅ SUCCESS — 10/10 power cycles pass. Cursor correctly positioned on RIGHT side of character in all cases.

---

## Observations

1. **Per-instance, persistent:** Second DigitArea instance always fails after first was used. First instance always works. Suggests instance-level state corruption, not global state.
2. **Purely visual:** Digit inc/dec operates on correct digit position. Only the blinking cursor display is wrong.
3. **Intermittent:** Not every power cycle triggers it, but once triggered for a given instance, it persists.
4. **Trigger pattern:** Requires using first field, closing edit, then opening second field.
5. **All label/layout fixes failed:** Every attempt to force geometry/char cache recomputation (attempts 1-7) was ineffective.
6. **LVGL early return:** `lv_textarea_set_cursor_pos()` skips all processing when `ta->cursor.pos == pos` (lv_textarea.c:349). The stale `valid_x` persists because the same charIdx is set while hidden (by VALUE_CHANGED handler) and again while visible (by highlightDigit), but LVGL sees no change.
7. **Cursor area staleness:** `ta->cursor.area` is computed correctly at `refr_cursor_area()` time, but becomes stale when pending async operations (e.g. previous field's `lv_async_call(hide)`) change geometry after `highlightDigit()` returns but before `draw_cursor` runs. The area is stored in label-relative coords; when `draw_cursor` adds `ta->label->coords.x1`, the label's coords have shifted.
8. **Always left, never right:** Misalignment is always to the LEFT of correct position, equal or less than 1 character width [1/2, 1]. This means the cursor is at the correct digit, but the vertical bar is rendered on the LEFT side ("|x") or MIDDLE of the character instead of the RIGHT side ("x|").
9. **Monospaced font, fixed format:** Text is always "+0000.00" (8 chars, monospaced). Character widths are identical. `letter_pos.x` for char index N = `N * char_width + alignment_offset`. The alignment offset is set once at construction (`text_align_center` or `text_align_right`) and never changes.
10. **Alignment explains persistence:** Once the cursor is mis-aligned, it keeps that error until the sensor is closed. This matches alignment being set once at construction time — the same wrong alignment offset is applied every draw for that instance.
11. **Text alignment offset is the missing piece:** `lv_txt_get_width()` measures from text start (x=0), but right-aligned text starts at `contentWidth - textWidth` within the label. Without this offset, cursor x is shifted left by exactly the alignment offset (~2 chars for the observed error magnitude).

## Hypothesis Directions

- **LVGL early return (CONFIRMED — attempt 8):** `ta->cursor.valid_x` is computed when the object is hidden (different geometry than visible). Subsequent calls with same charIdx hit early return, never updating `valid_x` to the visible-state value.
- **Instance-level state:** Something in `show()` or the transition from hidden→visible is not properly initializing the second instance's cursor state.
- **Shared state:** `charIdx` or `_cursorVisible` may be shared across instances (static or global).
- **Timing:** The cursor may be positioned before the label's char widths are fully computed (async layout).

## Code Under Investigation

- `highlightDigit()` — cursor pixel offset calculation, `lv_textarea_get_letter_pos()`
- `show()` — instance activation, focus acquisition, cursor timer start
- `update()` — text rendering, value display
- `DigitArea` constructor — initialization of `_cursorVisible`, `charIdx`, `_cursorTimer`
- `lv_textarea_set_cursor_pos()` — LVGL internal function, early return at line 349, `valid_x` computation at line 389
- `lv_textarea.c:734-744` — `LV_EVENT_VALUE_CHANGED` handler that calls `lv_textarea_set_cursor_pos` during `lv_textarea_set_text`
