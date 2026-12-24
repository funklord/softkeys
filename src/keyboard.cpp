#include <QEvent>
#include <QHash>
#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include "softkeys/keyboard.h"

#include "softkeys/key_cap.h"
#include "softkeys/painted_icon.h"
#include "softkeys/resize_grip.h"
#include "softkeys/touch_chords.h"

#include <QAbstractButton>
#include <QFont>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QSizePolicy>
#include <QTimer>
#include <QToolButton>

#include "softkeys/modifiers.h"
#include "softkeys/target.h"
#include "softkeys/modifiers.h"
#include "softkeys/keyboard_layout.h"
#include "softkeys/metrics.h"

namespace {

/*
 * How wide a key may be asked to be, in device-independent pixels.
 *
 * Sec 6.2's 48dp floor is a floor on what a thumb can HIT, and the check
 * that enforces it measures height for exactly this reason: ten keys at
 * 48dp wide is 480 of a 360dp phone, so no keyboard anybody ships is 48
 * wide. Android's own are around 34. What the floor actually protects is
 * the vertical dimension, where nothing is competing for the room.
 *
 * So the minimum WIDTH is set small and deliberately: a button left to
 * its own size hint asks for as much as its label needs, and twenty
 * half-columns of that is a keyboard wider than the screen -- which is
 * the defect sec 6.2 records the key row shipping with, where Ctrl drew
 * as "Ctr" and the row read as merely cramped.
 */
const int SK_KEY_MIN_WIDTH_DP = 12;

/*
 * What a screen reader says for a named key, or nothing where the label
 * says it. Labels are cut to fit a phone -- Hom, PgU -- or are glyphs,
 * and an arrow or a guillemet is read out as the character it is.
 */
QString spoken_name(const sk_key_t &key) {
	if (key.kind == sk_key_t::KEY) {
		switch (key.value) {
		case Qt::Key_Left:      return sk_keyboard::tr("Left");
		case Qt::Key_Right:     return sk_keyboard::tr("Right");
		case Qt::Key_Up:        return sk_keyboard::tr("Up");
		case Qt::Key_Down:      return sk_keyboard::tr("Down");
		case Qt::Key_Home:      return sk_keyboard::tr("Home");
		case Qt::Key_End:       return sk_keyboard::tr("End");
		case Qt::Key_PageUp:    return sk_keyboard::tr("Page up");
		case Qt::Key_PageDown:  return sk_keyboard::tr("Page down");
		case Qt::Key_Backspace: return sk_keyboard::tr("Backspace");
		case Qt::Key_Delete:    return sk_keyboard::tr("Delete");
		case Qt::Key_Insert:    return sk_keyboard::tr("Insert");
		case Qt::Key_Escape:    return sk_keyboard::tr("Escape");
		default:                return QString();
		}
	}
	if (key.kind == sk_key_t::CHORD && key.modifier == SK_MOD_CTRL) {
		if (key.value == Qt::Key_Left) return sk_keyboard::tr("Word back");
		if (key.value == Qt::Key_Right) return sk_keyboard::tr("Word forward");
		if (key.value == Qt::Key_A) return sk_keyboard::tr("Select all");
	}
	return QString();
}

/*
 * How an accent key is labelled. Typed alone it is the straight quote, and
 * printed on the key it is the accent, which nobody looks for as a quote.
 */
QChar accent_legend(QChar accent) {
	if (accent == QLatin1Char('\'')) return QChar(0x00b4);
	if (accent == QLatin1Char('"')) return QChar(0x00a8);
	return accent;
}

QString accent_name(QChar accent) {
	switch (accent.unicode()) {
	case '\'': return sk_keyboard::tr("Acute accent");
	case '`':  return sk_keyboard::tr("Grave accent");
	case '^':  return sk_keyboard::tr("Circumflex");
	case '~':  return sk_keyboard::tr("Tilde");
	case '"':  return sk_keyboard::tr("Diaeresis");
	case 0x02c7: return sk_keyboard::tr("Caron");
	default:   return QString();
	}
}

} /* namespace */

