/* Quick Match, game side: from the search into the fight and back (see quick_match.h). The
 * menu row and the way into the lobby come from the user's ranked match ISO
 * (work/ranked-match/build_ranked.py). */
#include "quick_match.h"

enum { TEXT_NAME = 32748, TEXT_HELP = 32749, TEXT_LOBBY = 32750, TEXT_LOBBY_HELP = 32751 };  /* text numbers the game does not use */
enum { STAGES = 0x28, NO_STAGE = 0xFF };

struct Mail qm_mail __attribute__((section(".mail"))) = {.magic = 0x4D513654u, .version = 10, .map = 0xFF, .rounds = 3, .time = 2, .choice = {0, 9, 0, 0}, .number = -1};

/* The private lobby controller, if this game has ours: 1 keeps it out of this match.
 * Already modded ISOs may not have it, and then its place belongs to somebody else. */
/* quick_match_hooks.S has these places as numbers. */
_Static_assert(__builtin_offsetof(struct Mail, lobby) == 232 && __builtin_offsetof(struct Mail, role) == 28 && __builtin_offsetof(struct Mail, turned_fighters) == 57, "quick_match_hooks.S");
extern u32 lobby_busy, lobby_code;
static void keep_lobby_out(u32 busy) { if (*(volatile u32 *)&lobby_code == LOBBY_CODE_WORD) lobby_busy = busy; }

const char *qm_message_text;  /* the next message says this instead */
static const char name_text[] = "QUICK MATCH";
static const char help_text[] = "Choose your side and character, then find an opponent.";
static const char lobby_text[] = "PLAYER LOBBY";
static const char lobby_help_text[] = "Make a lobby or join one. Two players fight, the others watch.";
const char qm_name_id[] = "32748";  /* the menu tables hold text numbers as text */
const char qm_help_id[] = "32749";
const char qm_lobby_id[] = "32750";
const char qm_lobby_help_id[] = "32751";
static u32 last_invite, settings_frames, saved_valid;
static u32 list_frames;  /* of the lobby's player list. The game's own counter stands still after a lost connection */
static u32 menu_frames;  /* since the way back from the lobby */
static u32 lost;  /* the connection was lost: search again from the menu */
u32 qm_ready, qm_wait;
static u32 last_stage;  /* in this room */
static u32 leaving, last_state, box_frames;  /* FIND NEW MATCH was chosen: a connection that ends now is no loss */
static u8 saved[8];  /* the lobby group the player had chosen */

static void copy8(volatile u8 *to, const volatile u8 *from) {
	u32 i;
	for (i = 0; i < 8; ++i) to[i] = from[i];
}

/* In a fight of ours, or watching one. */
static u32 over(void) { return qm_mail.role == ROLE_PLAYED || qm_mail.role == ROLE_WATCH; }
const char *returning(void) { return qm_mail.lobby ? "Returning to the lobby..." : "Finding a new match..."; }

/* Text lookup: our texts, or 0 for the game's own. */
const char *qm_text(u32 id) {
	if (id << 8 >> 8 == 0xD6 && id >> 24 == 3 && over()) return returning();
	id &= 0xFFFF;
	return id == TEXT_NAME ? name_text : id == TEXT_HELP ? help_text : id == TEXT_LOBBY ? lobby_text : id == TEXT_LOBBY_HELP ? lobby_help_text : 0;
}

/* Into the lobby: our room instead of the group the player had chosen. */
void qm_use_room(void) {
	volatile u8 *group = (volatile u8 *)CALL1(0x08A00774u, 0);
	if (!saved_valid) copy8(saved, group);
	saved_valid = 1;
	keep_lobby_out(1);
	copy8(group, qm_mail.group);
	qm_mail.enter = box_frames = last_invite = settings_frames = list_frames = lost = leaving = 0;
	qm_ready = READY;
	last_stage = NO_STAGE;
	qm_mail.battles = qm_mail.after = 0;
}

/* Every frame of the Network menu, before the game's own update. */
void qm_menu(void) {
	if (qm_mail.role) {  /* back from the lobby: nothing of the last match stays */
		qm_mail.resume = 1;  /* back to the search or the lobby, not to the menu; from there it is one step more */
		lost = menu_frames = qm_wait = 0;
		qm_mail.role = ROLE_OFF;
		qm_mail.enter = qm_mail.turned = qm_mail.turned_fighters = 0;
	}
	if (saved_valid) {
		copy8((volatile u8 *)CALL1(0x08A00774u, 0), saved);
		saved_valid = 0;
		keep_lobby_out(0);
	}
	/* The opponent never came or the connection was lost: on with the search. Not before the
	 * menu has opened its rows: it stays the way it is left. */
	if (qm_mail.resume && ++menu_frames >= 30) CALL1(0x08A08674u, SUBMODE_QUICK);
}

/* Player list of the lobby. `input` is what the player pressed (0 nothing, 1 choose,
 * 2 back). The inviter chooses the one opponent the app has agreed with. */
