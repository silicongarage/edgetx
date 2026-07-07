# Cursor Misalignment — Root Cause Analysis

## Status

**Fixed.** Verified 10/10 power cycles pass. Fix in `digitedit.cpp` LV_EVENT_DRAW_POST_BEGIN callback.

## Symptom

Intermittent visual cursor misalignment in `DigitArea`. Blinking cursor appears 1/2 to 1 character LEFT of correct position. Digit inc/dec operates on correct position — purely visual.

**Trigger sequence:** Power cycle → open sensor → hardware click first field → close edit → hardware click second field → cursor misaligned.

**Cursor type:** Vertical bar (`LV_BORDER_SIDE_RIGHT`), styled as a right border on `ta->cursor.area`. When correct, appears on RIGHT side of character ("x|"). When misaligned, appears on LEFT ("|x") or MIDDLE.

## Root Cause

### The LVGL Cursor Drawing Pipeline

LVGL's cursor rendering follows this path:

```
lv_textarea_set_cursor_pos(charIdx)
  → lv_label_get_letter_pos(label, charIdx, &letter_pos)  // compute x,y for char
  → ta->cursor.valid_x = cur_pos.x                          // save x for scroll
  → refr_cursor_area(obj)                                   // compute cursor rect
    → lv_label_get_letter_pos(label, cur_pos, &letter_pos)  // again
    → cur_area.x1 = letter_pos.x - left                     // left edge
    → cur_area.x2 = letter_pos.x + right + letter_w - 1     // right edge
    → ta->cursor.area = cur_area                            // store (label-relative)

draw_cursor(e)
  → cur_area = ta->cursor.area                              // read stored area
  → cur_area += ta->label->coords                           // convert to obj-relative
  → lv_draw_rect(draw_ctx, &cur_dsc, &cur_area)             // draw
```

The cursor area is computed ONCE at `set_cursor_pos` time and stored in `ta->cursor.area`. It is read LATER at draw time. If geometry changes between these two points, the cursor draws at the wrong position.

### The Stale Alignment Offset

`lv_label_get_letter_pos()` (lv_label.c:286-404) computes character position in two steps:

```cpp
// Step 1: measure text width from start to cursor position
lv_coord_t x = lv_txt_get_width(bidi_txt, visual_byte_pos, font, ...);

// Step 2: add alignment offset
if (align == LV_TEXT_ALIGN_RIGHT) {
  lv_coord_t line_w = lv_txt_get_width(bidi_txt, new_line_start - line_start, ...);
  x += lv_area_get_width(&txt_coords) - line_w;  // <-- uses cached content_coords
}
```

Step 1 (`lv_txt_get_width`) measures text width directly from font metrics — **cache-independent**.

Step 2 adds an alignment offset using `lv_area_get_width(&txt_coords)`, where `txt_coords` comes from `lv_obj_get_content_coords(obj, &txt_coords)` — **cached geometry, no internal layout update**.

For right-aligned text (used by Scale field), the alignment offset is `contentWidth - textWidth`. If `contentWidth` is stale, the offset is wrong, and the cursor x is shifted LEFT by the difference.

### Why Geometry Goes Stale

The trigger sequence creates an async geometry change:

1. User opens first field (Scale, center-aligned) → `show()` → `highlightDigit()` → `set_cursor_pos()` → cursor area computed correctly
2. User closes first field → `hide()` deferred via `lv_async_call(hide)` 
3. User opens second field (Offset, right-aligned) → `show()` → `highlightDigit()` → `set_cursor_pos()` → cursor area computed
4. **Meanwhile:** First field's async `hide()` fires, triggering layout recalculation on parent
5. Second field's label `content_coords` are updated by the layout pass — but `ta->cursor.area` was already computed from the PRE-layout `content_coords`
6. At draw time, `draw_cursor` reads the stale `ta->cursor.area` → cursor LEFT by the alignment offset difference

### Why It's Per-Instance and Persistent