sk_keyboard::sk_keyboard(sk_target *target, QWidget *parent)
    : QWidget(parent),
      m_target(target),
      m_keys(nullptr),
      m_grid(nullptr),
      m_group_button(nullptr),
      m_settings_button(nullptr),
      m_hide_button(nullptr),
      m_script_button(nullptr),
      m_system_button(nullptr),
      m_group(0),
      m_style(sk_catalog::STYLE_COMPACT) {
	/*
	 * The resize bar on top, the keys below it: the top is the edge that
	 * faces the terminal when this keyboard sits underneath (sec 6.2).
	 */
	QVBoxLayout *column = new QVBoxLayout(this);
	column->setContentsMargins(0, 0, 0, 0);
	column->setSpacing(0);
	m_top_grip = new sk_resize_grip(Qt::Vertical, this);
	column->addWidget(m_top_grip, 0);

	QHBoxLayout *outer = new QHBoxLayout;
	outer->setContentsMargins(0, 0, 0, 0);
	outer->setSpacing(0);
	column->addLayout(outer, 1);
	m_outer = outer;

	connect(m_top_grip, &sk_resize_grip::pressed, this, [this] {
		m_drag_from = m_keys->height();
	});
	connect(m_top_grip, &sk_resize_grip::dragged, this, [this](int distance) {
		/*
		 * Up is taller: the bar is on top. Never below 1, which the
		 * floor then raises to the smallest keys: 0 means "not chosen"
		 * to set_bottom_height, so a hard drag down snapped the keyboard
		 * back to its natural size -- the opposite of what the finger did.
		 */
		set_bottom_height(qMax(1, m_drag_from - distance));
	});
	connect(m_top_grip, &sk_resize_grip::released, this, [this] {
		emit size_chosen(m_style, m_bottom_height);
	});

	/*
	 * The split keyboard's halves (sec 6.2), built once and filled by
	 * rebuild(). Each is a key grid in a row of its own, so the right one
	 * can take the side buttons beside its keys while split.
	 */
	for (int side = 0; side < 2; ++side) {
		m_halves[side] = new QWidget(this);
		m_halves[side]->setObjectName(side ? QStringLiteral("keyboard-right")
		                                   : QStringLiteral("keyboard-left"));
		QHBoxLayout *row = new QHBoxLayout(m_halves[side]);
		row->setContentsMargins(0, 0, 0, 0);
		row->setSpacing(1);

		/*
		 * A column: the application's header on top (half_header), the
		 * keys under it. The header is outside the grid because rebuild()
		 * empties the grid, and what the application put there is not
		 * the keyboard's to delete. Empty, it takes no height.
		 */
		m_half_keys[side] = new QWidget(m_halves[side]);
		QVBoxLayout *column = new QVBoxLayout(m_half_keys[side]);
		column->setContentsMargins(0, 0, 0, 0);
		column->setSpacing(1);
		m_half_headers[side] = new QWidget(m_half_keys[side]);
		QVBoxLayout *header = new QVBoxLayout(m_half_headers[side]);
		header->setContentsMargins(0, 0, 0, 0);
		header->setSpacing(0);
		column->addWidget(m_half_headers[side], 0);
		QWidget *keys = new QWidget(m_half_keys[side]);
		m_half_grids[side] = new QGridLayout(keys);
		m_half_grids[side]->setContentsMargins(0, 0, 0, 0);
		m_half_grids[side]->setSpacing(1);
		column->addWidget(keys, 1);
		row->addWidget(m_half_keys[side], 1);

		/*
		 * On the INNER edge, beside the terminal: the left half's right
		 * edge and the right half's left. Dragging toward the terminal
		 * widens the half, so the sign flips between them.
		 */
		m_half_grips[side] = new sk_resize_grip(Qt::Horizontal, m_halves[side]);
		if (side) row->insertWidget(0, m_half_grips[side], 0);
		else row->addWidget(m_half_grips[side], 0);

		connect(m_half_grips[side], &sk_resize_grip::pressed, this, [this] {
			m_drag_from = m_half_keys[0]->width();
			for (sk_resize_grip *grip : m_half_grips) grip->set_lit(true);
		});
		connect(m_half_grips[side], &sk_resize_grip::dragged, this, [this, side](int distance) {
			const int wanted = side ? m_drag_from - distance : m_drag_from + distance;
			const int widest = qMax(120, window()->width() * 2 / 5);
			set_half_width(qBound(120, wanted, widest));
		});
		connect(m_half_grips[side], &sk_resize_grip::released, this, [this] {
			for (sk_resize_grip *grip : m_half_grips) grip->set_lit(false);
			emit size_chosen(sk_catalog::STYLE_SPLIT, m_half_width);
		});

		m_halves[side]->hide();
	}

	m_keys = new QWidget(this);
	m_grid = new QGridLayout(m_keys);
	m_grid->setContentsMargins(0, 0, 0, 0);
	m_grid->setSpacing(1);
	outer->addWidget(m_halves[0], 0);
	outer->addWidget(m_keys, 1);
	outer->addWidget(m_halves[1], 0);

	/*
	 * The side button, which is what the whole design turns on: one
	 * thumb-width column, full height, always in the same place. Reaching
	 * the other groups must not depend on finding a key that moved.
	 *
	 * On the right because that is where a right thumb rests, and it is
	 * the edge a phone is usually held by. A left-handed user reaches
	 * further for it than a right-handed one; making the side
	 * configurable is a real question and not one to answer by guessing
	 * here.
	 */
	/*
	 * The side column: settings, the page button, hide. Three things that
	 * are about the KEYBOARD rather than about a page, so they stay put
	 * when the page button is pressed -- which is what makes hide usable
	 * from the numpad and not only from the letters.
	 *
	 * The page button keeps the stretch, so it stays the big one: it is
	 * pressed constantly and the other two are not. The script toggle
	 * shares it where a layout has one.
	 *
	 * One key wide (fit_side_column), not the 48dp touch target it was:
	 * on a 320dp phone that took 15% of the row while each letter got
	 * about 21dp, so the column was the widest thing on the keyboard and
	 * paid for by every letter key (the holder, 2026-10-23). The floor is
	 * kept where SK_KEY_MIN_WIDTH_DP keeps it for every key: in height,
	 * where nothing competes for the room.
	 */
	m_side = new QWidget(this);
	QVBoxLayout *side = new QVBoxLayout(m_side);
	side->setContentsMargins(0, 0, 0, 0);
	side->setSpacing(1);   /* the key grid's own spacing */

	m_settings_button = new QToolButton(this);
	m_settings_button->setObjectName(QStringLiteral("keyboard-settings"));

	/*
	 * An icon, and the NAME is still said. A button whose label becomes
	 * a picture loses the text a screen reader was reading, so the word
	 * moves to the accessible name and the tooltip rather than being
	 * dropped -- the same trap the AltGr hint had, where what is drawn
	 * and what is announced are two different things.
	 */
	m_settings_button->setAccessibleName(tr("Settings"));
	m_settings_button->setToolTip(tr("Settings"));
	m_settings_button->setFocusPolicy(Qt::NoFocus);
	m_settings_button->setMinimumWidth(SK_KEY_MIN_WIDTH_DP);
	m_settings_button->setMinimumHeight(SK_TOUCH_TARGET_DP);
	m_settings_button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	side->addWidget(m_settings_button, 0);

	/*
	 * Back to the system keyboard, for an application that switched to
	 * this one from it (softkeys' project.md sec 4). In the settings
	 * key's place rather than beside it: the column is four keys tall on
	 * a phone and the page button needs the room, and an application
	 * offering the system keyboard is one whose settings are a page away
	 * anyway.
	 */
	m_system_button = new QToolButton(this);
	m_system_button->setObjectName(QStringLiteral("keyboard-system"));
	m_system_button->setAccessibleName(tr("System keyboard"));
	m_system_button->setToolTip(tr("System keyboard"));
	m_system_button->setFocusPolicy(Qt::NoFocus);
	m_system_button->setMinimumWidth(SK_KEY_MIN_WIDTH_DP);
	m_system_button->setMinimumHeight(SK_TOUCH_TARGET_DP);
	m_system_button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	m_system_button->hide();
	side->addWidget(m_system_button, 0);

	/*
	 * The script toggle, and it is only here for a layout that needs it.
	 *
	 * Russian, Greek and Ukrainian put their own script on the whole
	 * letter block, so a terminal opened under one of them had no a-z at
	 * all -- which is why they were refused rather than shipped. A Latin
	 * layout has no second script to reach, so it gets no button: an
	 * always-present control that does nothing on 27 of 30 layouts is
	 * worse than an absent one, and sec 11's absent-not-faked rule says
	 * which way to fall.
	 *
	 * In the side column rather than on a key, because it belongs to the
	 * KEYBOARD and not to a page -- the same argument that put settings
	 * and hide here, and it means the script can be changed from the
	 * numbers page without going back to the letters first.
	 */
	m_script_button = new sk_side_button(this);
	m_script_button->setObjectName(QStringLiteral("keyboard-script"));
	m_script_button->setFocusPolicy(Qt::NoFocus);
	m_script_button->setMinimumWidth(SK_KEY_MIN_WIDTH_DP);
	m_script_button->setMinimumHeight(SK_TOUCH_TARGET_DP);
	/*
	 * Half the stretch, with the page button: at one key's height its
	 * "abc" had no room to stack at a phone's width and stayed small.
	 * Hidden, as under every Latin layout, it takes none of it.
	 */
	m_script_button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
	side->addWidget(m_script_button, 1);

	connect(m_script_button, &QAbstractButton::clicked, this, [this] {
		sk_set_latin_mode(!sk_latin_mode());
		rebuild_keys();
	});

	m_group_button = new sk_side_button(this);
	m_group_button->setFocusPolicy(Qt::NoFocus);
	m_group_button->setMinimumWidth(SK_KEY_MIN_WIDTH_DP);
	/*
	 * Ignored across, every button in the column: the column's width is
	 * set (fit_side_column), and a button left to its own size hint kept
	 * the icon's 34 at a tablet's width while the column beside it was 58.
	 */
	m_group_button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
	side->addWidget(m_group_button, 1);

	m_hide_button = new QToolButton(this);
	m_hide_button->setObjectName(QStringLiteral("keyboard-hide"));
	m_hide_button->setAccessibleName(tr("Hide the keyboard"));
	m_hide_button->setToolTip(tr("Hide the keyboard"));
	m_hide_button->setFocusPolicy(Qt::NoFocus);
	m_hide_button->setMinimumWidth(SK_KEY_MIN_WIDTH_DP);
	m_hide_button->setMinimumHeight(SK_TOUCH_TARGET_DP);
	m_hide_button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	side->addWidget(m_hide_button, 0);

	refresh_side_icons();

	outer->addWidget(m_side, 0);

	connect(m_group_button, &QAbstractButton::clicked, this, [this] {
		set_group(m_group + 1);
	});
	connect(m_settings_button, &QAbstractButton::clicked,
	         this, &sk_keyboard::settings_requested);
	connect(m_hide_button, &QAbstractButton::clicked,
	         this, &sk_keyboard::hide_requested);
	connect(m_system_button, &QAbstractButton::clicked,
	         this, &sk_keyboard::system_keyboard_requested);

	/*
	 * One handler for the whole keyboard, halves included: a chord can
	 * span them -- Ctrl under the left thumb, C under the right -- and
	 * a handler per half would not know the other's finger was down.
	 */
	m_touch = new sk_touch_chords(this);
	m_touch->watch(m_halves[0]);
	m_touch->watch(m_halves[1]);
	m_touch->take_every_key();

	/*
	 * Two thumbs (sec 6.2): a finger resting on a modifier holds it on
	 * the router, and lifting it with nothing pressed in between is a tap
	 * -- the same cycle a click on the button gives.
	 */
	connect(m_touch, &sk_touch_chords::modifier_held, this, [this](quint8 modifier) {
		if (m_target) m_target->modifiers().hold(modifier);
		refresh_modifiers();
	});
	connect(m_touch, &sk_touch_chords::modifier_released,
	         this, [this](quint8 modifier, bool cancelled) {
		if (m_target && m_target->modifiers().release(modifier) && !cancelled) {
			m_target->modifiers().cycle(modifier);
		}
		refresh_modifiers();
	});

	if (m_target) {
		connect(&m_target->modifiers(), &sk_modifiers::armed_changed,
		         this, [this](quint8) { refresh_modifiers(); });
		connect(&m_target->modifiers(), &sk_modifiers::locked_changed,
		         this, [this](quint8) { refresh_modifiers(); });
		connect(&m_target->modifiers(), &sk_modifiers::held_changed,
		         this, [this](quint8) { refresh_modifiers(); });
	}

	rebuild();
}

