#ifndef SK_KEYBOARD_H
#define SK_KEYBOARD_H

#include <QList>
#include <QString>
#include <QStringList>
#include <QWidget>

#include "softkeys/key_cap.h"
#include "softkeys/key_row_layout.h"
#include "softkeys/keyboard_layout.h"

class QAbstractButton;
class QGridLayout;
class sk_target;
class sk_touch_chords;
class QHBoxLayout;
class sk_resize_grip;

/*
 * sk_keyboard -- the keyboard this app draws itself (project.md
 * sec 6.2).
 *
 * Sec 6.2 planned a key ROW: a strip of Ctrl, Esc, Tab and arrows above
 * whatever keyboard Android supplies, because Android's own keyboards
 * expose none of those. That answers the right question on a device where
 * a system keyboard appears. Where none does, the row is a strip of
 * modifiers with nothing to modify, and the terminal cannot be typed into
 * at all.
 *
 * So this is the other half rather than a replacement, and which one is
 * shown is a device-level setting (sec 10.6). The row still exists,
 * unchanged, for people whose system keyboard works and who want its
 * prediction, its languages and its layout.
 *
 * Every key goes through bssh_input_router, exactly as the row's do: one
 * translation path for physical keys, both on-screen keyboards and paste
 * (sec 6.3), or they drift apart.
 */
class sk_keyboard : public QWidget {
	Q_OBJECT

public:
	explicit sk_keyboard(sk_target *target, QWidget *parent = nullptr);

	/* Retargeted when the shown session changes (sec 3, principle 2). */
	void set_target(sk_target *target);

	/*
	 * Which group of keys is on screen. The side button walks these; the
	 * setter exists for restoring one and for tests.
	 */
	void set_group(int index);

	/*
	 * Which keyboard this is: the compact thumb one or the full-size
	 * board (sec 6.2). Rebuilds, because the two do not share a column
	 * grid -- and resets to the first group, since group indices are per
	 * style and a "terminal" index in a two-group catalog is off the end.
	 */
	void set_style(sk_catalog::style_t style);
	int group() const { return m_group; }
	QString group_id() const;

	/*
	 * The page with this id, "numbers" say. False where this keyboard has
	 * none, as the full keyboard has no numbers page.
	 */
	bool show_page(const QString &id);

	/* How many rows of keys the page on screen has. */
	int row_count() const;

	/* The side button, so a test can press what a thumb presses. */
	QAbstractButton *group_button() const { return m_group_button; }

	/*
	 * Draw the keys again, because the CATALOG changed underneath.
	 *
	 * set_style() and set_group() cover a change of mind about which
	 * keys to show; this covers the keys themselves being different --
	 * a new keyboard layout. The widget holds nothing but what it read
	 * from the catalog, so rebuilding is the whole of the update.
	 */
	void rebuild_keys() { rebuild(); }

	/*
	 * The same, only where the keys are older than the catalog: the layout,
	 * the script and the default pages are the application's, and another
	 * keyboard, or a setting, may have changed them since.
	 */
	void follow_catalog();

	/*
	 * Whether a finger is on a key now. QGuiApplication::mouseButtons()
	 * does not say, since the keyboard takes its touches itself.
	 */
	bool key_under_finger() const;

	sk_catalog::style_t style() const { return m_style; }

	/*
	 * The split keyboard's halves (sec 6.2), 0 for the left and 1 for the
	 * right. They live in this widget until somebody places them: the
	 * main window puts them either side of the terminal, where they take
	 * width instead of height, and this widget is then empty while split.
	 * Shown only while split and while this widget is not hidden, so the
	 * window's one show/hide of the keyboard still governs both.
	 */
	QWidget *half(int side) const { return m_halves[side ? 1 : 0]; }

	/*
	 * A place above each half's keys for the application's own widgets,
	 * 0 for the left half and 1 for the right, laid out by a QVBoxLayout:
	 * add to header->layout(). The keys sit at the bottom, where thumbs
	 * are, so a short wide window has a band above them doing nothing --
	 * BeerSSH puts its status line and its input selector there, and the
	 * terminal gets the row they used to take. Empty, it takes no height.
	 * What is added stays the application's; rebuilds leave it alone.
	 */
	QWidget *half_header(int side) const { return m_half_headers[side ? 1 : 0]; }

	/* How wide each half's keys are, in dp; the window decides. */
	void set_half_width(int width_dp);

	/*
	 * How tall the keys are when the keyboard sits under the terminal, in
	 * dp; 0 for their natural height. Below sec 6.2's 48dp floor only
	 * because somebody dragged it there, and never below a 28dp key.
	 */
	void set_bottom_height(int height_dp);

	/* Whether the resize bars show (sec 6.2); a setting decides. */
	void set_grips_shown(bool shown);

	/*
	 * This keyboard's own pages, in the order the side button walks them,
	 * for an application with two keyboards wanting different pages -- a
	 * terminal's and a form's. Empty follows sk_compact_pages(). Refused,
	 * with the reason, on the terms sk_set_compact_pages refuses; the full
	 * keyboard has no pages to choose and ignores this.
	 */
	bool set_pages(const QStringList &ids, QString *why = nullptr);
	QStringList pages() const { return m_pages; }

