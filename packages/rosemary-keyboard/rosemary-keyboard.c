/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Asaad Khan
 *
 * Floating touch keyboard that behaves like a physical PC keyboard: it creates
 * a uinput keyboard and sends real key codes, so layout, shortcuts, lock keys
 * and key repeat are handled by the system as for any USB keyboard.
 *
 * Modifiers: hold one finger on it and type, or tap it to apply it to the next
 * key (tap again to let go), or long-press to keep it down until tapped.
 *
 * Launching a second instance closes the running one.
 */
#include <errno.h>
#include <fcntl.h>
#include <glib-unix.h>
#include <gtk-layer-shell.h>
#include <gtk/gtk.h>
#include <linux/uinput.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define BAR 0.75             /* title bar height, in key units */
#define ROW 0.9              /* key row height, in key units */
#define LONG_PRESS_US 500000
#define MAX_CONTACTS 16

enum mod_state { OFF, TOUCHED, LATCHED, LOCKED };
enum action { TYPE, DRAG, NUMPAD, SMALLER, BIGGER, CLOSE };

struct key {
	const char *label;
	int code;
	enum action action;
	double x, y, w, h;   /* in key units; y from the top of the title bar */
	int is_mod, numpad;
	enum mod_state state;
	int used;            /* another key was pressed while this modifier was touched */
	gint64 since;
	int touches;
};

struct contact {
	void *id;
	struct key *key;
	double x, y;         /* where a drag started, inside the window */
};

static struct key keys[140];
static int nkeys;
static struct contact contacts[MAX_CONTACTS];
static GtkWidget *window, *area;
static int uinput = -1;
static guint led_watch;
static int show_numpad, caps_on, num_on;
static double wanted_unit = 100, unit = 100;
static int left, top, placed;
static gint64 last_move;

static void add(const char *label, int code, double x, double y, double w, double h)
{
	struct key *k = &keys[nkeys++];

	k->label = label;
	k->code = code;
	k->x = x;
	k->y = y;
	k->w = w;
	k->h = h;
	k->is_mod = code == KEY_LEFTSHIFT || code == KEY_RIGHTSHIFT || code == KEY_LEFTCTRL ||
		    code == KEY_RIGHTCTRL || code == KEY_LEFTALT || code == KEY_RIGHTALT ||
		    code == KEY_LEFTMETA || code == KEY_RIGHTMETA;
}

struct def {
	const char *label;
	int code;
	double width;        /* code 0 is a gap */
};

static void add_row(int row, double x, const struct def *d)
{
	for (; d->width > 0; d++) {
		if (d->code)
			add(d->label, d->code, x, BAR + row * ROW, d->width, ROW);
		x += d->width;
	}
}

#define K(l, c) { l, c, 1 }

