#include "softkeys/keyboard_switch.h"

#include <QApplication>
#include <QEvent>
#include <QGuiApplication>
#include <QInputMethod>
#include <QTimer>

#include "softkeys/metrics.h"
#include "softkeys/painted_icon.h"

namespace {

/*
 * The top of the system keyboard in the screen's dp, or -1 where Qt does
 * not say. Android's is in device pixels, unlike the rest of Qt, and
 * counts the window's pan: it is where the keyboard is in the window as
 * Qt knows it (QtActivityDelegate.java and QAndroidInputContext, 6.12).
 */
int system_keyboard_top(const QWidget *window) {
	const QRectF panel = QGuiApplication::inputMethod()->keyboardRectangle();
	if (panel.isEmpty()) return -1;
#ifdef Q_OS_ANDROID
	return int(panel.top() / window->devicePixelRatioF());
#else
	return window->mapToGlobal(QPoint(0, int(panel.top()))).y();
#endif
}

} /* namespace */

sk_keyboard_switch::sk_keyboard_switch(QWidget *window)
    : QToolButton(window),
      m_window(window) {
	setObjectName(QStringLiteral("keyboard-switch"));
	setAccessibleName(tr("Switch keyboard"));
	setToolTip(tr("Switch keyboard"));

	/* The field being typed into keeps the focus while this is pressed. */
	setFocusPolicy(Qt::NoFocus);
	setAutoRaise(false);
	setFixedSize(SK_TOUCH_TARGET_DP, SK_TOUCH_TARGET_DP);

	draw_icon();
	hide();

	m_panel_probe = [] { return QGuiApplication::inputMethod()->isVisible(); };
	m_top_probe = [this] { return system_keyboard_top(m_window); };

	connect(this, &QAbstractButton::clicked, this, &sk_keyboard_switch::switch_requested);

	/*
	 * Queued: the input method reports itself visible before the window
	 * has been resized to the room it leaves, and the focus moves before
	 * the new field has its geometry.
	 */
	const auto later = [this] { QTimer::singleShot(0, this, [this] { refresh(); }); };
	QInputMethod *input = QGuiApplication::inputMethod();
	connect(input, &QInputMethod::visibleChanged, this, later);
	connect(input, &QInputMethod::keyboardRectangleChanged, this, later);
	connect(qApp, &QApplication::focusChanged, this, later);
	m_window->installEventFilter(this);
}

/* In the palette's ink, and again when that changes: the icon is pixels. */
void sk_keyboard_switch::draw_icon() {
	const int size = qMax(16, int(SK_TOUCH_TARGET_DP * 0.6));
	setIcon(sk_painted_icon(SK_ICON_KEYBOARD, palette().color(QPalette::ButtonText), size * 2));
	setIconSize(QSize(size, size));
}

void sk_keyboard_switch::changeEvent(QEvent *event) {
	QToolButton::changeEvent(event);
	if (event->type() == QEvent::PaletteChange) draw_icon();
}

void sk_keyboard_switch::set_offered(bool offered) {
	m_offered = offered;
	refresh();
}

void sk_keyboard_switch::set_panel_probe(std::function<bool()> probe) {
	m_panel_probe = std::move(probe);
	refresh();
}

void sk_keyboard_switch::set_panel_top_probe(std::function<int()> probe) {
	m_top_probe = std::move(probe);
	refresh();
}

QWidget *sk_keyboard_switch::focused_field() const {
	QWidget *focus = QApplication::focusWidget();
	if (!focus || focus == this || !m_window->isAncestorOf(focus)) return nullptr;
	if (!focus->isVisible()) return nullptr;
	return focus->inputMethodQuery(Qt::ImEnabled).toBool() ? focus : nullptr;
}

void sk_keyboard_switch::refresh() {
	QWidget *field = m_offered && m_panel_probe && m_panel_probe() ? focused_field() : nullptr;
	if (!field) {
		hide();
		return;
	}

	/*
	 * Inside the window's CONTENTS, not its whole height. Qt 6.9 and later
	 * draw an Android window edge to edge and report the system keyboard
	 * as part of the safe area, which the layouts keep clear through the
	 * contents margins while the window itself stays full height -- so on
	 * the phone the button sat under the very keyboard it switches away
	 * from. Where the window does shrink (adjustResize without the safe
	 * area, or a desktop) the contents are the window and this is the same.
	 */
	QRect room = m_window->contentsRect();

	/*
	 * And above the keyboard itself. Without adjustResize in its manifest,
	 * which Qt's own does not have, an Android window keeps its height and
	 * its margins, and is panned until the field is clear of the keyboard:
	 * the button was then behind it, where nobody could find softkeys
	 * (API 36 emulator, 2026-12-20).
	 */
	const int top = m_top_probe ? m_top_probe() : -1;
	if (top >= 0) {
		const int local = m_window->mapFromGlobal(QPoint(0, top)).y();
		if (local > room.top() + height()) room.setBottom(qMin(room.bottom(), local - 1));
	}

	const int margin = 4;
	QRect spot(QPoint(room.left() + margin, room.bottom() - margin - height() + 1), size());
	const QRect under(field->mapTo(m_window, QPoint(0, 0)), field->size());
	if (spot.intersects(under)) spot.moveRight(room.right() - margin);

	/*
	 * A field as wide as the window is under both corners, and panned to
	 * just above the keyboard is where it usually is. Over it then, unless
	 * it fills the room, as a text edit does.
	 */
	if (spot.intersects(under) && under.top() - margin - height() >= room.top()) {
		spot.moveLeft(room.left() + margin);
		spot.moveBottom(under.top() - margin);
	}
	setGeometry(spot);
	show();
	raise();
}

bool sk_keyboard_switch::eventFilter(QObject *watched, QEvent *event) {
	if (watched == m_window && (event->type() == QEvent::Resize
	                            || event->type() == QEvent::ContentsRectChange)) {
		QTimer::singleShot(0, this, [this] { refresh(); });
	}
	return QToolButton::eventFilter(watched, event);
}
