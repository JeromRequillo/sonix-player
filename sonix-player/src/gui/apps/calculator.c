#include "calculator.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/theme.h"

lv_obj_t *calculator_screen;

#define KEY 92
#define KEY_GAP 12
#define COLUMNS 4
#define ROWS 5
#define MAX_DIGITS 9

// What a key does.
typedef enum { K_DIGIT, K_DOT, K_OP, K_EQUALS, K_CLEAR, K_SIGN, K_PERCENT } kind_t;
typedef enum { S_FUNCTION, S_DIGIT, S_OPERATOR } style_t;

typedef struct {
	const char *text;
	kind_t kind;
	char value; // the digit, or the operator: + - * /
	style_t style;
	int column;
	int row;
	int span;
} calc_key_t;

static const calc_key_t KEYS[] = {
	{"AC", K_CLEAR, 0, S_FUNCTION, 0, 0, 1}, {"+/-", K_SIGN, 0, S_FUNCTION, 1, 0, 1},
	{"%", K_PERCENT, 0, S_FUNCTION, 2, 0, 1}, {"÷", K_OP, '/', S_OPERATOR, 3, 0, 1},
	{"7", K_DIGIT, '7', S_DIGIT, 0, 1, 1},	  {"8", K_DIGIT, '8', S_DIGIT, 1, 1, 1},
	{"9", K_DIGIT, '9', S_DIGIT, 2, 1, 1},	  {"×", K_OP, '*', S_OPERATOR, 3, 1, 1},
	{"4", K_DIGIT, '4', S_DIGIT, 0, 2, 1},	  {"5", K_DIGIT, '5', S_DIGIT, 1, 2, 1},
	{"6", K_DIGIT, '6', S_DIGIT, 2, 2, 1},	  {"−", K_OP, '-', S_OPERATOR, 3, 2, 1},
	{"1", K_DIGIT, '1', S_DIGIT, 0, 3, 1},	  {"2", K_DIGIT, '2', S_DIGIT, 1, 3, 1},
	{"3", K_DIGIT, '3', S_DIGIT, 2, 3, 1},	  {"+", K_OP, '+', S_OPERATOR, 3, 3, 1},
	{"0", K_DIGIT, '0', S_DIGIT, 0, 4, 2},	  {".", K_DOT, 0, S_DIGIT, 2, 4, 1},
	{"=", K_EQUALS, 0, S_OPERATOR, 3, 4, 1},
};
#define KEY_COUNT ((int)(sizeof(KEYS) / sizeof(KEYS[0])))

static lv_obj_t *display;
static lv_obj_t *buttons[KEY_COUNT];
static lv_obj_t *clear_label;

// The state of a sum in progress.
static char entry[32] = "0"; // what is being typed, or the last result
static double accumulator;
static char pending;		 // + - * / waiting for its second number, or 0
static bool fresh = true;	 // the next digit starts a new number
static bool error;

static double entry_value(void) { return atof(entry); }

static void set_entry_from(double value) {
	if (isnan(value) || isinf(value)) {
		error = true;
		snprintf(entry, sizeof(entry), "Error");
		return;
	}
	// Nine significant digits, as a small calculator would, and no "-0".
	snprintf(entry, sizeof(entry), "%.9g", value);
	if (strcmp(entry, "-0") == 0) {
		strcpy(entry, "0");
	}
}

