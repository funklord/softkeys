#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAccessible>
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QCompleter>
#include <QDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPointer>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalSpy>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QtTest>

#include "softkeys/focus_target.h"
#include "softkeys/form_keyboard.h"
#include "softkeys/key_cap.h"
#include "softkeys/key_row.h"
#include "softkeys/keyboard.h"
#include "softkeys/keyboard_layout.h"
#include "softkeys/keyboard_switch.h"
#include "softkeys/modifiers.h"
#include "softkeys/target.h"

namespace {

/*
 * A target that writes down what reached it, so the keyboard is tested
 * without anything to type into. It spends the armed modifiers after each
 * keystroke, which is a target's job (sk_target::key).
 */
class recording_target : public sk_target {
public:
	sk_modifiers &modifiers() override { return m_modifiers; }

	void key(int qt_key, quint8 modifiers) override {
		keys.append(qMakePair(qt_key, quint8(modifiers | m_modifiers.effective())));
		m_modifiers.spend();
	}

	void text(const QString &text) override {
		texts.append(qMakePair(text, m_modifiers.effective()));
		m_modifiers.spend();
	}

	QList<QPair<int, quint8>> keys;
	QList<QPair<QString, quint8>> texts;

private:
	sk_modifiers m_modifiers;
};

QAbstractButton *button_labelled(const QWidget &parent, const QString &label) {
	for (QAbstractButton *button : parent.findChildren<QAbstractButton *>()) {
		if (button->text() == label) return button;
	}
	return nullptr;
}

QStringList labels(const QWidget *within) {
	QStringList out;
	for (const sk_key_cap *cap : within->findChildren<sk_key_cap *>()) out.append(cap->text());
	out.sort();
	return out;
}

/*
 * The compact pages back to the default however a test leaves, since the
 * catalog is one per application and every later test reads it.
 */
struct pages_restored {
	const QStringList saved = sk_compact_pages();
	~pages_restored() { sk_set_compact_pages(saved); }
};

/* The choice of keyboard is the application's, so every test gives it back. */
struct choice_restored {
	~choice_restored() { sk_form_keyboard::set_in_use(false); }
};

/* A phone's window: what a test puts in `column`, and the keyboard under it. */
struct form_window {
	QWidget window;
	QVBoxLayout *column = new QVBoxLayout;
	sk_form_keyboard *form = nullptr;

	explicit form_window(const QSize &size = QSize(400, 700)) {
		QVBoxLayout *outer = new QVBoxLayout(&window);
		outer->setContentsMargins(0, 0, 0, 0);
		outer->addLayout(column, 1);
		form = new sk_form_keyboard(&window);
		outer->addWidget(form);
		window.resize(size);
	}

	bool show() {
		window.show();
		window.activateWindow();
		return QTest::qWaitForWindowActive(&window);
	}
};

/*
 * For a test that is not about repeating: on a busy machine half a second
 * goes by within a tap, and the key rightly repeats.
 */
void hold_without_repeating(QWidget &keyboard) {
	for (sk_key_cap *key : keyboard.findChildren<sk_key_cap *>()) key->setAutoRepeatDelay(60000);
}

/* The layout and script are the application's too. */
struct layout_restored {
	~layout_restored() {
		sk_set_keyboard_layout(QString());
		sk_follow_languages({});
	}
};

/* Fingers on a window, by number, each on the middle of a key. */
struct thumbs {
	QWidget &window;
	QMap<int, QPoint> down;

	static QPointingDevice *screen() {
		static QPointingDevice *device = QTest::createTouchDevice();
		return device;
	}
	void press(int id, const QWidget *key) {
		QTest::QTouchEventWidgetSequence event = QTest::touchEvent(&window, screen());
		for (auto it = down.cbegin(); it != down.cend(); ++it) event.stationary(it.key());
		down.insert(id, key->mapTo(&window, key->rect().center()));
		event.press(id, down.value(id), &window);
	}
	void lift(int id) {
		QTest::QTouchEventWidgetSequence event = QTest::touchEvent(&window, screen());
		event.release(id, down.take(id), &window);
		for (auto it = down.cbegin(); it != down.cend(); ++it) event.stationary(it.key());
	}
};

/* A line edit in a window that is active, so it holds the focus. */
bool focus_on(QLineEdit &edit) {
	edit.show();
	edit.activateWindow();
	edit.setFocus();
	return QTest::qWaitForWindowActive(&edit) && QGuiApplication::focusObject() == &edit;
}

} /* namespace */

class softkeys_test : public QObject {
	Q_OBJECT

private slots:
	void a_tap_cycles_once_locked_off();
	void a_hold_carries_keys_and_leaves_nothing();
	void every_compact_page_is_one_height_and_starts_with_digits();
	void keys_reach_the_target_as_qt_keys_and_text();
	void the_split_holds_the_compact_keys_and_two_more();
	void the_focus_target_types_into_the_focused_field();
	void ctrl_over_a_letter_is_the_widgets_binding();
	void a_named_key_carries_the_text_a_keyboard_would();
	void the_applications_shortcuts_fire_and_the_fields_do_not();
	void the_letters_follow_the_systems_language_until_chosen();
	void form_keyboards_agree_on_layout_and_script();
	void the_switch_is_drawn_in_the_palettes_ink();
	void a_form_gets_its_keyboard_from_one_widget();
	void a_form_keyboard_serves_every_kind_of_field();
	void a_button_pressed_under_the_form_keyboard_is_clicked();
	void a_field_touched_keeps_the_focus_as_the_keyboard_comes();
	void the_keys_give_way_to_a_row_that_comes_later();
	void a_field_the_form_keyboard_covered_is_scrolled_back();
	void the_system_keyboard_stays_down_only_where_softkeys_is();
	void a_form_keyboard_leaves_room_on_a_phone_on_its_side();
	void a_form_keyboard_fits_beside_what_the_window_needs();
	void a_held_key_repeats_only_where_that_types();
	void a_held_key_stops_at_the_dialog_it_opened();
	void a_list_of_completions_takes_no_key_from_the_keyboard();
	void two_thumbs_typing_fast_lose_no_letter();
	void two_thumbs_type_past_a_list_of_completions();
	void a_touch_taken_away_lets_go_past_a_list_too();
	void a_finger_lifted_while_the_last_key_is_sent_lets_go();
	void a_dialog_opened_by_enter_types_with_its_own_keyboard();
	void a_tap_beside_the_keyboard_counts_with_a_thumb_on_a_key();
	void a_field_let_go_of_among_keys_does_not_keep_the_keyboard();
	void a_waiting_accent_leaves_shift_to_the_key();
	void the_letters_stay_true_to_the_keys_in_every_language();
	void a_custom_layout_is_judged_and_kept();
	void a_custom_row_has_function_keys_and_shows_when_edited();
	void a_key_let_go_of_under_one_finger_stays_let_go();
	void a_finger_that_drifts_off_a_keys_edge_still_types();
	void a_cell_being_edited_stays_in_view();
	void a_form_types_every_letter_of_its_language_data();
	void a_form_types_every_letter_of_its_language();
	void an_accent_waits_for_its_letter();
	void a_terminals_quotes_are_typed_at_once();
	void a_form_has_its_comma_and_full_stop_with_the_letters();
	void a_page_that_goes_away_leaves_the_letters();
	void a_form_keyboard_leaves_with_a_menu_button();
	void a_field_made_editable_gets_the_keyboard();
	void a_number_keeps_its_page_as_the_window_turns();
	void shift_and_tab_go_back_in_a_table();
	void ctrl_is_about_the_key_in_any_script();
	void the_editing_page_cuts_pastes_undoes_and_selects();
	void pages_are_the_applications_choice();
	void a_half_header_sits_above_the_keys_and_survives_a_rebuild();
	void a_keyboard_walks_its_own_pages();
	void a_screen_reader_is_told_what_a_glyph_does();
	void the_system_key_takes_the_settings_keys_place();
	void the_switch_shows_over_a_field_while_the_panel_is_up();
	void the_side_column_is_one_key_wide();
	void the_full_pages_share_a_bottom_row_and_esc_top_left();
	void a_label_grows_with_its_key_and_fits_it();
	void the_page_button_is_lettered_like_a_key();
	void render_readme_pictures();
};

void softkeys_test::a_tap_cycles_once_locked_off() {
	sk_modifiers state;
	state.cycle(SK_MOD_CTRL);
	QCOMPARE(state.state(SK_MOD_CTRL), sk_modifiers::ONCE);

	/* A keystroke spends an arm and not a lock. */
	state.spend();
	QCOMPARE(state.state(SK_MOD_CTRL), sk_modifiers::OFF);

	state.cycle(SK_MOD_CTRL);
	state.cycle(SK_MOD_CTRL);
	QCOMPARE(state.state(SK_MOD_CTRL), sk_modifiers::LOCKED);
	state.spend();
	QCOMPARE(state.state(SK_MOD_CTRL), sk_modifiers::LOCKED);

	state.cycle(SK_MOD_CTRL);
	QCOMPARE(state.state(SK_MOD_CTRL), sk_modifiers::OFF);
}

void softkeys_test::a_hold_carries_keys_and_leaves_nothing() {
	sk_modifiers state;

	/* Down, a key, up: a chord, so not a tap, and nothing left behind. */
	state.hold(SK_MOD_CTRL);
	QCOMPARE(state.effective(), quint8(SK_MOD_CTRL));
	state.spend();
	QCOMPARE(state.effective(), quint8(SK_MOD_CTRL));
	QVERIFY(!state.release(SK_MOD_CTRL));
	QCOMPARE(state.state(SK_MOD_CTRL), sk_modifiers::OFF);

	/* Down and up with nothing between is a tap. */
	state.hold(SK_MOD_CTRL);
	QVERIFY(state.release(SK_MOD_CTRL));

	/* A hold over a lock leaves the lock: the hold never owned it. */
	state.cycle(SK_MOD_CTRL);
	state.cycle(SK_MOD_CTRL);
	state.hold(SK_MOD_CTRL);
	state.spend();
	QVERIFY(!state.release(SK_MOD_CTRL));
	QCOMPARE(state.state(SK_MOD_CTRL), sk_modifiers::LOCKED);
}

void softkeys_test::every_compact_page_is_one_height_and_starts_with_digits() {
	const QList<sk_group_t> &pages = sk_catalog::instance().all(sk_catalog::STYLE_COMPACT);
	QVERIFY(pages.size() >= 3);

	const QStringList digits = { QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("3"),
	                             QStringLiteral("4"), QStringLiteral("5"), QStringLiteral("6"),
	                             QStringLiteral("7"), QStringLiteral("8"), QStringLiteral("9"),
	                             QStringLiteral("0"), QStringLiteral("-") };
	for (const sk_group_t &page : pages) {
		QCOMPARE(page.rows.size(), pages.first().rows.size());
		QStringList top;
		for (const sk_key_t &key : page.rows.value(0)) top.append(key.label);
		QCOMPARE(top, digits);
		QVERIFY(page.digit_row_first);
	}
}

void softkeys_test::keys_reach_the_target_as_qt_keys_and_text() {
	recording_target target;
	sk_keyboard keyboard(&target);

	QAbstractButton *esc = button_labelled(keyboard, QStringLiteral("Esc"));
	QAbstractButton *q = button_labelled(keyboard, QStringLiteral("q"));
	QAbstractButton *ctrl = button_labelled(keyboard, QStringLiteral("Ctrl"));
	QVERIFY(esc && q && ctrl);

	/* A named key is a Qt::Key: nothing of any one application's codes. */
	esc->click();
	QCOMPARE(target.keys.size(), 1);
	QCOMPARE(target.keys.at(0).first, int(Qt::Key_Escape));

	/* A letter is text, carrying an armed Ctrl, which it then spends. */
	ctrl->click();
	QCOMPARE(target.modifiers().state(SK_MOD_CTRL), sk_modifiers::ONCE);
	q->click();
	QCOMPARE(target.texts.size(), 1);
	QCOMPARE(target.texts.at(0).first, QStringLiteral("q"));
	QCOMPARE(target.texts.at(0).second, quint8(SK_MOD_CTRL));
	QCOMPARE(target.modifiers().state(SK_MOD_CTRL), sk_modifiers::OFF);
}

void softkeys_test::the_split_holds_the_compact_keys_and_two_more() {
	recording_target target;
	sk_keyboard keyboard(&target);

	/*
	 * Each page split: compact's keys, less the digit row the split leaves
	 * out, plus a second space bar and a second Shift, because each thumb
	 * reaches only its own half.
	 */
	const QList<sk_group_t> &pages = sk_catalog::instance().all(sk_catalog::STYLE_COMPACT);
	for (int g = 0; g < pages.size(); ++g) {
		keyboard.set_style(sk_catalog::STYLE_COMPACT);
		keyboard.set_group(g);
		QStringList expected = labels(&keyboard);
		if (pages.at(g).digit_row_first) {
			for (const sk_key_t &key : pages.at(g).rows.at(0)) expected.removeOne(key.label);
		}
		if (expected.contains(QStringLiteral("space"))) expected.append(QStringLiteral("space"));
		if (expected.contains(QStringLiteral("Shift"))) expected.append(QStringLiteral("Shift"));
		expected.sort();

		keyboard.set_style(sk_catalog::STYLE_SPLIT);
		keyboard.set_group(g);
		QStringList split = labels(keyboard.half(0)) + labels(keyboard.half(1));
		split.sort();
		QCOMPARE(split, expected);
	}
}

void softkeys_test::the_focus_target_types_into_the_focused_field() {
	QLineEdit edit;
	QVERIFY(focus_on(edit));
	sk_focus_target target;

	target.text(QStringLiteral("a"));
	target.text(QStringLiteral("b"));
	QCOMPARE(edit.text(), QStringLiteral("ab"));

	target.key(Qt::Key_Left, SK_MOD_NONE);
	target.text(QStringLiteral("x"));
	QCOMPARE(edit.text(), QStringLiteral("axb"));

	target.key(Qt::Key_Backspace, SK_MOD_NONE);
	QCOMPARE(edit.text(), QStringLiteral("ab"));
}