u32 qm_pick(u32 input, u32 child) {
	u32 lobby, model, rows, list, count, i, k;
	if (!qm_mail.role) return input;
	++list_frames;
	if (qm_mail.role == ROLE_WATCH && !leaving && qm_ready == READY_OFF) qm_ready = READY;  /* waits here for the next battle of the two */
	if (qm_mail.role == ROLE_PLAYED || (qm_mail.role == ROLE_WATCH && leaving)) {
		/* The match is over: leave the room. Not at once - the opponent's game still has to
		 * hear from this one that it is, or it reports a network error. */
		qm_ready = READY_BACK;
		return list_frames >= (leaving ? 30 : 120) || input == 2 ? 2 : 0;
	}
	if (list_frames == 300) qm_ready = READY_WAITING;  /* 5 s */
	if (input == 2) {  /* the player does not want to wait: on with the search */
		qm_mail.role = qm_ready = menu_frames = 0;
		qm_mail.resume = 1;
		return 2;
	}
	if (qm_mail.role != ROLE_INVITER || !readable(child, 100)) return 0;
	lobby = WORD(child + 96);
	if (!readable(lobby, 108)) return 0;
	model = WORD(lobby + 104);
	if (!readable(model, 12)) return 0;
	rows = WORD(model + 4);
	list = WORD(model + 8);
	if (!readable(rows, 180 + 64 * 4) || !readable(list, 272)) return 0;
	count = WORD(list + 4);
	if (!count || count > 64) return 0;
	if (last_invite && list_frames - last_invite < 300) return 0;  /* an unanswered invite: again after 5 s */
	for (i = 0; i < count; ++i) {
		u32 index = WORD(list + 12 + i * 4), entry;
		if (index >= 64) return 0;
		entry = WORD(rows + 180 + 4 * index);
		if (!readable(entry, 48)) return 0;
		for (k = 0; k < 6 && ((volatile u8 *)entry)[16 + k] == qm_mail.peer[k]; ++k) {}
		if (k < 6) continue;
		last_invite = list_frames;
		++qm_mail.invited;
		WORD(list + 8) = i;
		return 1;
	}
	return 0;
}

static u32 pairing(void) { return qm_mail.role == ROLE_INVITER || qm_mail.role == ROLE_GUEST; }

/* The yes/no boxes "invite this player?" and "accept the invite?": answered with yes. */
u32 qm_box_open(u32 box) { return pairing() ? 0 : CALL1(0x08A38054u, box); }
u32 qm_box_answer(u32 box) { return pairing() ? 0 : CALL1(0x08A37EFCu, box); }

/* "Discontinue connection and return to the Network Menu?" after the match: yes. */
u32 qm_leave_open(u32 box) { return over() ? 0 : CALL1(0x08A38054u, box); }
u32 qm_leave_answer(u32 box) { return over() ? 0 : CALL1(0x08A37EFCu, box); }

/* Leaving waits for 089C6104 to say 2, "not connected". When the connection was lost before,
 * the game's network is already shut down and the answer stays 0 ("no network"): for ever. */
u32 qm_leave_done(u32 session) {
	const u32 state = CALL1(0x089C6104u, session);
	return state ? state : 2;
}

/* REMATCH OPTIONS, as in Tekken 7 and 8: both players choose, each on their own screen, and
 * leaving wins over a rematch. In the game only player 1 (here: the host) chooses, and the
 * message "rematch_setting" shows it on the other screen, which sends it back as its answer.
 * That message {time left, cursor, OK byte, final byte} has room for both choices in its OK
 * byte, which the game never sets. The host decides, and the game's own final message starts it
 * on both screens. */
enum { SAME_STAGE = 1, RANDOM_STAGE, LEAVE, CHARACTERS };  /* 0: not chosen yet */
/* A player lobby has a row more than the game's window: the character select. */
#define ROWS (qm_mail.lobby ? 4u : 3u)
static u32 choice_of(u32 row) { return qm_mail.lobby && row > 1 ? (row == 2 ? CHARACTERS : LEAVE) : row + 1; }
static u32 characters;                         /* the next battle begins with it */
#define GUEST_CHOICE 0x10u                     /* tells the guest's choice from an answer */
#define LEAVE_FRAMES 180u                      /* long enough to read who leaves */
static struct { u32 open, own, peer, cursor, host_cursor, wait, late; const char *notice; } rematch;
u32 qm_menu_open(void) { return rematch.open; }
#define TIME(w) WORD((w) + 4)
#define CURSOR(w) HALF((w) + 8)
#define OK_BYTE(w) (*(volatile u8 *)((w) + 10))
#define ANSWER_OK_BYTE(w) (*(volatile u8 *)((w) + 0x12))
#define MOVED(w) WORD((w) + 0x28)
#define PRESSED_OK(w) WORD((w) + 0x2C)
#define FINAL(w) WORD((w) + 0x30)
#define ACTIVE(w) WORD((w) + 0x1C)

