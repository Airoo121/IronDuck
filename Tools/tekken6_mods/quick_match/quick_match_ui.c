/* Quick Match, game side: the screens before the match. Each one is the game's own window
 * (the one of BATTLE SETTINGS) with its own title, the texts the app puts into it (qm_mail.list)
 * and the game's help line, sounds and button line. It is a screen of the online mode like the
 * Battle Lobby, so the game opens it, draws it and closes it as it does its own. */
#include "quick_match.h"

void qm_use_room(void);
void qm_place(u32 movie, u32 part, u32 cursor);  /* the cursor onto a face */

enum { SOUND_MOVE = 0x8A3, SOUND_BACK = 0x8A5, SOUND_OK = 0x8E8 };
/* Pad of this player, with the menus' repeat. */
#define PAD_UP 0x100000u
#define PAD_DOWN 0x200000u
#define PAD_LEFT 0x400000u
#define PAD_RIGHT 0x800000u
/* The game's own rule for the two models of a fighter: the button it is chosen with. */
#define PAD_SQUARE 0x4000000u
#define PAD_TRIANGLE 0x1000000u
#define PAD_MODEL_1 0x5000000u  /* square, triangle */
#define PAD_MODEL_2 0x8000000u  /* cross, circle; circle goes back here */
/* The button line's pictures. */
enum { ICON_CROSS = 1, ICON_CIRCLE = 2, ICON_SQUARE = 0xE027, ICON_TRIANGLE = 0xE026, ICON_START = 0xE036, ICON_UP_DOWN = 0x2542, ICON_ALL_WAYS = 0x254B };

/* The window object. */
#define WINDOW_BYTES 0x3D20u
#define FRAME(w) ((w) + 0x200u)
#define TITLE(w) ((w) + 0x6E0u)
#define HELP(w) ((w) + 0x2Cu)
#define LIST_BYTES 0x1400u          /* behind it, for the app's texts */
#define TOP_MENU_CODE 0x08BC0280u  /* function table of the Network menu's screen */
#define CHARACTER_NAMES 0x08BE52C0u
#define GRID 0x08B9C808u            /* character select: 2 rows of 22, 8 bytes a cell */

#define page qm_mail.page
static u32 cursor, cell, window, shown_size, screen_code[17];

static void sound(u32 id) { CALL3(0x089673D0u, id, 0, 0); }

static u32 cell_character(u32 cell) { return HALF(GRID + 8 * cell); }
static void find_cell(u32 id) {
	u32 i;
	for (i = 0; i < 44; ++i) if (cell_character(i) == id) cell = i;
}
/* One step in the select screen's two rows of 22, over the "?" at their ends. */
static void move_cell(int right, u32 other_row) {
	u32 n = 44;
	if (other_row) cell = (cell + 22) % 44;
	do {
		if (right) cell = cell / 22 * 22 + (cell % 22 + 22 + right) % 22;
	} while (--n && cell_character(cell) >= 0x2B && (right || (right = 1)));
}

/* --- The window ------------------------------------------------------------------- */