void softkeys_test::a_named_key_carries_the_text_a_keyboard_would() {
	/* A text editor inserts a tab from the event's text, not its key. */
	QPlainTextEdit edit;
	edit.show();
	edit.activateWindow();
	edit.setFocus();
	QVERIFY(QTest::qWaitForWindowActive(&edit));
	QCOMPARE(QGuiApplication::focusObject(), &edit);

	sk_focus_target target;
	target.text(QStringLiteral("a"));
	target.key(Qt::Key_Tab, SK_MOD_NONE);
	target.text(QStringLiteral("b"));
	QCOMPARE(edit.toPlainText(), QStringLiteral("a\tb"));
}

void softkeys_test::ctrl_over_a_letter_is_the_widgets_binding() {
	QLineEdit edit;
	edit.setText(QStringLiteral("abc"));
	QVERIFY(focus_on(edit));
	sk_focus_target target;

	/* An armed Ctrl and the a key: select all, not an "a" typed. */
	target.modifiers().cycle(SK_MOD_CTRL);
	target.text(QStringLiteral("a"));
	QCOMPARE(edit.text(), QStringLiteral("abc"));
	QCOMPARE(edit.selectedText(), QStringLiteral("abc"));
	QCOMPARE(target.modifiers().state(SK_MOD_CTRL), sk_modifiers::OFF);

	/*
	 * Alt over a letter is a key with no text, as Ctrl is. A widget
	 * refuses Ctrl text by itself, so Ctrl alone cannot show it; Alt is
	 * where a letter sent as text gets typed.
	 */
	edit.setText(QStringLiteral("abc"));
	target.modifiers().cycle(SK_MOD_ALT);
	target.text(QStringLiteral("f"));
	QCOMPARE(edit.text(), QStringLiteral("abc"));
}

/*
 * A chord goes past the application's shortcuts, as a physical key does,
 * and what the field edits with stays the field's.
 */
void softkeys_test::the_applications_shortcuts_fire_and_the_fields_do_not() {
	QWidget window;
	QVBoxLayout *column = new QVBoxLayout(&window);
	QLineEdit *edit = new QLineEdit(&window);
	QPushButton *button = new QPushButton(QStringLiteral("&Open"), &window);
	column->addWidget(edit);
	column->addWidget(button);

	int saved = 0, undone = 0, plain = 0, sequence = 0;
	const auto on = [&window](const QKeySequence &keys, int &count) {
		QAction *action = new QAction(&window);
		action->setShortcut(keys);
		window.addAction(action);
		connect(action, &QAction::triggered, &window, [&count] { ++count; });
		return action;
	};
	QAction *save = on(QKeySequence(QStringLiteral("Ctrl+S")), saved);
	on(QKeySequence(QStringLiteral("Ctrl+Z")), undone);
	on(QKeySequence(QStringLiteral("S")), plain);
	on(QKeySequence(QStringLiteral("Ctrl+K, Ctrl+D")), sequence);
	QSignalSpy opened(button, &QAbstractButton::clicked);

	window.show();
	window.activateWindow();
	QVERIFY(QTest::qWaitForWindowActive(&window));
	edit->setFocus();
	sk_focus_target target;

	target.modifiers().cycle(SK_MOD_CTRL);
	target.text(QStringLiteral("s"));
	QCOMPARE(saved, 1);
	QCOMPARE(edit->text(), QString());

	target.modifiers().cycle(SK_MOD_ALT);
	target.text(QStringLiteral("o"));
	QTRY_COMPARE(opened.count(), 1);   /* it draws itself pressed for a moment first */

	/* Shortcuts of two chords, which the map holds half-matched between. */
	edit->setFocus();
	target.modifiers().cycle(SK_MOD_CTRL);
	target.text(QStringLiteral("k"));
	target.modifiers().cycle(SK_MOD_CTRL);
	target.text(QStringLiteral("d"));
	QCOMPARE(sequence, 1);

	/* The field's own: a letter, and undo. */
	target.text(QStringLiteral("s"));
	QCOMPARE(plain, 0);
	QCOMPARE(edit->text(), QStringLiteral("s"));
	target.key(Qt::Key_Z, SK_MOD_CTRL);
	QCOMPARE(undone, 0);
	QCOMPARE(edit->text(), QString());

	/* Away from any field, the plain letter is the application's. */
	button->setFocus();
	target.text(QStringLiteral("s"));
	QCOMPARE(plain, 1);

	/* An armed Ctrl is spent by the time the shortcut runs. */
	edit->setFocus();
	int armed = -1;
	connect(save, &QAction::triggered, &window, [&] { armed = target.modifiers().effective(); });
	target.modifiers().cycle(SK_MOD_CTRL);
	target.text(QStringLiteral("s"));
	QCOMPARE(saved, 2);
	QCOMPARE(armed, int(SK_MOD_NONE));
}

void softkeys_test::the_letters_follow_the_systems_language_until_chosen() {
	const auto layout = [](const char *names) {
		return sk_layout_for_languages(QString::fromLatin1(names).split(QLatin1Char(' ')));
	};
	QCOMPARE(layout("sv-SE"), QStringLiteral("se"));
	QCOMPARE(layout("sv-Latn-SE"), QStringLiteral("se"));
	QCOMPARE(layout("nb-NO"), QStringLiteral("no"));
	QCOMPARE(layout("en-US sv-SE"), QStringLiteral("us-intl"));
	QCOMPARE(layout("en-GB"), QStringLiteral("gb"));
	QCOMPARE(layout("fr-FR"), QStringLiteral("fr"));
	QCOMPARE(layout("fr-CH"), QStringLiteral("ch"));
	QCOMPARE(layout("nl-BE"), QStringLiteral("be"));
	QCOMPARE(layout("ja-JP sv-SE"), QStringLiteral("se"));   /* the first there is one for */
	QCOMPARE(layout("C"), QString());

	/* Every layout it can name exists, or it would be refused in silence. */
	for (const sk_keyboard_layout_t &known : sk_keyboard_layouts()) {
		QVERIFY(sk_set_keyboard_layout(known.id));
	}
	for (const char *name : { "sv", "nb", "nn", "da", "fi", "en-GB", "nl", "es", "pt", "de-CH", "pl", "lv",
	                          "ro", "de", "fr", "cs", "sk", "hu", "lt", "it", "nl-BE", "sl", "hr", "bs",
	                          "et", "is", "tr", "mt", "ru", "el", "uk" }) {
		QVERIFY2(sk_set_keyboard_layout(layout(name)) && !layout(name).isEmpty(), name);
	}

	/* Chosen, it stays; given up, it is the language's. */
	QVERIFY(sk_set_keyboard_layout(QStringLiteral("de")));
	sk_follow_languages({ QStringLiteral("sv-SE") });
	QCOMPARE(sk_keyboard_layout(), QStringLiteral("de"));
	QVERIFY(sk_set_keyboard_layout(QString()));
	QCOMPARE(sk_keyboard_layout(), QStringLiteral("se"));
	sk_follow_languages({ QStringLiteral("da-DK") });
	QCOMPARE(sk_keyboard_layout(), QStringLiteral("dk"));
	QVERIFY(!sk_set_keyboard_layout(QStringLiteral("no such")));
	QCOMPARE(sk_keyboard_layout(), QStringLiteral("dk"));

	/* A form is written in its language, and a dialog's keeps the script. */
	sk_follow_languages({ QStringLiteral("el-GR") });
	QVERIFY(!sk_latin_mode());
	sk_set_latin_mode(true);
	sk_follow_languages({ QStringLiteral("el-GR") });
	QVERIFY(sk_latin_mode());
	QVERIFY(sk_set_keyboard_layout(QStringLiteral("ru")));
	QVERIFY(sk_latin_mode());

	/* Given up, it is the language's again, in its script. */
	QVERIFY(sk_set_keyboard_layout(QString()));
	QCOMPARE(sk_keyboard_layout(), QStringLiteral("gr"));
	QVERIFY(!sk_latin_mode());

	/* A form keyboard asks the system, which is C here, so the default. */
	QWidget window;
	sk_form_keyboard form(&window);
	QCOMPARE(sk_keyboard_layout(), QStringLiteral("us-intl"));
	QVERIFY(button_labelled(form, QStringLiteral("[")));
}

/*
 * The script key in a dialog, and a layout picked in the settings, reach
 * the window's keyboard by the time it is typed on again.
 */
void softkeys_test::form_keyboards_agree_on_layout_and_script() {
	choice_restored restore;
	QVERIFY(sk_set_keyboard_layout(QStringLiteral("ru")));
	form_window phone;
	QLineEdit *edit = new QLineEdit;
	phone.column->addWidget(edit);
	QVERIFY(phone.show());
	sk_form_keyboard::set_in_use(true);
	edit->setFocus();
	QVERIFY(button_labelled(*phone.form, QStringLiteral("q")));
	const QString russian = QStringLiteral("\u0439");
	{
		form_window dialog;
		QLineEdit *name = new QLineEdit;
		dialog.column->addWidget(name);
		QVERIFY(dialog.show());
		name->setFocus();
		dialog.form->findChild<QAbstractButton *>(QStringLiteral("keyboard-script"))->click();
		QVERIFY(button_labelled(*dialog.form, russian));
	}
	phone.window.activateWindow();
	QVERIFY(QTest::qWaitForWindowActive(&phone.window));
	edit->setFocus();
	QTRY_VERIFY(phone.form->isVisible());
	QVERIFY(button_labelled(*phone.form, russian));

	/* And back with one press, not with a first that seems to do nothing. */
	phone.form->findChild<QAbstractButton *>(QStringLiteral("keyboard-script"))->click();
	QVERIFY(button_labelled(*phone.form, QStringLiteral("q")));

	phone.form->dismiss();
	QVERIFY(sk_set_keyboard_layout(QStringLiteral("se")));
	edit->setFocus();
	QVERIFY(button_labelled(*phone.form, QStringLiteral("\u00e5")));
	QVERIFY(sk_set_keyboard_layout(QString()));
}

void softkeys_test::the_switch_is_drawn_in_the_palettes_ink() {
	QWidget window;
	sk_keyboard_switch toggle(&window);
	for (const QColor &ink : { QColor(Qt::white), QColor(Qt::black) }) {
		QPalette palette = window.palette();
		palette.setColor(QPalette::ButtonText, ink);
		window.setPalette(palette);
		const QImage drawn = toggle.icon().pixmap(toggle.iconSize()).toImage();
		int solid = 0;
		for (int y = 0; y < drawn.height(); ++y) {
			for (int x = 0; x < drawn.width(); ++x) {
				if (drawn.pixelColor(x, y).alpha() < 255) continue;
				++solid;
				QCOMPARE(drawn.pixelColor(x, y).rgb(), ink.rgb());
			}
		}
		QVERIFY(solid > 0);
	}
}

/*
 * One widget in the layout: the keyboard comes with the focus of a field
 * once it is the one in use, types there, and goes by its own keys.
 */
void softkeys_test::a_form_gets_its_keyboard_from_one_widget() {
	choice_restored restore;
	form_window phone;
	QLineEdit *edit = new QLineEdit;
	QPushButton *button = new QPushButton(QStringLiteral("not a field"));
	button->setFocusPolicy(Qt::StrongFocus);
	phone.column->addWidget(edit);
	phone.column->addStretch(1);
	phone.column->addWidget(button);
	QVERIFY(phone.show());
	sk_form_keyboard *form = phone.form;
	edit->setFocus();

	/* The system's to begin with: ours takes no room, and the switch is offered. */
	QVERIFY(!form->isVisible());
	QVERIFY(form->switch_button()->offered());

	QSignalSpy changed(form, &sk_form_keyboard::in_use_changed);
	emit form->switch_button()->switch_requested();
	QCOMPARE(changed.count(), 1);
	QVERIFY(sk_form_keyboard::in_use());
	QVERIFY(form->isVisible());
	QVERIFY(!form->switch_button()->offered());
	QTRY_COMPARE(form->geometry().bottom(), phone.window.rect().bottom());
	QCOMPARE(form->width(), phone.window.width());
	QVERIFY(button->geometry().bottom() < form->geometry().top());

	button_labelled(*form, QStringLiteral("q"))->click();
	QCOMPARE(edit->text(), QStringLiteral("q"));

	button->setFocus();
	QVERIFY(!form->isVisible());
	edit->setFocus();
	QVERIFY(form->isVisible());

	/* Read only takes no typing, so it gets no keyboard. */
	edit->setReadOnly(true);
	button->setFocus();
	edit->setFocus();
	QVERIFY(!form->isVisible());
	edit->setReadOnly(false);
	button->setFocus();
	edit->setFocus();
	QVERIFY(form->isVisible());

	/* The hide key leaves the field, and so does Back. */
	form->findChild<QAbstractButton *>(QStringLiteral("keyboard-hide"))->click();
	QVERIFY(!form->isVisible());
	QVERIFY(!edit->hasFocus());
	QVERIFY(!form->dismiss());
	edit->setFocus();
	QVERIFY(form->isVisible());
	QVERIFY(form->dismiss());
	QVERIFY(!form->isVisible());

	edit->setFocus();
	form->keyboard()->system_button()->click();
	QVERIFY(!form->isVisible());
	QVERIFY(!sk_form_keyboard::in_use());
	QVERIFY(edit->hasFocus());
	QCOMPARE(changed.count(), 2);
}

/*
 * The fields Qt makes out of others -- a spin box, an editable combo box --
 * and the page each opens on. A combo box's list takes the focus while it
 * is open, which is not leaving the field.
 */