/* The game's window with the turning ring. The game closes it when one of its screens ends. */
#define WINDOWS WORD(HUB + 0x2CC)
static void please_wait(const char *text) { if (WINDOWS) CALL4(0x08988464u, WINDOWS, (u32)text, (u32)-1, 0); }
static void wait_over(void) { if (WINDOWS) CALL2(0x08984B9Cu, WINDOWS, 0); }
/* Instead of "Preparing Network Battle..." (qm_progress_box). */
void qm_wait_box(void) { please_wait("Please wait..."); }

/* The series of a player lobby is over: it decides who fights next. */
static u32 back_to_lobby(void) { return qm_mail.lobby && !qm_mail.series; }
static void rematch_over(void) {
	rematch.open = 0;
	qm_mail.after = 0x100 | rematch.own | rematch.peer << 4;
}
static void rematch_start(void) {
	u32 i;
	for (i = 0; i < sizeof(rematch) / 4; ++i) ((volatile u32 *)&rematch)[i] = 0;
	rematch.open = 1;
}
static void window_help(u32 window, const char *text) {
	qm_message_text = text;
	CALL4(0x08A3852Cu, window + 0x38, 0x25, 0, 0);
	qm_message_text = 0;
}
/* What the other player does: before the own choice in the window's help line (a move puts the
 * game's own text back), after it in a window that says to wait. Nobody goes back to the menu
 * without knowing why: that is always a window. */
static void rematch_notice(u32 window, u32 moved) {
	const u32 in_window = rematch.own || rematch.peer == LEAVE;
	const char *text = rematch.peer == LEAVE && rematch.own != LEAVE ? (qm_mail.lobby ? "Your opponent goes back to the lobby.\nYou stay for the next battle." : "Your opponent does not want a rematch.\nFinding a new match...") : rematch.own == LEAVE ? returning() :
		rematch.own && rematch.peer ? "Please wait..." : rematch.own ? "Please wait...\nThe opponent is choosing." :
		rematch.peer ? "The opponent wants to go on." : 0;
	if (!text || (text == rematch.notice && (!moved || in_window))) return;
	if (in_window) {
		rematch.notice = text;
		please_wait(text);
		return;
	}
	rematch.notice = text;
	window_help(window, text);
}
/* The game knows the help of its three rows only, and 0x27 of the third one says OK instead of NEXT. */
static void last_row_help(u32 window, u32 moved) {
	if (!moved || ROWS == 3) return;
	if (CURSOR(window) == 2) window_help(window, "Next battle: both choose a character, then the map.");
	if (CURSOR(window) == 3) CALL4(0x08A3852Cu, window + 0x38, 0x27, 0, 0);
}
/* Instead of 08A3585C, the window's buttons: with one row more. */
void qm_rematch_buttons(u32 window) {
	u32 pad;
	if (qm_mail.role != ROLE_PLAYED || ROWS == 3) {
		CALL1(0x08A3585Cu, window);
		return;
	}
	if (!ACTIVE(window)) return;
	PRESSED_OK(window) = CALL1(0x088AAA00u, 1) != 0;
	pad = FINAL(window) ? 0 : CALL1(0x088AA858u, 1);
	FINAL(window) = 0;
	pad = pad & 0x200000 ? 1 : pad & 0x100000 ? ROWS - 1 : 0;
	CURSOR(window) = (CURSOR(window) + pad) % ROWS;
	MOVED(window) = pad != 0;
}
/* Instead of 08A369DC, the window's step, on the host's screen (08A15260). */
u32 qm_rematch_host(u32 window, u32 screen) {
	u32 result = 0, step, chosen = 0;
	if (WORD(screen + 0x64) >= 3) {
		/* The final choice is on its way. The game's regular message, every 20 frames, would take it back and
		 * forget the answer: this side would wait for ever while the other one has already gone on. */
		CALL1(0x08A369DCu, window);
		return 0;
	}
	if (qm_mail.role != ROLE_PLAYED || WORD(screen + 0x64)) return CALL1(0x08A369DCu, window);
	if (!rematch.open) rematch_start();
	if (ANSWER_OK_BYTE(window) & GUEST_CHOICE) rematch.peer = ANSWER_OK_BYTE(window) & 7;
	if (!rematch.own) {
		if (back_to_lobby()) chosen = LEAVE;
		else if (PRESSED_OK(window)) chosen = choice_of(CURSOR(window));
		else if (TIME(window) <= 1) chosen = LEAVE;  /* no choice */
		rematch.own = chosen;
		rematch.cursor = CURSOR(window);
	} else {
		CURSOR(window) = rematch.cursor;
		MOVED(window) = PRESSED_OK(window) = 0;
	}
	OK_BYTE(window) = rematch.own;
	if (TIME(window) <= 1) {
		TIME(window) = 2;  /* at 0 the game would leave at once */
		if (!rematch.peer && ++rematch.late >= 90) rematch.peer = LEAVE;
	}
	if (rematch.own == LEAVE || rematch.peer == LEAVE) {
		if (++rematch.wait >= LEAVE_FRAMES || rematch.own == rematch.peer) result = LEAVE;
	} else if (rematch.own && rematch.peer && ++rematch.wait >= 30) {
		/* They differ: what changes more. */
		result = rematch.own == rematch.peer ? rematch.own : rematch.own == CHARACTERS || rematch.peer == CHARACTERS ? CHARACTERS : RANDOM_STAGE;
	}
	step = CALL1(0x08A369DCu, window);
	last_row_help(window, step == 2);
	rematch_notice(window, step == 2);
	if (result) {
		/* The game's own three: again, character select, leave. The OK byte says which of ours it is. */
		CURSOR(window) = result == CHARACTERS ? 1 : result - 1;
		leaving = result == LEAVE;
		characters = result == CHARACTERS;
		OK_BYTE(window) = characters ? CHARACTERS : 0;
		WORD(screen + 0x64) = 3;  /* chosen: send it as final, wait for the answer, go */
		rematch_over();
		qm_wait = !leaving;
	}
	return step == 3 || chosen ? 2 : step;  /* 3 would make the host's choice the final one */
}
/* The same on the other screen (08A15098), whose window only shows what the host sends. */
u32 qm_rematch_guest(u32 window) {
	u32 received, chosen = 0, step;
	if (qm_mail.role != ROLE_PLAYED) return CALL1(0x08A369DCu, window);
	if (FINAL(window)) {
		if (rematch.open) {
			characters = OK_BYTE(window) == CHARACTERS;
			rematch_over();
		}
		leaving = CURSOR(window) + 1 == LEAVE;
		qm_wait = !leaving;
		return CALL1(0x08A369DCu, window);
	}
	if (!rematch.open) rematch_start();
	received = MOVED(window) | PRESSED_OK(window) | WORD(window + 0x34);
	if (OK_BYTE(window)) rematch.peer = OK_BYTE(window) & 7;
	if (received) rematch.host_cursor = CURSOR(window);
	OK_BYTE(window) = 0;
	MOVED(window) = PRESSED_OK(window) = 0;
	CURSOR(window) = rematch.cursor;
	ACTIVE(window) = 1;
	if (!rematch.own) {
		qm_rematch_buttons(window);
		rematch.cursor = CURSOR(window);
		if (PRESSED_OK(window)) rematch.own = chosen = choice_of(rematch.cursor);
		if (back_to_lobby()) rematch.own = chosen = LEAVE;
	}
	if (chosen || (rematch.own && received)) {
		const u32 message = WORD(window + 0x14);
		WORD(message + 0x2C) = TIME(window);
		WORD(message + 0x30) = rematch.host_cursor | (GUEST_CHOICE | rematch.own) << 16;
		CALL3(0x08A025C4u, message, 0, 0);
	}
	step = CALL1(0x08A369DCu, window);
	last_row_help(window, step == 2);
	ACTIVE(window) = 0;
	rematch_notice(window, step == 2);
	return received ? 1 : 0;  /* the host is still there */
}
/* The online battle begins (08A2A694). A rematch on the same stage does not open the character
 * select: +0x118 of the room is 1, and the game takes both fighters and the stage from the room.
 * We do the same for every Quick Match - everybody has chosen before the search. What the game
 * needs from the other player (fighter, outfit, items) and the stage of the one who is the host
 * it still sends and checks by itself, right after this. Returns +0x118.
 * The character select also shares the seed of the fight's random numbers (08A2AB78). Ours comes
 * from what both devices know: the name of the room, itself random, and the number of the fight. */
