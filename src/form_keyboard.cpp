#include "softkeys/form_keyboard.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QEvent>
#include <QInputMethod>
#include <QLocale>
#include <QLoggingCategory>
#include <QPlainTextEdit>
#include <QScreen>
#include <QScrollArea>
#include <QTextEdit>
#include <QTimer>
#include <QVBoxLayout>

#include "softkeys/keyboard.h"
#include "softkeys/keyboard_switch.h"
#include "softkeys/metrics.h"
#include "softkeys/resize_grip.h"
#include "softkeys/touch_chords.h"

namespace {

Q_LOGGING_CATEGORY(form_log, "softkeys.form", QtInfoMsg)

/* One choice for the application, and everybody who follows it. */
bool g_in_use = false;
QList<sk_form_keyboard *> g_forms;

/* What the application had before the first form keyboard, given back after the last. */
bool g_auto_sip_before = true;

/* Hears of every finger there is, on whatever widget (sk_follow_fingers). */
class touch_watch : public QObject {
public:
	touch_watch() {
		/* A lift that came with nobody here was not heard of. */
		const QEvent none(QEvent::TouchCancel);
		sk_follow_fingers(&none);
		qApp->installEventFilter(this);
	}

protected:
	bool eventFilter(QObject *watched, QEvent *event) override {
		if (watched->isWindowType() || watched == qApp) sk_follow_fingers(event);
		return false;
	}
};

/* There from the first form keyboard to the last. */
touch_watch *g_touch = nullptr;

bool is_field(const QWidget *widget) {
	return widget && widget->isVisible() && widget->inputMethodQuery(Qt::ImEnabled).toBool();
}

/* A field for a number: a spin box, a date, or a line edit that says so. */
bool wants_numbers(const QWidget *field) {
	const Qt::InputMethodHints hints = field->inputMethodHints();
	return hints & (Qt::ImhDigitsOnly | Qt::ImhFormattedNumbersOnly | Qt::ImhDialableCharactersOnly
	                | Qt::ImhPreferNumbers | Qt::ImhDate | Qt::ImhTime);
}

} /* namespace */

sk_form_keyboard::sk_form_keyboard(QWidget *window)
    : QWidget(window),
      m_window(window),
      m_keyboard(new sk_keyboard(&m_target, this)),
      m_switch(new sk_keyboard_switch(window)) {
	setObjectName(QStringLiteral("form-keyboard"));
	setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);

	QVBoxLayout *column = new QVBoxLayout(this);
	column->setContentsMargins(0, 0, 0, 0);
	column->setSpacing(0);
	column->addWidget(m_keyboard);

	/* The letters of the system's language, unless the application chose. */
	const QString layout = sk_keyboard_layout();
	sk_follow_languages(QLocale::system().uiLanguages());
	if (sk_keyboard_layout() != layout) {
		qCDebug(form_log, "keyboard layout %s for the system's languages, %s",
		        qPrintable(sk_keyboard_layout()),
		        qPrintable(QLocale::system().uiLanguages().join(QLatin1Char(' '))));
	}

	/* Editing before numbers: every page has the digits along its top. */
	m_keyboard->set_pages({ QStringLiteral("letters"), QStringLiteral("editing"),
	                        QStringLiteral("numbers") });
	m_keyboard->set_prose(true);
	m_keyboard->set_system_key_shown(true);
	m_keyboard->rebuild_keys();   /* made before the layout was known */
	hide();

	connect(m_switch, &sk_keyboard_switch::switch_requested, this, [] { set_in_use(true); });
	connect(m_keyboard, &sk_keyboard::system_keyboard_requested, this, [] { set_in_use(false); });
	connect(m_keyboard, &sk_keyboard::hide_requested, this, [this] { dismiss(); });
	connect(m_keyboard, &sk_keyboard::size_chosen, this, [this](sk_catalog::style_t, int height_dp) {
		m_chosen_height = height_dp;
		emit height_chosen(height_dp);
	});
	connect(qApp, &QApplication::focusChanged, this, [this] {
		m_keyboard->drop_accent();
		refresh();
		refresh_system_keyboard();
	});
	m_window->installEventFilter(this);

	if (g_forms.isEmpty()) {
		g_auto_sip_before = qApp->autoSipEnabled();
		g_touch = new touch_watch;
	}
	g_forms.append(this);
	refresh();
	refresh_system_keyboard();
}

