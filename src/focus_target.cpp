#include "softkeys/focus_target.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QKeyEvent>

namespace {

Qt::KeyboardModifiers qt_modifiers(quint8 modifiers) {
	Qt::KeyboardModifiers out;
	if (modifiers & SK_MOD_SHIFT) out |= Qt::ShiftModifier;
	if (modifiers & SK_MOD_CTRL) out |= Qt::ControlModifier;
	if (modifiers & SK_MOD_ALT) out |= Qt::AltModifier;
	return out;
}

/*
 * The text a physical keyboard attaches to a named key. A widget inserts
 * from the text rather than the key -- QTextEdit puts a tab in only when
 * the event carries one -- so a Tab with no text does nothing at all.
 */
QString text_of(int qt_key) {
	switch (qt_key) {
	case Qt::Key_Tab:       return QStringLiteral("\t");
	case Qt::Key_Return:
	case Qt::Key_Enter:     return QStringLiteral("\r");
	case Qt::Key_Backspace: return QStringLiteral("\b");
	case Qt::Key_Escape:    return QStringLiteral("\x1b");
	case Qt::Key_Delete:    return QStringLiteral("\x7f");
	default:                return QString();
	}
}

} /* namespace */

void sk_focus_target::key(int qt_key, quint8 modifiers) {
	const quint8 all = quint8(modifiers | m_modifiers.effective());
	const bool chord = all & (SK_MOD_CTRL | SK_MOD_ALT);

	/*
	 * Spent before the key goes out: a shortcut may open a dialog and not
	 * return until it is closed, and an armed Ctrl would be on the first
	 * key typed there.
	 */
	m_modifiers.spend();

	/*
	 * Shift and Tab is a key of its own, as from a physical keyboard. A
	 * form takes either, but a table's cell looks at the key alone and
	 * went forward, and a text edit put a tab in.
	 */
	if (qt_key == Qt::Key_Tab && (all & SK_MOD_SHIFT)) {
		send(Qt::Key_Backtab, all, QString());
		return;
	}
	send(qt_key, all, chord ? QString() : text_of(qt_key));
}

void sk_focus_target::text(const QString &text) {
	const quint8 all = m_modifiers.effective();

	/*
	 * Ctrl or Alt over a character is a key, not text: Ctrl+Z is undo
	 * because the widget matches the KEY against its bindings, and an event
	 * carrying "z" as text is typed as a z. The key code is the character's
	 * capital, which is what Qt::Key_A to Key_Z are.
	 */
	if (all & (SK_MOD_CTRL | SK_MOD_ALT)) {
		m_modifiers.spend();
		if (text.size() == 1) send(text.at(0).toUpper().unicode(), all, QString());
		return;
	}

	/*
	 * Shift and AltGr already chose the character. Shift still goes with
	 * it, as it does from a physical keyboard; AltGr is not a Qt modifier
	 * a widget reads.
	 */
	const int code = text.size() == 1 ? int(text.at(0).toUpper().unicode()) : int(Qt::Key_unknown);
	m_modifiers.spend();
	send(code, all, text);
}

bool sk_focus_target::repeats(int qt_key) {
	if (qt_key == Qt::Key_Escape) return false;
	if (qt_key != Qt::Key_Return && qt_key != Qt::Key_Enter) return true;

	QObject *focus = QGuiApplication::focusObject();
	if (!focus) return false;
	QInputMethodQueryEvent query(Qt::ImHints);
	QCoreApplication::sendEvent(focus, &query);
	return Qt::InputMethodHints(query.value(Qt::ImHints).toInt()) & Qt::ImhMultiLine;
}

void sk_focus_target::send(int qt_key, quint8 modifiers, const QString &text) {
	QObject *receiver = QGuiApplication::focusObject();
	if (!receiver) return;

	const Qt::KeyboardModifiers held = qt_modifiers(modifiers);

	/*
	 * The application's shortcuts see it first: QApplication offers a key
	 * press a program sends to the shortcut map before the widget gets
	 * it, the widget having had its chance to keep the key for itself.
	 */
	QKeyEvent press(QEvent::KeyPress, qt_key, held, text);
	QCoreApplication::sendEvent(receiver, &press);

	/* The press may have moved focus -- Tab does -- and the release goes
	 * where a physical one would, to whatever has focus now. */
	receiver = QGuiApplication::focusObject();
	if (!receiver) return;
	QKeyEvent release(QEvent::KeyRelease, qt_key, held, text);
	QCoreApplication::sendEvent(receiver, &release);
}