static u32 random_stage(void) {
	u32 stages[STAGES], count = 0, i;
	for (i = 0; i < STAGES; ++i) {  /* as RANDOM of the character select, but never the last one again */
		if (i != last_stage && qm_mail.maps[i >> 5] >> (i & 31) & 1) stages[count++] = i;
	}
	return count ? stages[(CALL1(0x088DBD5Cu, count) + qm_mail.frames) % count] : 0;
}
static u32 fight_seed(void) {
	u32 seed = 2166136261u + ++qm_mail.battles, i;
	for (i = 0; i < 8; ++i) seed = (seed ^ qm_mail.group[i]) * 16777619u;
	return seed;
}
/* Watching: this device is alone in its room and plays somebody else's fight. The app gives it the
 * room object of one of the two fighters and what that one got from the other (the block of 08A29E70);
 * then the battle starts as if they were here. The buttons of both come from the app, too. */
static void copy_bytes(u32 to, const u8 *from, u32 bytes) {
	u32 i;
	for (i = 0; i < bytes; ++i) ((volatile u8 *)to)[i] = from[i];
}
/* Instead of 08A0F080, the step of the lobby's main screen. */
u32 qm_lobby_step(u32 state) {
	const u32 lobby = WORD(state + 0x60);
	u32 room;
	if (qm_mail.role != ROLE_WATCH || !qm_mail.watch_ready || leaving) return CALL1(0x08A0F080u, state);
	CALL1(0x08A2D9E0u, 0);  /* makes the room object */
	room = WORD(0x08C1B8F4u);
	copy_bytes(room + 8, qm_mail.watch_room + 8, 0x80);  /* player, player, settings; not the function tables */
	copy_bytes(room + 0x8C, qm_mail.watch_room + 0x8C, 0x12C - 0x8C);
	WORD(lobby + 0x244) = 0xC;  /* "exit_to_vs_battle" */
	return 3;
}
/* A map that cannot be loaded online never ends its loading. A modded game can offer one in its own map
 * select: another one instead, the same for both players whoever chose it. */