// The text as shown: thousands separated, and a size that fits the number.
static void show(void) {
	char shown[48];
	const char *text = entry;
	if (error) {
		snprintf(shown, sizeof(shown), "Error");
	} else {
		const char *start = text[0] == '-' ? text + 1 : text;
		const char *end = start;
		while (*end && *end != '.' && *end != 'e') {
			end++;
		}
		int integer_digits = (int)(end - start);
		size_t used = 0;
		if (text[0] == '-') {
			shown[used++] = '-';
		}
		for (int i = 0; i < integer_digits && used < sizeof(shown) - 8; i++) {
			shown[used++] = start[i];
			int left = integer_digits - 1 - i;
			if (left > 0 && left % 3 == 0 && !strchr(text, 'e')) {
				shown[used++] = ',';
			}
		}
		snprintf(shown + used, sizeof(shown) - used, "%s", end);
	}
	lv_label_set_text(display, shown);

	size_t length = strlen(shown);
	const lv_font_t *font = length <= 7 ? &font_ui_72 : (length <= 10 ? &font_ui_64_bold : &font_ui_36_bold);
	lv_obj_set_style_text_font(display, font, 0);

	// AC becomes C once there is something to clear, as on a phone.
	bool something = !(strcmp(entry, "0") == 0 && !pending);
	lv_label_set_text(clear_label, something ? "C" : "AC");

	// The operator waiting for its second number is drawn inverted.
	for (int i = 0; i < KEY_COUNT; i++) {
		if (KEYS[i].kind != K_OP) {
			continue;
		}
		bool active = pending == KEYS[i].value && fresh;
		lv_obj_set_style_bg_color(buttons[i], active ? lv_color_white() : lv_color_make(255, 159, 10), 0);
		lv_obj_set_style_text_color(lv_obj_get_child(buttons[i], 0), active ? lv_color_make(255, 159, 10) : lv_color_white(), 0);
	}
}

static double apply(double a, char op, double b) {
	switch (op) {
	case '+':
		return a + b;
	case '-':
		return a - b;
	case '*':
		return a * b;
	case '/':
		return b == 0 ? NAN : a / b;
	}
	return b;
}

static void clear_all(void) {
	strcpy(entry, "0");
	accumulator = 0;
	pending = 0;
	fresh = true;
	error = false;
}

static void press(const calc_key_t *key) {
	if (error && key->kind != K_CLEAR) {
		return;
	}
	switch (key->kind) {
	case K_DIGIT: {
		if (fresh) {
			entry[0] = key->value;
			entry[1] = '\0';
			fresh = false;
		} else if (strcmp(entry, "0") == 0) {
			entry[0] = key->value;
		} else {
			int digits = 0;
			for (const char *c = entry; *c; c++) {
				digits += (*c >= '0' && *c <= '9');
			}
			if (digits < MAX_DIGITS) {
				size_t n = strlen(entry);
				entry[n] = key->value;
				entry[n + 1] = '\0';
			}
		}
		break;
	}
	case K_DOT:
		if (fresh) {
			strcpy(entry, "0.");
			fresh = false;
		} else if (!strchr(entry, '.')) {
			strcat(entry, ".");
		}
		break;
	case K_OP:
		if (pending && !fresh) {
			set_entry_from(apply(accumulator, pending, entry_value()));
			if (error) {
				break;
			}
		}
		accumulator = entry_value();
		pending = key->value;
		fresh = true;
		break;
	case K_EQUALS:
		if (pending) {
			set_entry_from(apply(accumulator, pending, entry_value()));
			pending = 0;
			fresh = true;
		}
		break;
	case K_CLEAR:
		clear_all();
		break;
	case K_SIGN:
		if (strcmp(entry, "0") != 0) {
			if (entry[0] == '-') {
				memmove(entry, entry + 1, strlen(entry));
			} else {
				memmove(entry + 1, entry, strlen(entry) + 1);
				entry[0] = '-';
			}
		}
		break;
	case K_PERCENT:
		set_entry_from(entry_value() / 100.0);
		fresh = true;
		break;
	}
	show();
}