void softkeys_test::a_form_keyboard_serves_every_kind_of_field() {
	choice_restored restore;
	form_window phone;
	QLineEdit *line = new QLineEdit;
	QSpinBox *spin = new QSpinBox;
	QComboBox *combo = new QComboBox;
	combo->setEditable(true);
	combo->addItems({ QStringLiteral("one"), QStringLiteral("two") });
	QComboBox *fixed = new QComboBox;
	fixed->addItem(QStringLiteral("not a field"));
	fixed->setFocusPolicy(Qt::StrongFocus);
	QPlainTextEdit *text = new QPlainTextEdit;
	for (QWidget *each : std::initializer_list<QWidget *>{ line, spin, combo, fixed, text }) {
		phone.column->addWidget(each);
	}
	QVERIFY(phone.show());
	sk_form_keyboard *form = phone.form;
	sk_form_keyboard::set_in_use(true);

	line->setFocus();
	QVERIFY(form->isVisible());
	QCOMPARE(form->keyboard()->group_id(), QStringLiteral("letters"));

	/* A number, and then not one. */
	spin->setFocus();
	spin->selectAll();
	QVERIFY(form->isVisible());
	QCOMPARE(form->keyboard()->group_id(), QStringLiteral("numbers"));
	button_labelled(*form, QStringLiteral("7"))->click();
	QCOMPARE(spin->value(), 7);
	text->setFocus();
	QCOMPARE(form->keyboard()->group_id(), QStringLiteral("letters"));
	button_labelled(*form, QStringLiteral("q"))->click();
	QCOMPARE(text->toPlainText(), QStringLiteral("q"));

	/* The page the user turned to stays from one such field to the next. */
	QVERIFY(form->keyboard()->show_page(QStringLiteral("editing")));
	line->setFocus();
	QCOMPARE(form->keyboard()->group_id(), QStringLiteral("editing"));

	combo->setFocus();
	QVERIFY(form->isVisible());
	combo->showPopup();
	QVERIFY(QApplication::activePopupWidget());
	QCoreApplication::processEvents();
	QVERIFY(form->isVisible());
	combo->hidePopup();
	QTRY_VERIFY(!QApplication::activePopupWidget());
	QCoreApplication::processEvents();
	QVERIFY(form->isVisible());

	fixed->setFocus();
	QVERIFY(!form->isVisible());
}

/*
 * A button that takes the focus ends the typing at the press. Were the
 * keyboard gone at once, the button would have moved by the release and
 * never be clicked. Through the window, where Qt keeps the pressed state.
 */
void softkeys_test::a_button_pressed_under_the_form_keyboard_is_clicked() {
	choice_restored restore;
	form_window phone;
	QLineEdit *edit = new QLineEdit;
	QPushButton *save = new QPushButton(QStringLiteral("Save"));
	save->setFocusPolicy(Qt::StrongFocus);
	phone.column->addWidget(edit);
	phone.column->addStretch(1);
	phone.column->addWidget(save);
	QVERIFY(phone.show());
	sk_form_keyboard::set_in_use(true);
	edit->setFocus();
	QVERIFY(phone.form->isVisible());
	QTRY_VERIFY(save->geometry().bottom() < phone.form->geometry().top());

	QSignalSpy saved(save, &QAbstractButton::clicked);
	const QPoint at = save->mapTo(&phone.window, save->rect().center());
	QWindow *handle = phone.window.windowHandle();
	QTest::mousePress(handle, Qt::LeftButton, Qt::NoModifier, at);
	QVERIFY(save->hasFocus());
	QCoreApplication::processEvents();
	QVERIFY(phone.form->isVisible());
	QTest::mouseRelease(handle, Qt::LeftButton, Qt::NoModifier, at);
	QCOMPARE(saved.count(), 1);
	QTRY_VERIFY(!phone.form->isVisible());

	/* And the way in: the field is not moved while the finger is on it. */
	const QPoint field = edit->mapTo(&phone.window, edit->rect().center());
	QTest::mousePress(handle, Qt::LeftButton, Qt::NoModifier, field);
	QVERIFY(edit->hasFocus());
	QVERIFY(!phone.form->isVisible());
	QTest::mouseRelease(handle, Qt::LeftButton, Qt::NoModifier, field);
	QTRY_VERIFY(phone.form->isVisible());
}

/* A reply bar, say: on a phone the window has nowhere to grow. */
void softkeys_test::the_keys_give_way_to_a_row_that_comes_later() {
	choice_restored restore;
	for (const bool full : { true, false }) {
		form_window phone(QSize(800, 400));
		QLabel *rest = new QLabel(QStringLiteral("the rest"));
		QLabel *late = new QLabel(QStringLiteral("Replying"));
		QLineEdit *line = new QLineEdit;
		phone.column->addWidget(rest);
		phone.column->addWidget(late);
		phone.column->addWidget(line);
		late->setMinimumHeight(48);
		late->hide();
		if (full) phone.window.setWindowState(Qt::WindowMaximized);
		QVERIFY(phone.show());
		const int height = phone.window.height();
		rest->setMinimumHeight(height * 2 / 5 - line->sizeHint().height());
		sk_form_keyboard::set_in_use(true);
		line->setFocus();
		QTRY_VERIFY(phone.form->isVisible());
		QCoreApplication::processEvents();
		if (full) QCOMPARE(phone.window.height(), height);

		late->show();
		QTest::qWait(50);
		QVERIFY(phone.form->geometry().bottom() < phone.window.height());
		if (full) QCOMPARE(phone.window.height(), height);

		/* And it may grow as before once the keyboard has gone. */
		phone.form->dismiss();
		QTRY_VERIFY(!phone.form->isVisible());
		QCOMPARE(phone.window.layout()->sizeConstraint(), QLayout::SetDefaultConstraint);
	}
}

/*
 * By a finger and not a mouse: Qt moves the focus at the touch, and presses
 * the mouse after, on whatever is there by then.
 */
void softkeys_test::a_field_touched_keeps_the_focus_as_the_keyboard_comes() {
	choice_restored restore;
	form_window phone;
	phone.column->addStretch(3);
	QPlainTextEdit *text = new QPlainTextEdit;
	text->setFixedHeight(90);
	phone.column->addWidget(text);
	phone.column->addStretch(1);
	QTableWidget *table = new QTableWidget(3, 2);
	table->setFixedHeight(130);
	phone.column->addWidget(table);
	phone.column->addStretch(1);
	QVERIFY(phone.show());
	sk_form_keyboard::set_in_use(true);
	phone.window.setFocus();
	QCoreApplication::processEvents();
	QVERIFY(!phone.form->isVisible());

	thumbs on{ phone.window, {} };
	on.press(1, text);
	QVERIFY(!phone.form->isVisible());
	QCOMPARE(QApplication::focusWidget(), static_cast<QWidget *>(text));
	on.lift(1);
	QTRY_VERIFY(phone.form->isVisible());
	QCOMPARE(QApplication::focusWidget(), static_cast<QWidget *>(text));
}

void softkeys_test::a_field_the_form_keyboard_covered_is_scrolled_back() {
	choice_restored restore;
	form_window phone;
	QScrollArea *area = new QScrollArea;
	area->setWidgetResizable(true);
	QWidget *page = new QWidget;
	QVBoxLayout *rows = new QVBoxLayout(page);
	QList<QLineEdit *> fields;
	for (int i = 0; i < 12; ++i) {
		fields.append(new QLineEdit);
		fields.last()->setFixedHeight(48);
		rows->addWidget(fields.last());
	}
	area->setWidget(page);
	phone.column->addWidget(area);
	QVERIFY(phone.show());

	const auto in_view = [area](const QWidget *field) {
		const QRect at(field->mapTo(area->viewport(), QPoint(0, 0)), field->size());
		return area->viewport()->rect().contains(at);
	};
	QLineEdit *low = fields.at(9);
	low->setFocus();
	QVERIFY(in_view(low));
	sk_form_keyboard::set_in_use(true);
	QTRY_VERIFY(area->viewport()->height() < 500);
	QTRY_VERIFY(in_view(low));

	/* A text edit as tall as the window: the line being typed on. */
	QPlainTextEdit *tall = new QPlainTextEdit;
	tall->setPlainText(QStringLiteral("line\n").repeated(200));
	phone.form->dismiss();
	area->hide();
	phone.column->addWidget(tall);
	QCoreApplication::processEvents();
	QTextCursor cursor = tall->textCursor();
	cursor.movePosition(QTextCursor::Start);
	cursor.movePosition(QTextCursor::Down, QTextCursor::MoveAnchor, 25);
	tall->setTextCursor(cursor);
	const int before = tall->viewport()->height();
	QVERIFY(tall->cursorRect().bottom() < before);
	tall->setFocus();
	QVERIFY(phone.form->isVisible());
	QTRY_VERIFY(tall->viewport()->height() < before);
	QTRY_VERIFY(tall->viewport()->rect().contains(tall->cursorRect()));
}

/*
 * autoSipEnabled is what the fields ask before they bring up the system's
 * keyboard. Off in a window with a form keyboard, on in one without, and
 * the application's own again once the last form keyboard is gone.
 */
void softkeys_test::the_system_keyboard_stays_down_only_where_softkeys_is() {
	choice_restored restore;
	QVERIFY(qApp->autoSipEnabled());
	QLineEdit plain;
	{
		form_window phone;
		QLineEdit *edit = new QLineEdit;
		phone.column->addWidget(edit);
		QVERIFY(phone.show());
		edit->setFocus();
		QVERIFY(qApp->autoSipEnabled());
		sk_form_keyboard::set_in_use(true);
		QVERIFY(!qApp->autoSipEnabled());

		QVERIFY(focus_on(plain));
		QVERIFY(qApp->autoSipEnabled());

		/* A dialog with one of its own follows the choice made before it. */
		{
			form_window dialog(QSize(300, 400));
			QLineEdit *name = new QLineEdit;
			dialog.column->addWidget(name);
			QVERIFY(dialog.show());
			name->setFocus();
			QVERIFY(dialog.form->isVisible());
			QVERIFY(!phone.form->isVisible());
			QVERIFY(!qApp->autoSipEnabled());
		}

		phone.window.activateWindow();
		QVERIFY(QTest::qWaitForWindowActive(&phone.window));
		edit->setFocus();
		QVERIFY(!qApp->autoSipEnabled());
	}
	QVERIFY(qApp->autoSipEnabled());
}

/* Three fifths of the window at most, unless somebody dragged it taller. */
void softkeys_test::a_form_keyboard_leaves_room_on_a_phone_on_its_side() {
	choice_restored restore;
	form_window phone(QSize(700, 330));
	QLineEdit *edit = new QLineEdit;
	phone.column->addWidget(edit);
	phone.column->addStretch(1);
	QVERIFY(phone.show());
	sk_form_keyboard::set_in_use(true);
	edit->setFocus();
	QVERIFY(phone.form->isVisible());
	QTRY_COMPARE(phone.form->geometry().bottom(), phone.window.rect().bottom());
	QVERIFY2(phone.form->height() <= 330 * 3 / 5 + 20, qPrintable(QString::number(phone.form->height())));
	QVERIFY(edit->geometry().bottom() < phone.form->geometry().top());
	QCOMPARE(phone.form->keyboard()->style(), sk_catalog::STYLE_COMPACT);

	/* Turned upright, its keys are their own size again. */
	const int sideways = phone.form->height();
	phone.window.resize(400, 700);
	QTRY_VERIFY(phone.form->height() > sideways);

	/* The full keyboard where there is the width for it, and only there. */
	phone.form->set_style(sk_catalog::STYLE_FULL);
	QCOMPARE(phone.form->keyboard()->style(), sk_catalog::STYLE_COMPACT);
	phone.window.resize(900, 700);
	QTRY_COMPARE(phone.form->keyboard()->style(), sk_catalog::STYLE_FULL);
	phone.form->set_key_area_height(200);
	QTRY_COMPARE(phone.form->keyboard()->findChild<sk_key_cap *>()->parentWidget()->height(), 200);
}

/* A press through the window, where Qt keeps the pressed state, and its release. */
struct finger {
	QWindow *handle;
	QPoint at;

	finger(QWidget &window, const QWidget *key)
	    : handle(window.windowHandle()),
	      at(key->mapTo(&window, key->rect().center())) {
		QTest::mousePress(handle, Qt::LeftButton, Qt::NoModifier, at);
	}
	void lift() { QTest::mouseRelease(handle, Qt::LeftButton, Qt::NoModifier, at); }
};

void softkeys_test::a_form_keyboard_fits_beside_what_the_window_needs() {
	choice_restored restore;
	form_window phone;
	QWidget *content = new QWidget;
	content->setMinimumHeight(500);
	phone.column->addWidget(content);
	QLineEdit *edit = new QLineEdit(content);
	QVERIFY(phone.show());
	sk_form_keyboard::set_in_use(true);
	edit->setFocus();
	QVERIFY(phone.form->isVisible());
	QTest::qWait(50);

	/* A phone's window is the screen: here it grew by what did not fit. */
	QCOMPARE(phone.window.height(), 700);
	QVERIFY(phone.form->geometry().bottom() < 700);

	/* With a height somebody chose too, and their own size once there is room. */
	phone.form->set_key_area_height(300);
	QTest::qWait(50);
	QCOMPARE(phone.window.height(), 700);
	phone.form->set_key_area_height(0);
	content->setMinimumHeight(100);
	QTest::qWait(50);
	phone.window.resize(400, 701);
	QTest::qWait(50);
	QCOMPARE(button_labelled(*phone.form, QStringLiteral("q"))->height(), 48);
}

/*
 * What repeats under a finger, in a form: not Enter in a line, which opens
 * or accepts something, nor a key with a modifier armed for one key only.
 */