QString sk_keyboard::group_id() const {
	const QList<sk_group_t> &groups = walked_groups();
	if (m_group < 0 || m_group >= groups.size()) return QString();
	return groups.at(m_group).id;
}

void sk_keyboard::set_system_key_shown(bool shown) {
	m_system_button->setVisible(shown);
	m_settings_button->setVisible(!shown);
}

QList<sk_group_t> sk_keyboard::walked_groups() const {
	const sk_catalog &catalog = sk_catalog::instance();
	if (m_style == sk_catalog::STYLE_FULL || (m_pages.isEmpty() && !m_prose)) {
		return catalog.all(m_style);
	}
	return catalog.compact_groups(m_pages.isEmpty() ? sk_compact_pages() : m_pages, m_prose);
}

bool sk_keyboard::set_pages(const QStringList &ids, QString *why) {
	if (!ids.isEmpty() && !sk_compact_pages_valid(ids, why)) return false;
	if (ids == m_pages) return true;
	m_pages = ids;
	m_group = 0;
	rebuild();
	return true;
}

void sk_keyboard::set_style(sk_catalog::style_t style) {
	if (style == m_style) return;

	m_style = style;
	m_group = 0;
	rebuild();
}

void sk_keyboard::set_group(int index) {
	const QList<sk_group_t> &groups = walked_groups();
	if (groups.isEmpty()) return;

	const int wanted = (index % groups.size() + groups.size()) % groups.size();
	if (wanted == m_group && m_grid->count() > 0) return;

	m_group = wanted;
	rebuild();
}