- **Per-instance:** Each `DigitArea` has its own `lvobj` (textarea) with its own `ta->cursor.area`. The first field's geometry is unaffected by the async hide because it was already hidden. The second field's geometry is affected because it was shown DURING the layout pass triggered by the first field's hide.
- **Persistent:** Once `ta->cursor.area` is computed with stale geometry, it is never recomputed. LVGL's cursor blink timer calls `draw_cursor` every 400ms, but `draw_cursor` only reads `ta->cursor.area` — it does not recompute it.

### Why Previous Fixes Failed

| Attempt | Approach | Why it failed |
|---------|----------|---------------|
| 1-3 | `lv_label_set_text`, `lv_obj_update_layout` in `highlightDigit` | `highlightDigit` runs before async hide fires. Geometry is correct at that moment. Staleness happens AFTER. |
| 4-7 | Always call `lv_textarea_set_text` in `update` | Same timing issue. Also, `lv_textarea_set_text` fires VALUE_CHANGED which calls `set_cursor_pos` while hidden — wrong geometry. |
| 8 | Perturb `cursor.pos` to bypass early return | Forces `refr_cursor_area` to run, but it still uses `lv_label_get_letter_pos` which reads stale `content_coords`. |
| 9 | `LV_EVENT_DRAW_POST_BEGIN` + `set_cursor_pos` | `set_cursor_pos` calls `lv_obj_update_layout` and `LV_ANIM_ON` scrolls — nested layout invalidations mid-draw with undefined geometry. |
| 10 | Re-enforce `LV_BORDER_SIDE_RIGHT` in draw callback | Style was correct. The problem was `x` position in `ta->cursor.area`, not border side. |
| 11 | Direct area computation via `lv_label_get_letter_pos` | `lv_label_get_letter_pos` uses cached `content_coords` with NO internal layout update. Same stale offset. |
| 12 | `lv_txt_get_width` only (no alignment offset) | Missing alignment offset for right-aligned text. Cursor shifted LEFT by `contentWidth - textWidth`. |

## The Fix

### Approach

Compute cursor area from first principles at draw time, bypassing LVGL's cached geometry path entirely.

### Implementation

`LV_EVENT_DRAW_POST_BEGIN` callback in `DigitArea` constructor (`digitedit.cpp:96-142`):

```cpp
lv_obj_add_event_cb(lvobj, [](lv_event_t* e) {
  lv_obj_t* obj = lv_event_get_current_target(e);
  lv_textarea_t* ta = (lv_textarea_t*)obj;
  if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return;

  uint32_t cur = ta->cursor.pos;
  if (cur == 0) return;

  const lv_font_t* font = lv_obj_get_style_text_font(obj, LV_PART_MAIN);
  lv_coord_t letter_h = lv_font_get_line_height(font);

  const char* txt = lv_label_get_text(ta->label);
  uint32_t txtLen = _lv_txt_get_encoded_length(txt);
  if (cur > txtLen) cur = txtLen;

  // Cursor on RIGHT side of char: x = width to (cur+1)
  lv_coord_t charW = lv_font_get_glyph_width(font, '0', '\0');
  lv_coord_t xRight = lv_txt_get_width(txt, cur, font, 0, LV_TEXT_FLAG_NONE) + charW;

  // Add alignment offset: text may not start at x=0 within the label
  lv_obj_update_layout(ta->label);
  lv_coord_t textW = lv_txt_get_width(txt, txtLen, font, 0, LV_TEXT_FLAG_NONE);
  lv_coord_t contentW = lv_obj_get_width(ta->label);
  lv_coord_t alignOff = 0;
  lv_text_align_t align = lv_obj_calculate_style_text_align(ta->label, LV_PART_MAIN, txt);
  if (align == LV_TEXT_ALIGN_CENTER)
    alignOff = (contentW - textW) / 2;
  else if (align == LV_TEXT_ALIGN_RIGHT)
    alignOff = contentW - textW;

  xRight += alignOff;

  // Compute cursor area from scratch
  lv_coord_t bw = lv_obj_get_style_border_width(obj, LV_PART_CURSOR);
  lv_coord_t right = lv_obj_get_style_pad_right(obj, LV_PART_CURSOR) + bw;
  lv_coord_t top = lv_obj_get_style_pad_top(obj, LV_PART_CURSOR) + bw;
  lv_coord_t bottom = lv_obj_get_style_pad_bottom(obj, LV_PART_CURSOR) + bw;

  uint32_t bytePos = _lv_txt_encoded_get_byte_id(txt, cur);
  ta->cursor.txt_byte_pos = bytePos;
  ta->cursor.area.x1 = xRight - charW;
  ta->cursor.area.y1 = -top;
  ta->cursor.area.x2 = xRight + right - 1;
  ta->cursor.area.y2 = letter_h - 1 + bottom;

  lv_obj_set_style_border_side(obj, LV_BORDER_SIDE_RIGHT, LV_PART_CURSOR);
  lv_obj_set_style_border_width(obj, 4, LV_PART_CURSOR);
}, LV_EVENT_DRAW_POST_BEGIN, nullptr);
```