void softkeys_test::a_held_key_repeats_only_where_that_types() {
	choice_restored restore;
	form_window phone;
	QLineEdit *line = new QLineEdit;
	QPlainTextEdit *text = new QPlainTextEdit;
	phone.column->addWidget(line);
	phone.column->addWidget(text);
	int entered = 0;
	connect(line, &QLineEdit::returnPressed, &phone.window, [&] { ++entered; });
	QVERIFY(phone.show());
	sk_form_keyboard::set_in_use(true);
	line->setFocus();
	QVERIFY(phone.form->isVisible());
	QCoreApplication::processEvents();
	const auto key = [&](const char *label) { return button_labelled(*phone.form, QLatin1String(label)); };

	finger letter(phone.window, key("q"));
	QTRY_VERIFY(line->text().size() > 2);
	letter.lift();

	finger enter(phone.window, key("Enter"));
	QTest::qWait(700);
	QCOMPARE(entered, 0);
	enter.lift();
	QCOMPARE(entered, 1);

	/* Select all, armed for one key: no row of a over the selection. */
	const QString typed = line->text();
	key("Ctrl")->click();
	finger all(phone.window, key("a"));
	QTest::qWait(700);
	all.lift();
	QCOMPARE(line->text(), typed);
	QCOMPARE(line->selectedText(), typed);

	/* A new line is typing, and the key that just did not repeat does. */
	text->setFocus();
	finger lines(phone.window, key("Enter"));
	QTRY_VERIFY(text->blockCount() > 3);
	lines.lift();
}

/*
 * A held key whose repeat opens a dialog. The window under a modal dialog
 * hears no release, so the key was held for as long as the program ran.
 */
void softkeys_test::a_held_key_stops_at_the_dialog_it_opened() {
	choice_restored restore;
	form_window phone;
	QLineEdit *edit = new QLineEdit;
	phone.column->addWidget(edit);
	phone.column->addStretch(1);
	int opened = 0;
	QString typed_in_dialog;
	connect(edit, &QLineEdit::textEdited, &phone.window, [&] {
		if (++opened > 1) return;
		QDialog dialog(&phone.window);
		QVBoxLayout *rows = new QVBoxLayout(&dialog);
		QLineEdit *name = new QLineEdit;
		rows->addWidget(name);
		QTimer::singleShot(500, &dialog, &QDialog::reject);
		dialog.exec();
		typed_in_dialog = name->text();
	});
	QVERIFY(phone.show());
	sk_form_keyboard::set_in_use(true);
	edit->setFocus();
	QVERIFY(phone.form->isVisible());
	QCoreApplication::processEvents();

	QAbstractButton *letter = button_labelled(*phone.form, QStringLiteral("q"));
	finger held(phone.window, letter);
	QTRY_COMPARE(opened, 1);
	held.lift();
	QTest::qWait(200);
	QCOMPARE(typed_in_dialog, QString());
	QCOMPARE(edit->text(), QStringLiteral("q"));
	QVERIFY(!letter->isDown());
}

/* A completer's list is a popup, and a popup takes the next press. */
/*
 * The next letter goes down before the last thumb is up, which is how
 * anybody types at speed, and the first thumb is not always the first up.
 */
void softkeys_test::two_thumbs_typing_fast_lose_no_letter() {
	choice_restored restore;
	form_window phone;
	QLineEdit *edit = new QLineEdit;
	phone.column->addWidget(edit);
	phone.column->addStretch(1);
	QVERIFY(phone.show());
	sk_form_keyboard::set_in_use(true);
	edit->setFocus();
	QVERIFY(phone.form->isVisible());
	QCoreApplication::processEvents();
	hold_without_repeating(*phone.form);
	const auto key = [&](const char *label) {
		return button_labelled(*phone.form, QString::fromUtf8(label));
	};

	thumbs on{ phone.window, {} };
	on.press(0, key("q"));
	QCOMPARE(edit->text(), QString());
	on.press(1, key("w"));
	QCOMPARE(edit->text(), QStringLiteral("q"));
	on.lift(0);
	on.press(0, key("e"));
	QCOMPARE(edit->text(), QStringLiteral("qw"));

	/* The later finger up first: still in the order they went down. */
	on.lift(0);
	on.lift(1);
	QCOMPARE(edit->text(), QStringLiteral("qwe"));

	/* A letter still down as Shift goes down is not a capital. */
	on.press(0, key("r"));
	on.press(1, key("Shift"));
	on.lift(0);
	on.press(0, key("T"));
	on.lift(0);
	on.lift(1);
	QCOMPARE(edit->text(), QStringLiteral("qwerT"));
	QCOMPARE(phone.form->keyboard()->findChildren<sk_key_cap *>().isEmpty(), false);
	for (QAbstractButton *button : phone.form->findChildren<QAbstractButton *>()) {
		QVERIFY2(!button->isDown(), qPrintable(button->text()));
	}

	/* The page button, and a key of the page it turns to, as fast. */
	QAbstractButton *page = nullptr;
	for (sk_side_button *button : phone.form->findChildren<sk_side_button *>()) {
		if (button->objectName().isEmpty()) page = button;
	}
	QVERIFY(page);
	const QString before = phone.form->keyboard()->group_id();
	on.press(0, page);
	on.press(1, key("5"));
	on.lift(0);
	QVERIFY(phone.form->keyboard()->group_id() != before);
	on.lift(1);
	QCOMPARE(edit->text(), QStringLiteral("qwerT5"));
}

void softkeys_test::two_thumbs_type_past_a_list_of_completions() {
	choice_restored restore;
	form_window phone;
	QLineEdit *edit = new QLineEdit;
	edit->setCompleter(new QCompleter({ QStringLiteral("qwerty"), QStringLiteral("qwertz") }, edit));
	phone.column->addWidget(edit);
	phone.column->addStretch(1);
	QVERIFY(phone.show());
	sk_form_keyboard::set_in_use(true);
	edit->setFocus();
	QVERIFY(phone.form->isVisible());
	QCoreApplication::processEvents();
	hold_without_repeating(*phone.form);
	const auto key = [&](const char *label) {
		return button_labelled(*phone.form, QString::fromLatin1(label));
	};

	/* The list opens under the second finger, and stays while they go on. */
	thumbs on{ phone.window, {} };
	on.press(0, key("q"));
	on.press(1, key("w"));
	QTRY_VERIFY(QApplication::activePopupWidget());
	on.lift(0);
	on.press(0, key("e"));
	QTest::qWait(20);
	on.lift(1);
	on.press(1, key("r"));
	on.lift(0);
	on.lift(1);
	for (QAbstractButton *button : phone.form->findChildren<QAbstractButton *>()) {
		QVERIFY2(!button->isDown(), qPrintable(button->text()));
	}
	QCOMPARE(edit->text(), QStringLiteral("qwer"));
	QVERIFY(QApplication::activePopupWidget());
}

void softkeys_test::a_touch_taken_away_lets_go_past_a_list_too() {
	choice_restored restore;
	form_window phone;
	QLineEdit *edit = new QLineEdit;
	edit->setCompleter(new QCompleter({ QStringLiteral("qwerty"), QStringLiteral("qwertz") }, edit));
	phone.column->addWidget(edit);
	phone.column->addStretch(1);
	QVERIFY(phone.show());
	sk_form_keyboard::set_in_use(true);
	edit->setFocus();
	QVERIFY(phone.form->isVisible());
	QCoreApplication::processEvents();
	hold_without_repeating(*phone.form);
	button_labelled(*phone.form, QStringLiteral("q"))->click();
	QTRY_VERIFY(QApplication::activePopupWidget());

	/* The system says so with no finger named. */
	thumbs on{ phone.window, {} };
	QAbstractButton *key = button_labelled(*phone.form, QStringLiteral("t"));
	on.press(0, key);
	QVERIFY(key->isDown());
	QTouchEvent cancelled(QEvent::TouchCancel, thumbs::screen());
	QCoreApplication::sendEvent(phone.window.windowHandle(), &cancelled);
	QVERIFY(!key->isDown());
	QCOMPARE(edit->text(), QStringLiteral("q"));
	on.lift(0);
}

/*
 * Sending a letter may run an event loop, as opening a list of completions
 * does on Android, and the fingers go on in it: the second is lifted, or a
 * third comes down, before the second's key was ever pressed.
 */
void softkeys_test::a_finger_lifted_while_the_last_key_is_sent_lets_go() {
	choice_restored restore;
	form_window phone;
	QLineEdit *edit = new QLineEdit;
	phone.column->addWidget(edit);
	phone.column->addStretch(1);
	QVERIFY(phone.show());
	sk_form_keyboard::set_in_use(true);
	edit->setFocus();
	QVERIFY(phone.form->isVisible());
	QCoreApplication::processEvents();
	hold_without_repeating(*phone.form);
	const auto key = [&phone](const char *label) {
		return button_labelled(*phone.form, QString::fromLatin1(label));
	};

	thumbs on{ phone.window, {} };
	bool third = false;
	int nested = 0;
	connect(edit, &QLineEdit::textEdited, this, [&](const QString &text) {
		if (text != QLatin1String("a") || nested++) return;
		if (third) on.press(3, key("d"));
		else on.lift(2);
	});

	on.press(1, key("a"));
	on.press(2, key("s"));
	QCOMPARE(nested, 1);
	QCOMPARE(edit->text(), QStringLiteral("as"));
	QVERIFY(!key("s")->isDown());
	on.lift(1);
	QCOMPARE(edit->text(), QStringLiteral("as"));

	third = true;
	nested = 0;
	edit->clear();
	on.press(1, key("a"));
	on.press(2, key("s"));
	QCOMPARE(edit->text(), QStringLiteral("as"));
	on.lift(1);
	on.lift(2);
	on.lift(3);
	QCOMPARE(edit->text(), QStringLiteral("asd"));
	for (const char *label : { "a", "s", "d" }) QVERIFY(!key(label)->isDown());
}

/*
 * The dialog runs inside the Enter that opened it, whose touch Qt has not
 * finished with: the next finger of that number was let go of in the window
 * behind, and its key stayed down.
 */
void softkeys_test::a_dialog_opened_by_enter_types_with_its_own_keyboard() {
	choice_restored restore;
	form_window phone;
	QLineEdit *edit = new QLineEdit;
	phone.column->addWidget(edit);
	phone.column->addStretch(1);
	QVERIFY(phone.show());
	sk_form_keyboard::set_in_use(true);
	edit->setFocus();
	QVERIFY(phone.form->isVisible());
	QCoreApplication::processEvents();
	hold_without_repeating(*phone.form);

	bool next_finger = false;
	bool ready = false;
	QString typed;
	QStringList left_down;
	thumbs behind{ phone.window, {} };
	connect(edit, &QLineEdit::returnPressed, this, [&] {
		QDialog dialog(&phone.window);
		QVBoxLayout *column = new QVBoxLayout(&dialog);
		QLineEdit *name = new QLineEdit;
		column->addWidget(name);
		column->addStretch(1);
		sk_form_keyboard *form = new sk_form_keyboard(&dialog);
		column->addWidget(form);
		dialog.resize(400, 700);
		name->setFocus();

		QTimer::singleShot(0, &dialog, [&] {
			ready = QTest::qWaitForWindowActive(&dialog);
			if (next_finger) {
				behind.lift(2);
				behind.lift(1);
			}
			ready = ready && QTest::qWaitFor([form] { return form->isVisible(); });
			hold_without_repeating(*form);
			thumbs on{ dialog, {} };
			for (const char *letter : { "x", "y", "x" }) {
				on.press(1, button_labelled(*form, QString::fromLatin1(letter)));
				on.lift(1);
			}
			for (const QAbstractButton *key : form->findChildren<QAbstractButton *>()) {
				if (key->isDown()) left_down.append(key->text());
			}
			typed = name->text();
			dialog.accept();
		});
		dialog.exec();
	});

	behind.press(1, button_labelled(*phone.form, QStringLiteral("Enter")));
	behind.lift(1);
	QVERIFY(ready);
	QCOMPARE(typed, QStringLiteral("xyx"));
	QCOMPARE(left_down, QStringList());

	/* Enter sent because the next finger came down; both lift in there. */
	next_finger = true;
	ready = false;
	phone.window.activateWindow();
	edit->setFocus();
	QVERIFY(QTest::qWaitForWindowActive(&phone.window));
	QTRY_VERIFY(phone.form->isVisible());
	QCoreApplication::processEvents();
	behind.press(1, button_labelled(*phone.form, QStringLiteral("Enter")));
	behind.press(2, button_labelled(*phone.form, QStringLiteral("a")));
	QVERIFY(ready);
	QVERIFY2(typed.endsWith(QLatin1String("xyx")), qPrintable(typed));
	QCOMPARE(left_down, QStringList());
	QVERIFY(!button_labelled(*phone.form, QStringLiteral("a"))->isDown());
}

/* The last letter, then Send with the other thumb before the first lifts. */
void softkeys_test::a_tap_beside_the_keyboard_counts_with_a_thumb_on_a_key() {
	choice_restored restore;
	form_window phone;
	QLineEdit *edit = new QLineEdit;
	QLineEdit *second = new QLineEdit;
	QPushButton *send = new QPushButton(QStringLiteral("Send"));
	for (QWidget *widget : { static_cast<QWidget *>(edit), static_cast<QWidget *>(second),
	                         static_cast<QWidget *>(send) }) phone.column->addWidget(widget);
	phone.column->addStretch(1);
	send->setFocusPolicy(Qt::NoFocus);
	QVERIFY(phone.show());
	sk_form_keyboard::set_in_use(true);
	edit->setFocus();
	QVERIFY(phone.form->isVisible());
	QCoreApplication::processEvents();
	hold_without_repeating(*phone.form);
	QString sent;
	int clicks = 0;
	connect(send, &QPushButton::clicked, this, [&] { sent = edit->text(); ++clicks; });
	QAbstractButton *a = button_labelled(*phone.form, QStringLiteral("a"));

	thumbs on{ phone.window, {} };
	for (const bool key_first : { true, false }) {
		edit->clear();
		sent.clear();
		clicks = 0;
		on.press(1, a);
		on.press(2, send);
		QVERIFY(send->isDown());
		on.lift(key_first ? 1 : 2);
		on.lift(key_first ? 2 : 1);
		QCOMPARE(clicks, 1);
		QCOMPARE(sent, QStringLiteral("a"));
		QCOMPARE(edit->text(), QStringLiteral("a"));
		QVERIFY(!send->isDown());
	}

	/* And another field is gone to, with the letter in the one before. */
	edit->clear();
	on.press(1, a);
	on.press(2, second);
	on.lift(1);
	on.lift(2);
	QCOMPARE(edit->text(), QStringLiteral("a"));
	QCOMPARE(QApplication::focusWidget(), static_cast<QWidget *>(second));
	QTest::qWait(20);
	QVERIFY(phone.form->isVisible());
}