static void build_layout(void)
{
	static const struct def r0[] = {
		K("Esc", KEY_ESC), { 0, 0, 1 }, K("F1", KEY_F1), K("F2", KEY_F2), K("F3", KEY_F3),
		K("F4", KEY_F4), { 0, 0, .5 }, K("F5", KEY_F5), K("F6", KEY_F6), K("F7", KEY_F7),
		K("F8", KEY_F8), { 0, 0, .5 }, K("F9", KEY_F9), K("F10", KEY_F10), K("F11", KEY_F11),
		K("F12", KEY_F12), { 0, 0, .25 }, K("PrtSc", KEY_SYSRQ), K("ScrLk", KEY_SCROLLLOCK),
		K("Pause", KEY_PAUSE), { 0 } };
	static const struct def r1[] = {
		K("~\n`", KEY_GRAVE), K("!\n1", KEY_1), K("@\n2", KEY_2), K("#\n3", KEY_3),
		K("$\n4", KEY_4), K("%\n5", KEY_5), K("^\n6", KEY_6), K("&\n7", KEY_7),
		K("*\n8", KEY_8), K("(\n9", KEY_9), K(")\n0", KEY_0), K("_\n-", KEY_MINUS),
		K("+\n=", KEY_EQUAL), { "\u232b Backspace", KEY_BACKSPACE, 2 }, { 0, 0, .25 },
		K("Ins", KEY_INSERT), K("Home", KEY_HOME), K("PgUp", KEY_PAGEUP), { 0 } };
	static const struct def r2[] = {
		{ "Tab", KEY_TAB, 1.5 }, K("Q", KEY_Q), K("W", KEY_W), K("E", KEY_E), K("R", KEY_R),
		K("T", KEY_T), K("Y", KEY_Y), K("U", KEY_U), K("I", KEY_I), K("O", KEY_O),
		K("P", KEY_P), K("{\n[", KEY_LEFTBRACE), K("}\n]", KEY_RIGHTBRACE),
		{ "|\n\\", KEY_BACKSLASH, 1.5 }, { 0, 0, .25 }, K("Del", KEY_DELETE),
		K("End", KEY_END), K("PgDn", KEY_PAGEDOWN), { 0 } };
	static const struct def r3[] = {
		{ "Caps Lock", KEY_CAPSLOCK, 1.75 }, K("A", KEY_A), K("S", KEY_S), K("D", KEY_D),
		K("F", KEY_F), K("G", KEY_G), K("H", KEY_H), K("J", KEY_J), K("K", KEY_K),
		K("L", KEY_L), K(":\n;", KEY_SEMICOLON), K("\"\n'", KEY_APOSTROPHE),
		{ "Enter", KEY_ENTER, 2.25 }, { 0 } };
	static const struct def r4[] = {
		{ "Shift", KEY_LEFTSHIFT, 2.25 }, K("Z", KEY_Z), K("X", KEY_X), K("C", KEY_C),
		K("V", KEY_V), K("B", KEY_B), K("N", KEY_N), K("M", KEY_M), K("<\n,", KEY_COMMA),
		K(">\n.", KEY_DOT), K("?\n/", KEY_SLASH), { "Shift", KEY_RIGHTSHIFT, 2.75 },
		{ 0, 0, 1.25 }, K("\u2191", KEY_UP), { 0 } };
	static const struct def r5[] = {
		{ "Ctrl", KEY_LEFTCTRL, 1.25 }, { "Super", KEY_LEFTMETA, 1.25 },
		{ "Alt", KEY_LEFTALT, 1.25 }, { " ", KEY_SPACE, 6.25 },
		{ "AltGr", KEY_RIGHTALT, 1.25 }, { "Super", KEY_RIGHTMETA, 1.25 },
		{ "Menu", KEY_COMPOSE, 1.25 }, { "Ctrl", KEY_RIGHTCTRL, 1.25 }, { 0, 0, .25 },
		K("\u2190", KEY_LEFT), K("\u2193", KEY_DOWN), K("\u2192", KEY_RIGHT), { 0 } };
	static const struct {
		const char *label;
		int code;
		double x, row, w, rows;
	} pad[] = {
		{ "Num\nLock", KEY_NUMLOCK, 0, 1, 1, 1 }, { "/", KEY_KPSLASH, 1, 1, 1, 1 },
		{ "*", KEY_KPASTERISK, 2, 1, 1, 1 }, { "-", KEY_KPMINUS, 3, 1, 1, 1 },
		{ "7", KEY_KP7, 0, 2, 1, 1 }, { "8", KEY_KP8, 1, 2, 1, 1 },
		{ "9", KEY_KP9, 2, 2, 1, 1 }, { "+", KEY_KPPLUS, 3, 2, 1, 2 },
		{ "4", KEY_KP4, 0, 3, 1, 1 }, { "5", KEY_KP5, 1, 3, 1, 1 },
		{ "6", KEY_KP6, 2, 3, 1, 1 }, { "1", KEY_KP1, 0, 4, 1, 1 },
		{ "2", KEY_KP2, 1, 4, 1, 1 }, { "3", KEY_KP3, 2, 4, 1, 1 },
		{ "Enter", KEY_KPENTER, 3, 4, 1, 2 }, { "0", KEY_KP0, 0, 5, 2, 1 },
		{ ".", KEY_KPDOT, 2, 5, 1, 1 },
	};
	const struct def *rows[] = { r0, r1, r2, r3, r4, r5 };

	for (int i = 0; i < 6; i++)
		add_row(i, 0, rows[i]);
	for (size_t i = 0; i < G_N_ELEMENTS(pad); i++) {
		add(pad[i].label, pad[i].code, 18.5 + pad[i].x, BAR + pad[i].row * ROW, pad[i].w,
		    pad[i].rows * ROW);
		keys[nkeys - 1].numpad = 1;
	}
}