bool sk_keyboard::show_page(const QString &id) {
	const QList<sk_group_t> groups = walked_groups();
	for (int i = 0; i < groups.size(); ++i) {
		if (groups.at(i).id != id) continue;
		set_group(i);
		return true;
	}
	return false;
}

sk_key_cap *sk_keyboard::make_button(const QString &label, QWidget *parent) {
	sk_key_cap *button = new sk_key_cap(parent);
	button->setText(label);

	/*
	 * Never takes focus, for the reason the key row gives: a key press
	 * that lands on a button instead of the terminal is a keystroke the
	 * remote never sees, and nothing tells the user why.
	 */
	button->setFocusPolicy(Qt::NoFocus);

	button->setMinimumHeight(SK_TOUCH_TARGET_DP);
	button->setMinimumWidth(SK_KEY_MIN_WIDTH_DP);
	button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

	return button;
}

void sk_keyboard::add_key(const sk_key_t &key, QGridLayout *grid, int row,
                                 int column) {
	/*
	 * A spacer holds its columns and draws nothing: the gap between the
	 * function banks, and the keys a terminal cannot send. No button is
	 * made, because a button that does nothing is worse than a gap -- it
	 * invites a press and answers with silence.
	 */
	if (key.kind == sk_key_t::SPACER) return;

	sk_key_cap *button = make_button(key.label, grid->parentWidget());
	button->setAccessibleName(spoken_name(key));
	grid->addWidget(button, row, column, 1, key.span);

	switch (key.kind) {
	case sk_key_t::SPACER:
		/* Returned above; named so the switch stays exhaustive. */
		break;

	case sk_key_t::KEY: {
		const int code = key.value;
		sk_repeat_while_held(button, [this] { return m_target; }, code);
		connect(button, &QAbstractButton::clicked, this, [this, code] {
			send_key(code, SK_MOD_NONE);
		});
		break;
	}
	case sk_key_t::MODIFIER: {
		const quint8 modifier = key.modifier;
		button->setCheckable(true);
		button->setProperty("sk_hold_modifier", uint(modifier));
		m_modifier_buttons.append(button);
		m_modifier_values.append(modifier);
		connect(button, &QAbstractButton::clicked, this, [this, modifier] {
			/* One press arms, a second locks, a third releases (sec 6.2). */
			if (m_target) m_target->modifiers().cycle(modifier);

			/*
			 * Refreshed outside the guard: the button is checkable, so
			 * Qt has already toggled it, and returning early would leave
			 * it drawn as pressed with no terminal behind it.
			 */
			refresh_modifiers();
		});
		break;
	}
	case sk_key_t::TEXT: {
		const char32_t ch = char32_t(key.value);

		/*
		 * Every key that CHANGES under Shift goes in the relabelling
		 * list: letters, which become capitals, and anything carrying a
		 * second legend -- 1 becoming !, / becoming ?.
		 *
		 * This used to hold letters only, on the reasoning that "a digit
		 * or a bracket has no capital to become". True of toUpper and
		 * false of a keyboard, and on the full-size board's real number
		 * row it left 21 characters unreachable.
		 */
		if (QChar::isLetter(uint(ch)) || key.shifted_value != 0
		     || key.altgr_value != 0 || key.dead != 0) {
			m_letter_buttons.append(button);
			m_letter_keys.append(key);
		}

		/* An accent twice is the accent alone, which nobody holds it for. */
		const bool accent = m_prose && (key.dead & 0x3);
		if (!accent) sk_repeat_while_held(button, [this] { return m_target; }, Qt::Key_unknown);
		connect(button, &QAbstractButton::clicked, this, [this, key] { type(key); });
		break;
	}
	case sk_key_t::CHORD: {
		const int code = key.value;
		const quint8 modifier = key.modifier;
		sk_repeat_while_held(button, [this] { return m_target; }, code);
		connect(button, &QAbstractButton::clicked, this, [this, code, modifier] {
			send_key(code, modifier);
		});
		break;
	}
	case sk_key_t::FUNCTION_TOGGLE:
		/*
		 * A row swaps itself for F1..F12 because it has one strip to
		 * spend (sec 6.2). This keyboard has a group for them and the
		 * side button to reach it, so the toggle has nothing to do here
		 * and no layout uses it. Named rather than defaulted, so adding
		 * a kind to sk_key_t fails to compile here rather than
		 * silently drawing a dead button.
		 */
		break;
	}
}

void sk_keyboard::set_prose(bool on) {
	if (on == m_prose) return;
	m_prose = on;
	m_touch->set_carries_taps(on);
	m_accents.clear();
	rebuild();
}

void sk_keyboard::drop_accent() {
	if (m_accents.isEmpty()) return;
	m_accents.clear();
	refresh_letter_labels();
}

/* What the key sends now, an accent waiting for a letter left aside. */
QChar sk_keyboard::char_of(const sk_key_t &key) const {
	const bool altgr = altgr_armed();
	if (m_prose && !altgr && m_target
	            && m_target->modifiers().state(SK_MOD_SHIFT) == sk_modifiers::LOCKED) {
		const QChar plain = QChar(uint(key.value));
		/* Turkish has a dotted capital of its own, on Shift, for its i. */
		const bool dotted = key.shifted_value == 0x0130;
		if (plain.toUpper() != plain && !dotted) return plain.toUpper();
	}
	return sk_keyboard_char(key, shift_on(), altgr);
}