/* Qt had the mouse button down from then on, and it was waited for. */
void softkeys_test::a_field_let_go_of_among_keys_does_not_keep_the_keyboard() {
	choice_restored restore;
	form_window phone;
	QLineEdit *edit = new QLineEdit;
	QLineEdit *second = new QLineEdit;
	phone.column->addWidget(edit);
	phone.column->addWidget(second);
	phone.column->addStretch(1);
	QVERIFY(phone.show());
	sk_form_keyboard::set_in_use(true);
	edit->setFocus();
	QVERIFY(phone.form->isVisible());
	QCoreApplication::processEvents();
	hold_without_repeating(*phone.form);

	thumbs on{ phone.window, {} };
	on.press(1, second);
	on.press(2, button_labelled(*phone.form, QStringLiteral("a")));
	on.press(3, button_labelled(*phone.form, QStringLiteral("s")));
	on.lift(1);
	on.lift(2);
	on.lift(3);
	QCOMPARE(second->text(), QStringLiteral("as"));
	sk_form_keyboard::set_in_use(false);
	QTRY_VERIFY(!phone.form->isVisible());
}

/* The accent spent it, so Tab went forward and an arrow selected nothing. */
void softkeys_test::a_waiting_accent_leaves_shift_to_the_key() {
	layout_restored layout;
	QVERIFY(sk_set_keyboard_layout(QStringLiteral("es")));
	QLineEdit edit;
	QVERIFY(focus_on(edit));
	sk_focus_target target;
	sk_keyboard keyboard(&target);
	keyboard.set_prose(true);
	QVERIFY(keyboard.set_pages({ QStringLiteral("letters"), QStringLiteral("editing") }));
	keyboard.show();
	const QString acute(QChar(0x00b4));
	QAbstractButton *accent = button_labelled(keyboard, acute);
	QVERIFY(accent);

	accent->click();
	target.modifiers().cycle(SK_MOD_SHIFT);
	QVERIFY(keyboard.show_page(QStringLiteral("editing")));
	QAbstractButton *left = button_labelled(keyboard, QString(QChar(0x2190)));
	QVERIFY(left);
	left->click();
	QCOMPARE(edit.text(), QStringLiteral("'"));
	QCOMPARE(edit.selectedText(), edit.text());

	/* Hidden with one waiting, the keys are themselves again. */
	QVERIFY(keyboard.show_page(QStringLiteral("letters")));
	button_labelled(keyboard, acute)->click();
	QVERIFY(!button_labelled(keyboard, QStringLiteral("e")));
	keyboard.hide();
	keyboard.show();
	QVERIFY(button_labelled(keyboard, QStringLiteral("e")));
}

void softkeys_test::the_letters_stay_true_to_the_keys_in_every_language() {
	layout_restored layout;
	recording_target target;
	sk_keyboard keyboard(&target);
	keyboard.set_prose(true);

	/* Shift locked is Shift: a Turkish i has its dot in a capital too. */
	QVERIFY(sk_set_keyboard_layout(QStringLiteral("tr")));
	keyboard.follow_catalog();
	target.modifiers().cycle(SK_MOD_SHIFT);
	target.modifiers().cycle(SK_MOD_SHIFT);
	QVERIFY(button_labelled(keyboard, QString(QChar(0x0130))));
	QVERIFY(button_labelled(keyboard, QStringLiteral("I")));
	target.modifiers().cycle(SK_MOD_SHIFT);

	/* Ctrl+Q is the key Q is on, where Greek has a semicolon. */
	QVERIFY(sk_set_keyboard_layout(QStringLiteral("gr")));
	sk_set_latin_mode(false);
	keyboard.follow_catalog();
	target.modifiers().cycle(SK_MOD_CTRL);
	QAbstractButton *semicolon = button_labelled(keyboard, QStringLiteral(";"));
	QVERIFY(semicolon);
	target.texts.clear();
	semicolon->click();
	QCOMPARE(target.texts.size(), 1);
	QCOMPARE(target.texts.first().first, QStringLiteral("q"));
}

void softkeys_test::a_custom_layout_is_judged_and_kept() {
	layout_restored layout;
	QString why;

	/* The same answer whichever half is showing. */
	for (const bool latin : { true, false }) {
		sk_set_latin_mode(latin);
		QVERIFY2(sk_set_custom_layout(QStringLiteral("Mine"),
		                              sk_shipped_layout_slots(QStringLiteral("ru")), &why),
		         qPrintable(why));
		QCOMPARE(sk_latin_mode(), latin);
	}

	/* A place left out is a gap, and no key that types a NUL. */
	QList<sk_custom_slot_t> rows = sk_shipped_layout_slots(QStringLiteral("se"));
	for (int i = rows.size() - 1; i >= 0; --i) {
		if (rows.at(i).slot == QLatin1String("AD11")) rows.removeAt(i);
		else if (rows.at(i).slot == QLatin1String("AC10")) rows[i].level[0].clear();
	}
	QVERIFY2(sk_set_custom_layout(QStringLiteral("Mine"), rows, &why), qPrintable(why));
	for (const sk_catalog::style_t style : { sk_catalog::STYLE_COMPACT, sk_catalog::STYLE_FULL }) {
		for (const sk_group_t &group : sk_catalog::instance().all(style)) {
			for (const QList<sk_key_t> &row : group.rows) {
				for (const sk_key_t &key : row) {
					if (key.kind == sk_key_t::TEXT) QVERIFY2(key.value != 0, qPrintable(key.label));
				}
			}
		}
	}

	/* Chosen, so the language's does not come back with the next window. */
	sk_follow_languages({ QStringLiteral("de-DE") });
	QCOMPARE(sk_keyboard_layout(), QStringLiteral("custom"));
}

void softkeys_test::a_custom_row_has_function_keys_and_shows_when_edited() {
	const QString first = QStringLiteral("esc tab ctrl alt left down up right gap f1 f12");
	const QList<sk_key_t> keys = sk_parse_key_row(first);
	QCOMPARE(keys.size(), 11);
	QCOMPARE(keys.last().value, int(Qt::Key_F12));
	QCOMPARE(sk_key_row_spec(keys), first);

	sk_key_row_catalog &catalog = sk_key_row_catalog::instance();
	const QList<sk_key_t> before = catalog.by_id(QStringLiteral("custom"))->keys;
	QVERIFY(catalog.set_custom(keys));
	recording_target target;
	sk_key_row row(&target);
	row.set_layout(QStringLiteral("custom"));
	QVERIFY(button_labelled(row, QStringLiteral("F1")));
	const int children = row.findChildren<QWidget *>().size();

	QVERIFY(catalog.set_custom(sk_parse_key_row(QStringLiteral("esc tab ctrl alt left down up right gap f2 f3"))));
	row.set_layout(QStringLiteral("custom"));
	QVERIFY(button_labelled(row, QStringLiteral("F2")));
	QVERIFY(!button_labelled(row, QStringLiteral("F1")));
	QCOMPARE(row.findChildren<QWidget *>().size(), children);
	catalog.set_custom(before);
}

/* Hidden, or given to another target, under a finger: it types nothing. */
void softkeys_test::a_key_let_go_of_under_one_finger_stays_let_go() {
	recording_target first;
	recording_target second;
	QWidget window;
	QVBoxLayout *column = new QVBoxLayout(&window);
	sk_keyboard *keyboard = new sk_keyboard(&first, &window);
	column->addWidget(keyboard);
	window.resize(400, 400);
	window.show();
	QVERIFY(QTest::qWaitForWindowExposed(&window));
	hold_without_repeating(*keyboard);

	thumbs on{ window, {} };
	on.press(0, button_labelled(*keyboard, QStringLiteral("q")));
	keyboard->set_target(&second);
	on.lift(0);
	QVERIFY(first.texts.isEmpty());
	QVERIFY(second.texts.isEmpty());

	QAbstractButton *held = button_labelled(*keyboard, QStringLiteral("w"));
	on.press(0, held);
	QVERIFY(held->isDown());
	keyboard->hide();
	QVERIFY(!held->isDown());
	on.lift(0);
	QVERIFY(second.texts.isEmpty());
}

void softkeys_test::a_finger_that_drifts_off_a_keys_edge_still_types() {
	recording_target target;
	sk_keyboard keyboard(&target);
	keyboard.resize(400, 300);
	keyboard.show();
	QVERIFY(QTest::qWaitForWindowExposed(&keyboard));
	hold_without_repeating(keyboard);
	QAbstractButton *key = button_labelled(keyboard, QStringLiteral("g"));
	const auto drag = [&](const QPoint &to) {
		QTest::mousePress(key, Qt::LeftButton, Qt::NoModifier, key->rect().center());
		QTest::mouseMove(key, to);
		QTest::mouseRelease(key, Qt::LeftButton, Qt::NoModifier, to);
	};

	drag(QPoint(key->rect().right() + 6, key->rect().center().y()));
	QCOMPARE(target.texts.size(), 1);

	/* Further is changing one's mind, as on any button. */
	drag(QPoint(key->rect().right() + 20, key->rect().center().y()));
	QCOMPARE(target.texts.size(), 1);

	/* And letting go of a finger is never a press, edge or not. */
	thumbs on{ keyboard, {} };
	on.press(0, key);
	QVERIFY(key->isDown());
	keyboard.set_target(nullptr);
	QVERIFY(!key->isDown());
	QCOMPARE(target.texts.size(), 1);
	on.lift(0);
}

void softkeys_test::a_cell_being_edited_stays_in_view() {
	choice_restored restore;
	form_window phone;
	QTableWidget *table = new QTableWidget(30, 2);
	phone.column->addWidget(table);
	QVERIFY(phone.show());
	QCoreApplication::processEvents();

	/* The lowest whole row there is before the keyboard takes its room. */
	const int row = table->rowAt(table->viewport()->height() - 1) - 1;
	QVERIFY(row > 5);
	table->setCurrentCell(row, 0);
	sk_form_keyboard::set_in_use(true);
	table->editItem(table->item(row, 0) ? table->item(row, 0) : [&] {
		QTableWidgetItem *item = new QTableWidgetItem;
		table->setItem(row, 0, item);
		return item;
	}());
	QTRY_VERIFY(phone.form->isVisible());
	QTest::qWait(50);

	QLineEdit *editor = table->viewport()->findChild<QLineEdit *>();
	QVERIFY(editor);
	QVERIFY(editor->hasFocus());
	QVERIFY2(table->viewport()->rect().contains(editor->geometry().center()),
	         qPrintable(QString::number(editor->geometry().center().y())));
	button_labelled(*phone.form, QStringLiteral("q"))->click();
	QCOMPARE(editor->text(), QStringLiteral("q"));
}

void softkeys_test::a_form_types_every_letter_of_its_language_data() {
	QTest::addColumn<QString>("layout");
	QTest::addColumn<QString>("letters");

	/* The small letters past a to z; the capitals are asked of each too. */
	const QList<QPair<QString, QString>> languages = {
		{ QStringLiteral("se"), QString::fromUtf8("\u00e5\u00e4\u00f6\u00e9") },
		{ QStringLiteral("no"), QString::fromUtf8("\u00e6\u00f8\u00e5\u00e9\u00e8\u00ea\u00f3\u00f2\u00f4\u00e0") },
		{ QStringLiteral("dk"), QString::fromUtf8("\u00e6\u00f8\u00e5\u00e9") },
		{ QStringLiteral("fi"), QString::fromUtf8("\u00e5\u00e4\u00f6\u00e9\u0161\u017e") },
		{ QStringLiteral("nl"), QString::fromUtf8("\u00e9\u00e8\u00eb\u00ea\u00ef\u00f3\u00f6\u00fc\u00ed") },
		{ QStringLiteral("es"), QString::fromUtf8("\u00e1\u00e9\u00ed\u00f3\u00fa\u00fc\u00f1") },
		{ QStringLiteral("pt"), QString::fromUtf8("\u00e3\u00f5\u00e2\u00ea\u00f4\u00e1\u00e9\u00ed\u00f3\u00fa\u00e0\u00e7") },
		{ QStringLiteral("ch"), QString::fromUtf8("\u00e4\u00f6\u00fc\u00e9\u00e8\u00e0\u00e2\u00ea\u00ee\u00f4\u00fb\u00eb\u00ef") },
		{ QStringLiteral("pl"), QString::fromUtf8("\u0105\u0107\u0119\u0142\u0144\u00f3\u015b\u017a\u017c") },
		{ QStringLiteral("de"), QString::fromUtf8("\u00e4\u00f6\u00fc\u00df\u00e9") },
		{ QStringLiteral("fr"), QString::fromUtf8("\u00e2\u00ea\u00ee\u00f4\u00fb\u00eb\u00ef\u00fc\u00e9\u00e8\u00e0\u00e7\u00f9") },
		{ QStringLiteral("be"), QString::fromUtf8("\u00e2\u00ea\u00ee\u00f4\u00fb\u00eb\u00ef\u00fc\u00e9\u00e8\u00e0\u00e7\u00f9") },
		{ QStringLiteral("it"), QString::fromUtf8("\u00e0\u00e8\u00e9\u00ec\u00f2\u00f9") },
		{ QStringLiteral("cz"), QString::fromUtf8("\u00e1\u010d\u010f\u00e9\u011b\u00ed\u0148\u00f3\u0159\u0161\u0165\u00fa\u016f\u00fd\u017e") },
		{ QStringLiteral("sk"), QString::fromUtf8("\u00e1\u00e4\u010d\u010f\u00e9\u00ed\u013a\u013e\u0148\u00f3\u00f4\u0155\u0161\u0165\u00fa\u00fd\u017e") },
		{ QStringLiteral("is"), QString::fromUtf8("\u00e1\u00e9\u00ed\u00f3\u00fa\u00fd\u00f0\u00fe\u00e6\u00f6") },
		{ QStringLiteral("hu"), QString::fromUtf8("\u00e1\u00e9\u00ed\u00f3\u00f6\u0151\u00fa\u00fc\u0171") },
		{ QStringLiteral("gr"), QString::fromUtf8("\u03ac\u03ad\u03ae\u03af\u03cc\u03cd\u03ce\u03ca\u03cb\u0390\u03b0\u03b1\u03c9") },
	};
	for (const auto &language : languages) {
		QTest::addRow("%s", qPrintable(language.first)) << language.first << language.second;
	}
}

