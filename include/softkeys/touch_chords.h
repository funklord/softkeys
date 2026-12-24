#ifndef SK_TOUCH_CHORDS_H
#define SK_TOUCH_CHORDS_H

#include <QEvent>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointF>
#include <QPointer>

class QAbstractButton;
class QMouseEvent;
class QTouchEvent;
class QWidget;
class QWindow;

/*
 * Two thumbs on an on-screen keyboard (project.md sec 6.2): a finger held
 * on Ctrl while another presses C sends Ctrl-C, as on a physical keyboard,
 * and a letter pressed before the last one is let go of is typed.
 *
 * Qt cannot do this with plain buttons. It turns only ONE touch into
 * mouse events, so a second finger landing on another key while the
 * first is down presses nothing at all. This takes a board's touches and
 * gives every finger its own button.
 *
 * A strip that scrolls has them taken ONLY once a chord is under way: a
 * touch beginning on a modifier, or any touch while a modifier is held.
 * Every other touch is left alone there, so the key row's drag-to-scroll
 * -- a QScroller fed by synthesized mouse events -- keeps working. A
 * keyboard, which does not scroll, asks for every finger on a key
 * (take_every_key).
 *
 * A key is sent when its finger lifts, or when the next one goes down,
 * whichever is first: so letters come in the order they were pressed even
 * where the thumbs lift in the other, and Shift is not on the letter
 * before it.
 *
 * A finger on a key is handed to its button as mouse events, so the
 * button does what it already does: draws pressed, repeats when held,
 * sends on release, and sends nothing when the finger slides off. A
 * finger on a modifier is reported instead, and the board turns that
 * into a hold on the router; a modifier button is one whose
 * "sk_hold_modifier" property is set to the modifier it stands for.
 */
class sk_touch_chords : public QObject {
	Q_OBJECT

public:
	explicit sk_touch_chords(QWidget *board);

	/*
	 * A further board sharing these fingers: the split keyboard's halves
	 * (sec 6.2), so Ctrl held on one half carries a key on the other.
	 */
	void watch(QWidget *board);

	/*
	 * Every finger that lands on a key, and not only a chord's: softkeys'
	 * project.md sec 6, "Two thumbs". For a board that does not scroll.
	 */
	void take_every_key() { m_every_key = true; }

	/* Whether a finger is on a key, a modifier not counting. */
	bool pressing() const;

	/*
	 * Lets go of every finger without sending anything: keys are released
	 * off their buttons, modifiers reported as cancelled. For a board
	 * changing session or rebuilding under a finger.
	 */
	void cancel();

	/*
	 * Whether to hear a press that a list of completions would take, and
	 * give it to the key under it: a popup takes every press there is, so
	 * each second letter typed into such a field closed its list instead
	 * of being typed. On while the board is shown.
	 */
	void set_past_completions(bool on);

	/*
	 * Whether a finger beside the board, while another is on a key, is made
	 * the mouse (carry_tap). For a form; an application's own touch widgets,
	 * a terminal say, would hear of that finger twice. Heard while
	 * set_past_completions is on.
	 */
	void set_carries_taps(bool on) { m_carries_taps = on; }

Q_SIGNALS:
	void modifier_held(quint8 modifier);

	/*
	 * `cancelled` is true when the touch did not end with a lift -- the
	 * system took it, or cancel() was called -- so the board releases the
	 * hold without reading it as a tap.
	 */
	void modifier_released(quint8 modifier, bool cancelled);

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	struct finger_t {
		QPointer<QAbstractButton> button;
		quint8 modifier;
		QPointF at;

		/* Down on keys that were just replaced: its key is found at the lift. */
		bool late = false;

		/* Followed at the window, Qt having no widget for it or the wrong one. */
		bool at_window = false;

		/* Its key is not down yet: the one pressed before is being sent. */
		bool waiting = false;
	};

	bool touch(QTouchEvent *event, bool at_window);
	bool touch_past_popup(QTouchEvent *event);
	void carry_tap(QWindow *window, QTouchEvent *event);
	void send_tap(QEvent::Type type, const QPointF &global);
	bool on_board(const QPointF &global) const;
	void press(int id, const QPointF &global, bool at_window);
	void put_down(finger_t &finger);
	void send_press(const finger_t &finger);
	bool let_go_of_keys(int except);
	bool covered(const QPointF &global) const;
	bool is_key(const QAbstractButton *button) const;
	bool past_completions(QMouseEvent *event);
	QAbstractButton *button_down() const;
	QAbstractButton *button_at(const QPointF &global) const;
	quint8 modifier_of(const QAbstractButton *button) const;
	void release(finger_t &finger, const QPointF &global, bool cancelled);

	QList<QPointer<QWidget>> m_boards;
	QHash<int, finger_t> m_fingers;
	bool m_every_key = false;
	bool m_carries_taps = false;

	/* The window and the finger of a tap being carried. */
	QPointer<QWindow> m_tap_window;
	int m_tap_id = 0;

	/* Counts cancel(), so a press can tell that its finger is gone. */
	int m_cancels = 0;
	QPointer<QAbstractButton> m_past_completions;
};

/*
 * Whether a finger or a mouse button is down. Qt moves the focus at the touch, before
 * it has made the mouse press of it, so QGuiApplication::mouseButtons() says
 * that nothing is down just when it is asked. Heard at the windows, where the
 * touch comes before anything is done about it, by each event filter that is
 * there: one that takes the event keeps it from the others.
 *
 * Nor is mouseButtons() asked after a finger has lifted: a finger on a field
 * that lifts while others are on keys leaves the button down for Qt.
 */
void sk_follow_fingers(const QEvent *event);
bool sk_pointer_down();

/*
 * Whether this popup is the list of completions of the field being typed
 * into, which stays open while that goes on, unlike a menu.
 */
bool sk_is_completion_list(const QWidget *popup);

#endif /* SK_TOUCH_CHORDS_H */
