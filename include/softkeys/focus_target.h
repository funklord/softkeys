#ifndef SK_FOCUS_TARGET_H
#define SK_FOCUS_TARGET_H

#include <QString>

#include "softkeys/modifiers.h"
#include "softkeys/target.h"

/*
 * The target for an ordinary application (softkeys' project.md sec 4):
 * every key goes to whatever has focus, as the key events a physical
 * keyboard would have produced, so a QLineEdit, a QTextEdit or anything
 * else that reads key events works with no code of its own.
 *
 * The keyboard's buttons take no focus, so the widget the user was typing
 * into keeps it while they press them.
 *
 * Past the application's shortcuts on the way, as a physical key goes: the
 * focused widget may keep the key for itself, then a QAction or a QShortcut
 * on it fires, and only then is it typed. So Ctrl+S saves, and Alt with a
 * button's underlined letter presses the button.
 */
class sk_focus_target : public sk_target {
public:
	sk_modifiers &modifiers() override { return m_modifiers; }
	void key(int qt_key, quint8 modifiers) override;
	void text(const QString &text) override;

	/*
	 * Enter only in a field of several lines, where it types one, and
	 * Escape never: anywhere else they open, accept and close things.
	 */
	bool repeats(int qt_key) override;

private:
	void send(int qt_key, quint8 modifiers, const QString &text);

	sk_modifiers m_modifiers;
};

#endif /* SK_FOCUS_TARGET_H */