void sk_keyboard::type(const sk_key_t &key) {
	if (!m_target) return;
	sk_modifiers &modifiers = m_target->modifiers();
	const bool ctrl = modifiers.state(SK_MOD_CTRL) != sk_modifiers::OFF;
	const bool chord = ctrl || modifiers.state(SK_MOD_ALT) != sk_modifiers::OFF;

	/*
	 * Shift is applied HERE, to the character, and not sent as a
	 * modifier. That is what a shift key on a soft keyboard is:
	 * the button sends a different character. The router masks
	 * SHIFT out of send_text for the same reason, so doing it
	 * there as well would be asking twice and getting neither.
	 */
	QChar sent = char_of(key);

	if (chord) {
		m_accents.clear();
	} else if (m_prose && sk_key_is_accent(key, shift_on(), altgr_armed())) {
		if (!m_accents.contains(sent)) {
			m_accents.append(sent);
			modifiers.spend();
			refresh_letter_labels();
			return;
		}
		m_accents.clear();
	} else if (!m_accents.isEmpty()) {
		const QString accents = m_accents;
		m_accents.clear();

		/* Where there is no such letter, both are typed, as Windows does. */
		const QChar letter = sk_accented(accents, sent);
		if (!letter.isNull()) sent = letter;
		else m_target->text(accents);
		if (letter.isNull() && sent == QLatin1Char(' ')) {
			refresh_letter_labels();
			return;
		}
	}

	/*
	 * Ctrl is about the key and not its letter: Ctrl and the key of Z is
	 * undo on a Russian board too, and no widget binds Ctrl to a Ya. Greek
	 * has a semicolon in the place of Q, so a symbol gives way as well.
	 */
	const bool latin = sent.isLetter() && sent.unicode() < 0x0370;
	if (ctrl && !latin && key.latin_value != 0 && !sk_layout_has_latin()) {
		sent = QChar(uint(key.latin_value));
		if (shift_on()) sent = sent.toUpper();
	}

	/*
	 * Offered to the application before it is typed, exactly as a
	 * physical keyboard's letter is: a chord the application keeps
	 * (Ctrl+Shift+C as copy) or a remap is its business, not a
	 * character to send. The letter as it will be typed, so a
	 * capital reads as Shift held.
	 */
	if (!m_target->claim_letter(char32_t(sent.unicode()))) m_target->text(QString(sent));
	refresh_letter_labels();
}

/*
 * An accent waiting when a key that is no letter is pressed. Backspace and
 * Escape take it back and do nothing else; before any other it is typed.
 */
void sk_keyboard::send_key(int qt_key, quint8 modifiers) {
	if (!m_target) return;
	if (!m_accents.isEmpty()) {
		const QString accents = m_accents;
		drop_accent();
		if (qt_key == Qt::Key_Backspace || qt_key == Qt::Key_Escape) return;

		/* An armed Shift is for the key, and the accent would spend it. */
		const quint8 armed = m_target->modifiers().effective();
		if (!((armed | modifiers) & (SK_MOD_CTRL | SK_MOD_ALT))) {
			m_target->text(accents);
			modifiers = quint8(modifiers | (armed & SK_MOD_SHIFT));
		}
	}
	m_target->key(qt_key, modifiers);
}

void sk_keyboard::follow_catalog() {
	if (m_catalog_revision != sk_catalog::instance().revision()) rebuild();
}

void sk_keyboard::rebuild() {
	m_catalog_revision = sk_catalog::instance().revision();
	refresh_script_button();

	m_modifier_buttons.clear();
	m_modifier_values.clear();
	m_letter_buttons.clear();
	m_letter_keys.clear();

	/*
	 * Retired, not deleted, because this can run INSIDE the grid's own
	 * activation: showing the keyboard lays the grid out, that resizes
	 * the window, and the window's resize asks for the style -- which
	 * lands here while QLayout::activate() is still walking the items
	 * this would free. valgrind showed both reads, the layout item and
	 * the cap; it was silent until a heap layout happened to put
	 * something that faults under the freed memory.
	 *
	 * Unparented now, so findChildren sees only the new keys the moment
	 * this returns; freed on the next turn of the event loop, after
	 * whatever is above this on the stack has finished with them.
	 */
	QList<QLayoutItem *> retired;
	for (QGridLayout *grid : { m_grid, m_half_grids[0], m_half_grids[1] }) {
		while (QLayoutItem *item = grid->takeAt(0)) {
			if (QWidget *widget = item->widget()) {
				widget->hide();
				widget->setParent(nullptr);
				widget->deleteLater();
			}
			retired.append(item);
		}
	}
	update_halves();
	if (!retired.isEmpty()) {
		QTimer::singleShot(0, [retired] { qDeleteAll(retired); });
	}

	const QList<sk_group_t> &groups = walked_groups();
	if (groups.isEmpty()) return;

	/*
	 * The page shown may be gone: the fourth is there for some layouts
	 * only. The letters then, not a keyboard with no keys on it.
	 */
	if (m_group < 0 || m_group >= groups.size()) m_group = 0;

	const sk_group_t &group = groups.at(m_group);

	if (m_style == sk_catalog::STYLE_SPLIT) {
		lay_out_split(group);
	} else {
		for (int r = 0; r < group.rows.size(); ++r) {
			int column = 0;
			for (const sk_key_t &key : group.rows.at(r)) {
				add_key(key, m_grid, r, column);
				column += key.span;
			}
		}
	}

	/*
	 * Every half-column pulls equally, so a key's width is its span and
	 * nothing else. Without this the columns are sized from whatever
	 * happens to sit in them and a row of ten letters comes out ragged.
	 */
	for (int c = 0; c < group.columns; ++c) m_grid->setColumnStretch(c, 1);

	/*
	 * And the columns the PREVIOUS group used and this one does not, or a
	 * narrower group keeps stretch on columns nothing occupies and comes
	 * out squeezed into the left of the widget.
	 */
	for (int c = group.columns; c < SK_KEYBOARD_MAX_COLUMNS; ++c) {
		m_grid->setColumnStretch(c, 0);
	}

	/* Any key will do: a page's rows are one height. */
	QWidget *const page = m_style == sk_catalog::STYLE_SPLIT ? m_half_keys[1] : m_keys;
	QWidget *const key = page->findChild<sk_key_cap *>();
	m_group_button->set_measure_key(key);
	m_script_button->set_measure_key(key);

	/* New keys are made at the default height; give them the chosen one. */
	apply_bottom_height();

	/*
	 * The side button names the group it goes TO, not the one on screen.
	 * A button labelled with where you already are is one nobody presses.
	 */
	const int next = groups.isEmpty() ? 0 : (m_group + 1) % groups.size();
	if (next >= 0 && next < groups.size()) {
		m_group_button->setText(groups.at(next).button_label);
		m_group_button->setAccessibleName(tr("Show page: %1").arg(groups.at(next).display_name));
	}

	fit_side_column();
	refresh_modifiers();
}