// The keys take their colours from the theme each time the page comes up: dark
// keys on the dark page, light grey ones on the light.
static void restyle(void) {
	bool dark = theme()->dark;
	for (int i = 0; i < KEY_COUNT; i++) {
		const calc_key_t *key = &KEYS[i];
		lv_color_t base;
		lv_color_t pressed;
		lv_color_t text;
		if (key->style == S_OPERATOR) {
			base = lv_color_make(255, 159, 10);
			pressed = lv_color_make(255, 200, 100);
			text = lv_color_white();
		} else if (key->style == S_FUNCTION) {
			base = dark ? lv_color_make(165, 165, 165) : lv_color_make(200, 200, 206);
			pressed = dark ? lv_color_make(215, 215, 215) : lv_color_make(170, 170, 176);
			text = lv_color_black();
		} else {
			base = dark ? lv_color_make(51, 51, 51) : lv_color_make(255, 255, 255);
			pressed = dark ? lv_color_make(115, 115, 115) : lv_color_make(210, 210, 216);
			text = dark ? lv_color_white() : lv_color_black();
		}
		lv_obj_set_style_bg_color(buttons[i], base, 0);
		lv_obj_set_style_bg_color(buttons[i], pressed, LV_STATE_PRESSED);
		lv_obj_set_style_text_color(lv_obj_get_child(buttons[i], 0), text, 0);
	}
	show();
}

static void shown_cb(lv_event_t *e) {
	(void)e;
	restyle();
}

static void key_cb(lv_event_t *e) { press(lv_event_get_user_data(e)); }

void calculator_init(gui_config_t *cfg) {
	lv_obj_add_style(calculator_screen, &theme_style_screen, 0); // the page follows light and dark

	int grid_w = COLUMNS * KEY + (COLUMNS - 1) * KEY_GAP;
	int left = (cfg->screen_width - grid_w) / 2;
	int grid_h = ROWS * KEY + (ROWS - 1) * KEY_GAP;
	int top = cfg->screen_height - grid_h - 28;

	display = lv_label_create(calculator_screen);
	lv_label_set_text(display, "0");
	lv_obj_add_style(display, &theme_style_text, 0);
	lv_obj_set_style_text_font(display, &font_ui_72, 0);
	lv_obj_set_style_text_align(display, LV_TEXT_ALIGN_RIGHT, 0);
	lv_label_set_long_mode(display, LV_LABEL_LONG_CLIP);
	lv_obj_set_width(display, grid_w);
	lv_obj_align(display, LV_ALIGN_TOP_LEFT, left, top - 100);

	for (int i = 0; i < KEY_COUNT; i++) {
		const calc_key_t *key = &KEYS[i];
		lv_color_t base = key->style == S_OPERATOR ? lv_color_make(255, 159, 10)
							: key->style == S_FUNCTION ? lv_color_make(165, 165, 165)
													   : lv_color_make(51, 51, 51);
		lv_color_t pressed = key->style == S_OPERATOR ? lv_color_make(255, 200, 100)
							 : key->style == S_FUNCTION ? lv_color_make(215, 215, 215)
														: lv_color_make(115, 115, 115);

		lv_obj_t *button = lv_button_create(calculator_screen);
		lv_obj_remove_style_all(button);
		int width = key->span * KEY + (key->span - 1) * KEY_GAP;
		lv_obj_set_size(button, width, KEY);
		lv_obj_set_pos(button, left + key->column * (KEY + KEY_GAP), top + key->row * (KEY + KEY_GAP));
		lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_bg_color(button, base, 0);
		lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
		lv_obj_set_style_bg_color(button, pressed, LV_STATE_PRESSED);

		lv_obj_t *label = lv_label_create(button);
		lv_label_set_text(label, key->text);
		lv_obj_set_style_text_font(label, &font_ui_36_bold, 0);
		lv_obj_set_style_text_color(label, key->style == S_FUNCTION ? lv_color_black() : lv_color_white(), 0);
		if (key->span > 1) {
			lv_obj_align(label, LV_ALIGN_LEFT_MID, 36, 0);
		} else {
			lv_obj_center(label);
		}
		lv_obj_add_event_cb(button, key_cb, LV_EVENT_CLICKED, (void *)key);
		buttons[i] = button;
		if (key->kind == K_CLEAR) {
			clear_label = label;
		}
	}
	lv_obj_add_event_cb(calculator_screen, shown_cb, LV_EVENT_SCREEN_LOAD_START, NULL);
	restyle();
}