static u32 font(u32 slot) {  /* the online mode's fonts */
	const u32 res = WORD(HUB + 0x2C8);
	u32 index, entry;
	if (!res) return 0;
	index = WORD(res + slot);
	entry = index < 21 ? WORD(res + 0xCC + 24 * index) : 0;
	return entry ? *(volatile u8 *)(entry + 0x5C + 10) : 255;
}
/* One text in front of the windows (as the game's keyboard), and the font's size as it was. */
static void print(u32 slot, u32 size, u32 align, u32 x, u32 y, u32 rgb, const char *text) {
	qm_call(0x088872B8u, (u32)"%F%A%S%h%v%C", font(slot), align, size, x, y, rgb);
	CALL2(0x088872B8u, (u32)"%s", (u32)text);
	CALL2(0x088872B8u, (u32)"%S", 100);
}
/* The app's texts. */
static void draw_texts(void) {
	u32 p = qm_mail.list;
	while (WORD(p)) {
		const u32 at = WORD(p + 4), color = WORD(p);
		const char *text = (const char *)(p + 8);
		print(0x2FC + (at >> 18 & 12), at >> 24, at >> 18 & 3, at & 0x3FF, at >> 10 & 0xFF, color, text);
		p += 8;
		while (*(volatile u8 *)p++) {}
		p = (p + 3) & ~3u;
	}
}
static void open_window(void) {
	u32 i;
	window = qm_call(0x0887CE24u, WINDOW_BYTES + LIST_BYTES, 0, 0, 0, 16, 0, 0);
	if (!window) return;
	qm_message_text = " ";
	CALL3(0x08A35044u, window, 0, 0);
	qm_message_text = 0;
	shown_size = 0;
	for (i = 0; i < 5; ++i) CALL2(0x0897AC9Cu, window + 0x15C0u + 0x8C0u * i, (u32)" ");  /* the values of the battle settings */
	qm_mail.list = window + WINDOW_BYTES;
	WORD(qm_mail.list) = 0;
}
static void close_window(void) {
	if (!window) return;
	CALL1(WORD(WORD(window)), window);
	qm_call(0x0887CA7Cu, window, 0, 0, 0, 0, 0, 0);
	window = qm_mail.list = 0;
}
/* --- The game's own character select ------------------------------------------------ */

/* The select screen's packages: the picture (frame, faces, names, cursors) with its textures,
 * loaded and drawn by the class the online mode uses for its pictures. Until it is there the
 * page works with the name in the window alone. The big pictures of the fighters are a third
 * package, too large for this place as a whole: only the one on the screen is read. */
#define PICTURE_BYTES 0xF0u
#define FILE_BYTES 0xACu
#define CELL_PARTS 0x08B9CE98u  /* the part with a fighter's face in the grid, by fighter; -1 none */
#define BIG_PICTURES 0x08B9CF44u  /* the number of the big picture, by fighter and side */
#define BIG_NAMES 0x08B9D0A4u
enum { PART_PICTURE = 2, PART_NAME = 5, PART_CURSOR = 0x42 };  /* player 1's; player 2's is the next one */
enum { BIG_LIST, BIG_FIRST, BIG_BLOCKS = 3 };  /* {count, {start, bytes}...}, and two pictures in turn */
#define BIG_LIST_BYTES 0x800u
#define BIG_MOST_BYTES 0x20000u
#define NONE 0xFFFFu
#define LOAD_FRAMES 180u  /* after that the page works without the picture */
static u32 picture, picture_ready, picture_frames, shown_fighter, shown_big[2];  /* own side, other side */
static u32 big[BIG_BLOCKS][3];  /* the game's memory handles */
static int big_slot[BIG_BLOCKS];  /* the game's eight places for loaded textures */
static u32 big_number[BIG_BLOCKS], big_file, big_target, big_off;
u32 qm_part[2];  /* start and length, for qm_part_hook */

static u32 code_size(u32 at, u32 otherwise) {  /* lui / ori in the select screen's loader */
	const u32 size = (u32)HALF(at) << 16 | HALF(at + 4);
	return size >= 0x1000 && size < 0x400000 ? size : otherwise;
}
static u32 new_part(u32 self, u32 bytes) { return qm_call(0x0885FA44u, bytes, self, 0, 0, (u32)-1, 0, 0); }

static void open_picture(u32 self) {
	static u32 package[4];
	if (picture) return;
	package[0] = 0xFF;
	package[1] = code_size(0x08885CA8u, 0xB9C6C);
	package[2] = 0x100;
	package[3] = code_size(0x08885C84u, 0x79110);
	picture_ready = big_file = 0;
	picture = new_part(self, PICTURE_BYTES);
	if (!picture) return;
	CALL2(0x08A303DCu, picture, (u32)package);
	WORD(picture + 0x64) = 0;
	CALL1(0x08A308B8u, picture);  /* starts loading */
}
static u32 parts(void) {  /* the loaded picture's parts, or 0 */
	const u32 p = picture ? WORD(picture + 0x88) : 0;
	return p && readable(p, 0x90) && WORD(p + 0x64) ? p : 0;
}
static void show_part(u32 p, u32 part, u32 on) { CALL3(0x08926588u, p, part, on); }
static u32 block(u32 which) { return WORD(big[which][1]); }
static u32 big_group(u32 which) { return CALL1(0x089286E8u, big_slot[which]); }
static u32 big_texture(u32 which) { return CALL1(0x08928710u, big_slot[which]); }