void sk_keyboard::refresh_modifiers() {
	/* No router means no session, so nothing is armed; see the key row. */
	for (int i = 0; i < m_modifier_buttons.size(); ++i) {
		QAbstractButton *button = m_modifier_buttons.at(i);
		const sk_modifiers::state_t state =
		        m_target ? m_target->modifiers().state(m_modifier_values.at(i))
		                 : sk_modifiers::OFF;

		button->setChecked(state != sk_modifiers::OFF);
		button->setProperty("sk_modifier_state", int(state));
		/* Checked is all a screen reader has otherwise, armed or locked. */
		button->setAccessibleDescription(state == sk_modifiers::LOCKED ? tr("Locked") : QString());
		button->update();

		QFont font = button->font();
		if (font.bold() != (state == sk_modifiers::LOCKED)) {
			font.setBold(state == sk_modifiers::LOCKED);
			button->setFont(font);
		}
	}

	refresh_letter_labels();
}

/*
 * One group into two grids, each key in the half its middle falls in
 * (sk_catalog::in_left_half). Rows keep their stagger: the
 * left half keeps each key's column, and the right half measures from the
 * leftmost column any right-hand key starts at, so the two halves are the
 * one keyboard pulled apart rather than two keyboards.
 *
 * Then two keys a split keyboard needs and a one-piece keyboard does not
 * (sec 6.2, asked for by the holder 2026-10-08), because each thumb now
 * reaches only its own half:
 *
 *   - the space bar on BOTH halves: the cut put it on the right, so the
 *     left thumb could not type a space;
 *   - Shift on both: the left half has it, and the right half's last key
 *     in that row gives up one key's width to a Shift at the outer edge,
 *     mirroring the left one.
 *
 * The second space bar is also what makes a key one width on either side.
 * Without it the left half spanned 10 columns and the right 13, and the
 * left keys came out a third wider, measured on the Fold; with it both are
 * 13. Equalising the counts explicitly was written too, and a sabotage
 * showed it changed nothing once the space bar was there, so it went --
 * the_split_keyboard_holds_every_key_once asserts the widths instead.
 *
 * The keys sit at the BOTTOM of each half, at their own height, with the
 * space above them empty: a half is as tall as the terminal, and a thumb
 * holding a phone sideways reaches the lower corners, not the middle.
 */
void sk_keyboard::lay_out_split(const sk_group_t &group) {
	struct placed_t {
		sk_key_t key;
		int column;
	};
	/*
	 * Without the compact pages' digit row (sk_group_t::
	 * digit_row_first): it was asked for in portrait, and five rows of
	 * 48dp keys did not fit a landscape phone.
	 */
	const int skip = group.digit_row_first ? 1 : 0;
	const int rows = int(group.rows.size()) - skip;
	QList<QList<placed_t>> left(rows), right(rows);

	for (int r = 0; r < rows; ++r) {
		int column = 0;
		for (const sk_key_t &key : group.rows.at(skip + r)) {
			if (sk_catalog::in_left_half(column, key.span, group.columns)) {
				left[r].append({ key, column });
			} else {
				right[r].append({ key, column });
			}
			column += key.span;
		}
	}

	const auto is_space = [](const sk_key_t &key) {
		return key.kind == sk_key_t::TEXT && key.value == int(U' ');
	};
	const auto is_shift = [](const sk_key_t &key) {
		return key.kind == sk_key_t::MODIFIER && key.modifier == SK_MOD_SHIFT;
	};
	const auto end_of = [](const QList<placed_t> &row) {
		return row.isEmpty() ? 0 : row.last().column + row.last().key.span;
	};

	for (int r = 0; r < rows; ++r) {
		const bool left_space = std::any_of(left[r].cbegin(), left[r].cend(),
		                                    [&](const placed_t &p) { return is_space(p.key); });
		for (const placed_t &p : right[r]) {
			if (!left_space && is_space(p.key)) {
				left[r].append({ p.key, end_of(left[r]) });
				break;
			}
		}

		const bool left_shift = std::any_of(left[r].cbegin(), left[r].cend(),
		                                    [&](const placed_t &p) { return is_shift(p.key); });
		const bool right_shift = std::any_of(right[r].cbegin(), right[r].cend(),
		                                     [&](const placed_t &p) { return is_shift(p.key); });
		if (left_shift && !right_shift && !right[r].isEmpty() && right[r].last().key.span >= 4) {
			sk_key_t shift;
			for (const placed_t &p : left[r]) {
				if (is_shift(p.key)) shift = p.key;
			}
			right[r].last().key.span -= 2;
			shift.span = 2;
			right[r].append({ shift, end_of(right[r]) });
		}
	}

	int right_origin = group.columns;
	int left_columns = 0;
	int right_end = 0;
	for (int r = 0; r < rows; ++r) {
		left_columns = qMax(left_columns, end_of(left[r]));
		if (!right[r].isEmpty()) right_origin = qMin(right_origin, right[r].first().column);
		right_end = qMax(right_end, end_of(right[r]));
	}
	const int right_columns = qMax(0, right_end - right_origin);

	/* Row 0 is the empty space above the keys; the keys start at 1. */
	for (int r = 0; r < rows; ++r) {
		for (const placed_t &p : left[r]) add_key(p.key, m_half_grids[0], 1 + r, p.column);
		for (const placed_t &p : right[r]) {
			add_key(p.key, m_half_grids[1], 1 + r, p.column - right_origin);
		}
	}

	for (QGridLayout *grid : m_half_grids) {
		const int used = grid == m_half_grids[0] ? left_columns : right_columns;
		for (int c = 0; c < SK_KEYBOARD_MAX_COLUMNS; ++c) {
			grid->setColumnStretch(c, c < used ? 1 : 0);
		}
		grid->setRowStretch(0, 1);
		for (int r = 0; r < rows; ++r) grid->setRowStretch(1 + r, 0);
	}
}

