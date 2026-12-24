#include "softkeys/touch_chords.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QTouchEvent>
#include <QWidget>
#include <QWindow>

#include "softkeys/key_cap.h"

namespace {

/*
 * How many keys are being sent, one inside the other, on any board: Enter may
 * open a dialog, which has a keyboard of its own and types within that Enter.
 */
int g_sending = 0;

bool g_finger_down = false;

/* Whether the last press was a finger's, and not a mouse of its own. */
bool g_by_touch = false;

/*
 * One mouse event straight to the button, not through the window: each
 * finger has its own button, and the window's single mouse grab would
 * hand the second finger's press to the first one's button.
 */
void send_mouse(QAbstractButton *button, QEvent::Type type, const QPointF &global) {
	const QPointF local = button->mapFromGlobal(global);
	const Qt::MouseButton changed = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
	const Qt::MouseButtons down = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
	QMouseEvent event(type, local, global, changed, down, Qt::NoModifier);
	++g_sending;
	QCoreApplication::sendEvent(button, &event);
	--g_sending;
}

} /* namespace */

sk_touch_chords::sk_touch_chords(QWidget *board)
    : QObject(board) {
	watch(board);
}

void sk_touch_chords::watch(QWidget *board) {
	board->setAttribute(Qt::WA_AcceptTouchEvents);
	board->installEventFilter(this);
	m_boards.append(board);
}

void sk_follow_fingers(const QEvent *event) {
	switch (event->type()) {
	case QEvent::TouchBegin:
		g_finger_down = true;
		g_by_touch = true;
		break;
	case QEvent::MouseButtonPress:
		if (static_cast<const QMouseEvent *>(event)->source() == Qt::MouseEventNotSynthesized) {
			g_by_touch = false;
		}
		break;
	case QEvent::TouchEnd:
	case QEvent::TouchCancel:
	case QEvent::ApplicationStateChange:
		g_finger_down = false;
		break;
	default:
		break;
	}
}

bool sk_pointer_down() {
	return g_finger_down || (!g_by_touch && QGuiApplication::mouseButtons() != Qt::NoButton);
}

bool sk_is_completion_list(const QWidget *popup) {
	const QWidget *focus = QApplication::focusWidget();
	const QWidget *field = popup ? popup->focusProxy() : nullptr;
	if (!focus || !field) return false;

	/* An editable combo box and the line in it stand for each other. */
	return field == focus || field->focusProxy() == focus || focus->focusProxy() == field;
}

void sk_touch_chords::set_past_completions(bool on) {
	qApp->removeEventFilter(this);
	if (on) qApp->installEventFilter(this);
	else m_past_completions = nullptr;
}

/*
 * A press over the board while the list is open goes to its key, which
 * types into the field, and the list follows what is typed. The release
 * goes where the press went even if that closed the list -- and to the key
 * being held where the list opened under a finger already down.
 */
bool sk_touch_chords::past_completions(QMouseEvent *event) {
	const QPointF global = event->globalPosition();
	const QWidget *popup = QApplication::activePopupWidget();
	const bool listed = sk_is_completion_list(popup);

	switch (event->type()) {
	case QEvent::MouseButtonPress:
		m_past_completions = nullptr;
		if (!listed || event->button() != Qt::LeftButton) return false;
		if (popup->geometry().contains(global.toPoint())) return false;
		m_past_completions = button_at(global);
		break;
	case QEvent::MouseButtonRelease:
		if (!m_past_completions && listed) m_past_completions = button_down();
		break;
	case QEvent::MouseButtonDblClick:
	case QEvent::MouseMove:
		break;
	default:
		return false;
	}
	if (!m_past_completions) return false;

	/* Qt says a second quick press twice, as a press and a double click. */
	const QPointer<QAbstractButton> button = m_past_completions;
	if (event->type() == QEvent::MouseButtonRelease) m_past_completions = nullptr;
	if (event->type() != QEvent::MouseButtonDblClick) send_mouse(button, event->type(), global);
	event->accept();
	return true;
}