/* The picture and the file being read are parts of the screen and go with it; the memory is ours
 * (and the file's, which has its own hold on it), and so are the texture slots. */
static void close_picture(void) {
	const u32 p = parts();
	u32 i;
	if (p) {
		show_part(p, PART_PICTURE, 0);
		show_part(p, PART_PICTURE + 1, 0);
	}
	picture = big_file = 0;
	for (i = 0; i < BIG_BLOCKS; ++i) {
		if (!big[i][1]) continue;
		if (i != BIG_LIST && big_slot[i] >= 0) {
			CALL2(0x08825F1Cu, big_group(i), 0x15);
			CALL1(0x08928738u, big_slot[i]);
		}
		CALL1(0x0887C640u, (u32)big[i]);
		big[i][1] = 0;
	}
}
static u32 new_block(u32 which, u32 bytes) {
	CALL2(0x08878930u, (u32)big[which], 2);  /* the online mode's memory with the most room */
	qm_call(0x0887C3D8u, (u32)big[which], 16, bytes, 0, 0, 0, 0);
	big_number[which] = NONE;
	if (!big[which][1]) return 0;
	big_slot[which] = which == BIG_LIST ? 0 : (int)CALL1(0x08928770u, 0);
	return block(which) && big_slot[which] >= 0;
}
static void read_big(u32 self, u32 which, u32 start, u32 bytes) {
	u32 share[3];
	big_file = new_part(self, FILE_BYTES);
	if (!big_file) return;
	big_target = which;
	CALL3(0x08968E48u, big_file, 0x101, 0x101);
	CALL2(0x08878CD4u, (u32)share, (u32)big[which]);
	qm_part[0] = start;
	qm_part[1] = bytes;
	CALL3(0x089699ECu, big_file, (u32)share, 0);
	qm_part[1] = 0;
	CALL1(0x0887C640u, (u32)share);
}
static void open_big(u32 self) {
	big_off = !new_block(BIG_LIST, BIG_LIST_BYTES);
	if (!big_off) read_big(self, BIG_LIST, 0, BIG_LIST_BYTES);
}
static void list_read(void) {
	const u32 list = block(BIG_LIST), count = WORD(list);
	u32 i, most = 0;
	big_off = !count || count > BIG_LIST_BYTES / 8 - 1;
	for (i = 0; !big_off && i < count; ++i) {
		if (WORD(list + 8 + 8 * i) > most) most = WORD(list + 8 + 8 * i);
	}
	if (!most || most > BIG_MOST_BYTES) big_off = 1;
	for (i = BIG_FIRST; !big_off && i < BIG_BLOCKS; ++i) big_off = !new_block(i, most);
	big_number[BIG_LIST] = 0;
}
/* The texture of big picture `number`, or 0 while it is being read. */
static u32 big_there(u32 self, u32 number) {
	u32 which;
	if (big_off) return 0;
	if (big_file) {
		if (CALL1(0x08968BA8u, big_file)) big_off = 1;  /* cannot be read: the grid and the name alone */
		else if (!CALL1(0x08968BB4u, big_file)) return 0;
		WORD(big_file + 0xA0) = 1;
		big_file = 0;
		if (big_off) return 0;
		if (big_target == BIG_LIST) {
			list_read();
		} else {  /* as 08883C68 */
			qm_call(0x08825ED4u, block(big_target), big_texture(big_target), 1, big_group(big_target), 0x16, 0, 0);
		}
	}
	if (big_off || number >= WORD(block(BIG_LIST)) || !WORD(block(BIG_LIST) + 8 + 8 * number)) return 0;
	for (which = BIG_FIRST; which < BIG_BLOCKS; ++which) {
		if (big_number[which] == number) return big_texture(which);
	}
	which = big_target == BIG_FIRST ? BIG_FIRST + 1 : BIG_FIRST;  /* not the one on the screen until now */
	if (big_number[which] != NONE) CALL2(0x08825F1Cu, big_group(which), 0x15);
	big_number[which] = number;
	read_big(self, which, WORD(block(BIG_LIST) + 4 + 8 * number), WORD(block(BIG_LIST) + 8 + 8 * number));
	return 0;
}
static void set_up(u32 p) {
	static const u8 unused[] = {2, 3, 5, 6, 0x0A, 0x0B, 0x0C, 0x0D, 0x3D, 0x3E, 0x3F, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48};
	u32 i, part;
	for (i = 0; i < sizeof(unused); ++i) show_part(p, unused[i], 0);
	for (i = 0; i < 0x2B; ++i) {
		part = WORD(CELL_PARTS + 4 * i);
		if ((int)part >= 0) CALL3(0x089266C8u, p, part, CALL1(0x0893A3D4u, i) ? 0x11 : 0x10);
	}
	shown_fighter = 0xFFFF;
}
static void show_fighter(u32 p, u32 face, u32 side, u32 other) {
	show_part(p, PART_PICTURE, 0);
	show_part(p, PART_PICTURE + 1, 0);
	show_part(p, PART_NAME + !side, 0);
	show_part(p, PART_CURSOR + !side, 0);
	show_part(p, PART_CURSOR + side, !qm_mail.box);
	show_part(p, PART_NAME + side, face < 0x2C);
	if (face < 0x2C) CALL3(0x089266C8u, p, PART_NAME + side, WORD(BIG_NAMES + 4 * face));
	if (other < 0x2C) {
		show_part(p, PART_NAME + !side, 1);
		CALL3(0x089266C8u, p, PART_NAME + !side, WORD(BIG_NAMES + 4 * other));
	}
	shown_big[0] = shown_big[1] = NONE;
}
/* The game's own window for the map, as in its multiplayer character select. It draws itself. */
#define BOX_BYTES 0x1020u
static u32 box;
static void close_box(void) {
	static const u16 parts[] = {0xED0, 0xD90, 0x930, 0x4D0};
	u32 i;
	if (!box) return;
	for (i = 0; i < 4; ++i) CALL1(0x0897F28Cu, box + parts[i]);
	CALL1(0x0897F328u, box + 0x474);
	CALL1(0x0897F28Cu, box + 0x10);
	qm_call(0x0887CA7Cu, box, 0, 0, 0, 0, 0, 0);
	box = 0;
}
/* More boxes beside the window, each the frame of the one above alone. */
#define SIDES 3  /* a later one lies over the others */
static u32 side_box[SIDES], side_place[SIDES], side_size[SIDES];
static void close_one(u32 i) {
	if (!side_box[i]) return;
	CALL1(0x0897F328u, side_box[i] + 0x464);
	CALL1(0x0897F28Cu, side_box[i]);
	qm_call(0x0887CA7Cu, side_box[i], 0, 0, 0, 0, 0, 0);
	side_box[i] = 0;
}
static void close_side(void) {
	u32 i;
	for (i = 0; i < SIDES; ++i) close_one(i);
}
static void draw_side(void) {
	const u32 windows = WORD(HUB + 0x2CC) ? WORD(WORD(HUB + 0x2CC) + 0x114) : 0;
	u32 i;
	for (i = 0; i < SIDES; ++i) {
		const u32 x = qm_mail.boxes[i].x, y = qm_mail.boxes[i].y, width = qm_mail.boxes[i].width, height = qm_mail.boxes[i].height;
		if (side_box[i] && (side_place[i] != (x | y << 16) || side_size[i] != (width | height << 16))) close_one(i);
		if (!width || side_box[i] || !windows) continue;
		side_box[i] = qm_call(0x0887CE24u, 0x4C0, 0, 0, 0, 16, 0, 0);
		if (!side_box[i]) return;
		side_place[i] = x | y << 16;
		side_size[i] = width | height << 16;
		CALL1(0x0897E510u, side_box[i]);
		qm_call(0x08978F78u, side_box[i], x + (width >> 1) - 240, y, width, height, 1, 0);  /* x from the middle of the screen */
		CALL4(0x0897EE98u, windows, side_box[i], 0, 0);
	}
}
static void draw_box(void) {
	if (!box) {
		box = qm_call(0x0887CE24u, BOX_BYTES, 0, 0, 0, 16, 0, 0);
		if (!box) return;
		CALL1(0x08931738u, box);
		CALL3(0x08932754u, box, 0, qm_mail.box == 2);
	}
	CALL2(0x0897AC9Cu, box + 0x930, (u32)qm_mail.map_name);
}
/* 1 while the game's select screen is on the screen, or about to be. */
static u32 select_screen(u32 self) {
	const u32 p = parts(), side = qm_mail.choice[0] & 1, fighter = cell_character(cell), on = page == PAGE_CHARACTER || (page == PAGE_SEARCH && qm_mail.box);
	const u32 other = qm_mail.box ? qm_mail.other : 0xFF, key = other << 16 | qm_mail.box << 12 | side << 8 | fighter;
	u32 part, face[2], number, texture, i;
	if (!p) {
		if (!on || picture_frames >= LOAD_FRAMES) return 0;
		++picture_frames;
		open_picture(self);
		return 1;  /* on its way */
	}
	if (!on) {
		WORD(p + 0x74) |= 0x200;  /* not drawn */
		return 0;
	}
	WORD(p + 0x74) &= ~0x200u;
	if (!picture_ready) {
		picture_ready = 1;
		set_up(p);
		open_big(self);
	}
	face[0] = CALL1(0x08934C30u, fighter);
	face[1] = other < 0x2C ? CALL1(0x08934C30u, other) : NONE;
	if (shown_fighter != key) {
		shown_fighter = key;
		show_fighter(p, face[0], side, face[1]);
	}
	for (i = 0; i < 2; ++i) {  /* the opponent's when the own one is there */
		number = face[i] < 0x2C ? WORD(BIG_PICTURES + 4 * (2 * face[i] + (side ^ i))) : NONE;
		texture = big_there(self, number);
		if (texture && shown_big[i] != number) {
			shown_big[i] = number;
			WORD(WORD(p + 0x68) + 4 * (side ^ i ? 0x33 : 0x2E)) = texture;
			CALL2(0x089265F0u, p, PART_PICTURE + (side ^ i));  /* slides in */
		}
		if (shown_big[0] == NONE) break;
	}
	part = WORD(CELL_PARTS + 4 * fighter);
	if ((int)part >= 0 && !qm_mail.box) qm_place(WORD(p + 0x64), part, PART_CURSOR + side);
	return 1;
}