### Why It Works

1. **Draw-time computation:** `LV_EVENT_DRAW_POST_BEGIN` fires immediately before LVGL's `draw_cursor` reads `ta->cursor.area`. The area is always current.

2. **Cache-independent text measurement:** `lv_txt_get_width(txt, cur, ...)` measures text width directly from font metrics. No label geometry cache involved.

3. **Fresh alignment offset:** `lv_obj_update_layout(ta->label)` forces the label to recompute its `content_coords` synchronously. Then `contentW = lv_obj_get_width(ta->label)` reads the current value. Alignment offset is computed from current geometry.

4. **No LVGL side effects:** The callback writes `ta->cursor.area` directly. No calls to `lv_textarea_set_cursor_pos` (which would trigger `lv_obj_update_layout` on the parent, `LV_ANIM_ON` scrolls, and `lv_obj_invalidate_area` mid-draw).

5. **Monospaced font assumption:** Text is always fixed-format "+0000.00" with monospaced font. `charW = lv_font_get_glyph_width(font, '0', '\0')` is sufficient for all characters.

### Key Design Decisions

| Decision | Rationale |
|----------|-----------|
| `LV_EVENT_DRAW_POST_BEGIN` not `LV_EVENT_DRAW_POST` | Must fire before LVGL's `draw_cursor` (which is `LV_EVENT_DRAW_POST`). |
| Direct `ta->cursor.area` write, no `refr_cursor_area` | `refr_cursor_area` uses `lv_label_get_letter_pos` which reads stale cache. |
| `lv_obj_update_layout(ta->label)` only, not `lvobj` | Only the label's `content_coords` are needed. Updating the parent textarea would trigger nested layouts. |
| `lv_txt_get_width` not `lv_label_get_letter_pos` | `lv_txt_get_width` is cache-independent (font metrics only). `lv_label_get_letter_pos` depends on cached `content_coords`. |
| `xRight = widthTo(cur) + charW` | Cursor on RIGHT side of character. `widthTo(cur)` gives left edge. Adding `charW` gives right edge. |
| `alignOff` added to `xRight` | Text may not start at x=0 within the label. Alignment offset accounts for text positioning within the label's content area. |

## Lessons Learned

1. **LVGL's cursor area is computed-once, read-many.** `ta->cursor.area` is set at `set_cursor_pos` time and never auto-refreshed. Any geometry change between set and draw produces misalignment.

2. **`lv_label_get_letter_pos` is not cache-independent.** It uses `lv_obj_get_content_coords` (cached) for alignment offsets. A caller must ensure `lv_obj_update_layout` has been called recently.

3. **Async operations can invalidate geometry between computation and use.** `lv_async_call(hide)` on one field triggers layout on the parent, which updates sibling label `content_coords`. This is invisible to code that already computed cursor positions.

4. **Calling LVGL functions during draw is dangerous.** `lv_textarea_set_cursor_pos` calls `lv_obj_update_layout` and `lv_obj_scroll_to_x/y` with `LV_ANIM_ON`. These can trigger nested invalidations and layout passes mid-draw, producing undefined geometry state.

5. **For monospaced, fixed-format text, first-principles measurement is simpler and more reliable than LVGL's general-purpose path.** `lv_txt_get_width` + font metrics + alignment offset is deterministic and cache-independent.