QAbstractButton *sk_touch_chords::button_down() const {
	for (const QPointer<QWidget> &board : m_boards) {
		if (!board) continue;
		for (QAbstractButton *button : board->findChildren<QAbstractButton *>()) {
			if (button->isDown()) return button;
		}
	}
	return nullptr;
}

bool sk_touch_chords::eventFilter(QObject *watched, QEvent *event) {
	/*
	 * At the window, which is before Qt gives the press to the popup. Not
	 * again at the widgets, where send_mouse's own events arrive.
	 */
	if (watched->isWindowType()) {
		switch (event->type()) {
		case QEvent::MouseButtonPress:
		case QEvent::MouseButtonDblClick:
		case QEvent::MouseMove:
		case QEvent::MouseButtonRelease:
			/* Qt's own, of the finger on the key, would slide the tap off. */
			if (m_tap_window && static_cast<QMouseEvent *>(event)->source()
			                            == Qt::MouseEventSynthesizedByQt) return true;
			return past_completions(static_cast<QMouseEvent *>(event));
		case QEvent::TouchBegin:
		case QEvent::TouchUpdate:
		case QEvent::TouchEnd:
		case QEvent::TouchCancel:
			sk_follow_fingers(event);
			carry_tap(static_cast<QWindow *>(watched), static_cast<QTouchEvent *>(event));
			return touch_past_popup(static_cast<QTouchEvent *>(event));
		default:
			return false;
		}
	}

	bool ours = false;
	for (const QPointer<QWidget> &board : m_boards) {
		if (board == watched) ours = true;
	}
	if (!ours) return false;

	switch (event->type()) {
	case QEvent::TouchBegin:
	case QEvent::TouchUpdate:
	case QEvent::TouchEnd:
	case QEvent::TouchCancel:
		return touch(static_cast<QTouchEvent *>(event), false);
	default:
		return false;
	}
}

/*
 * With a popup open Qt gives touches to no widget at all, only mouse events
 * made from the first finger. So a finger already on a key is followed here,
 * or its key would stay down for ever, and one landing on a key while the
 * popup is a list of completions is taken here, as past_completions takes
 * the mouse. Followed here to its end, since Qt knows of no widget for it.
 *
 * Nor can Qt be trusted with a finger that came while a key was being sent:
 * see press().
 */
bool sk_touch_chords::touch_past_popup(QTouchEvent *event) {
	/* It names no finger, and with a popup open no widget would hear it. */
	if (event->type() == QEvent::TouchCancel) {
		if (!m_fingers.isEmpty()) cancel();
		return false;
	}

	const QWidget *popup = QApplication::activePopupWidget();
	const bool listed = m_every_key && sk_is_completion_list(popup);

	bool ours = false;
	for (const QEventPoint &point : event->points()) {
		const auto found = m_fingers.constFind(point.id());
		if (found != m_fingers.cend()) {
			ours = ours || popup || found->at_window || found->waiting;
		} else if (listed && point.state() == QEventPoint::State::Pressed) {
			ours = ours || (!popup->geometry().contains(point.globalPosition().toPoint())
			                && is_key(button_at(point.globalPosition())));
		}
	}
	return ours && touch(event, true);
}

/*
 * Qt makes a mouse of the first finger only, so with a thumb still on a key
 * a tap by the other on the form's own button or field was lost: the last
 * letter, then Send. That finger is made the mouse here, for the window to
 * give to what is under it, and the letter is sent before it.
 */
void sk_touch_chords::carry_tap(QWindow *window, QTouchEvent *event) {
	if (event->type() == QEvent::TouchCancel) {
		if (m_tap_window) send_tap(QEvent::MouseButtonRelease, QPointF(-1000, -1000));
		m_tap_window = nullptr;
		return;
	}
	for (const QEventPoint &point : event->points()) {
		const QPointF global = point.globalPosition();
		if (point.state() == QEventPoint::State::Pressed) {
			if (!m_carries_taps || m_tap_window || !pressing() || m_fingers.contains(point.id())) continue;
			if (QApplication::activePopupWidget() || on_board(global)) continue;
			m_tap_window = window;
			m_tap_id = point.id();
			let_go_of_keys(point.id());
			send_tap(QEvent::MouseButtonPress, global);
		} else if (m_tap_window && point.id() == m_tap_id) {
			if (point.state() == QEventPoint::State::Updated) {
				send_tap(QEvent::MouseMove, global);
			} else if (point.state() == QEventPoint::State::Released) {
				send_tap(QEvent::MouseButtonRelease, global);
				m_tap_window = nullptr;
			}
		}
	}
}