/*
 * The keyboard goes while the target it types into, a member here, is
 * still there. The focus moves as the window's children go, and nobody
 * is told of it here any more.
 */
sk_form_keyboard::~sk_form_keyboard() {
	disconnect(qApp, nullptr, this, nullptr);
	qApp->removeEventFilter(this);
	g_forms.removeOne(this);
	delete m_switch;
	delete m_keyboard;
	m_keyboard = nullptr;
	if (g_forms.isEmpty()) {
		qApp->setAutoSipEnabled(g_auto_sip_before);
		delete g_touch;
		g_touch = nullptr;
	} else {
		refresh_system_keyboard();
	}
}

sk_keyboard_switch *sk_form_keyboard::switch_button() const {
	return m_switch;
}

bool sk_form_keyboard::in_use() {
	return g_in_use;
}

void sk_form_keyboard::set_in_use(bool in_use) {
	if (g_in_use == in_use) return;
	g_in_use = in_use;
	qCDebug(form_log, "the %s keyboard is the one in use from now on, in %d window(s)",
	        in_use ? "softkeys" : "system", int(g_forms.size()));

	/* A copy: what a window does when told may open or close another. */
	const QList<QPointer<sk_form_keyboard>> forms(g_forms.cbegin(), g_forms.cend());
	for (const QPointer<sk_form_keyboard> &form : forms) {
		if (form) form->refresh();
	}
	refresh_system_keyboard();

	if (!in_use && is_field(QApplication::focusWidget())) QGuiApplication::inputMethod()->show();

	for (const QPointer<sk_form_keyboard> &form : forms) {
		if (form) emit form->in_use_changed(in_use);
	}
}

/*
 * The system keyboard is kept down by autoSipEnabled and by nothing else: a
 * QLineEdit asks for it on focus and on a tap whatever its attributes say
 * (BeerSSH's finding, its project.md sec 6.2). Down only while a window
 * with a form keyboard is the active one, so a window without can still be
 * typed into. With no window active, the application is in the background
 * or between two, and it stays as it was.
 */
void sk_form_keyboard::refresh_system_keyboard() {
	const QWidget *active = QApplication::activeWindow();
	if (!active || g_forms.isEmpty()) return;

	bool ours = false;
	for (const sk_form_keyboard *form : std::as_const(g_forms)) {
		if (g_in_use && form->m_window && form->m_window->window() == active) ours = true;
	}
	qApp->setAutoSipEnabled(!ours);

	/* Asked for before this was told that the window had changed. */
	QInputMethod *system = QGuiApplication::inputMethod();
	if (ours && system->isVisible()) {
		qCDebug(form_log, "the system keyboard is up over a window that types with softkeys; hiding it");
		system->hide();
	}
}

QWidget *sk_form_keyboard::focused_field() const {
	QWidget *focus = QApplication::focusWidget();
	if (!m_window || !is_field(focus) || isAncestorOf(focus)) return nullptr;
	return m_window->isAncestorOf(focus) ? focus : nullptr;
}

void sk_form_keyboard::refresh() {
	if (m_switch) m_switch->set_offered(!g_in_use);

	/*
	 * A combo box's list or a context menu takes the focus while it is
	 * open and gives it back: not a field left, and hiding for it would
	 * move the window about under the popup.
	 *
	 * Asked again when it closes, since a button's menu takes no focus and
	 * gives none back: the button did, and the keyboard was left standing.
	 */
	watch(m_focus, QApplication::focusWidget());
	watch(m_popup, QApplication::activePopupWidget());
	if (m_popup) return;

	QWidget *field = g_in_use ? focused_field() : nullptr;
	const bool wanted = field != nullptr;
	if (wanted) {
		/* Another window's script key or a setting may have moved it. */
		m_keyboard->follow_catalog();
		choose_page(field);
	}
	if (wanted == !isHidden()) return;

	/*
	 * Showing and hiding both move what is in the window. The focus
	 * changes at the press, so done at once the button being pressed slides
	 * out from under the finger and is never clicked, or the field does and
	 * what took its place is.
	 */
	if (QGuiApplication::mouseButtons() != Qt::NoButton || sk_finger_down()
	            || m_keyboard->key_under_finger()) {
		wait_for_release();
		return;
	}

	qCDebug(form_log, "%s softkeys in the window \"%s\"", wanted ? "showing" : "hiding",
	        qPrintable(m_window ? m_window->objectName() : QString()));
	if (wanted) fit();
	hold_window(wanted);
	setVisible(wanted);
	if (wanted) QTimer::singleShot(0, this, [this] { reveal_field(); });
}

