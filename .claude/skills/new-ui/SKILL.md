---
name: new-ui
description: Design, mock up, add or change anything visible in Juno - iPhone, watch, widgets, CarPlay or hub screen; a card, page, chart, chip, label, colour or layout. Use before drawing or editing a mockup and before writing any UI code, including small changes.
---
# UI in Juno

## 1. Read the design system, for a mockup too

- All of `docs/DESIGN.md` and `design/tokens.json`, not an excerpt.
- The closest approved screens: their artboards on the design canvas, or their code. A new kind of screen (a widget, CarPlay) still
  has close ones.

## 2. Find where each element was approved

List every visible element you're about to add or change, with its source: an artboard on the design canvas (linked in
`docs/DESIGN.md`) or an existing screen. If it already exists on another screen, copy it exactly: what's big, what's small, the
words, the colours.

**Anything without a source gets a mockup and the owner's yes before code.** Show the states too: live, stale, warning, fault
and never heard. Look for what the owner has already said about that element.

**Drawing the mockup:** copy icons, buttons, age dots and the look of each state from those screens; don't redraw them. Colours, text
sizes, corners and spacing are tokens. Give the owner the mockup with a short list of everything in it that's new or breaks the
design system, and why, so they approve that knowingly. If nothing is, say so.

**Once it's approved, tidy the canvas in the same piece of work,** before you say it's done. The canvas shows the design as it is, not how
it got there:

- New colours, icons and other tokens go on the Tokens artboard with the rest, and into `design/tokens.json`. Never leave them on their own artboard.
- Delete the proposal's own artboards: "new" sheets, options that weren't picked, and versions this one replaces. Keep the approved screens and
  their states. Check first that `docs/DESIGN.md` doesn't link to one you delete.

## 3. Check the content

- Data only: no advice, explanation or filler. A word instead of a number the owner can't read ("Good", not only ppm).
- The words, levels and states come from the hub. Missing one? `/hub-message`.
- "Space Beam", never "Starlink". Ages never in seconds.
- Solid colour means running (Space Beam: online), and nothing else.

## 4. Build it

- Values come from `design/tokens.json` (`task design`). A new one is part of the mockup's approval.
- iPhone: `Pieces.swift` has the shared parts. Hub: `firmware/src/ui.cpp`; decisions and wording in `lib/core`, tested.
- Leave taps, holds, slides, rollbacks and animations as they are unless that's the task. On the hub, `test_screen` covers them.

## 5. Look at it

| Screen | How |
|---|---|
| iPhone | `task app:sim`, with `-demoStale`, `-demoEmpty`, `-demoWarnings`, `-demoHeater …`, `-demoFan …`, `-demoBeam …`, `-demoLeveling` |
| Watch | `task app:sim:watch` (49 mm), `-page N` |
| Hub | `task hub:test` (`test_screen`), then the real one with `screen page NAME` |

Take a screenshot of each state and compare it with the mockup before saying it's done. Update `docs/DESIGN.md` if a pattern changed.

## 6. Make the mockups match

**Every time, before the commit,** however small the change and whatever it was for: a word that changed because the data's meaning did counts.
Later screens are copied from the canvas, so one stale label there makes the next piece of work wrong.

1. List what changed on screen from the diff, not from memory: labels, layout, colours and states, on the phone, watch, widgets and hub.
2. Search the canvas's files for each old word or element. The same thing is often on several artboards, and a state's artboard may only
   import another one.
3. Change them all, and add an artboard for a state that has none.
4. Look at the result beside the real screen. Name the artboards you changed when you say it's done. If the canvas can't be reached, the work isn't
   done: say so.