void sk_touch_chords::send_tap(QEvent::Type type, const QPointF &global) {
	if (!m_tap_window) return;
	const QPointF local = m_tap_window->mapFromGlobal(global);
	const Qt::MouseButton changed = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
	const Qt::MouseButtons down = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
	QMouseEvent mouse(type, local, local, global, changed, down, Qt::NoModifier,
	                  Qt::MouseEventSynthesizedByApplication);
	QCoreApplication::sendEvent(m_tap_window, &mouse);
}

bool sk_touch_chords::on_board(const QPointF &global) const {
	for (const QPointer<QWidget> &board : m_boards) {
		if (board && board->isVisible()
		            && board->rect().contains(board->mapFromGlobal(global).toPoint())) return true;
	}
	return false;
}

bool sk_touch_chords::touch(QTouchEvent *event, bool at_window) {
	if (event->type() == QEvent::TouchCancel) {
		cancel();
		event->accept();
		return true;
	}

	/*
	 * Ours only from a finger that is (see the header). Ignoring the rest
	 * is what hands them back to Qt, which then makes the mouse events the
	 * resize bar and the key row's scroller have always had.
	 */
	bool ours = !m_fingers.isEmpty();
	for (const QEventPoint &point : event->points()) {
		if (point.state() != QEventPoint::State::Pressed) continue;
		const QAbstractButton *button = button_at(point.globalPosition());
		if (modifier_of(button) != 0 || (m_every_key && is_key(button))) ours = true;
	}
	if (!ours) {
		event->ignore();
		return false;
	}

	for (const QEventPoint &point : event->points()) {
		const QPointF global = point.globalPosition();

		switch (point.state()) {
		case QEventPoint::State::Pressed:
			press(point.id(), global, at_window);
			break;
		case QEventPoint::State::Updated: {
			auto found = m_fingers.find(point.id());
			if (found == m_fingers.end()) break;
			found->at = global;
			if (found->button && found->modifier == 0) {
				send_mouse(found->button, QEvent::MouseMove, global);
			}
			break;
		}
		case QEventPoint::State::Released: {
			auto found = m_fingers.find(point.id());
			if (found == m_fingers.end()) break;
			finger_t finger = *found;
			m_fingers.erase(found);
			if (finger.waiting) {
				put_down(finger);
				send_press(finger);
			}
			if (finger.late) {
				finger.button = button_at(global);
				if (!is_key(finger.button)) break;
				send_mouse(finger.button, QEvent::MouseButtonPress, global);
			}
			release(finger, global, false);
			break;
		}
		default:
			break;
		}
	}

	event->accept();
	return true;
}

/*
 * The key pressed before is sent first, and what that does may run an event
 * loop: a list of completions opens a window, for which Android's Qt waits
 * with the touches still coming in. So this finger is known of before that, or
 * its lift found nobody, and its key stayed down and repeated for ever.
 *
 * A key sent by its lift has Qt still busy with that finger, and the next of
 * its number, in a dialog the key opened, is taken for the same one: its lift
 * goes to the widget the first was on. So that one is followed at the window.
 */
void sk_touch_chords::press(int id, const QPointF &global, bool at_window) {
	finger_t finger = { nullptr, 0, global, false, at_window || g_sending > 0, true };
	m_fingers.insert(id, finger);
	const int cancels = m_cancels;
	const bool replaced = m_every_key && let_go_of_keys(id);
	const auto found = m_fingers.find(id);

	/* Lifted in there, or sent for the finger that came after it, or cancelled. */
	if (cancels != m_cancels || found == m_fingers.end() || !found->waiting) return;

	put_down(*found);
	found->late = replaced && !found->button && !covered(global);
	if (!found->button) return;

	/* A copy, since the hash may change under what this sets off. */
	finger = *found;
	send_press(finger);
}

