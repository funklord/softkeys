# softkeys

A phone or tablet has no keyboard, so it draws one on the screen -- and
the one it draws is made for writing messages. Arrow keys, Escape, Tab,
Ctrl and the function keys are missing or a long press away, and moving
the cursor, selecting, cutting, pasting and undoing are left to fiddly
gestures on the text itself. For a terminal, a form full of fields or an
editor, that is most of what the keys are for.

softkeys is an on-screen keyboard that a Qt Widgets application builds
into its own window, in place of the system's. It has the keys a real
keyboard has, and the application chooses which pages it shows: a
terminal gets Esc, Ctrl and F1 to F12, a form gets an editing page of
undo, redo, cut, copy, paste, select all, word jumps and Home and End.
It types into any text field through ordinary Qt key events, so each
widget does what it would do with a physical key.

![The compact keyboard under a text field at a phone's width: a digit
row, letters with their AltGr characters in each key's corner, and Ctrl,
Alt, Esc, AltGr and Tab beside the space bar](doc/screenshot/phone.png)

![The full keyboard at a tablet's width: Esc and F1 to F12 along the top,
then a desktop keyboard's main block in its own
proportions](doc/screenshot/tablet.png)

It is compared here with what an application on a touch screen
otherwise has:

- **The system keyboard** (Gboard and its kind) is a separate program
  in a window of its own, and the application cannot add a key to it.
  softkeys is part of the application, so its keys are the ones the
  application needs; a button over the window switches between the two,
  and a key on softkeys switches back.
- **A strip of extra keys above the system keyboard**, as terminal apps
  add, gives a handful of keys and leaves modifiers awkward. softkeys has
  that strip as well, for those who keep the system keyboard, and a whole
  keyboard for those who do not.
- **Qt Virtual Keyboard** is built on Qt Quick and draws in QML; softkeys
  is plain Qt Widgets, compiled into the application from a `.pri` or a
  Makefile fragment, with no QML runtime.
- **Modifiers work three ways at once**: a tap arms one for the next
  key, a second tap locks it, a third releases it, and a finger held on
  it chords with the keys another finger presses, as on a physical
  keyboard. The key draws its own state.
- **Three shapes**: compact, sized for thumbs with digits on every page;
  full, with a real keyboard's proportions; and split, the compact one
  cut in two beside the content, chosen by itself on a short wide screen.
  Each can be resized by dragging its edge, and keeps its size.
- **About thirty language layouts**, Latin, Greek and Cyrillic among them,
  taken from the X keyboard tables, with AltGr for a layout's third and
  fourth characters rather than long presses. In a form the accent keys
  work as on the layout's own board, and the keys show the letters they
  would give; in a terminal a quote is typed at once. A form's letters
  have a comma and a full stop beside the space bar.

It came out of BeerSSH, an SSH client, where it was written for a
terminal on a phone. It is a library an application embeds, not an
input method installed for the whole system.

`project.md` holds the design and the plan.

## Building

    make            # the static library, in build/
    fmake           # the same, with no build file to read

    make test       # build and run the tests
    fmake test

    make style      # the style gate
    make screenshots  # the pictures above, from the current build

An application built with qmake compiles softkeys in with
`include(softkeys/softkeys.pri)`; one with a hand-written Makefile sets
`SOFTKEYS_DIR` and includes `softkeys.mk`, which lists the sources, the
headers moc must see, and the include directory (`make check-mk` builds
the tests from it alone).

An ordinary window needs one widget at the bottom of its layout:

    layout->addWidget(new sk_form_keyboard(window));

It shows while a text field in the window has the focus and takes no room
otherwise, opens on the digits for a spin box, scrolls the field back
into view, and puts a button over the system keyboard that switches to
it. The choice between the two holds for the whole application:
`sk_form_keyboard::set_in_use(true)` starts with softkeys. Its letters
are those of the system's language until `sk_set_keyboard_layout` says
otherwise. On Android, call its `dismiss()` first when Back is pressed. A
dialog with text fields gets one of its own.

An application with a place of its own for the keyboard, or a target that
is not a text field, uses the parts: `sk_keyboard` is the keyboard,
`sk_focus_target` types into whatever widget has the focus, and an
`sk_target` of the application's own receives the keys instead.

## Copyright

Copyright (C) 2026 Nabeel Sowan <nabeel@vibes.se>