/* --- The button line, drawn straight to the screen ------------------------------------ */

static void button(u32 icon, const char *text, u32 right) {
	qm_call(0x0898B664u, WORD(HUB + 0x2CC), icon, (u32)text, (u32)-1, right, 0, 0);
}
static void buttons(void) {
	if (!WORD(HUB + 0x2CC)) return;
	if ((page == PAGE_SEARCH || qm_mail.lobby) && qm_mail.number >= 0)
		qm_call(0x088968DCu, (u32)"%h%v%A%F%C%d", 460, 22, 2, font(0x308), 0xFFFFC000u, (u32)qm_mail.number);
	if (page == PAGE_SEARCH) {
		if (qm_mail.allowed & KEY_WAYS) button(qm_mail.allowed & KEY_LEFT ? ICON_ALL_WAYS : ICON_UP_DOWN, "SELECT", 0);
		if (qm_mail.allowed & KEY_TRIANGLE) button(ICON_TRIANGLE, qm_mail.extra2, 1);
		if (qm_mail.allowed & (KEY_SQUARE | KEY_START)) button(qm_mail.allowed & KEY_START ? ICON_START : ICON_SQUARE, qm_mail.extra, 1);
		if (qm_mail.allowed & KEY_OK) button(ICON_CROSS, qm_mail.ok, 1);
		if (qm_mail.allowed & KEY_BACK) button(ICON_CIRCLE, qm_mail.cancel, 1);
		return;
	}
	button(page == PAGE_SIDE ? ICON_UP_DOWN : ICON_ALL_WAYS, "SELECT", 0);
	if (page == PAGE_CHARACTER) {
		button(ICON_SQUARE, "P1 MODEL", 1);
		button(ICON_CROSS, "P2 MODEL", 1);
	} else {
		button(ICON_CROSS, "OK", 1);
	}
	button(ICON_CIRCLE, "BACK", 1);
}