static double total_width(void)
{
	return show_numpad ? 22.5 : 18.25;
}

static void add_controls(void)
{
	static const struct {
		const char *label;
		enum action action;
		double from_right, w;
	} c[] = {
		{ "\u2715 Close", CLOSE, 2.5, 2.5 }, { "A+", BIGGER, 4, 1.25 },
		{ "A\u2212", SMALLER, 5.5, 1.25 }, { "Numpad", NUMPAD, 8, 2.25 },
		{ "\u2630  drag to move", DRAG, 0, 0 },
	};

	for (size_t i = 0; i < G_N_ELEMENTS(c); i++) {
		add(c[i].label, 0, c[i].from_right, 0, c[i].w, BAR);
		keys[nkeys - 1].action = c[i].action;
	}
}

/* The title bar buttons hang from the right edge, whatever the width. */
static void key_rect(const struct key *k, double *x, double *y, double *w, double *h)
{
	double kx = k->x, kw = k->w;

	if (k->action == DRAG) {
		kx = 0;
		kw = total_width() - 8.25;
	} else if (k->action != TYPE) {
		kx = total_width() - k->x;
	}
	*x = kx * unit;
	*y = k->y * unit;
	*w = kw * unit;
	*h = k->h * unit;
}

static void send(int type, int code, int value)
{
	struct input_event ev = { .type = type, .code = code, .value = value };

	if (write(uinput, &ev, sizeof(ev)) != sizeof(ev))
		g_warning("uinput write: %s", g_strerror(errno));
}

static void send_key(int code, int down)
{
	send(EV_KEY, code, down);
	send(EV_SYN, SYN_REPORT, 0);
}

static void get_screen(int *width, int *height)
{
	GdkDisplay *display = gdk_display_get_default();
	GdkMonitor *monitor = gdk_display_get_monitor(display, 0);
	GdkRectangle geometry = { 0, 0, 1080, 2400 };

	if (monitor)
		gdk_monitor_get_geometry(monitor, &geometry);
	*width = geometry.width;
	*height = geometry.height;
}

/* Size the window to the screen and keep all of it on screen. */
static void relayout(void)
{
	int sw, sh, w, h;

	get_screen(&sw, &sh);
	unit = MIN(wanted_unit, sw / total_width());
	w = total_width() * unit;
	h = (BAR + 6 * ROW) * unit;
	if (!placed) {
		left = (sw - w) / 2;
		top = sh - h - 130; /* leaves the dock visible */
		placed = 1;
	}
	left = CLAMP(left, 0, MAX(0, sw - w));
	top = CLAMP(top, 0, MAX(0, sh - h));
	gtk_layer_set_margin(GTK_WINDOW(window), GTK_LAYER_SHELL_EDGE_LEFT, left);
	gtk_layer_set_margin(GTK_WINDOW(window), GTK_LAYER_SHELL_EDGE_TOP, top);
	gtk_widget_set_size_request(area, w, h);
	gtk_window_resize(GTK_WINDOW(window), 1, 1);
	gtk_widget_queue_draw(area);
}