/*
 * Whether the halves show, and where the side buttons go. Split keeps the
 * side buttons on the right half's outer edge, where the bottom keyboard
 * has them; otherwise they go back beside the bottom grid.
 */
void sk_keyboard::update_halves() {
	const bool split = m_style == sk_catalog::STYLE_SPLIT;

	QBoxLayout *right_row = qobject_cast<QBoxLayout *>(m_halves[1]->layout());
	if (split && m_side->parentWidget() != m_halves[1]) {
		right_row->addWidget(m_side, 0);
	} else if (!split && m_side->parentWidget() != this) {
		m_outer->addWidget(m_side, 0);
	}
	fit_side_column();

	m_keys->setVisible(!split);
	const bool shown = split && !isHidden();
	for (QWidget *half : m_halves) half->setVisible(shown);

	m_top_grip->setVisible(m_grips_shown && !split);
	for (QWidget *grip : m_half_grips) grip->setVisible(m_grips_shown);
}

/*
 * The side column as wide as one key of the page shown: the width the
 * page's most common key spans, out of the row's columns plus the
 * column's own share -- K + S is the row, and S = K * span / columns.
 * Counted rather than read off a button, which would be circular: the
 * column's width is what decides the buttons'. Not for the split style,
 * where the column sits in the right half's header and the halves have
 * a width of their own.
 */
void sk_keyboard::fit_side_column() {
	if (!m_side) return;
	const QList<sk_group_t> &groups = walked_groups();
	const bool unsplit = m_side->parentWidget() == this;
	if (!unsplit || m_group < 0 || m_group >= groups.size()) {
		m_side->setMinimumWidth(0);
		m_side->setMaximumWidth(QWIDGETSIZE_MAX);
		return;
	}
	const sk_group_t &group = groups.at(m_group);
	QHash<int, int> spans;
	for (const QList<sk_key_t> &row : group.rows)
		for (const sk_key_t &key : row)
			if (key.kind != sk_key_t::SPACER && key.span > 0) ++spans[key.span];
	int span = 0, most = 0;
	for (auto it = spans.cbegin(); it != spans.cend(); ++it) {
		if (it.value() > most || (it.value() == most && it.key() < span)) {
			span = it.key();
			most = it.value();
		}
	}
	if (span <= 0 || group.columns <= 0) return;
	m_side->setFixedWidth(qMax(SK_KEY_MIN_WIDTH_DP, width() * span / (group.columns + span)));
}

void sk_keyboard::resizeEvent(QResizeEvent *event) {
	QWidget::resizeEvent(event);
	fit_side_column();
}

void sk_keyboard::set_half_width(int width_dp) {
	m_half_width = width_dp;
	for (QWidget *keys : m_half_keys) keys->setFixedWidth(width_dp);
}

void sk_keyboard::set_grips_shown(bool shown) {
	if (shown == m_grips_shown) return;
	m_grips_shown = shown;
	update_halves();
}

int sk_keyboard::row_count() const {
	const QList<sk_group_t> &groups = walked_groups();
	if (m_group < 0 || m_group >= groups.size()) return 1;
	return qMax(1, int(groups.at(m_group).rows.size()));
}

void sk_keyboard::set_bottom_height(int height_dp) {
	if (height_dp > 0) {
		/*
		 * Between the smallest keys anybody may drag to and three fifths
		 * of the window: a keyboard taller than that leaves the terminal
		 * less than the keyboard, which is the problem the bar exists to
		 * solve rather than to cause.
		 */
		const int rows = row_count();
		const int lowest = rows * SMALLEST_KEY_DP + (rows - 1);
		const int highest = qMax(lowest, window()->height() * 3 / 5);
		height_dp = qBound(lowest, height_dp, highest);
	}
	m_bottom_height = qMax(0, height_dp);
	apply_bottom_height();
}

/*
 * The keys' minimum height follows the chosen height, down to
 * SMALLEST_KEY_DP; at 0 everything goes back to the 48dp floor and the
 * keys' own size. Applied again after every rebuild, since a rebuild makes
 * new keys at the default.
 */
void sk_keyboard::apply_bottom_height() {
	const bool chosen = m_bottom_height > 0
	                    && m_style != sk_catalog::STYLE_SPLIT;
	int key = SK_TOUCH_TARGET_DP;
	if (chosen) {
		const int rows = row_count();
		key = qBound(SMALLEST_KEY_DP, (m_bottom_height - (rows - 1)) / rows,
		             SK_TOUCH_TARGET_DP);
		m_keys->setFixedHeight(m_bottom_height);
	} else {
		m_keys->setMinimumHeight(0);
		m_keys->setMaximumHeight(QWIDGETSIZE_MAX);
	}
	for (sk_key_cap *cap : m_keys->findChildren<sk_key_cap *>()) {
		cap->setMinimumHeight(key);
	}
}

bool sk_keyboard::key_under_finger() const {
	return m_touch->pressing();
}

void sk_keyboard::showEvent(QShowEvent *event) {
	QWidget::showEvent(event);
	m_touch->set_past_completions(true);
	update_halves();
}