/*
 * By what the keys send and compose, at every level, on the compact pages a
 * form has and on the full keyboard.
 */
void softkeys_test::a_form_types_every_letter_of_its_language() {
	QFETCH(QString, layout);
	QFETCH(QString, letters);
	layout_restored restore;
	QVERIFY(sk_set_keyboard_layout(layout));
	if (!sk_layout_has_latin()) sk_set_latin_mode(false);

	const QStringList pages = { QStringLiteral("letters"), QStringLiteral("editing"),
	                            QStringLiteral("numbers") };
	const sk_catalog &catalog = sk_catalog::instance();
	QStringList compact_ids;
	for (const bool full : { false, true }) {
		const QList<sk_group_t> groups = full ? catalog.all(sk_catalog::STYLE_FULL)
		                                      : catalog.compact_groups(pages, true);
		QSet<QChar> plain;
		QString accents;
		for (const sk_group_t &group : groups) {
			if (!full) compact_ids.append(group.id);
			int width = -1;
			for (const QList<sk_key_t> &row : group.rows) {
				int columns = 0;
				for (const sk_key_t &key : row) {
					columns += key.span;
					if (key.kind != sk_key_t::TEXT) continue;
					for (int level = 0; level < 4; ++level) {
						const QChar at = sk_keyboard_char(key, level & 1, level & 2);
						if (sk_key_is_accent(key, level & 1, level & 2)) accents.append(at);
						else plain.insert(at);
					}
					plain.insert(QChar(uint(key.value)).toUpper());   /* Shift locked */
				}
				QCOMPARE(columns, group.columns);
				width = columns;
			}
			QVERIFY(width > 0);
		}

		QSet<QChar> typed = plain;
		for (const QChar one : std::as_const(accents)) {
			for (const QChar base : std::as_const(plain)) {
				typed.insert(sk_accented(QString(one), base));
				for (const QChar two : std::as_const(accents)) {
					if (one != two) typed.insert(sk_accented(QString(one) + two, base));
				}
			}
		}
		QString missing;
		for (const QChar letter : std::as_const(letters)) {
			if (!typed.contains(letter)) missing.append(letter);
			const QChar capital = letter.toUpper();
			if (!typed.contains(capital)) missing.append(capital);
		}
		QVERIFY2(missing.isEmpty(), qPrintable((full ? "full: " : "compact: ") + missing));

		/* And the plain characters a program or an address is written in. */
		for (ushort c = 0x21; c < 0x7f; ++c) {
			const bool there = typed.contains(QChar(c)) || accents.contains(QChar(c));
			if (sk_layout_has_latin()) QVERIFY2(there, qPrintable(QString(QChar(c))));
		}
	}

	/* No page more than a terminal has, but for the circumflex of the Swiss. */
	bool had = layout == QStringLiteral("ch");
	for (const sk_group_t &group : catalog.compact_groups(pages)) had = had || group.id == QStringLiteral("outer");
	QVERIFY(had || !compact_ids.contains(QStringLiteral("outer")));
}

void softkeys_test::an_accent_waits_for_its_letter() {
	choice_restored restore;
	layout_restored layout;
	form_window phone;
	QLineEdit *edit = new QLineEdit;
	QLineEdit *other = new QLineEdit;
	phone.column->addWidget(edit);
	phone.column->addWidget(other);
	phone.column->addStretch(1);
	QVERIFY(sk_set_keyboard_layout(QStringLiteral("es")));
	QVERIFY(phone.show());
	sk_form_keyboard::set_in_use(true);
	edit->setFocus();
	QVERIFY(phone.form->isVisible());
	const auto tap = [&](const char *label) {
		QAbstractButton *key = button_labelled(*phone.form, QString::fromUtf8(label));
		if (!key) qWarning("no key %s", label);
		else key->click();
	};

	/* The keys show what they would type, and the accent is not a quote. */
	tap("\u00b4");
	QCOMPARE(edit->text(), QString());
	QVERIFY(button_labelled(*phone.form, QString(QChar(0x00e1))));
	tap("\u00e1");
	QCOMPARE(edit->text(), QString(QChar(0x00e1)));
	QVERIFY(button_labelled(*phone.form, QStringLiteral("a")));

	/* A capital, the accent on Shift, and both. */
	tap("\u00b4"); tap("Shift"); tap("\u00c9");
	tap("Shift"); tap("\u00a8"); tap("\u00fc");
	QCOMPARE(edit->text(), QStringLiteral("\u00e1\u00c9\u00fc"));

	/* Alone: with the space bar, or twice. No letter takes it: both. */
	edit->clear();
	tap("\u00b4"); tap("space");
	tap("\u00b4"); tap("\u00b4");
	tap("\u00b4"); tap("t");
	QCOMPARE(edit->text(), QStringLiteral("'''t"));

	/* Backspace takes back the accent and not the letter before it. */
	tap("\u00b4"); tap("Bksp"); tap("a");
	QCOMPARE(edit->text(), QStringLiteral("'''ta"));

	/* It was for this field and is not for the next. */
	tap("\u00b4");
	other->setFocus();
	tap("a");
	QCOMPARE(other->text(), QStringLiteral("a"));

	/* Shift locked gives a capital where Shift gives another character. */
	QVERIFY(sk_set_keyboard_layout(QStringLiteral("it")));
	edit->setFocus();
	edit->clear();
	tap("Shift"); tap("Shift");
	tap("\u00c8");
	tap("Shift");
	QCOMPARE(edit->text(), QString(QChar(0x00c8)));
}

void softkeys_test::a_terminals_quotes_are_typed_at_once() {
	layout_restored layout;
	QVERIFY(sk_set_keyboard_layout(QStringLiteral("es")));
	recording_target target;
	sk_keyboard keyboard(&target);
	QAbstractButton *quote = button_labelled(keyboard, QStringLiteral("'"));
	QVERIFY(quote);
	quote->click();
	QCOMPARE(target.texts.size(), 1);
	QCOMPARE(target.texts.first().first, QStringLiteral("'"));
}

void softkeys_test::a_form_has_its_comma_and_full_stop_with_the_letters() {
	choice_restored restore;
	layout_restored layout;
	form_window phone;
	QLineEdit *edit = new QLineEdit;
	phone.column->addWidget(edit);
	QVERIFY(phone.show());
	sk_form_keyboard::set_in_use(true);
	edit->setFocus();
	const auto tap = [&phone](const QString &label) {
		QAbstractButton *key = button_labelled(*phone.form, label);
		if (key) key->click();
		return key != nullptr;
	};

	for (const char *id : { "us-intl", "fr", "gr", "ru" }) {
		QVERIFY(sk_set_keyboard_layout(QString::fromLatin1(id)));
		sk_set_latin_mode(false);
		phone.form->findChild<sk_keyboard *>()->follow_catalog();
		edit->clear();
		QVERIFY2(tap(QStringLiteral(",")) && tap(QStringLiteral(".")), id);
		QVERIFY(tap(QStringLiteral("Shift")));
		QVERIFY2(tap(QStringLiteral("?")), id);
		QVERIFY(tap(QStringLiteral("Shift")));
		QVERIFY2(tap(QStringLiteral("!")), id);
		QCOMPARE(edit->text(), QStringLiteral(",.?!"));
	}

	/* A terminal keeps its Esc, and a form has one a page away. */
	QVERIFY(!button_labelled(*phone.form, QStringLiteral("Esc")));
	phone.form->findChild<sk_keyboard *>()->show_page(QStringLiteral("editing"));
	QVERIFY(button_labelled(*phone.form, QStringLiteral("Esc")));
	for (const sk_group_t &group : sk_catalog::instance().all(sk_catalog::STYLE_COMPACT)) {
		QCOMPARE(group.rows.last().at(2).value, int(Qt::Key_Escape));
	}
}

void softkeys_test::a_page_that_goes_away_leaves_the_letters() {
	layout_restored layout;
	QVERIFY(sk_set_keyboard_layout(QStringLiteral("ru")));
	sk_set_latin_mode(false);
	recording_target target;
	sk_keyboard keyboard(&target);
	QVERIFY(keyboard.show_page(QStringLiteral("outer")));
	keyboard.findChild<QAbstractButton *>(QStringLiteral("keyboard-script"))->click();
	QCOMPARE(keyboard.group_id(), QStringLiteral("letters"));
	QVERIFY(!keyboard.findChildren<sk_key_cap *>().isEmpty());
}

void softkeys_test::a_form_keyboard_leaves_with_a_menu_button() {
	choice_restored restore;
	form_window phone;
	QLineEdit *edit = new QLineEdit;
	QPushButton *more = new QPushButton(QStringLiteral("More"));
	QMenu menu;
	menu.addAction(QStringLiteral("One"));
	more->setMenu(&menu);
	phone.column->addWidget(edit);
	phone.column->addWidget(more);
	phone.column->addStretch(1);
	QVERIFY(phone.show());
	sk_form_keyboard::set_in_use(true);
	edit->setFocus();
	QVERIFY(phone.form->isVisible());

	connect(&menu, &QMenu::aboutToShow, &menu, [&menu] {
		QTimer::singleShot(100, &menu, [&menu] { menu.close(); });
	});
	QTest::mousePress(more, Qt::LeftButton);
	more->setFocus();
	QTRY_VERIFY(!menu.isVisible());
	QTest::mouseRelease(more, Qt::LeftButton);
	QTRY_VERIFY(!phone.form->isVisible());
}

void softkeys_test::a_field_made_editable_gets_the_keyboard() {
	choice_restored restore;
	form_window phone;
	QPlainTextEdit *note = new QPlainTextEdit;
	note->setReadOnly(true);
	QLineEdit *line = new QLineEdit;
	phone.column->addWidget(note);
	phone.column->addWidget(line);
	QVERIFY(phone.show());
	sk_form_keyboard::set_in_use(true);
	note->setFocus();
	QCoreApplication::processEvents();
	QVERIFY(!phone.form->isVisible());
	note->setReadOnly(false);
	QTRY_VERIFY(phone.form->isVisible());
	note->setReadOnly(true);
	QTRY_VERIFY(!phone.form->isVisible());

	/* Hints have no event; the next tap on the field finds them. */
	line->setFocus();
	QVERIFY(phone.form->isVisible());
	line->setInputMethodHints(Qt::ImhDigitsOnly);
	QTest::mouseClick(line, Qt::LeftButton);
	QTRY_COMPARE(phone.form->keyboard()->group_id(), QStringLiteral("numbers"));
}

void softkeys_test::a_number_keeps_its_page_as_the_window_turns() {
	choice_restored restore;
	form_window phone(QSize(900, 700));
	phone.form->set_style(sk_catalog::STYLE_FULL);
	QSpinBox *count = new QSpinBox;
	phone.column->addWidget(count);
	phone.column->addStretch(1);
	QVERIFY(phone.show());
	sk_form_keyboard::set_in_use(true);
	count->setFocus();
	QVERIFY(phone.form->isVisible());
	QCOMPARE(phone.form->keyboard()->style(), sk_catalog::STYLE_FULL);
	phone.window.resize(400, 900);
	QTRY_COMPARE(phone.form->keyboard()->style(), sk_catalog::STYLE_COMPACT);
	QCOMPARE(phone.form->keyboard()->group_id(), QStringLiteral("numbers"));
}

void softkeys_test::shift_and_tab_go_back_in_a_table() {
	QTableWidget table(2, 3);
	for (int column = 0; column < 3; ++column) table.setItem(0, column, new QTableWidgetItem);
	table.show();
	table.activateWindow();
	QVERIFY(QTest::qWaitForWindowActive(&table));
	table.setCurrentCell(0, 1);
	table.editItem(table.item(0, 1));
	sk_focus_target target;
	target.modifiers().cycle(SK_MOD_SHIFT);
	target.key(Qt::Key_Tab, SK_MOD_NONE);
	QCOMPARE(table.currentColumn(), 0);
	target.key(Qt::Key_Tab, SK_MOD_NONE);
	QCOMPARE(table.currentColumn(), 1);
}

void softkeys_test::ctrl_is_about_the_key_in_any_script() {
	layout_restored layout;
	QVERIFY(sk_set_keyboard_layout(QStringLiteral("ru")));
	sk_set_latin_mode(false);
	recording_target target;
	sk_keyboard keyboard(&target);
	target.modifiers().cycle(SK_MOD_CTRL);
	button_labelled(keyboard, QString(QChar(0x044f)))->click();
	QCOMPARE(target.texts.size(), 1);
	QCOMPARE(target.texts.first().first, QStringLiteral("z"));
	button_labelled(keyboard, QString(QChar(0x044f)))->click();
	QCOMPARE(target.texts.last().first, QString(QChar(0x044f)));
}