static struct key *key_at(double px, double py)
{
	for (int i = nkeys - 1; i >= 0; i--) {
		double x, y, w, h;

		if (keys[i].numpad && !show_numpad)
			continue;
		key_rect(&keys[i], &x, &y, &w, &h);
		if (px >= x && px < x + w && py >= y && py < y + h)
			return &keys[i];
	}
	return NULL;
}

static void press(struct contact *c, double x, double y)
{
	struct key *k = c->key;

	c->x = x;
	c->y = y;
	if (k->action != TYPE)
		return;
	k->touches++;
	if (k->is_mod) {
		if (k->state == LATCHED || k->state == LOCKED) {
			send_key(k->code, 0);
			k->state = OFF;
		} else if (k->state == OFF) {
			send_key(k->code, 1);
			k->state = TOUCHED;
			k->used = 0;
			k->since = g_get_monotonic_time();
		}
		return;
	}
	for (int i = 0; i < nkeys; i++)
		if (keys[i].state == TOUCHED)
			keys[i].used = 1;
	if (k->touches == 1)
		send_key(k->code, 1);
}

static void release(struct contact *c, double x, double y, int cancelled)
{
	struct key *k = c->key;

	if (k->action != TYPE) {
		if (cancelled || key_at(x, y) != k)
			return;
		if (k->action == CLOSE) {
			gtk_widget_destroy(window);
			return;
		}
		if (k->action == NUMPAD)
			show_numpad = !show_numpad;
		else if (k->action == SMALLER)
			wanted_unit = MAX(60, unit - 10);
		else if (k->action == BIGGER)
			wanted_unit = MIN(150, unit + 10);
		if (k->action != DRAG)
			relayout();
		return;
	}
	if (--k->touches > 0)
		return;
	if (k->is_mod) {
		if (k->state != TOUCHED)
			return;
		if (k->used || cancelled) {
			send_key(k->code, 0);
			k->state = OFF;
		} else {
			k->state = g_get_monotonic_time() - k->since > LONG_PRESS_US ? LOCKED
										     : LATCHED;
		}
		return;
	}
	send_key(k->code, 0);
	for (int i = 0; i < nkeys; i++) {
		if (keys[i].state == LATCHED) {
			send_key(keys[i].code, 0);
			keys[i].state = OFF;
		}
	}
}

static void drag(const struct contact *c, double x, double y)
{
	/* Coordinates are relative to the window, which only moves once the
	 * compositor has applied the last margin, so do not add up stale deltas. */
	if (g_get_monotonic_time() - last_move < 40000)
		return;
	left += x - c->x;
	top += y - c->y;
	last_move = g_get_monotonic_time();
	relayout();
}

static struct contact *find_contact(void *id)
{
	for (int i = 0; i < MAX_CONTACTS; i++)
		if (contacts[i].key && contacts[i].id == id)
			return &contacts[i];
	return NULL;
}

/* phase: 0 down, 1 motion, 2 up, 3 cancel */
static void pointer(void *id, int phase, double x, double y)
{
	struct contact *c = find_contact(id);

	if (phase == 0) {
		struct key *k = key_at(x, y);

		for (int i = 0; !c && i < MAX_CONTACTS; i++)
			if (!contacts[i].key)
				c = &contacts[i];
		if (!c || !k)
			return;
		c->id = id;
		c->key = k;
		press(c, x, y);
	} else if (!c) {
		return;
	} else if (phase == 1) {
		if (c->key->action == DRAG)
			drag(c, x, y);
		return;
	} else {
		struct contact done = *c;

		c->key = NULL;
		release(&done, x, y, phase == 3);
	}
	if (GTK_IS_WIDGET(area))
		gtk_widget_queue_draw(area);
}