static u32 check_map(u32 at) {  /* by how much the number has changed */
	const u32 map = WORD(at);
	if (map >= STAGES || qm_mail.maps[map >> 5] >> (map & 31) & 1) return 0;
	WORD(at) = 28 + (map & 3);
	return WORD(at) - map;
}
/* Instead of 08A29BEC, "send my block and get the other one's". */
u32 qm_exchange(u32 mode, u32 kind) {
	if (qm_mail.lobby && qm_mail.role == ROLE_PLAYED) {
		check_map(CALL1(0x08998FE0u, 0) + 0x164);
		if (kind == 0xC) WORD(mode + 0x1A0 + 0xF4) += check_map(mode + 0x1A0 + 0xEC);  /* it goes over with its sum */
	}
	if (qm_mail.role != ROLE_WATCH) return CALL2(0x08A29BECu, mode, kind);
	if (kind == 0xC) {  /* both fighters: name, outfit, items. The game has put this device's player into the first */
		copy_bytes(mode + 0x1A0, qm_mail.watch_own, 0xF8);
		copy_bytes(mode + 0x298, qm_mail.watch_block, 0xF8);
	}
	WORD(mode + 0x398) = kind;
	WORD(mode + 0x3A0) = 0;
	WORD(mode + 0x390) = 1;  /* on its way; qm_opponent_hook lets it arrive a frame later, as from a real player */
	return 0;
}
/* The game's own box with YES and NO (as "Discontinue connection and return to the Network Menu?"). */
#define BOX_OPEN (WINDOWS && WORD(WINDOWS + 0x118) && WORD(WORD(WINDOWS + 0x118) + 0x7730))
void qm_ask(void) {
	static u32 shown, hidden;  /* the game hides its windows in a fight (+0x7C) */
	if (qm_mail.ask == 1 && !shown && WINDOWS && !BOX_OPEN) {
		qm_call(0x089887F0u, WINDOWS, (u32)qm_mail.question, 1, (u32)-1, 1, 0, 0);
		shown = 1;
		hidden = WORD(WINDOWS + 0x7C);
		WORD(WINDOWS + 0x7C) = 0;
	} else if (shown && (qm_mail.ask != 1 || !BOX_OPEN)) {
		if (qm_mail.ask == 1) qm_mail.answer = CALL2(0x089835A4u, WINDOWS, 0) ? 2 : 1;
		else if (WINDOWS) CALL2(0x08984B9Cu, WINDOWS, 0);
		if (WINDOWS) WORD(WINDOWS + 0x7C) = hidden;
		shown = qm_mail.ask = 0;
	} else if (!shown && qm_mail.ask == 2) {
		qm_mail.ask = 0;
	}
}
/* Every frame of the battle mode: whether the opponent is still there (10): 0 as the game sees it,
 * 1 yes, 2 no. A spectator has none,
 * and that is fine until the app says that the fight is over: then as if the opponent had left. */
extern u32 qm_winner;
u32 qm_winner_frames;
enum { WINNER_FRAMES = 125 };  /* as long as the fighters see YOU WIN or YOU LOSE */
u32 qm_watching(void) {
	if (qm_mail.role != ROLE_WATCH) return 0;
	if (!qm_mail.watch_stop) {
		if (qm_winner && ++qm_winner_frames > WINNER_FRAMES) qm_winner = qm_winner_frames = 0;
		qm_ask();
		return 1;
	}
	/* The next battle of the same two players: in the same room, behind "Get ready for the next battle". */
	if (!qm_mail.watch_next) leaving = 1;
	qm_ready = READY;
	return 2;
}
/* 08A2C220, "is the box about the lost opponent still open?": the window object, or 0. In a player
 * lobby it goes by itself: the others are waiting. */
u32 qm_lost_box(void) {
	if (qm_mail.lobby && over() && ++box_frames > (leaving || qm_mail.watch_next ? 20 : 130)) {
		wait_over();
		return 0;
	}
	return WINDOWS;
}
/* A sum of the fight's state for each frame, for the app: a spectator's fight must be the one of the
 * fighters. As everything in the game's memory a rollback puts it back, too. */