/* What is on top is what was pressed, and a popup hangs over the keys. */
bool sk_touch_chords::covered(const QPointF &global) const {
	const QWidget *popup = QApplication::activePopupWidget();
	return popup && popup->geometry().contains(global.toPoint());
}

void sk_touch_chords::put_down(finger_t &finger) {
	finger.waiting = false;
	finger.button = covered(finger.at) ? nullptr : button_at(finger.at);
	finger.modifier = modifier_of(finger.button);
}

void sk_touch_chords::send_press(const finger_t &finger) {
	if (!finger.button) return;
	if (finger.modifier != 0) {
		finger.button->setDown(true);
		emit modifier_held(finger.modifier);
	} else {
		send_mouse(finger.button, QEvent::MouseButtonPress, finger.at);
	}
}

/*
 * The keys down until now are sent, the next having been pressed. True when
 * one of them replaced the keys, as the page button does: the new ones have
 * no places yet.
 */
bool sk_touch_chords::let_go_of_keys(int except) {
	bool replaced = false;
	for (const int id : m_fingers.keys()) {
		auto found = m_fingers.find(id);
		if (id == except || found == m_fingers.end()) continue;

		/* Pressed before `except`, so sent before it; a modifier is held for it. */
		if (found->waiting) {
			put_down(*found);
			const finger_t pressed = *found;
			send_press(pressed);
			found = m_fingers.find(id);
			if (found == m_fingers.end()) continue;
		}
		if (!found->button || found->modifier != 0) continue;
		finger_t finger = *found;
		found->button = nullptr;
		replaced = replaced || !qobject_cast<sk_key_cap *>(finger.button);
		release(finger, finger.at, false);
	}
	return replaced;
}

bool sk_touch_chords::pressing() const {
	for (const finger_t &finger : m_fingers) {
		if (finger.waiting || (finger.button && finger.modifier == 0)) return true;
	}
	return false;
}

/* A key or the page and script buttons, and not an application's own. */
bool sk_touch_chords::is_key(const QAbstractButton *button) const {
	return qobject_cast<const sk_key_cap *>(button) || qobject_cast<const sk_side_button *>(button);
}

void sk_touch_chords::cancel() {
	++m_cancels;

	/* Taken first: a release can rebuild the board and call back in. */
	const QHash<int, finger_t> fingers = m_fingers;
	m_fingers.clear();

	for (finger_t finger : fingers) {
		release(finger, finger.at, true);
	}
}

void sk_touch_chords::release(finger_t &finger, const QPointF &global, bool cancelled) {
	if (finger.modifier != 0) {
		if (finger.button) finger.button->setDown(false);
		emit modifier_released(finger.modifier, cancelled);
		return;
	}
	if (!finger.button) return;

	/*
	 * Cancelled, it is released well OUTSIDE its button, past the slop a
	 * key allows (sk_key_cap::hitButton): so a button is let go of without
	 * being clicked.
	 */
	const QPointF at = cancelled ? finger.button->mapToGlobal(QPointF(-1000, -1000)) : global;
	send_mouse(finger.button, QEvent::MouseButtonRelease, at);
}

/*
 * Asked of every board rather than the one the event came to, since a
 * board may be placed anywhere -- the split halves are not even in the
 * same parent once the window has put them beside the terminal.
 */
QAbstractButton *sk_touch_chords::button_at(const QPointF &global) const {
	for (const QPointer<QWidget> &board : m_boards) {
		if (!board || !board->isVisible()) continue;
		const QPoint local = board->mapFromGlobal(global).toPoint();
		if (!board->rect().contains(local)) continue;

		QWidget *widget = board->childAt(local);
		while (widget && widget != board) {
			if (QAbstractButton *button = qobject_cast<QAbstractButton *>(widget)) {
				return button;
			}
			widget = widget->parentWidget();
		}
	}
	return nullptr;
}

quint8 sk_touch_chords::modifier_of(const QAbstractButton *button) const {
	if (!button) return 0;
	return quint8(button->property("sk_hold_modifier").toUInt());
}