void softkeys_test::a_list_of_completions_takes_no_key_from_the_keyboard() {
	choice_restored restore;
	form_window phone;
	QLineEdit *edit = new QLineEdit;
	edit->setCompleter(new QCompleter({ QStringLiteral("qwerty"), QStringLiteral("qwertz") }, edit));
	phone.column->addWidget(edit);
	phone.column->addStretch(1);
	QVERIFY(phone.show());
	sk_form_keyboard::set_in_use(true);
	edit->setFocus();
	QVERIFY(phone.form->isVisible());
	QCoreApplication::processEvents();
	hold_without_repeating(*phone.form);

	QWindow *handle = phone.window.windowHandle();
	for (const char *letter : { "q", "w", "e", "r" }) {
		QAbstractButton *key = button_labelled(*phone.form, QString::fromLatin1(letter));
		QVERIFY(key);
		const QPoint at = key->mapTo(&phone.window, key->rect().center());
		QTest::mousePress(handle, Qt::LeftButton, Qt::NoModifier, at);
		QTest::mouseRelease(handle, Qt::LeftButton, Qt::NoModifier, at);
		QTest::qWait(50);
		QVERIFY2(QApplication::activePopupWidget(), letter);
	}
	QCOMPARE(edit->text(), QStringLiteral("qwer"));

	/* Held until it has repeated with the list open, and let go of then. */
	QAbstractButton *erase = button_labelled(*phone.form, QStringLiteral("Bksp"));
	sk_set_key_repeat(erase);
	const QPoint at = erase->mapTo(&phone.window, erase->rect().center());
	QTest::mousePress(handle, Qt::LeftButton, Qt::NoModifier, at);
	QTRY_COMPARE(edit->text(), QString());
	QTest::mouseRelease(handle, Qt::LeftButton, Qt::NoModifier, at);
	QVERIFY(!erase->isDown());

	/* A press in the list itself is the list's: it completes the word. */
	button_labelled(*phone.form, QStringLiteral("q"))->click();
	QTRY_VERIFY(QApplication::activePopupWidget());
	QAbstractItemView *list = qobject_cast<QAbstractItemView *>(QApplication::activePopupWidget());
	QVERIFY(list);
	const QPoint second = list->visualRect(list->model()->index(1, 0)).center();
	const QPoint global = list->viewport()->mapToGlobal(second);
	QTest::mouseClick(handle, Qt::LeftButton, Qt::NoModifier, phone.window.mapFromGlobal(global));
	QCOMPARE(edit->text(), QStringLiteral("qwertz"));

	/* Also where the list hangs over the keys: what is on top is pressed. */
	edit->clear();
	phone.column->insertStretch(0, 1);
	phone.column->itemAt(2)->spacerItem()->changeSize(0, 0);
	phone.column->invalidate();
	phone.column->setStretch(2, 0);
	QCoreApplication::processEvents();
	button_labelled(*phone.form, QStringLiteral("q"))->click();
	QTRY_VERIFY(QApplication::activePopupWidget());
	const QPoint over = list->viewport()->mapToGlobal(list->visualRect(list->model()->index(1, 0)).center());
	const QPoint in_window = phone.window.mapFromGlobal(over);
	QVERIFY(phone.form->geometry().contains(in_window));
	QTest::mouseClick(handle, Qt::LeftButton, Qt::NoModifier, in_window);
	QCOMPARE(edit->text(), QStringLiteral("qwertz"));
}

void softkeys_test::the_editing_page_cuts_pastes_undoes_and_selects() {
	pages_restored restore;
	QVERIFY(sk_set_compact_pages({ QStringLiteral("letters"), QStringLiteral("editing") }));

	QLineEdit edit;
	edit.setText(QStringLiteral("hello world"));
	QVERIFY(focus_on(edit));
	sk_focus_target target;
	sk_keyboard keyboard(&target);
	keyboard.set_style(sk_catalog::STYLE_COMPACT);
	const int page = sk_catalog::instance().index_of(QStringLiteral("editing"),
	                                                 sk_catalog::STYLE_COMPACT);
	QVERIFY(page >= 0);
	keyboard.set_group(page);

	auto press = [&](const char *label) {
		QAbstractButton *button = button_labelled(keyboard, QString::fromUtf8(label));
		if (!button) QTest::qFail(qPrintable(QStringLiteral("no key labelled %1").arg(QString::fromUtf8(label))), __FILE__, __LINE__);
		else button->click();
	};

	QApplication::clipboard()->clear();
	press("All");
	press("Cut");
	QCOMPARE(edit.text(), QString());
	QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("hello world"));

	press("Paste");
	press("Paste");
	QCOMPARE(edit.text(), QStringLiteral("hello worldhello world"));
	press("Undo");
	QCOMPARE(edit.text(), QStringLiteral("hello world"));
	press("Redo");
	QCOMPARE(edit.text(), QStringLiteral("hello worldhello world"));

	/* Shift armed over a word jump selects the word. */
	edit.setText(QStringLiteral("hello world"));
	press("Hom");
	press("Shift");
	press("\u00bb");
	QVERIFY2(edit.selectedText().startsWith(QStringLiteral("hello")),
	         qPrintable(edit.selectedText()));
	QVERIFY(!edit.selectedText().contains(QStringLiteral("world")));

	press("Copy");
	QCOMPARE(QApplication::clipboard()->text(), edit.selectedText());
}

void softkeys_test::pages_are_the_applications_choice() {
	pages_restored restore;
	const QStringList before = sk_compact_pages();
	QString why;

	QVERIFY(!sk_set_compact_pages({ QStringLiteral("editing") }, &why));
	QVERIFY(why.contains(QStringLiteral("letters")));
	QVERIFY(!sk_set_compact_pages({ QStringLiteral("letters"), QStringLiteral("edit") }, &why));
	QVERIFY(why.contains(QStringLiteral("edit")));
	QVERIFY(!sk_set_compact_pages({ QStringLiteral("letters"), QStringLiteral("letters") }, &why));
	QCOMPARE(sk_compact_pages(), before);

	const QStringList every = sk_compact_page_ids();
	QVERIFY(sk_set_compact_pages(every));
	QStringList built;
	for (const sk_group_t &page : sk_catalog::instance().all(sk_catalog::STYLE_COMPACT)) {
		built.append(page.id);

		/* Every row fills its grid: a short one puts each key after
		 * the mistake in the wrong column. */
		for (const QList<sk_key_t> &row : page.rows) {
			int columns = 0;
			for (const sk_key_t &key : row) columns += key.span;
			QCOMPARE(columns, page.columns);
		}
		QCOMPARE(page.rows.size(), sk_catalog::instance().all(sk_catalog::STYLE_COMPACT).first().rows.size());
	}
	QCOMPARE(built.mid(0, every.size()), every);
}

void softkeys_test::a_half_header_sits_above_the_keys_and_survives_a_rebuild() {
	recording_target target;
	sk_keyboard keyboard(&target);
	keyboard.set_style(sk_catalog::STYLE_SPLIT);

	/* The halves outside the keyboard, where an application puts them. */
	QWidget window;
	QHBoxLayout *row = new QHBoxLayout(&window);
	row->addWidget(keyboard.half(0));
	row->addWidget(keyboard.half(1));
	window.resize(800, 400);
	window.show();
	keyboard.show();
	QVERIFY(QTest::qWaitForWindowExposed(&window));

	QPointer<QLabel> status = new QLabel(QStringLiteral("connected"));
	keyboard.half_header(0)->layout()->addWidget(status);
	QCoreApplication::processEvents();

	/* A page change empties the grids; the header is not the grid's. */
	keyboard.set_group(1);
	QCoreApplication::processEvents();
	QTest::qWait(1);
	QVERIFY2(status, "a rebuild deleted what the application put in the header");
	QVERIFY(status->isVisible());

	const QList<sk_key_cap *> caps = keyboard.half(0)->findChildren<sk_key_cap *>();
	QVERIFY(!caps.isEmpty());
	int top = INT_MAX;
	for (const sk_key_cap *cap : caps) top = qMin(top, cap->mapTo(&window, QPoint(0, 0)).y());
	const int status_bottom = status->mapTo(&window, QPoint(0, status->height())).y();
	QVERIFY2(status_bottom <= top, qPrintable(QStringLiteral("the header ends at %1, the keys start at %2")
	                                               .arg(status_bottom).arg(top)));
}

namespace {

/* The ids the side button walks, from where the keyboard is, once round. */
QStringList walked(sk_keyboard &keyboard) {
	QStringList ids;
	keyboard.set_group(0);
	do {
		ids.append(keyboard.group_id());
		keyboard.group_button()->click();
	} while (keyboard.group() != 0 && ids.size() < 10);
	return ids;
}

} /* namespace */

/*
 * Two keyboards in one application, a terminal's and a form's, each
 * walking its own pages -- and neither moved by the other or by the
 * application-wide default.
 */
void softkeys_test::a_keyboard_walks_its_own_pages() {
	pages_restored restore;
	recording_target target;
	sk_keyboard form(&target);
	sk_keyboard terminal(&target);

	const QStringList chosen = { QStringLiteral("letters"), QStringLiteral("editing"),
	                             QStringLiteral("numbers") };
	QVERIFY(form.set_pages(chosen));
	QCOMPARE(walked(form).mid(0, chosen.size()), chosen);
	QCOMPARE(walked(terminal), sk_compact_pages());

	QString why;
	QVERIFY(!form.set_pages({ QStringLiteral("editing") }, &why));
	QVERIFY(why.contains(QStringLiteral("letters")));
	QCOMPARE(form.pages(), chosen);

	QVERIFY(sk_set_compact_pages({ QStringLiteral("letters"), QStringLiteral("terminal") }));
	terminal.rebuild_keys();
	form.rebuild_keys();
	/* Without the numbers page the fourth one may follow; it is not chosen. */
	QCOMPARE(walked(terminal).mid(0, 2), QStringList({ QStringLiteral("letters"), QStringLiteral("terminal") }));
	QCOMPARE(walked(form).mid(0, chosen.size()), chosen);

	/* And empty goes back to the default. */
	QVERIFY(form.set_pages({}));
	QCOMPARE(walked(form), walked(terminal));
}

/* Through the accessibility interface, which falls back to a button's text. */
void softkeys_test::a_screen_reader_is_told_what_a_glyph_does() {
	recording_target target;
	sk_keyboard keyboard(&target);
	QVERIFY(keyboard.set_pages({ QStringLiteral("letters"), QStringLiteral("editing") }));
	const auto said = [](QObject *widget) {
		QAccessibleInterface *about = QAccessible::queryAccessibleInterface(widget);
		return about ? about->text(QAccessible::Name) : QString();
	};
	QCOMPARE(said(keyboard.group_button()), QStringLiteral("Show page: Editing"));
	QCOMPARE(said(button_labelled(keyboard, QStringLiteral("q"))), QStringLiteral("q"));

	QVERIFY(keyboard.show_page(QStringLiteral("editing")));
	for (const sk_key_cap *key : keyboard.findChildren<sk_key_cap *>()) {
		const QString name = said(const_cast<sk_key_cap *>(key));
		QVERIFY2(!name.isEmpty(), qPrintable(key->text()));

		/* Where a key's label is no word, its name is. */
		if (QStringLiteral("\u2190\u2191\u2192\u2193\u00ab\u00bb").contains(key->text())) {
			QVERIFY2(name.size() > 1 && name.at(0).isLetter(), qPrintable(name));
		}
	}
	QCOMPARE(said(button_labelled(keyboard, QStringLiteral("\u00ab"))), QStringLiteral("Word back"));
	QCOMPARE(said(button_labelled(keyboard, QStringLiteral("Hom"))), QStringLiteral("Home"));

	/* Whether one capital comes or every letter is one. */
	QVERIFY(keyboard.show_page(QStringLiteral("letters")));
	QAbstractButton *shift = button_labelled(keyboard, QStringLiteral("Shift"));
	QVERIFY(shift);
	const auto more = [shift] {
		QAccessibleInterface *about = QAccessible::queryAccessibleInterface(shift);
		return about ? about->text(QAccessible::Description) : QString();
	};
	shift->click();
	const QString armed = more();
	shift->click();
	QCOMPARE(more(), QStringLiteral("Locked"));
	QVERIFY(armed != more());
	shift->click();
	QVERIFY(more() != QStringLiteral("Locked"));
}

void softkeys_test::the_system_key_takes_the_settings_keys_place() {
	recording_target target;
	sk_keyboard keyboard(&target);
	QAbstractButton *settings = keyboard.findChild<QAbstractButton *>(QStringLiteral("keyboard-settings"));
	QVERIFY(settings);
	QVERIFY(keyboard.system_button());

	QVERIFY(keyboard.system_button()->isHidden());
	QVERIFY(!settings->isHidden());

	keyboard.set_system_key_shown(true);
	QVERIFY(!keyboard.system_button()->isHidden());
	QVERIFY(settings->isHidden());

	QSignalSpy asked(&keyboard, &sk_keyboard::system_keyboard_requested);
	keyboard.system_button()->click();
	QCOMPARE(asked.count(), 1);

	keyboard.set_system_key_shown(false);
	QVERIFY(keyboard.system_button()->isHidden());
	QVERIFY(!settings->isHidden());
}

/*
 * The switch shows when it means something and not otherwise: offered,
 * the system keyboard up, and a text field focused in the window. Each
 * of the three is taken away in turn with the other two held.
 */