/* --- The screen: enter, leave, update, draw ------------------------------------------ */

static u32 leave_to(u32 self, u32 submode) {
	const u32 context = WORD(self + 0x60);
	WORD(context) = submode;
	WORD(context + 4) = SUBMODE_QUICK;
	return 3;
}
static void go(u32 to) {
	page = to;
	cursor = to == PAGE_SIDE ? qm_mail.choice[0] : 0;
	find_cell(qm_mail.choice[1]);
}

static u32 enter(u32 self) {
	(void)self;
	side_box[0] = side_box[1] = side_box[2] = 0;
	box = picture = picture_frames = big_file = big[BIG_LIST][1] = big[BIG_FIRST][1] = big[BIG_FIRST + 1][1] = 0;  /* leave() has given them back */
	const char *name = (const char *)CALL1(0x08AA68ECu, 0);
	u32 i;
	for (i = 0; i < 15 && name && name[i]; ++i) qm_mail.player[i] = name[i];
	qm_mail.player[i] = 0;
	qm_mail.maps[0] = qm_mail.maps[1] = 0;
	/* Online only four maps fit into the memory the game keeps for them (08B92658). A modded game can say
	 * that it has more and still have no more memory: loading one of those never ends. */
	for (i = 0; i < 0x28; ++i) {
		if (CALL1(0x0899C710u, i) && (WORD(0x08B92658u) != 0x120000u || (i >= 28 && i < 32))) qm_mail.maps[i >> 5] |= 1u << (i & 31);
	}
	qm_mail.keys = qm_mail.left = qm_mail.back = qm_mail.ask = qm_mail.answer = 0;
	qm_mail.allowed = KEY_BACK;
	qm_ready = READY_OFF;
	if (qm_mail.resume) {
		qm_mail.resume = 0;
		go(PAGE_SEARCH);
		qm_mail.search = 1;
	} else if (qm_mail.lobby) {
		go(PAGE_SEARCH);
		qm_mail.search = 1;
	} else {
		go(PAGE_SIDE);
	}
	open_window();
	return 0;
}
static u32 leave(u32 self) {
	(void)self;
	close_picture();
	close_window();
	close_box();
	close_side();
	qm_mail.left = 1;
	return 3;
}