static void note_state(void) {
	static const u32 parts[] = {0x08C07860, 0x08C07864, 0x08C07868, 0x08C08190, 0x08C08194, 0x08C08198, 0x08C00D3C};
	const u32 inputs = WORD(0x08C19CCCu);
	u32 sequence, sum = 1, i;
	if (!qm_mail.lobby || !over() || !readable(inputs, 112)) return;
	sequence = WORD(inputs + 96);
	if (sequence + 60 < last_state) ++qm_mail.check_round;
	last_state = sequence;
	for (i = 0; i < sizeof(parts) / 4; ++i) sum = (sum ^ WORD(parts[i])) * 16777619u;
	qm_mail.checks[sequence % CHECKS].key = qm_mail.check_round << 16 | (sequence & 0xFFFF);
	/* The upper half: everything to the last bit. The lower half: the health of both, all that a spectator
	 * would notice. */
	sum = (sum ^ sum << 16) & 0xFFFF0000u;
	sum |= (WORD(0x08C078D4u) & 0xFF) << 8 | (WORD(0x08C08204u) & 0xFF);
	qm_mail.checks[sequence % CHECKS].sum = sum ? sum : 1;
}
u32 qm_battle_start(u32 room) {
	last_state = 0;
	++qm_mail.check_round;  /* another battle in the same room, too */
	if (qm_mail.role == ROLE_WATCH) {
		list_frames = 0;
		CALL1(0x088DB910u, WORD(room + 0x120));
		CALL1(0x088DBBF8u, 0);
		qm_ready = READY_OFF;
		return 1;
	}
	if (qm_mail.role == ROLE_PLAYED) {
		u32 n;
		if (characters && qm_mail.lobby && qm_mail.battles && !WORD(room + 0x118)) {
			/* CHARACTER SELECT after a battle: the game's own one of its multiplayer, with its map select.
			 * What they choose stays in the room for a rematch. */
			++qm_mail.battles;
			qm_ready = READY_OFF;
			qm_wait = 0;
			wait_over();
			return 0;
		}
		for (n = 0; n < 2 && !(qm_mail.lobby && qm_mail.battles); ++n) {
			const u32 fighter = qm_mail.fighters[n];
			WORD(CALL2(0x08A2D6E4u, room, n) + 0x68) = CALL2(0x0893A12Cu, fighter & 0x7F, fighter >> 7);
		}
		if (qm_mail.lobby && qm_mail.battles) last_stage = WORD(room + 0x124);
		if (!WORD(room + 0x118)) WORD(room + 0x124) = last_stage = !qm_mail.battles && qm_mail.map < STAGES ? qm_mail.map : random_stage();
		WORD(room + 0x118) = 1;
		WORD(room + 0x120) = fight_seed();
		CALL1(0x088DB910u, WORD(room + 0x120));
		CALL1(0x088DBBF8u, 0);
		qm_ready = READY_OFF;
		if (qm_wait) {
			qm_wait = WAIT_LOADING;
			qm_wait_box();
		}
	}
	return WORD(room + 0x118);
}
/* 08A38054, "is a box still open?". On the way back to the menu no box waits for a button: the
 * other player may be gone a moment earlier, and the game tells that with one, too. The same on
 * the way into the fight, where nobody sees it: an invitation that failed is sent again after
 * a second, because the other game was not ready for it. */
u32 qm_box_is_open(u32 box) {
	const u32 view = WORD(HUB + 0x2CC), dialog = view ? WORD(view + 0x118) : 0, open = dialog ? WORD(dialog + 0x7730) : 0;
	if (!open) return 0;
	if (qm_mail.lobby && over() && !leaving && (lost || qm_mail.watch_stop)) {  /* nobody has to press OK: the others wait */
		if (++box_frames <= 70) return open;
		box_frames = 0;
	} else if (!(over() ? leaving : qm_ready && pairing())) {
		return open;
	}
	if (qm_ready) last_invite = list_frames - 240;
	CALL1(0x08A3802Cu, box);  /* closes it, as its OK does */
	return 0;
}
/* "Returning to the menu. OK": nobody has to press it. */
u32 qm_returning_open(u32 box) { return over() ? 0 : CALL1(0x08A38054u, box); }
/* "The opponent wants a rematch, accept?": both have already chosen it. */
u32 qm_rematch_open(u32 box) { return over() ? 0 : CALL1(0x08A38054u, box); }
u32 qm_rematch_answer(u32 box) { return over() ? 0 : CALL1(0x08A37EFCu, box); }

/* Battle settings, every frame, both players. The inviter's screen decides (+24) and the game
 * sends it to the other one: first to 3 rounds, RANKED MATCH off, everything else as the game
 * has it, then NEXT. */
u32 qm_settings(u32 screen) {
	rematch.open = 0;
	if (qm_ready) qm_ready = READY;
	if (qm_mail.role == ROLE_GUEST) {
		qm_mail.role = ROLE_PLAYED;
		list_frames = 0;
		++qm_mail.started;
	} else if (qm_mail.role == ROLE_INVITER && WORD(screen + 24) && ++settings_frames >= 20) {
		HALF(screen + 16) = qm_mail.rounds - 1;  /* ROUNDS: 1 to 5 */
		HALF(screen + 18) = qm_mail.time;        /* TIME: 30, 40, 60, 80, 99 */
		HALF(screen + 22) = 0;  /* RANKED MATCH */
		HALF(screen + 10) = 1;
		WORD(screen + 40) = 1;  /* NEXT was chosen */
		qm_mail.role = ROLE_PLAYED;
		list_frames = 0;
		++qm_mail.started;
	}
	return CALL1(0x08A34180u, screen);
}

