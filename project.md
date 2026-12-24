# project.md

**softkeys** -- an on-screen keyboard for Qt Widgets applications on
touch screens, as a library the application embeds. Extracted from
BeerSSH's built-in keyboard on 2026-10-08, on the copyright holder's
instruction, so that the holder's other Qt applications get the same
keyboard rather than Android's.

This document is the source of truth and wins over the code. Where the
implementation learns something this does not say, this gains it.

## 1. What it is, and what it is not

**For the holder's own applications only** -- settled 2026-10-08 in as
many words. Inside an application it replaces the system keyboard; it is
not a system-wide Android input method. A phone-wide keyboard would be an
Android `InputMethodService` drawing native views, which Qt Widgets cannot
realistically run inside, so it would share these layouts and this design
but not this code. Not planned.

**Why the system keyboard is not enough** (the holder's reasons): arrow
keys, undo, cut and paste "suck on the android keyboard". A terminal adds
Ctrl, Esc, Tab and the function keys, which is where this keyboard came
from.

## 2. Consumers

| Consumer | How | Status |
|---|---|---|
| beerssh | vendored submodule; its terminal is a target | where it came from; moves over first |
| fuzznet | vendored submodule; its `gui/` views have text entry | the first NEW consumer, the holder's choice |
| fuzzypickles | through fuzznet's views | follows fuzznet |

fuzznet's views with text entry, counted 2026-10-08: `config_view`,
`entries_view`, `log_view`, `notebook_view`, `retention_view` (QLineEdit,
QTextEdit or QPlainTextEdit). fuzznet builds them with a hand-written
Makefile rather than qmake, so softkeys must be consumable from both: a
`softkeys.pri` for qmake and a source list a Makefile can read.

## 3. What comes with it from BeerSSH

All of it already built, tested and sabotage-proved there (BeerSSH's
project.md sec 6.2 has the history and the measurements):

- **Pages and styles.** Compact (thumb-sized, with a digit row on every
  page), full (a real keyboard's proportions), and split (the compact
  keyboard cut in two, beside the content, automatic on a short wide
  screen). Language layouts from XKB-style slot tables, a fourth page where
  a layout needs one, AltGr.
- **Modifiers, three ways at once.** A tap arms for one key, a second locks,
  a third releases (the Treo's cycle); a finger held on a modifier while
  another presses keys chords as on a physical keyboard. The states are
  drawn by the key itself -- ring and short bar for armed, filled with a
  long bar for locked.
- **Two-finger touch** (`touch_chords`), across the split halves too.
- **Resize bars** on the edge facing the content, sizes kept per keyboard.
- **The key row** -- a strip of extra keys over the system keyboard, for
  when the system keyboard is the one in use.

## 4. Design for being generic

Three things tied the keyboard to BeerSSH, and each becomes an interface:

- **What it types into: `sk_target`.** Named keys go out as `Qt::Key`
  values and text as text. softkeys ships a default target that sends
  ordinary Qt key events to whatever has focus, so any text field works --
  arrows, Home/End, and Ctrl+Z/X/C/V for undo and the clipboard. BeerSSH
  supplies its own target, adapting to its terminal input router.
- **The modifier state: `sk_modifiers`.** The once/locked/held machine moves
  here. BeerSSH's router holds one and delegates, because its physical
  keyboard and its on-screen one must share a single state (a Ctrl armed on
  screen applies to the next physical key, and Caps-as-Ctrl arms it).
- **Key codes.** The catalogue names keys in `Qt::Key` rather than in
  BeerSSH's emulator codes. Modifier bits keep the values BeerSSH already
  uses -- Shift 0x01, Alt 0x02, Ctrl 0x04, AltGr 0x08 -- so its adapter can
  assert the two agree at compile time.

**Pages per application.** A terminal wants its F-keys and Esc; a text
editor wants an editing page -- arrows, word jumps, Home/End, undo/redo,
cut/copy/paste, select all. The application chooses.

**The switch to and from the system keyboard.** An application cannot draw
on the system keyboard, which is a window of its own above the
application's. What it can do is put a small button in its own window at
the top-left of the space the system keyboard leaves -- Qt reports where
that keyboard is -- which hides the system keyboard and shows this one; a
key on this one switches back.

## 5. Plan

1. **Skeleton** -- this tree, its gate and its build. [2026-10-08]
2. **Move the code** from BeerSSH's `keyboard/`, with the three interfaces
   above, and its tests. BeerSSH vendors this tree and switches over; its
   whole suite and its keyboard sabotage specs are the proof that nothing
   changed in the move. **Where it stands, 2026-10-08:** the interfaces and
   the `sk_` names were made inside BeerSSH first (its commits `a67bc6a`,
   `19e6d86`) and proved by its suite; the code is here from `19e6d86`, with
   this tree's own tests. BeerSSH builds from this tree as its `softkeys`
   submodule since 2026-10-08 (its commit `0f8357b`), with its suite
   unchanged at 756 and its 73 keyboard sabotage specs all caught here.
3. **The generic target and the editing page.** [2026-10-08]
   `sk_focus_target` sends every key to the focused widget as the key event
   a physical keyboard would; `sk_set_compact_pages` lets an application
   choose its pages, and `editing` is the new one -- Undo, Redo, Cut, Copy,
   Paste, All, Del; Home, word back, the arrows, word forward, End, PgUp,
   PgDn; Shift for selecting. Its keys are the widgets' own bindings (Ctrl+Z,
   Ctrl+Shift+Z, Ctrl+Left...), so the widget decides what each does. The
   default pages stay letters, numbers, terminal, so BeerSSH is unchanged.
4. **The switch button.** [2026-10-09] `sk_keyboard_switch` is a button
   over the application's window, at the bottom-left -- the top-left of the
   room the system keyboard leaves -- shown only while the application
   offers it, the system keyboard is up and a text field in the window has
   the focus; it moves to the bottom-right rather than cover a field there.
   Pressing it only says so (`switch_requested`): the application hides the
   system keyboard and shows its own, since only it knows where that goes.
   The way back is `sk_keyboard::set_system_key_shown`, a key in the
   settings key's place emitting `system_keyboard_requested`. And
   `sk_keyboard::set_pages` gives one keyboard pages of its own, because an
   application with a terminal's keyboard and a form's wants both, and the
   catalog's list is one per application. BeerSSH is the first to use it,
   in its forms, by the holder's choice.
5. **One widget for an ordinary window.** [2026-12-20] `sk_form_keyboard`,
   added to a window's layout, is the keyboard, its target, the switch and
   when each shows. BeerSSH had written that twice, in its main window and
   in its password prompt, and every next consumer would have met the same
   traps; they are handled here once:
   - the system keyboard is kept down by `QApplication::autoSipEnabled`, off
     only while a window with a form keyboard is the active one;
   - **showing and hiding wait for the finger to lift.** The focus moves at
     the press, so a button that takes it would slide down by the keyboard's
     height and never be clicked. A finger is asked about as well as the mouse
     (2026-12-24): Qt moves the focus at the touch and makes the mouse press
     after it, which went to what had slid under the finger, so a tap on one
     field ended in the next (on the emulator; every test had used a mouse).
     BeerSSH's prompt avoided it by giving its buttons no focus, which every
     application would have had to know;
   - a window that fills the screen is kept from growing while the keyboard is up
     (`hold_window`): a reply bar shown then made fuzznet's conversation page
     taller than the phone, with the last keys off the edge (rehearsal,
     2026-12-24). The keys give way instead. Any other window still grows, as a
     small dialog on a desktop has to;
   - an open combo box list or context menu is not a field left;
   - the field, and the line being typed on, are scrolled back into view;
   - the keyboard goes before the target it types into.
   - the letters are those of the system's language (`sk_follow_languages`),
     so a Swedish phone has its three without AltGr, until the application
     chooses a layout; the empty id gives that choice up, for a setting's
     "Default". A Greek or Russian one opens in its own script, where a layout
     chosen for a terminal opens in Latin. A terminal's keyboard, which nobody asks to follow, stays
     US International.
   - the layout, the script and the pages are one per application too, so a
     form keyboard draws its keys again when it is next typed on if another
     window or a setting changed them (`sk_keyboard::follow_catalog`).
   - the keys give way, down to the smallest a drag may make them, to what the
     rest of the window needs. A form with no scroll area pushed the last row
     off a phone's screen (2026-12-23); one needing more than that still does.
   The choice of keyboard is one per application, so a dialog follows its
   window. **Rejected: one object serving every window by itself**, dialogs
   included, since it would have to alter layouts it does not own; a dialog
   with fields adds its own line, and one without gets the system keyboard.
   Compact by default, since the full keyboard has no editing page. BeerSSH
   keeps its own, whose rule for what is a form is particular to it.
   Seen on the API 36 emulator, 2026-12-20, in a program of one scroll area
   and Qt's own manifest: both ways of switching, the hide key, a low field
   scrolled into view, a button clicked as the keyboard left, a spin box, a
   turn on its side, and a `QInputDialog` with the system keyboard. Not yet
   on a phone in the hand.
6. **fuzznet adopts it**, arranged with whichever session is working there
   (its inbox, `.git/cc-inbox/`), since that tree is in active use.

## 6. Findings

**A class constant with no definition linked only when optimised.**
`static const int SMALLEST_KEY_DP` and `THICKNESS_DP` were declared in their
classes and never defined outside them; `qBound` takes its arguments by
reference, which needs the definition. Under qmake's `-Os` the value was
folded in and the symbol never asked for, so BeerSSH never saw it; fmake's
less optimised test build failed to link (`undefined reference to
sk_keyboard::SMALLEST_KEY_DP`). Both are `static constexpr` now, which is
its own definition since C++17. Found by trying `fmake` before writing its
README line, which is what that rule is for.

**Comments cite BeerSSH's project.md.** The code came from there, and a bare
`sec 6.2` in a comment is BeerSSH's section, not one of this document's.
They are left as they are rather than rewritten from memory; a comment that
grows a softkeys-specific claim cites this document by name.

**A widget refuses Ctrl text by itself, so a test of Ctrl cannot see a
target that sends it.** The focus target turns Ctrl or Alt over a letter into
a key with no text. Deleting that branch left the Ctrl+A test green: Qt's
`QInputControl` refuses text under Ctrl, and the key alone matched Select All.
Alt has no such guard, so the test asserts Alt+f types nothing; that is the
case the branch exists for, and the sabotage now fails there.

**The style gate is the shared one, and so is its suite.** softkeys was added
to the holder's private list on 2026-10-08 (claude-guidelines `fc87500`), which
puts it in `sync.py`'s spread: `tool/style_gate.py` and now
`tool/test_style_gate.py` are copies of `~/.claude/tool/`, and `make style`
runs the suite before the gate, since a gate's pass means something only once
the gate is known to work.

**The side column is one key wide, not 48dp (the holder, 2026-10-23).**
Settings, the page button and hide were each held to `SK_TOUCH_TARGET_DP`
across, so on a 320dp phone the column took 15% of the row while a letter
got about 21dp: the widest thing on the keyboard, paid for by every letter
key. `fit_side_column()` now sets it to the width the page's most common key
spans, out of the page's columns plus the column's own share, on every
resize and page change; the split style, where it sits in the right half's
header, is left alone. The floor stays where `SK_KEY_MIN_WIDTH_DP` already
put it for the keys, in height. The buttons are `Ignored` across: left to
their size hints they kept the icon's 34px inside a 58px column at a
tablet's width, which the first version of the test caught.
`the_side_column_is_one_key_wide` checks a phone and a tablet width, and
without the fit fails at 320 (a 12px column beside a 27px letter).

**A label is sized to its key, not to the desktop's text (the holder,
through BeerSSH, 2026-12-12: "the keyboard font is too small it should
optimize for visibility").** On BeerSSH's emulator a 120px key drew a
lower-case letter 25px tall, in the widget's font, which `fitted_font` only
ever shrank. `sk_key_cap::label_font` now grows a single glyph until a
capital stands `SK_LABEL_HEIGHT_SHARE` (0.42) of the key's height, a word
to 0.6 of that with a margin either side, each then shrunk to fit the
width; the AltGr hint grows to 0.45 of the label. Words grow less because,
grown to the full share, Shift and Esc out-shouted the letters and Alt
stood taller than Ctrl only for being shorter -- seen in the render, not in
an assertion. A key too small to grow draws exactly as before, through the
style, so `needs_own_paint` keeps its meaning and BeerSSH's test of it
holds. No consumer knob: BeerSSH sets no font and takes what this does.
`a_label_grows_with_its_key_and_fits_it` fails with the growth taken out.

**The page button's label is sized like a word on a key, and stacked where
it does not fit across (2026-12-17).** The page button and the script toggle
were plain `QToolButton`s and kept the desktop's text size when the keys'
labels grew. They are `sk_side_button` now: the label's height comes from a
key of the page shown, since the page button is several keys tall and its own
height made the label the largest on the keyboard. That alone did nothing at
412dp, where the column is 33dp wide and the width held "123" at 10px beside
Ctrl's 18, and giving up the side margin still left it at 10. So where the
word does not fit, its characters go one under another, which the tall button
has room for. Rejected: turning the word on its side, which is slower to read
than upright characters. The script toggle was one key tall, with
no room to stack, and its "abc" stayed at 10px; where a layout has one it now
shares the page button's stretch, half each, which holds three characters
down to 48dp keys. Not an `sk_key_cap`, because `findChildren<sk_key_cap *>` means the
keys alone, in BeerSSH's tests as in these.
`the_page_button_is_lettered_like_a_key` measures both buttons' drawn ink
from 360 to 960 wide, in Swedish and Russian, and fails without the key's
height, without the stacking, and with the toggle one key tall.

**Application shortcuts are reached, and this document said they were not
(2026-12-20).** It had reasoned that an event sent to the focus object goes
past the shortcut map, and filed the map as needing Qt's private headers.
`QApplication::notify` offers a key press a program sends to the map before
the widget gets it, so `Ctrl+S`, a button's `Alt+O` and a two-chord sequence
have fired since the target was written. Found by writing the test and a
call into the map, and seeing each shortcut fire twice.
`the_applications_shortcuts_fire_and_the_fields_do_not` holds it. One real
fault came with it: the armed modifiers were spent after the key was sent, so
a shortcut that opened a dialog ran with Ctrl still armed.

**The switch was behind the system keyboard wherever an application has Qt's
own manifest (2026-12-20).** It was placed in the room the window's margins
leave, which is right under `adjustResize`, BeerSSH's choice. Without that
line the window keeps its height and margins and Android pans it, and nobody
could have found softkeys. It now stays above the top of
`QInputMethod::keyboardRectangle()` too, which on Android is in device pixels
and already counts the pan. Panned, the field being typed in sits just above
the keyboard and is as wide as the window, so both corners covered it; the
switch goes above such a field.

**A held key met what it had opened, in three ways (2026-12-20).** Keys
repeat under a finger, and a repeat is a press nobody made:
- Enter held on a line whose Return opens a dialog went on to press OK in
  it. On Android it ended the program: the dialog's surface was made while
  the finger was down and Android's input connection held Qt's deadlock
  protector, which is `qFatal` in Qt 6.12 (`eglSurface()`), at each of four
  tries on the emulator, where a tap never did it. So the target is asked
  which keys repeat, `sk_target::repeats`: `sk_focus_target` says Enter only
  in a field of several lines, and Escape never. A terminal's target, which
  does not override it, repeats them all as before.
- Any other key that opens one was never let go: the window under a modal
  dialog hears no release. `sk_key_cap` lets go of itself then.
- Ctrl armed for one key and S held was Ctrl+S and a row of s, the first
  repeat having spent the Ctrl. A key under an armed modifier goes once.

**A list of completions took every press on the keyboard (2026-12-20).** It
is a popup, and Qt gives a popup every press there is, so letters typed
while it was open closed it and were lost: "qwer" came out "qer". fuzznet's
fields for a name use such a list (qtkit's `qtkit_choice_edit`). While the
keyboard is shown, `sk_touch_chords` takes a press over a key before the
popup does, and leaves the list its own. Other popups close, as they should.

**Two thumbs lost letters (2026-12-23).** Qt makes mouse events from one
finger only, so a letter pressed before the last was let go of was never
typed: "qwe" at speed came out "qe". The chords' handler knew, and took
touches only from a modifier on, to leave the key row its scrolling; the
keyboard does not scroll, so it asks for every finger on a key now
(`sk_touch_chords::take_every_key`). A key is sent when its finger lifts or
when the next goes down, so letters come in the order they were pressed
whichever thumb lifts first, and a Shift pressed after a letter is not on it.
Six things follow from the touches no longer being Qt's:
- with a popup open Qt gives touches to no widget, so a finger on a key is
  then followed at the window, or its key would have stayed down for ever;
- a finger is known of before the key pressed last is sent, since that may run
  an event loop: on Android a list of completions opens a window, for which Qt
  waits with the touches still coming in. The next finger's lift came before
  its press was recorded and found nobody, and its key repeated for ever
  ("aplllll", on the API 36 emulator, 2026-12-24; offscreen nothing waits, and
  the tests of a day before passed);
- a finger that comes while a key is being sent is followed at the window too.
  Enter in a form opens a dialog and types on inside that Enter, whose touch Qt
  has not finished with, so the next finger of its number was let go of on the
  keyboard behind, and the dialog's first letter repeated for ever (the same
  emulator and day);
- in a form a finger that lands beside the keyboard with another on a key is
  made the mouse (`carry_tap`), after the letter is sent: Qt makes one of the
  first finger only, so the last letter and then Send, with the first thumb
  not yet up, did nothing. Not in a terminal, which takes touches of its own;
- `QGuiApplication::mouseButtons()` is empty with a finger on a key, so
  `sk_form_keyboard` asks `sk_keyboard::key_under_finger()` as well;
- a keyboard hidden or given another target under a finger lets go of it,
  where the letter used to go to the new target.

**A key is still pressed 8dp past its edge (2026-12-23)**, Android's own
slop for a button. A thumb rolls as it lifts, and a letter that ended a pixel
outside a 33dp key was not typed. Further off is still a change of mind.

**A cell being edited went behind the keyboard (2026-12-23).** The field was
scrolled back into view in a `QScrollArea` alone, and a table or a list is
not one.

**Accents (2026-12-23).** A Spanish, Portuguese or Greek form could not type
its own language: the tables hold each dead key as the character it stands
for alone, so the acute and then a gave `'a`, and there was no a-acute on
any page. BeerSSH had left composing for later as fidelity (its sec 6.2),
which is right for a shell and wrong for a form. So it is the keyboard's
choice, `sk_keyboard::set_prose`: a form's composes, and a terminal's
types a quote or a tilde at once, as the holder decided for it.
- An accent waits, and the keys show what each would type. With the space bar
  or twice it is typed alone; before a letter that has no such form both are,
  as Windows does; Backspace takes it back.
- Which keys are dead is read from xkeyboard-config through libxkbcommon
  (`SK_DEAD_KEYS`). The letters are Unicode's own composition, so there is no
  table of them to be wrong.
- **An accent has to be on the letters page.** Most layouts have theirs there
  or on AltGr there. Portuguese, Czech and Slovak do not, and an accent key
  changes places with a symbol; the Nordic four get the acute and the grave on
  AltGr with P, Finnish a caron on L. Rejected: a page for them, five taps to
  an e-acute; and AltGr alone, which has one place on an a and Portuguese
  needs four.
- Shift locked gives the capital of a letter whose Shift is another character,
  as Caps Lock does, since an Italian E-grave has no other way.
`a_form_types_every_letter_of_its_language` holds eighteen languages to their
alphabets, on both keyboards. Not reachable: the Swiss capital C-cedilla on
the full keyboard.

**A form's letters page has a comma and a full stop (2026-12-24)**, where
the default page has Alt and Esc, with ! and ? on their Shift as on the iPad's
keys. They were on the editing page: four taps for each, the way back
included, which nobody would write a note with. The editing and numbers pages
keep Alt and Esc, and the space bar does not move between pages. It goes with
the accents, `sk_keyboard::set_prose` (`set_dead_keys` for the one day before,
when no application had it yet); a terminal's page is as it was.

**Ctrl is about the key, not its letter (2026-12-23).** With Ctrl on, a Greek
or Cyrillic key is the Latin one in its place, so undo is where it is on a
Russian board. In terminals too, where Ctrl and a Cyrillic letter meant
nothing.

**What a form keyboard did not hear of (2026-12-23).** It asked whether to
show when the focus moved, and three things change the answer without that: a
button's menu closing, which left it standing over no field; a field made
editable while it has the focus; and a field's hints, which have no event and
are read at the next tap. And turning to a page that is gone, the fourth of a
layout just left, drew a keyboard with no keys.

## 7. Open

- **Licence:** none chosen; the holder's to decide.
- **The editor for the keyboard's keys** that the key row already has:
  deferred by the holder until the default keyboard is right (BeerSSH sec
  6.2, 2026-10-08).