static u32 update(u32 self) {
	const u32 repeat = CALL1(0x088AA858u, 1), ok = CALL1(0x088AAA00u, 1), back = CALL1(0x088AA964u, 1);
	const u32 pressed = CALL1(0x088AA7D8u, 1);
	const int step = repeat & PAD_RIGHT ? 1 : repeat & PAD_LEFT ? -1 : 0;
	u8 *c = qm_mail.choice;
	u32 way;
	++qm_mail.frames;
	qm_ask();
	if (qm_mail.ask) return 0;  /* the buttons are for the box */
	if (qm_mail.hurry && (page == PAGE_SIDE || page == PAGE_CHARACTER)) {  /* the time is over, or the other player has gone */
		qm_mail.search = qm_mail.hurry & 1;
		qm_mail.hurry = 0;
		go(PAGE_SEARCH);
		return 0;
	}
	if (page == PAGE_SEARCH) {
		if (qm_mail.enter) {
			qm_use_room();
			return leave_to(self, SUBMODE_LOBBY);
		}
		if (qm_mail.choose) {
			go(PAGE_SIDE);
			qm_mail.choose = 0;
			return 0;
		}
		way = (repeat & PAD_UP ? KEY_UP : repeat & PAD_DOWN ? KEY_DOWN : step < 0 ? KEY_LEFT : step ? KEY_RIGHT : 0) & qm_mail.allowed;
		if (qm_mail.back == 2) {
			qm_mail.back = 0;
			return leave_to(self, SUBMODE_MENU);
		} else if (qm_mail.back) {
			qm_mail.back = 0;
			go(PAGE_CHARACTER);
		} else if (way) {
			qm_mail.keys |= way;
			sound(SOUND_MOVE);
		} else if (pressed & PAD_SQUARE && (qm_mail.allowed & KEY_SQUARE)) {
			qm_mail.keys |= KEY_SQUARE;
			sound(SOUND_OK);
		} else if (pressed & PAD_TRIANGLE && (qm_mail.allowed & KEY_TRIANGLE)) {
			qm_mail.keys |= KEY_TRIANGLE;
			sound(SOUND_OK);
		} else if ((qm_mail.allowed & KEY_START) && CALL1(0x08AA67ACu, 8)) {
			qm_mail.keys |= KEY_START;
			sound(SOUND_OK);
		} else if (ok && (qm_mail.allowed & KEY_OK)) {
			qm_mail.keys |= KEY_OK;
			sound(SOUND_OK);
		} else if (back && (qm_mail.allowed & KEY_BACK)) {
			qm_mail.keys |= KEY_BACK;
			sound(SOUND_BACK);
		}
		return 0;
	}
	if (page == PAGE_CHARACTER) {
		const u32 loading = !parts() && picture_frames < LOAD_FRAMES;
		if (loading && !back) return 0;
		if (step || repeat & (PAD_UP | PAD_DOWN)) {
			move_cell(step, repeat & (PAD_UP | PAD_DOWN));
			sound(SOUND_MOVE);
		}
		c[1] = (u8)cell_character(cell);
		if (back) {
			sound(SOUND_BACK);
			go(PAGE_SIDE);
		} else if (pressed & (PAD_MODEL_1 | PAD_MODEL_2)) {
			c[2] = pressed & PAD_MODEL_1 ? 0 : 1;
			sound(SOUND_OK);
			qm_mail.back = qm_mail.keys = 0;
			qm_mail.search = 1;
			go(PAGE_SEARCH);
		}
		return 0;
	}
	if (step || repeat & (PAD_UP | PAD_DOWN)) {
		cursor ^= 1;
		sound(SOUND_MOVE);
	}
	c[0] = (u8)cursor;
	if (back) {
		sound(SOUND_BACK);
		if (!qm_mail.lobby) return leave_to(self, SUBMODE_MENU);
		qm_mail.keys = KEY_BACK;
		go(PAGE_SEARCH);
		return 0;
	}
	if (ok) {
		sound(SOUND_OK);
		go(PAGE_CHARACTER);
	}
	return 0;
}