void sk_keyboard::hideEvent(QHideEvent *event) {
	QWidget::hideEvent(event);
	m_touch->set_past_completions(false);

	/* A key under a finger would go on repeating where nobody sees it. */
	m_touch->cancel();
	drop_accent();
	update_halves();
}

bool sk_keyboard::shift_on() const {
	return m_target && m_target->modifiers().state(SK_MOD_SHIFT) != sk_modifiers::OFF;
}

bool sk_keyboard::altgr_armed() const {
	return m_target
	        && m_target->modifiers().state(SK_MOD_ALTGR)
	                != sk_modifiers::OFF;
}

/*
 * Paint the side icons for the CURRENT palette.
 *
 * Called again on a palette change, because the icons carry their colour
 * rather than taking it from the widget when drawn: a theme switch would
 * otherwise leave a dark glyph on a dark button, which is the failure
 * sk_key_cap avoids by using alpha and this cannot, an icon being
 * pixels.
 */
/*
 * Show, hide and relabel the script toggle.
 *
 * The label says what the button will GIVE you, the way the page button
 * names the page it will move to: under Russian in Latin mode it reads
 * RU, and pressing it reads abc.
 *
 * The id in capitals rather than a sample of the script, which was tried
 * and does not generalise. Three letters of the layout's own AD row is
 * idiomatic for Cyrillic -- YTsU is to a Russian keyboard what QWERTY is
 * to this one -- and wrong for Greek, whose AD row opens on a semicolon
 * and a final sigma. A two-letter id is short, fits the column, and is
 * the same string the setting uses.
 */
void sk_keyboard::refresh_script_button() {
	if (!m_script_button) return;

	const bool offered = !sk_layout_has_latin();
	m_script_button->setVisible(offered);
	if (!offered) return;

	const QString id = sk_keyboard_layout();

	QString named = id;
	for (const sk_keyboard_layout_t &known : sk_keyboard_layouts()) {
		if (known.id == id) named = known.display_name;
	}

	const bool latin = sk_latin_mode();
	m_script_button->setText(latin ? id.toUpper() : QStringLiteral("abc"));

	const QString says = latin
	        ? tr("Switch to %1 letters").arg(named)
	        : tr("Switch to Latin letters");
	m_script_button->setAccessibleName(says);
	m_script_button->setToolTip(says);
}

void sk_keyboard::refresh_side_icons() {
	if (!m_settings_button || !m_hide_button || !m_system_button) return;

	const QColor ink = palette().color(QPalette::ButtonText);
	const int size = qMax(16, int(SK_TOUCH_TARGET_DP * 0.55));

	m_settings_button->setIcon(sk_painted_icon(SK_ICON_SETTINGS, ink, size * 2));
	m_settings_button->setIconSize(QSize(size, size));

	m_hide_button->setIcon(sk_painted_icon(SK_ICON_HIDE, ink, size * 2));
	m_hide_button->setIconSize(QSize(size, size));

	m_system_button->setIcon(sk_painted_icon(SK_ICON_KEYBOARD, ink, size * 2));
	m_system_button->setIconSize(QSize(size, size));
}

void sk_keyboard::changeEvent(QEvent *event) {
	QWidget::changeEvent(event);
	if (event->type() == QEvent::PaletteChange) refresh_side_icons();
}

void sk_keyboard::refresh_letter_labels() {
	/*
	 * Same rule as the modifiers: with no session there is no Shift, so
	 * the letters read lowercase. Returning early left a keyboard drawn
	 * in capitals after the session that shifted it had gone.
	 */
	const bool shifted = shift_on();
	const bool altgr = altgr_armed();

	for (int i = 0; i < m_letter_buttons.size(); ++i) {
		const sk_key_t &key = m_letter_keys.at(i);
		QChar active = char_of(key);

		/* With an accent waiting, the letter it would make. */
		const QChar accented = m_accents.isEmpty() ? QChar() : sk_accented(m_accents, active);
		if (!accented.isNull()) active = accented;

		/*
		 * ANNOTATED while AltGr is idle, because US International is
		 * unfamiliar to most people and a third legend nobody can see is
		 * a feature nobody finds.
		 *
		 * The cap always reads, prominently, the character it will
		 * actually send: the plain letter now, the accented one once
		 * AltGr is armed. The third level rides along as a HINT in the
		 * corner -- smaller and dimmer, the way it is printed on a real
		 * keycap -- and goes away when AltGr arms it, because a hint
		 * repeating what the user has just done is forty caps' worth of
		 * reading at the moment they are hunting for a character.
		 * sk_key_cap draws it; see there for why it is a paint rather
		 * than a longer string.
		 */
		const bool accent = m_prose && accented.isNull() && sk_key_is_accent(key, shifted, altgr);
		m_letter_buttons.at(i)->setText(QString(accent ? accent_legend(active) : active));
		if (m_prose) {
			m_letter_buttons.at(i)->setAccessibleName(accent ? accent_name(active) : QString());
		}

		QChar hint = altgr ? QChar() : QChar(uint(key.altgr_value));
		if (m_prose && (key.dead & 0x4)) hint = accent_legend(hint);
		m_letter_buttons.at(i)->set_hint(hint.isNull() || !m_accents.isEmpty() ? QString() : QString(hint));
	}
}

void sk_keyboard::set_target(sk_target *target) {
	if (m_target == target) return;

	/* A finger still down belongs to the old session; let it go there. */
	if (m_touch) m_touch->cancel();
	m_accents.clear();

	if (m_target) disconnect(&m_target->modifiers(), nullptr, this, nullptr);
	m_target = target;

	if (m_target) {
		connect(&m_target->modifiers(), &sk_modifiers::armed_changed,
		         this, [this](quint8) { refresh_modifiers(); });
		connect(&m_target->modifiers(), &sk_modifiers::locked_changed,
		         this, [this](quint8) { refresh_modifiers(); });
		connect(&m_target->modifiers(), &sk_modifiers::held_changed,
		         this, [this](quint8) { refresh_modifiers(); });
	}

	refresh_modifiers();
}