/*
 * A layout makes its window as tall as the widgets need, at once, when one more
 * of them shows. Where the window fills the screen that puts the last row off
 * the edge, so there the keys give way instead, in fit(). Any other window may
 * grow, and a small dialog has to, or there is no room for the keys at all.
 */
void sk_form_keyboard::hold_window(bool hold) {
	QLayout *layout = m_window && m_window->isWindow() ? m_window->layout() : nullptr;
	if (!layout) return;

	const bool full = m_window->isMaximized() || m_window->isFullScreen()
	                  || m_window->height() >= m_window->screen()->availableGeometry().height();
	hold = hold && full;
	if (hold && !m_holding && layout->sizeConstraint() == QLayout::SetDefaultConstraint) {
		qCDebug(form_log, "keeping the window at %d x %d, which is the screen",
		        m_window->width(), m_window->height());
		layout->setSizeConstraint(QLayout::SetNoConstraint);
		m_holding = true;
	} else if (!hold && m_holding) {
		layout->setSizeConstraint(QLayout::SetDefaultConstraint);
		m_holding = false;
	}
}

void sk_form_keyboard::watch(QPointer<QWidget> &watched, QWidget *widget) {
	if (watched == widget) return;
	QWidget *const before = watched;
	watched = widget;
	if (before && before != m_window && before != m_focus && before != m_popup) {
		before->removeEventFilter(this);
	}
	if (widget && widget != m_window) widget->installEventFilter(this);
}

void sk_form_keyboard::wait_for_release() {
	if (m_waiting) return;
	m_waiting = true;
	qApp->installEventFilter(this);
}

bool sk_form_keyboard::eventFilter(QObject *watched, QEvent *event) {
	/*
	 * Queued, so the button has had its release and answered it. Any of
	 * these ends the wait: a press whose release never came is over by
	 * the next one.
	 */
	if (m_waiting && (event->type() == QEvent::MouseButtonRelease
	                  || event->type() == QEvent::TouchEnd
	                  || event->type() == QEvent::TouchCancel
	                  || event->type() == QEvent::ApplicationStateChange)) {
		m_waiting = false;
		qApp->removeEventFilter(this);
		QTimer::singleShot(0, this, [this] { refresh(); });
	}
	/*
	 * The menu is gone; or the widget with the focus was made editable, or
	 * tapped, which is how somebody asks for the keyboard and the only
	 * notice there is that its hints have changed.
	 */
	const QEvent::Type type = event->type();
	if ((watched == m_popup && type == QEvent::Hide)
	            || (watched == m_focus && (type == QEvent::ReadOnlyChange
	                                       || type == QEvent::MouseButtonRelease))) {
		QTimer::singleShot(0, this, [this] { refresh(); });
	}
	/* What the form shows while the keyboard is up needs its room too. */
	if (watched == m_window && event->type() == QEvent::LayoutRequest && !isHidden()) fit();
	if (watched == m_window && event->type() == QEvent::Resize && !isHidden()) {
		hold_window(true);
		fit();
		QTimer::singleShot(0, this, [this] { reveal_field(); });
	}
	return QWidget::eventFilter(watched, event);
}