void softkeys_test::the_switch_shows_over_a_field_while_the_panel_is_up() {
	QWidget window;
	QVBoxLayout *column = new QVBoxLayout(&window);
	QLineEdit *top = new QLineEdit(&window);
	QPushButton *button = new QPushButton(QStringLiteral("not a field"), &window);
	button->setFocusPolicy(Qt::StrongFocus);
	column->addWidget(top);
	column->addWidget(button);
	column->addStretch(1);
	window.resize(400, 600);

	bool panel = true;
	sk_keyboard_switch toggle(&window);
	toggle.set_panel_probe([&panel] { return panel; });

	window.show();
	window.activateWindow();
	QVERIFY(QTest::qWaitForWindowActive(&window));
	top->setFocus();
	QCoreApplication::processEvents();

	QVERIFY(!toggle.isVisible());
	toggle.set_offered(true);
	QVERIFY(toggle.isVisible());

	/* The top-left of the room the system keyboard leaves. */
	QVERIFY(toggle.geometry().left() < window.width() / 2);
	QCOMPARE(toggle.geometry().bottom(), window.height() - 4 - 1);

	/*
	 * The system keyboard as Qt 6.9+ reports it on Android: a bottom
	 * margin of the safe area, the window itself staying full height. The
	 * switch has to sit above it, not under the keyboard.
	 */
	window.setContentsMargins(0, 0, 0, 200);
	QTRY_COMPARE(toggle.geometry().bottom(), window.height() - 200 - 4 - 1);
	window.setContentsMargins(0, 0, 0, 0);
	QTRY_COMPARE(toggle.geometry().bottom(), window.height() - 4 - 1);

	panel = false;
	toggle.refresh();
	QVERIFY(!toggle.isVisible());
	panel = true;
	toggle.refresh();
	QVERIFY(toggle.isVisible());

	button->setFocus();
	QTRY_VERIFY(!toggle.isVisible());
	top->setFocus();
	QTRY_VERIFY(toggle.isVisible());

	QSignalSpy asked(&toggle, &sk_keyboard_switch::switch_requested);
	toggle.click();
	QCOMPARE(asked.count(), 1);
	QCOMPARE(QApplication::focusWidget(), static_cast<QWidget *>(top));

	/* A field under the bottom-left is not covered: the switch moves over. */
	top->setGeometry(0, window.height() - 40, window.width() / 3, 40);
	toggle.refresh();
	QVERIFY(toggle.isVisible());
	QVERIFY(toggle.geometry().left() > window.width() / 2);
	QVERIFY(!toggle.geometry().intersects(top->geometry()));

	/*
	 * Android with Qt's own manifest: the window keeps its height, and
	 * only the keyboard's own rectangle says where it is.
	 */
	const int keyboard_top = 350;
	toggle.set_panel_top_probe([&] { return window.mapToGlobal(QPoint(0, keyboard_top)).y(); });
	QCOMPARE(toggle.geometry().bottom(), keyboard_top - 1 - 4);
	QVERIFY(toggle.geometry().left() < window.width() / 2);

	/* A field the window's width, panned to just above it: the switch over that. */
	top->setGeometry(0, keyboard_top - 42, window.width(), 40);
	toggle.refresh();
	QVERIFY(!toggle.geometry().intersects(top->geometry()));
	QVERIFY(toggle.geometry().bottom() < top->geometry().top());

	/* One that fills the room leaves nowhere else: a corner of it. */
	top->setGeometry(0, 0, window.width(), keyboard_top);
	toggle.refresh();
	QVERIFY(toggle.isVisible());
	QCOMPARE(toggle.geometry().bottom(), keyboard_top - 1 - 4);

	toggle.set_offered(false);
	QVERIFY(!toggle.isVisible());
}

/*
 * The side column -- settings, the page button, hide -- as wide as one
 * letter key, at a phone's width and at a tablet's. It was the 48dp touch
 * target, which on a 320dp phone made it the widest thing on the keyboard
 * and took the room from every letter (the holder, 2026-10-23).
 */
void softkeys_test::the_side_column_is_one_key_wide() {
	for (const int across : { 320, 700 }) {
		recording_target target;
		QWidget window;
		QVBoxLayout *layout = new QVBoxLayout(&window);
		layout->setContentsMargins(0, 0, 0, 0);
		sk_keyboard *keyboard = new sk_keyboard(&target, &window);
		keyboard->set_style(sk_catalog::STYLE_COMPACT);
		layout->addWidget(keyboard);
		window.resize(across, 400);
		window.show();
		QVERIFY(QTest::qWaitForWindowExposed(&window));
		QCoreApplication::processEvents();

		QAbstractButton *q = button_labelled(*keyboard, QStringLiteral("q"));
		QAbstractButton *hide = keyboard->findChild<QAbstractButton *>(QStringLiteral("keyboard-hide"));
		QVERIFY(q && hide);
		QTRY_VERIFY(q->width() > 0);
		QVERIFY2(qAbs(hide->width() - q->width()) <= 3,
		          qPrintable(QStringLiteral("at %1: the column is %2 wide, a letter %3")
		                             .arg(across).arg(hide->width()).arg(q->width())));
	}
}

/*
 * A thumb that knows where space is on one page of the full keyboard
 * must find it there on the other: the keypad page once had Esc in the
 * wide key (the holder, through BeerSSH, 2026-12-12). Esc is top left on
 * both instead, so neither page loses it.
 */
void softkeys_test::the_full_pages_share_a_bottom_row_and_esc_top_left() {
	const QList<sk_group_t> &pages = sk_catalog::instance().all(sk_catalog::STYLE_FULL);
	QVERIFY(pages.size() >= 2);
	auto describe = [](const QList<sk_key_t> &row) {
		QStringList out;
		for (const sk_key_t &key : row) {
			out.append(QStringLiteral("%1/%2/%3/%4").arg(key.label).arg(int(key.kind))
			                   .arg(key.value).arg(key.span));
		}
		return out;
	};
	const QStringList bottom = describe(pages.first().rows.last());
	QVERIFY2(bottom.join(' ').contains(QStringLiteral("space/")), qPrintable(bottom.join(' ')));
	for (const sk_group_t &page : pages) {
		QCOMPARE(describe(page.rows.last()), bottom);
		const sk_key_t &first = page.rows.first().first();
		QVERIFY2(first.label == QStringLiteral("Esc") && first.value == Qt::Key_Escape,
		         qPrintable(page.id + QStringLiteral(" starts with ") + first.label));
	}
}

/*
 * A label is sized to its key, not to the desktop's text: the holder
 * found a phone's labels too small (through BeerSSH, 2026-12-12), where a
 * 120px key drew a letter in the widget's font.
 */
void softkeys_test::a_label_grows_with_its_key_and_fits_it() {
	QFont base = QApplication::font();
	base.setPixelSize(16);

	/* A phone's key: tall and fairly wide, so a letter grows to the share. */
	const QSize phone(81, 118);
	const QFont letter = sk_key_cap::label_font(base, QStringLiteral("q"), phone);
	const qreal cap = QFontMetricsF(letter).capHeight();
	QVERIFY2(cap >= phone.height() * sk_key_cap::SK_LABEL_HEIGHT_SHARE * 0.9 &&
	                 cap <= phone.height() * sk_key_cap::SK_LABEL_HEIGHT_SHARE * 1.1,
	         qPrintable(QStringLiteral("a capital is %1px on a %2px key").arg(cap).arg(phone.height())));

	/* A long label on the same key grows only as far as its width allows. */
	const QFont word = sk_key_cap::label_font(base, QStringLiteral("PgUp"), phone);
	QVERIFY(QFontMetrics(word).horizontalAdvance(QStringLiteral("PgUp")) <= phone.width());
	QVERIFY(word.pixelSize() > base.pixelSize());

	/* A key too small to grow into draws exactly as fitted_font would. */
	const QSize small(30, 24);
	QCOMPARE(sk_key_cap::label_font(base, QStringLiteral("q"), small),
	         sk_key_cap::fitted_font(base, QStringLiteral("q"), small.width()));
	QCOMPARE(sk_key_cap::label_font(base, QStringLiteral("PgUp"), small),
	         sk_key_cap::fitted_font(base, QStringLiteral("PgUp"), small.width()));

	/* And a keyboard really draws its letters bigger on a bigger key. */
	recording_target target;
	sk_keyboard keyboard(&target);
	keyboard.set_style(sk_catalog::STYLE_COMPACT);
	keyboard.resize(400, 700);
	keyboard.show();
	QVERIFY(QTest::qWaitForWindowExposed(&keyboard));
	QAbstractButton *q = button_labelled(keyboard, QStringLiteral("q"));
	QVERIFY(q);
	QTRY_VERIFY(q->height() > 60);
	const QFont drawn = sk_key_cap::label_font(q->font(), QStringLiteral("q"),
	                                           q->rect().adjusted(2, 1, -2, -1).size());
	QVERIFY2(QFontInfo(drawn).pixelSize() > QFontInfo(q->font()).pixelSize(),
	         qPrintable(QStringLiteral("a %1x%2 key draws q at %3px, its font %4px")
	                            .arg(q->width()).arg(q->height())
	                            .arg(QFontInfo(drawn).pixelSize())
	                            .arg(QFontInfo(q->font()).pixelSize())));
}

/*
 * The page button's label is drawn at the size a word on a key is: it kept
 * the desktop's text size when the keys' labels grew. Measured in the
 * picture, since what was wrong is what was drawn. Not larger either,
 * though the button is several keys tall.
 */
void softkeys_test::the_page_button_is_lettered_like_a_key() {
	/*
	 * The tallest unbroken run of rows with ink, so that characters one
	 * under another count one at a time. Each row against its own left
	 * edge, the style's fill being a gradient.
	 */
	const auto ink_height = [](QWidget *button) {
		const QImage image = button->grab().toImage();
		int run = 0, tallest = 0;
		for (int y = 5; y < image.height() - 5; ++y) {
			const int ground = qGray(image.pixel(5, y));
			bool inked = false;
			for (int x = 6; x < image.width() - 5 && !inked; ++x) {
				inked = qAbs(qGray(image.pixel(x, y)) - ground) >= 70;
			}
			run = inked ? run + 1 : 0;
			tallest = qMax(tallest, run);
		}
		return tallest;
	};

	struct shape_t {
		sk_catalog::style_t style;
		QSize size;
	};
	const struct restore_t {
		QString layout = sk_keyboard_layout();
		bool latin = sk_latin_mode();
		~restore_t() {
			sk_set_keyboard_layout(layout);
			sk_set_latin_mode(latin);
		}
	} restore;

	/* Russian has the script toggle too: "abc" in its own script, "RU" in Latin. */
	for (const bool latin : { false, true }) {
		for (const QString &layout : { QStringLiteral("se"), QStringLiteral("ru") }) {
			for (const shape_t &shape : { shape_t{ sk_catalog::STYLE_COMPACT, QSize(360, 300) },
			                              shape_t{ sk_catalog::STYLE_COMPACT, QSize(412, 420) },
			                              shape_t{ sk_catalog::STYLE_COMPACT, QSize(700, 420) },
			                              shape_t{ sk_catalog::STYLE_FULL, QSize(960, 420) } }) {
				QVERIFY(sk_set_keyboard_layout(layout));
				sk_set_latin_mode(latin);
				recording_target target;
				sk_keyboard keyboard(&target);
				keyboard.set_style(shape.style);
				keyboard.resize(shape.size);
				keyboard.show();
				QVERIFY(QTest::qWaitForWindowExposed(&keyboard));
				QCoreApplication::processEvents();

				QAbstractButton *ctrl = button_labelled(keyboard, QStringLiteral("Ctrl"));
				QAbstractButton *script = keyboard.findChild<QAbstractButton *>(
				        QStringLiteral("keyboard-script"));
				QVERIFY(ctrl && script);
				QCOMPARE(script->isVisible(), layout == QStringLiteral("ru"));
				const int word = ink_height(ctrl);
				for (QAbstractButton *button : { keyboard.group_button(), script }) {
					if (!button->isVisible()) continue;
					const int drawn = ink_height(button);
					const QString seen = QStringLiteral("%1 at %2x%3: %4 drawn %5, Ctrl %6")
					                             .arg(layout).arg(shape.size.width())
					                             .arg(shape.size.height()).arg(button->text())
					                             .arg(drawn).arg(word);
					qInfo("%s", qPrintable(seen));
					QVERIFY2(qAbs(drawn - word) <= 3, qPrintable(seen));
				}
			}
		}
	}
}

/*
 * The README's pictures, made by `make screenshots` and skipped in every
 * other run: SK_README_SHOTS names the directory they go in. A text
 * field over the keyboard, as an application has it, at a phone's width
 * with the compact keyboard and a tablet's with the full one.
 */
void softkeys_test::render_readme_pictures() {
	const QString directory = qEnvironmentVariable("SK_README_SHOTS");
	if (directory.isEmpty()) QSKIP("SK_README_SHOTS names no directory");

	struct shot_t {
		const char *file;
		sk_catalog::style_t style;
		QSize size;
	};
	const shot_t shots[] = {
		{ "phone.png", sk_catalog::STYLE_COMPACT, QSize(412, 420) },
		{ "tablet.png", sk_catalog::STYLE_FULL, QSize(960, 520) },
	};
	for (const shot_t &shot : shots) {
		sk_focus_target target;
		QWidget window;
		QVBoxLayout *layout = new QVBoxLayout(&window);
		layout->setContentsMargins(8, 8, 8, 0);
		QLineEdit *edit = new QLineEdit(QStringLiteral("Undo, arrows and Ctrl, on a touch screen"));
		layout->addWidget(edit);
		layout->addStretch(1);
		sk_keyboard *keyboard = new sk_keyboard(&target, &window);
		keyboard->set_style(shot.style);
		layout->addWidget(keyboard, 4);
		window.resize(shot.size);
		window.show();
		QVERIFY(QTest::qWaitForWindowExposed(&window));
		QCoreApplication::processEvents();
		const QString path = directory + QLatin1Char('/') + QLatin1String(shot.file);
		QVERIFY2(window.grab().save(path), qPrintable(path));
	}
}

int main(int argc, char *argv[]) {
	/*
	 * An offscreen run has nothing to theme, and a theme plugin such as
	 * gtk3 opens a display of its own whatever the platform is -- with no
	 * display it kills the run before a test (BeerSSH found this).
	 */
	if (qgetenv("QT_QPA_PLATFORM") == QByteArrayLiteral("offscreen")) {
		qunsetenv("QT_QPA_PLATFORMTHEME");
	}

	/* The layout follows the language, and the tests press keys by label. */
	qputenv("LC_ALL", "C");
	qunsetenv("LANGUAGE");
	QApplication app(argc, argv);
	softkeys_test test;
	return QTest::qExec(&test, argc, argv);
}

#include "main.moc"