static gboolean on_event(GtkWidget *widget, GdkEvent *event, gpointer data)
{
	(void)widget;
	(void)data;
	switch (event->type) {
	case GDK_TOUCH_BEGIN:
	case GDK_TOUCH_UPDATE:
	case GDK_TOUCH_END:
	case GDK_TOUCH_CANCEL:
		pointer(event->touch.sequence,
			event->type == GDK_TOUCH_BEGIN ? 0 :
			event->type == GDK_TOUCH_UPDATE ? 1 :
			event->type == GDK_TOUCH_END ? 2 : 3,
			event->touch.x, event->touch.y);
		return TRUE;
	case GDK_BUTTON_PRESS:
	case GDK_BUTTON_RELEASE:
		if (gdk_event_get_pointer_emulated(event) || event->button.button != 1)
			return TRUE;
		pointer(&uinput, event->type == GDK_BUTTON_PRESS ? 0 : 2, event->button.x,
			event->button.y);
		return TRUE;
	case GDK_MOTION_NOTIFY:
		if (!gdk_event_get_pointer_emulated(event))
			pointer(&uinput, 1, event->motion.x, event->motion.y);
		return TRUE;
	default:
		return FALSE;
	}
}

static gboolean on_draw(GtkWidget *widget, cairo_t *cr, gpointer data)
{
	PangoLayout *layout = gtk_widget_create_pango_layout(widget, NULL);
	PangoFontDescription *font = pango_font_description_from_string("Inter, Sans");

	(void)data;
	cairo_set_source_rgb(cr, .10, .10, .11);
	cairo_paint(cr);
	pango_layout_set_alignment(layout, PANGO_ALIGN_CENTER);
	for (int i = 0; i < nkeys; i++) {
		struct key *k = &keys[i];
		double x, y, w, h;
		int tw, th;
		int lit = k->touches > 0 || k->state != OFF ||
			  (k->code == KEY_CAPSLOCK && caps_on) || (k->code == KEY_NUMLOCK && num_on);

		if (k->numpad && !show_numpad)
			continue;
		key_rect(k, &x, &y, &w, &h);
		if (lit)
			cairo_set_source_rgb(cr, .20, .48, .95);
		else if (k->action == CLOSE)
			cairo_set_source_rgb(cr, .62, .18, .18);
		else if (k->action == DRAG)
			cairo_set_source_rgb(cr, .14, .14, .15);
		else
			cairo_set_source_rgb(cr, .24, .24, .26);
		cairo_rectangle(cr, x + 2, y + 2, w - 4, h - 4);
		cairo_fill(cr);
		pango_font_description_set_absolute_size(
			font, unit * (strlen(k->label) <= 3 ? .34 : .23) * PANGO_SCALE);
		pango_layout_set_font_description(layout, font);
		pango_layout_set_text(layout, k->label, -1);
		pango_layout_get_pixel_size(layout, &tw, &th);
		cairo_set_source_rgb(cr, 1, 1, 1);
		cairo_move_to(cr, x + (w - tw) / 2, y + (h - th) / 2);
		pango_cairo_show_layout(cr, layout);
		if (k->state == LOCKED) {
			cairo_rectangle(cr, x + w * .3, y + h - 10, w * .4, 4);
			cairo_fill(cr);
		}
	}
	pango_font_description_free(font);
	g_object_unref(layout);
	return TRUE;
}

/* The system reports the Caps Lock and Num Lock lights back to the device. */
static gboolean on_leds(gint fd, GIOCondition condition, gpointer data)
{
	struct input_event ev;

	(void)condition;
	(void)data;
	while (read(fd, &ev, sizeof(ev)) == sizeof(ev)) {
		if (ev.type != EV_LED)
			continue;
		if (ev.code == LED_CAPSL)
			caps_on = ev.value;
		else if (ev.code == LED_NUML)
			num_on = ev.value;
		if (area)
			gtk_widget_queue_draw(area);
	}
	return G_SOURCE_CONTINUE;
}