/* The player's own side, as in Tekken 7. The fight and its camera are the same on both
 * devices, always. What differs is only
 *  - the picture: a turned screen draws from the other side of the ring (qm_look_hook and
 *    qm_view_hook turn the copies the game makes for drawing; nothing in the fight reads those)
 *  - left and right of the buttons: for the fighter whose owner has a turned screen they
 *    are the other way round. Both devices know whose that is and do the same here, so
 *    the fight stays the same on both. */
#define FIGHTER_1 0x08C07860u
#define FIGHTER_2 0x08C08190u
u32 qm_side(u32 camera, u32 fighter, u32 opponent) {
	u32 side = CALL2(0x089481B8u, fighter, opponent);
	(void)camera;
	if (fighter == FIGHTER_1) note_state();
	if (qm_wait) {  /* the fight is there */
		qm_wait = 0;
		wait_over();
	}
	if (over() && (qm_mail.turned_fighters & (fighter == FIGHTER_1 ? 1 : fighter == FIGHTER_2 ? 2 : 0))) {
		side ^= 1;
		WORD(fighter + 0x264) = WORD(fighter + 0x268) = side;
	}
	return side;
}

/* Whether this camera's picture is turned: the ones that show both fighters from the side.
 * Close-ups before and after the fight stay as they are. */
u32 qm_turn_picture(u32 camera) {
	const u32 code = WORD(camera), shot = WORD(camera + 0x1B0);
	if (qm_mail.role != ROLE_PLAYED || !qm_mail.turned) return 0;
	return code == 0x08B9ED68u || code == 0x08B9ED20u || code == 0x08B9ECD8u ||  /* the fight */
		code == 0x08B9EAB8u || code == 0x08B9E618u ||                            /* throws, attacks */
		(code == 0x08B9EB50u && shot >= 0x11 && shot <= 0x13);                   /* closing in on both at the start */
}

/* The camera as the drawing asks for it: where it is, where it looks. The stage hides what is
 * behind the camera, effects and pictures face it, and sounds come from its left or right.
 * Instead of 08946DAC, 08946D6C, 08948328 and 08946ABC, only at places that draw. */
void qm_mirror(u32 value, u32 sum);  /* the float at value = the float at sum - itself */
void qm_aim(u32 from, u32 eye, u32 a, u32 b);  /* from[0], from[1] = x and z of what is explained here */
void qm_twice(u32 sum, u32 a, u32 b);  /* sum = 2 * (a + b) */
/* A turned screen shall have the camera player 1 has, only from the other side of the ring. The
 * game's camera is calm: it comes after the fighters slowly and looks where both are equally far
 * from the middle of the picture. So the half turn goes round the point it looks at, and is as
 * calm. But the fighter who is nearer to one side's camera is farther from the other's, so that
 * middle is a little beside it, by
 *     (x1 - x2) * (z1 - z2) / (2 * distance)      x: to the side, z: into the picture
 * for the two bodies, and half of that is where to turn round. Nothing here remembers anything:
 * a rollback that repeats frames comes to the same picture. */
static u32 turn_from[2];  /* x and z from where the camera looks to the point to turn round */
u32 qm_turn_sum[2];       /* twice that point, x and z */
u32 qm_turn_frame(u32 camera) {  /* every frame, when the camera has moved */
	const u32 nobody = 0x08C00DC0u, turned = qm_turn_picture(camera);
	turn_from[0] = turn_from[1] = 0;
	if (turned && WORD(camera) != 0x08B9EB50u) {  /* not the shots before the fight */
		const u32 a = CALL1(0x0880468Cu, FIGHTER_1), b = CALL1(0x0880468Cu, FIGHTER_2);
		if (a != nobody && b != nobody) qm_aim((u32)turn_from, camera + 0x60, a + 0x30, b + 0x30);
	}
	return turned;
}
void qm_turn_middle(u32 camera) {
	qm_twice((u32)&qm_turn_sum[0], camera + 0x70, (u32)&turn_from[0]);
	qm_twice((u32)&qm_turn_sum[1], camera + 0x78, (u32)&turn_from[1]);
}
static u32 turned_camera(u32 cameras) {
	const u32 set = WORD(cameras + 0xA4), camera = WORD(set + 0x90 + 0x18 * WORD(set + 0x6C));
	return qm_turn_picture(camera) ? camera : 0;
}
static void turn_place(u32 camera, u32 place) {
	if (!camera) return;
	qm_turn_middle(camera);
	qm_mirror(place, (u32)&qm_turn_sum[0]);
	qm_mirror(place + 8, (u32)&qm_turn_sum[1]);
}
static void turn_direction(u32 camera, u32 direction) {
	if (!camera) return;
	WORD(direction) ^= 0x80000000u;
	WORD(direction + 8) ^= 0x80000000u;
}
void qm_draw_place(u32 cameras, u32 out) {
	CALL2(0x08946DACu, cameras, out);
	turn_place(turned_camera(cameras), out);
}
void qm_draw_place4(u32 cameras, u32 out) {
	CALL2(0x08946D6Cu, cameras, out);
	turn_place(turned_camera(cameras), out);
}
void qm_draw_direction(u32 cameras, u32 out) {
	CALL2(0x08948328u, cameras, out);
	turn_direction(turned_camera(cameras), out);
}
void qm_draw_look(u32 cameras, u32 place, u32 target, u32 up) {
	CALL4(0x08946ABCu, cameras, place, target, up);
	turn_place(turned_camera(cameras), place);
	turn_place(turned_camera(cameras), target);
	turn_direction(turned_camera(cameras), up);
}