static void draw(u32 self) {
	if (select_screen(self)) {  /* it has no window */
		const u32 map = page == PAGE_SEARCH;
		close_window();
		close_side();
		if (map) draw_box(); else close_box();
		if (!parts()) return;
		qm_call(0x088968DCu, (u32)"%F%A%h%v%C%s", font(0x308), 1, 240, map ? 84 : 138, 0xFFFFFFFFu, (u32)(map ? qm_mail.help : qm_mail.lobby ? "PLAYER LOBBY" : "QUICK MATCH"));
		buttons();
		return;
	}
	close_box();
	if (!window) open_window();
	if (!window) return;
	CALL2(0x0897AC9Cu, TITLE(window), (u32)qm_mail.title);  /* never the whole title call again: it empties the window */
	qm_message_text = qm_mail.help;
	CALL4(0x08A3852Cu, HELP(window), 0x1A, 0, 0);
	qm_message_text = 0;
	if (shown_size != (qm_mail.width | (u32)qm_mail.height << 16)) {
		shown_size = qm_mail.width | (u32)qm_mail.height << 16;
		CALL4(WORD(WORD(FRAME(window)) + 0x4C), FRAME(window), qm_mail.width, qm_mail.height, 0);
	}
	draw_side();
	CALL1(0x08A38360u, HELP(window));
	draw_texts();
	buttons();
}

/* The online mode asks for screen 1009: the Network menu's screen object with our functions. */
u32 qm_create(u32 root) {
	const u32 screen = CALL1(0x08A076E8u, root);
	u32 i;
	if (!screen) return 0;
	for (i = 0; i < 17; ++i) screen_code[i] = WORD(TOP_MENU_CODE + 4 * i);
	screen_code[12] = (u32)enter;
	screen_code[13] = (u32)leave;
	screen_code[14] = (u32)update;
	screen_code[15] = (u32)draw;
	WORD(screen) = (u32)screen_code;
	return screen;
}