static int open_uinput(void)
{
	struct uinput_setup setup = { .id = { .bustype = BUS_VIRTUAL, .vendor = 1, .product = 1 },
				      .name = "rosemary touch keyboard" };
	int fd = open("/dev/uinput", O_RDWR | O_NONBLOCK | O_CLOEXEC);

	if (fd < 0)
		return -1;
	ioctl(fd, UI_SET_EVBIT, EV_KEY);
	ioctl(fd, UI_SET_EVBIT, EV_LED);
	ioctl(fd, UI_SET_LEDBIT, LED_CAPSL);
	ioctl(fd, UI_SET_LEDBIT, LED_NUML);
	for (int i = 0; i < nkeys; i++)
		if (keys[i].code)
			ioctl(fd, UI_SET_KEYBIT, keys[i].code);
	if (ioctl(fd, UI_DEV_SETUP, &setup) || ioctl(fd, UI_DEV_CREATE)) {
		close(fd);
		return -1;
	}
	return fd;
}

static void on_destroy(GtkWidget *widget, gpointer data)
{
	(void)widget;
	/* Stop watching first: a destroyed device polls as ready for ever. */
	g_source_remove(led_watch);
	/* Destroying the device releases any key that is still down. */
	ioctl(uinput, UI_DEV_DESTROY);
	close(uinput);
	uinput = -1;
	area = NULL;
	window = NULL;
	g_application_quit(G_APPLICATION(data));
}

static void on_activate(GtkApplication *app, gpointer data)
{
	GdkScreen *screen;

	(void)data;
	if (window) {
		gtk_widget_destroy(window);
		return;
	}
	uinput = open_uinput();
	if (uinput < 0) {
		g_printerr("cannot create a keyboard on /dev/uinput: %s\n", g_strerror(errno));
		return;
	}
	if (!gtk_layer_is_supported()) {
		g_printerr("the compositor does not offer layer-shell to this program\n");
		return;
	}
	window = gtk_application_window_new(app);
	gtk_layer_init_for_window(GTK_WINDOW(window));
	gtk_layer_set_layer(GTK_WINDOW(window), GTK_LAYER_SHELL_LAYER_OVERLAY);
	gtk_layer_set_namespace(GTK_WINDOW(window), "keyboard");
	gtk_layer_set_anchor(GTK_WINDOW(window), GTK_LAYER_SHELL_EDGE_LEFT, TRUE);
	gtk_layer_set_anchor(GTK_WINDOW(window), GTK_LAYER_SHELL_EDGE_TOP, TRUE);

	area = gtk_drawing_area_new();
	gtk_widget_add_events(area, GDK_TOUCH_MASK | GDK_BUTTON_PRESS_MASK |
					    GDK_BUTTON_RELEASE_MASK | GDK_BUTTON1_MOTION_MASK);
	g_signal_connect(area, "event", G_CALLBACK(on_event), NULL);
	g_signal_connect(area, "draw", G_CALLBACK(on_draw), NULL);
	gtk_container_add(GTK_CONTAINER(window), area);
	g_signal_connect(window, "destroy", G_CALLBACK(on_destroy), app);

	screen = gdk_screen_get_default();
	g_signal_connect_swapped(screen, "size-changed", G_CALLBACK(relayout), NULL);
	g_signal_connect_swapped(screen, "monitors-changed", G_CALLBACK(relayout), NULL);
	led_watch = g_unix_fd_add(uinput, G_IO_IN, on_leds, NULL);
	relayout();
	gtk_widget_show_all(window);
}

int main(int argc, char **argv)
{
	GtkApplication *app;
	int status;

	gdk_set_allowed_backends("wayland");
	build_layout();
	add_controls();
	app = gtk_application_new("org.rosemary.Keyboard", G_APPLICATION_DEFAULT_FLAGS);
	g_signal_connect(app, "activate", G_CALLBACK(on_activate), NULL);
	status = g_application_run(G_APPLICATION(app), argc, argv);
	g_object_unref(app);
	return status;
}