	/*
	 * Whether a language is written with this keyboard, and not commands.
	 *
	 * The compact letters page has a comma and a full stop, in the places
	 * of Alt and Esc, with the exclamation and question marks on Shift.
	 *
	 * And the layout's accent keys work as on its own board: pressed,
	 * one waits for the letter and goes on it, and the keys show what each
	 * would type; with the space bar, or twice, it is typed alone. Shift
	 * locked then also gives the capital of a letter whose Shift is another
	 * character, as Caps Lock does: a French e-acute has no other way.
	 *
	 * False at the start, as a terminal wants it: a quote or a tilde is
	 * typed at once there (softkeys' project.md sec 6, "Accents").
	 */
	void set_prose(bool on);

	/* Forgets an accent waiting for its letter: that was for another field. */
	void drop_accent();

	/*
	 * The key back to the system keyboard, in the settings key's place,
	 * for an application that switched to this keyboard from that one
	 * (softkeys' project.md sec 4). Off by default.
	 */
	void set_system_key_shown(bool shown);
	QAbstractButton *system_button() const { return m_system_button; }

	/* The smallest a key gets by dragging, in dp. */
	static constexpr int SMALLEST_KEY_DP = 28;

Q_SIGNALS:
	/*
	 * A resize bar was let go: `size_dp` is a split half's width for
	 * STYLE_SPLIT, and the keys' height for the others. The window keeps
	 * it; this widget keeps nothing between runs.
	 */
	void size_chosen(sk_catalog::style_t style, int size_dp);

	/*
	 * The configuration key: show the settings the user would otherwise
	 * reach through the front door and a menu, which from a live session
	 * on a phone is several screens away.
	 */
	void settings_requested();

	/*
	 * The hide key. The keyboard does not hide ITSELF: the window owns
	 * whether it is shown, has to remember that the user asked rather
	 * than the layout deciding, and is the only thing that can bring it
	 * back when the terminal is tapped. A widget that hid itself would
	 * leave nobody holding that state.
	 */
	void hide_requested();

	/*
	 * The system keyboard key: the application hides this keyboard and
	 * brings the system's back, as it did the reverse to get here.
	 */
	void system_keyboard_requested();

protected:
	void changeEvent(QEvent *event) override;
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	void resizeEvent(QResizeEvent *event) override;

private:
	void rebuild();
	bool shift_on() const;
	QChar char_of(const sk_key_t &key) const;
	void type(const sk_key_t &key);
	void send_key(int qt_key, quint8 modifiers);

	/* The groups the side button walks: this keyboard's pages, or the default. */
	QList<sk_group_t> walked_groups() const;
	void refresh_side_icons();
	void refresh_script_button();
	sk_key_cap *make_button(const QString &label, QWidget *parent);
	bool altgr_armed() const;
	void add_key(const sk_key_t &key, QGridLayout *grid, int row, int column);
	void lay_out_split(const sk_group_t &group);
	void update_halves();
	void fit_side_column();
	void apply_bottom_height();
	void refresh_modifiers();

	/*
	 * A letter reads as its capital while Shift is on, because that is
	 * what it will send.
	 *
	 * Not decoration. A soft keyboard's Shift is a LAYOUT change rather
	 * than a modifier on the wire -- the character itself differs -- so a
	 * key still reading "q" while about to send "Q" is the one thing on
	 * screen that could have said so, saying the wrong thing.
	 */
	void refresh_letter_labels();

	sk_target *m_target;
	sk_touch_chords *m_touch = nullptr;

	QWidget *m_keys;
	QGridLayout *m_grid;

	QHBoxLayout *m_outer = nullptr;
	sk_resize_grip *m_top_grip = nullptr;
	sk_resize_grip *m_half_grips[2] = { nullptr, nullptr };
	bool m_grips_shown = true;
	int m_half_width = 0;
	int m_bottom_height = 0;
	int m_drag_from = 0;
	QWidget *m_side = nullptr;
	QWidget *m_halves[2] = { nullptr, nullptr };
	QWidget *m_half_keys[2] = { nullptr, nullptr };
	QWidget *m_half_headers[2] = { nullptr, nullptr };
	QGridLayout *m_half_grids[2] = { nullptr, nullptr };
	sk_side_button *m_group_button;

	/*
	 * In the SIDE COLUMN rather than on a page, and that is the whole
	 * decision (sec 6.2).
	 *
	 * Hide has to be reachable from wherever you are: a key that lives on
	 * the letters page cannot be reached from the numpad, so a user who
	 * cycled over to type a digit would have to cycle back to put the
	 * keyboard away. The side column is the only part of this widget that
	 * does not change when the page button is pressed.
	 *
	 * It also leaves the row arithmetic alone. Both keyboards have rows
	 * that must sum exactly to their own width, and the full-size one is
	 * written in quarter keys where a wrong span puts every key after it
	 * in the wrong place -- so adding two keys to a row is the expensive
	 * way to do this and buys nothing.
	 */
	QAbstractButton *m_settings_button;
	QAbstractButton *m_hide_button;
	sk_side_button *m_script_button;
	QAbstractButton *m_system_button;
	QStringList m_pages;
	bool m_prose = false;
	QString m_accents;   /* pressed, and waiting for their letter */

	int m_group;
	int m_catalog_revision = 0;
	sk_catalog::style_t m_style;

	QList<QAbstractButton *> m_modifier_buttons;
	QList<quint8> m_modifier_values;

	/* Buttons whose label follows Shift; see refresh_letter_labels. */
	/*
	 * The keys that CHANGE under Shift, and what each becomes. Parallel
	 * lists rather than a struct because they are filled and read in one
	 * place each; the second legend is zero for a letter, which takes its
	 * capital instead (sk_shifted_char).
	 */
	QList<sk_key_cap *> m_letter_buttons;
	QList<sk_key_t> m_letter_keys;
};

#endif /* SK_KEYBOARD_H */
