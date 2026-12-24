#ifndef SK_FORM_KEYBOARD_H
#define SK_FORM_KEYBOARD_H

#include <QPointer>
#include <QWidget>

#include "softkeys/focus_target.h"
#include "softkeys/keyboard_layout.h"

class sk_keyboard;
class sk_keyboard_switch;

/*
 * softkeys for an ordinary window (softkeys' project.md sec 4): the
 * keyboard, what it types into, the button that switches to it from the
 * system's, and when each of them shows. The application adds this one
 * widget at the bottom of its window's layout and does nothing else:
 *
 *     layout->addWidget(new sk_form_keyboard(window));
 *
 * It takes no room until softkeys is the keyboard in use and a text field
 * in its window has the focus. It then shows, the window's layout gives it
 * its room, and the field is scrolled back into view where a scroll area
 * lost it. The hide key leaves the field, so the next tap brings it back.
 *
 * Which keyboard is in use, the system's or softkeys, is one choice for the
 * whole application: a dialog opened over a window follows what was chosen
 * there. A dialog with fields of its own needs an sk_form_keyboard of its
 * own, since a modal one blocks the window under it; one without gets the
 * system's keyboard, whatever the choice.
 *
 * Its letters are those of the system's language until the application
 * chooses a layout with sk_set_keyboard_layout.
 *
 * It works QApplication::autoSipEnabled, which is what keeps the system
 * keyboard down while softkeys is up, so an application using this leaves
 * that property alone.
 */
class sk_form_keyboard : public QWidget {
	Q_OBJECT

public:
	/* `window` is the window whose fields it types into. */
	explicit sk_form_keyboard(QWidget *window);
	~sk_form_keyboard() override;

	/*
	 * Whether softkeys is the keyboard in use, in every window of the
	 * application. False at the start: the system's, with the switch over
	 * it. An application that keeps the choice sets it here and saves it
	 * on in_use_changed.
	 */
	static bool in_use();
	static void set_in_use(bool in_use);

	/*
	 * STYLE_COMPACT, the default, or STYLE_FULL, which a window narrower
	 * than SK_FULL_KEYBOARD_MIN_DP shows as compact. Never split: its
	 * halves go beside the content, and a form has none to spare there.
	 */
	void set_style(sk_catalog::style_t style);

	/*
	 * The keys' height, in dp, as height_chosen gave it when somebody
	 * dragged the bar; 0 for their own, held to three fifths of the
	 * window so a phone on its side still shows the field. Either gives
	 * way, down to small keys, to what the rest of the window needs.
	 */
	void set_key_area_height(int height_dp);

	/*
	 * Put the keyboard away if it is showing, and say whether it was. For
	 * Android's Back, which is the application's to handle: it closes the
	 * keyboard first, and only then the page.
	 */
	bool dismiss();

	/* For its pages, its settings key and its resize bar. */
	sk_keyboard *keyboard() const { return m_keyboard; }
	sk_keyboard_switch *switch_button() const;

Q_SIGNALS:
	/* From every sk_form_keyboard there is, so any one will do. */
	void in_use_changed(bool in_use);
	void height_chosen(int height_dp);

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	/* The field of this window being typed into, or null. */
	QWidget *focused_field() const;

	/* Show or hide, from the focus and the choice now. */
	void refresh();
	void wait_for_release();
	void watch(QPointer<QWidget> &watched, QWidget *widget);
	void fit();
	void hold_window(bool hold);
	void choose_page(QWidget *field);
	void reveal_field();
	static void refresh_system_keyboard();

	QPointer<QWidget> m_window;
	sk_focus_target m_target;
	sk_keyboard *m_keyboard;
	QPointer<sk_keyboard_switch> m_switch;
	sk_catalog::style_t m_style = sk_catalog::STYLE_COMPACT;
	int m_chosen_height = 0;
	bool m_numeric = false;
	bool m_waiting = false;

	/* The window's layout is kept from growing it. */
	bool m_holding = false;

	/* The widget with the focus, which may become a field, and what is over it. */
	QPointer<QWidget> m_focus;
	QPointer<QWidget> m_popup;
};

#endif /* SK_FORM_KEYBOARD_H */