/* The display of the fight on a turned screen: player 2's health bar, name, rank and round
 * lamps are on the left. The drawing gets the other values handed to it. The game's own data
 * must not be changed for this, not even for a moment: its network thread uses it meanwhile. */
u32 qm_display_turned(void) {
	return qm_mail.role == ROLE_PLAYED && qm_mail.turned;
}
/* What the drawing of a health bar reads: a copy, for the other end. */
static void draw_other_end(u32 draw, u32 from, u32 end, u32 place) {
	u32 copy[42];
	for (u32 i = 0; i < 42; ++i) copy[i] = WORD(from + 4 * i);
	copy[end / 4] ^= 1;                        /* which end the picture is for */
	if (place) copy[place / 4] ^= 0x80000000u;  /* its place, from the middle of the screen */
	CALL1(draw, (u32)copy);
}
void qm_draw_bar(u32 bar) {
	if (qm_display_turned()) draw_other_end(0x0892C124u, bar, 0x5C, 0x84);
	else CALL1(0x0892C124u, bar);
}
void qm_draw_rage(u32 glow) {
	if (qm_display_turned()) draw_other_end(0x0892C290u, glow, 0x8C, 0);
	else CALL1(0x0892C290u, glow);
}
/* Instead of 0883CD98, 0883D030 and 0883D080 in the drawing of the display: a player's name,
 * rank and state, wins and losses. */
u32 qm_display_player(u32 players, u32 n) {
	return CALL2(0x0883CD98u, players, n ^ qm_display_turned());
}
u32 qm_display_wins(u32 players, u32 n) {
	return CALL2(0x0883D030u, players, n ^ qm_display_turned());
}
u32 qm_display_losses(u32 players, u32 n) {
	return CALL2(0x0883D080u, players, n ^ qm_display_turned());
}

/* Online messages. The screens of Quick Match set their own (the game's are not loaded in the
 * Network menu). After a Quick Match the game's REMATCH OPTIONS say what its choices mean here:
 * "character select" is a rematch on a random stage (qm_battle_start), and leaving goes back to
 * the search, as in Tekken 7, not to a lobby. In a player lobby the character select is there, too: the third row,
 * and leaving is a fourth one (qm_rematch_rows). */
static const struct { u32 id; const char *text, *lobby; } after_match[] = {  /* lobby: another one there */
	{ 0x13, "REMATCH (SAME STAGE)", "REMATCH" },
	{ 0x14, "REMATCH (RANDOM STAGE)", "REMATCH (RANDOM MAP)" },
	{ 0x15, "FIND NEW MATCH", "SELECT CHARACTER" },
	{ 0x25, 0, "Next battle: same characters, same map." },
	{ 0x26, "Fight again with the same characters on a random stage.", "Next battle: same characters, on a random map." },
	{ 0x27, "Leave this opponent and look for a new one.", "Stop here. Your opponent stays in the lobby for the next battle." },
	{ 0x2E, "You did not accept the rematch." },
	{ 0x2F, "The opponent did not accept the rematch." },
	{ 0x32, "Leave this opponent and look for a new one?" },
};
static const char *after_match_text(u32 id) {
	u32 i;
	if (id == 0x1B && qm_mail.role == ROLE_WATCH) return " ";  /* "Synching...": the app shows what there is to say */
	if (qm_mail.role && (id == 0x03 || id == 0x06)) {  /* a network error, on the way to the menu or the lobby */
		if (leaving) return returning();
		lost = 1;
		qm_ready = qm_wait = 0;
		return qm_mail.lobby ? "The connection was lost.\nReturning to the lobby..." : "The opponent left or the connection was lost.\nSearching for an opponent again.";
	}
	if (qm_mail.role != ROLE_PLAYED) return 0;
	for (i = 0; i < sizeof(after_match) / sizeof(after_match[0]); ++i) {
		if (after_match[i].id == id) return qm_mail.lobby && after_match[i].lobby ? after_match[i].lobby : after_match[i].text;
	}
	return 0;
}
/* The game is about to write a message to `out` (384 bytes): 1 if we did. */
u32 qm_message(const u32 *request, char *out) {
	const char *text = qm_message_text ? qm_message_text : readable(*request, 4) ? after_match_text(WORD(*request)) : 0;
	u32 i;
	if (!text || !out) return 0;
	for (i = 0; i < 380 && text[i]; ++i) out[i] = text[i];
	out[i] = 0;
	return 1;
}
/* A label of the online screens, or 0 for the game's own. */
const char *qm_label(u32 id) {
	return after_match_text(id);
}
