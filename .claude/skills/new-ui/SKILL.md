---
name: new-ui
description: Design, mock up, add or change anything visible in Juno - iPhone, watch, widgets, CarPlay or hub screen; a card, page, chart, chip, label, colour or layout. Use before drawing or editing a mockup and before writing any UI code, including small changes.
---
# UI in Juno

**The [design canvas](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk) is the source of truth.** What's drawn on a screen's page (Phone,
Hub, Watch, CarPlay) is what the app must look like. If the code differs, the code is wrong: say so, and never describe a screen from its code.

**Work in progress goes on its own page, `<screen>::<feature>`,** never on the screen's page. When it's done, it's merged into `<screen>`.

## 1. Read the design system, for a mockup too

- All of `docs/DESIGN.md` and `design/tokens.json`, not an excerpt.
- The closest approved screens: their artboards on the canvas, on the `<screen>` pages. A new kind of screen (a widget, CarPlay) still
  has close ones.
- **Look at them drawn.** An artboard's markup and the app's code can both hold things that never show. If you've only read one, say so, and don't
  tell the owner what's on their screen. If they say it looks different, they're right: find out why before going on.

## 2. Find where each element was approved

List every visible element you're about to add or change, with its source: an artboard on a `<screen>` page (linked in
`docs/DESIGN.md`). If it's already on another screen, copy it exactly: what's big, what's small, the
words, the colours.

**Anything without a source gets a mockup and the owner's yes before code.** Show the states too: live, stale, warning, fault
and never heard. Look for what the owner has already said about that element.

**Where it goes:** a new canvas page named `<screen>::<feature>`: the screen's page name, then the feature in a few words (`Phone::Graph touch`,
`Hub::Graph touch`). One for each screen the feature touches. All of the work stays there, options and states included, until it's done; the
`<screen>` page isn't touched. If a page for it exists, use that one.

**Drawing the mockup:** copy icons, buttons, age dots and the look of each state from those screens; don't redraw them. Colours, text
sizes, corners and spacing are tokens. Give the owner the mockup with a short list of everything in it that's new or breaks the
design system, and why, so they approve that knowingly. If nothing is, say so.

**If it changes while you build it,** change the `<screen>::<feature>` page first and get a yes to that, then the code.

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

Matching the canvas is one line of `CLAUDE.md`, "What done means". A picture can't show the others: how fast it answers a finger, what it costs, or
whether anyone would know it broke.

| Screen | How |
|---|---|
| iPhone | `task app:sim`, with `-demoStale`, `-demoEmpty`, `-demoWarnings`, `-demoHeater …`, `-demoFan …`, `-demoBeam …`, `-demoLeveling` |
| Watch | `task app:sim:watch` (49 mm), `-page N` |
| Hub | `task hub:test` (`test_screen`), then the real one with `screen page NAME` |

Take a screenshot of each state and compare it with the `<screen>::<feature>` page, drawn, before saying it's done. Where they differ, the code changes. Update `docs/DESIGN.md` if a pattern changed.

## 6. Merge it

**When the work is done, before the commit:** built, and every state looks like the `<screen>::<feature>` page. Then the `<screen>` page becomes
what the app now looks like, with nothing left over:

1. Change the screen's own artboards to show the feature, in place: their names stay, so links to them still work. The same element is often on
   several artboards, and a state's artboard may only import another one: search the canvas's files for each old word or element.
2. Move over an artboard for a state the screen's page doesn't have.
3. New colours, icons and other tokens go on the Tokens artboard with the rest, and into `design/tokens.json`.
4. Delete the `<screen>::<feature>` page and what's left on it: options that weren't picked, and sketches. Check first that `docs/DESIGN.md`
   doesn't link to one.
5. Look at the `<screen>` page, drawn, beside the real screen. Name the artboards you changed when you say it's done. If the canvas can't be
   reached, the work isn't done: say so.

**A small change goes the same way,** down to one word. Work that's dropped: delete its page, and leave `<screen>` alone.