/* The style and the height for the window as it is now. */
void sk_form_keyboard::fit() {
	if (!m_window) return;
	sk_catalog::style_t style = m_style;
	if (style == sk_catalog::STYLE_FULL && m_window->width() < SK_FULL_KEYBOARD_MIN_DP) {
		style = sk_catalog::STYLE_COMPACT;
	}
	if (style != m_keyboard->style()) {
		m_keyboard->set_style(style);   /* which opens on the letters */
		if (m_numeric) m_keyboard->show_page(QStringLiteral("numbers"));
	}

	const int rows = m_keyboard->row_count();
	const int natural = rows * SK_TOUCH_TARGET_DP + rows - 1;
	int most = m_window->height() * 3 / 5;

	/*
	 * And no more than the rest of the window can give up. A phone's window
	 * is the screen and does not grow, so where a form without a scroll area
	 * needs most of it, the keyboard's last row was below the edge.
	 */
	if (const QLayout *layout = m_window->layout()) {
		/* Hidden, it takes nothing yet, nor does the gap there will be beside it. */
		const int ours = isHidden() ? -qMax(0, layout->spacing()) : minimumSizeHint().height();
		const int rest = layout->totalMinimumSize().height() - ours;
		most = qMin(most, m_window->height() - rest - sk_resize_grip::THICKNESS_DP);
	}

	/* 0 is the keys' own height, and the least there is is the keyboard's to say. */
	const int wanted = m_chosen_height > 0 ? m_chosen_height : natural;
	const int height = qMax(1, qMin(wanted, most));
	m_keyboard->set_bottom_height(m_chosen_height <= 0 && natural <= most ? 0 : height);
}

void sk_form_keyboard::set_style(sk_catalog::style_t style) {
	m_style = style == sk_catalog::STYLE_SPLIT ? sk_catalog::STYLE_COMPACT : style;
	fit();
}

void sk_form_keyboard::set_key_area_height(int height_dp) {
	m_chosen_height = qMax(0, height_dp);
	fit();
}

/*
 * The numbers page for a field that takes a number, and the letters after
 * it. Only where that changes between two fields: from one name to the
 * next, the page the user turned to stays.
 */
void sk_form_keyboard::choose_page(QWidget *field) {
	const bool numeric = wants_numbers(field);
	if (numeric == m_numeric) return;
	m_numeric = numeric;
	m_keyboard->show_page(numeric ? QStringLiteral("numbers") : QStringLiteral("letters"));
}

/*
 * The field back in view, the window having lost the keyboard's height: the
 * cursor within a text edit, and its place within every scroll area the
 * field is in.
 */
void sk_form_keyboard::reveal_field() {
	QWidget *field = isVisible() ? focused_field() : nullptr;
	if (!field) return;

	if (QPlainTextEdit *plain = qobject_cast<QPlainTextEdit *>(field)) plain->ensureCursorVisible();
	else if (QTextEdit *rich = qobject_cast<QTextEdit *>(field)) rich->ensureCursorVisible();

	const QRect cursor = field->inputMethodQuery(Qt::ImCursorRectangle).toRect();
	for (QWidget *at = field->parentWidget(); at && at != m_window; at = at->parentWidget()) {
		/* A cell being edited, in a table or a list that now shows fewer rows. */
		QAbstractItemView *view = qobject_cast<QAbstractItemView *>(at);
		if (view && view->viewport()->isAncestorOf(field)) {
			const QPoint middle = field->mapTo(view->viewport(), field->rect().center());
			const QModelIndex cell = view->indexAt(middle);
			view->scrollTo(cell.isValid() ? cell : view->currentIndex());
			continue;
		}

		QScrollArea *area = qobject_cast<QScrollArea *>(at);
		if (!area || !area->widget() || !area->widget()->isAncestorOf(field)) continue;

		/*
		 * The whole field where it fits, and the cursor in one taller
		 * than the room left. Not ensureWidgetVisible(), which looks at
		 * the cursor alone and left a line edit's lower edge cut off.
		 */
		const QPoint spot = field->mapTo(area->widget(), cursor.center());
		if (field->height() <= area->viewport()->height()) {
			const QPoint middle = field->mapTo(area->widget(), field->rect().center());
			area->ensureVisible(spot.x(), middle.y(), cursor.width(), field->height() / 2 + 1);
		} else {
			area->ensureVisible(spot.x(), spot.y(), cursor.width(), cursor.height());
		}
	}
}

bool sk_form_keyboard::dismiss() {
	if (isHidden()) return false;
	QWidget *focus = focused_field();
	if (focus) focus->clearFocus();
	else refresh();
	return true;
}