/* --- In the fight of a lobby, with the names of the players --------------------------- */

u32 qm_menu_open(void);
const char *returning(void);
u32 qm_winner;  /* of the round a spectator has just seen, 1 or 2 */
static void print_shadow(u32 align, u32 x, u32 rgb, const char *text) {  /* readable on every stage */
	print(0x300, 80, align, x + 1, 253, 0xFF000000u, text);
	print(0x300, 80, align, x, 252, rgb, text);
}
void qm_fight_texts(void) {
	char text[16];
	u32 i;
	/* A spectator's battle is over: nothing of the game's own lobby on the way, from the first frame. */
	if (qm_mail.role == ROLE_WATCH && qm_mail.watch_stop && !qm_ready) qm_ready = qm_mail.watch_next ? READY : READY_BACK;
	if (!qm_mail.lobby || qm_ready || (qm_mail.role != ROLE_PLAYED && qm_mail.role != ROLE_WATCH)) return;
	if (qm_menu_open()) {  /* the menu after a battle: beside the opponent's name */
		print(0x300, 100, 2, 458, 131, 0xFFFFCC00u, qm_mail.hud);
		return;
	}
	if (qm_mail.role == ROLE_WATCH) print_shadow(2, 470, qm_mail.hud[0] == 'S' ? 0xFFFFFFFFu : 0xFFFFCC00u, qm_mail.hud);
	if (qm_mail.role == ROLE_WATCH && (qm_winner == 1 || qm_winner == 2)) {
		char wins[24];
		const char *name = qm_mail.fighter_names[qm_winner - 1];
		for (i = 0; i < 16 && name[i]; ++i) wins[i] = name[i];
		CALL3(0x08B7CA68u, (u32)wins + i, (u32)" WINS", 6);
		print(0x308, 200, 1, 242, 124, 0xFF000000u, wins);
		print(0x308, 200, 1, 240, 122, 0xFFFFCC00u, wins);
	}
	if (!qm_mail.spectators) return;
	for (i = 0; i < 12; ++i) text[i] = "SPECTATORS: "[i];
	text[12] = (char)('0' + qm_mail.spectators % 10);
	text[13] = 0;
	print_shadow(0, 10, 0xFFFFFFFFu, text);
}

/* --- On the way into the fight ------------------------------------------------------- */

/* The drawing of the lobby (its title and player list), of its windows and of the way back into
 * a rematch: one text instead of all that while qm_ready is set. */
static void draw_ready(void) {
	const char *text = qm_ready == READY_BACK ? returning() : "GET READY FOR THE NEXT BATTLE";
	const char *second = qm_ready == READY_BACK ? "" : qm_mail.role == ROLE_WATCH ? qm_mail.hud : qm_ready == READY_WAITING ? "Waiting for the opponent... (Circle: back)" : "";
	qm_call(0x088968DCu, (u32)"%F%A%h%v%C%s", font(0x308), 1, 240, 138, 0xFFFFFFFFu, (u32)text);
	qm_call(0x088968DCu, (u32)"%F%A%h%v%C%s", font(0x300), 1, 240, 160, 0xFFFFCC00u, (u32)second);
}
void qm_lobby_draw(u32 self) { if (qm_ready) draw_ready(); else CALL1(0x08A09240u, self); }
/* The fourth row of REMATCH OPTIONS in a player lobby (08A35D48, where the window's other texts are drawn). */
void qm_rematch_rows(u32 help) {
	const u32 window = help - 0x38;
	CALL1(0x08A38360u, help);
	if (qm_mail.lobby && qm_mail.role == ROLE_PLAYED && WORD(window + 0x210) && !qm_ready)
		print(0x300, 100, 0, 26, 98, HALF(window + 8) == 3 ? 0xFF00CCFFu : 0xFFFFFFFFu, "RETURN TO LOBBY");
}
void qm_rematch_draw(u32 self) { (void)self; if (qm_ready) draw_ready(); }  /* the game draws nothing here */
void qm_invite_draw(u32 self) { if (!qm_ready) CALL1(0x08A0C56Cu, self); }
void qm_answer_draw(u32 self) { if (!qm_ready) CALL1(0x08A0C72Cu, self); }
