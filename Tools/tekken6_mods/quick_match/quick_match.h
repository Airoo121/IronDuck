/* RollbackPSPTekken v1.0.8 Quick Match, game side (Tekken 6 USA, ULUS10466).
 *
 * The app finds the opponent (Core/Tekken6QuickMatch.cpp). The code here is what the
 * player sees and what a player would do in the game's own menus:
 *   quick_match.c     into the lobby, invite, yes, settings; sides; the menu after the match
 *   quick_match_ui.c  the screens before the match, in the game's own window
 * It is asleep unless QUICK MATCH is used, so the normal lobby works exactly as before.
 * Built and installed by make_ulus10466_mods.py. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

enum { ROLE_OFF, ROLE_INVITER, ROLE_GUEST, ROLE_PLAYED, ROLE_WATCH };
enum { KEY_OK = 1, KEY_BACK = 2, KEY_UP = 4, KEY_DOWN = 8, KEY_LEFT = 16, KEY_RIGHT = 32, KEY_SQUARE = 64, KEY_TRIANGLE = 128, KEY_START = 256 };
enum { KEY_WAYS = KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT };
enum { CHECKS = 64 };
enum { PAGE_SIDE, PAGE_CHARACTER, PAGE_SEARCH };
enum { SUBMODE_MENU = 1000, SUBMODE_LOBBY = 1002, SUBMODE_QUICK = 1009 };  /* 1009: ours */

struct Mail {  /* the same as Tekken6QuickMatch::Mail */
	u32 magic, version;
	u32 search;      /* game -> app: start the search with `choice` (the app clears it) */
	u32 keys;        /* game -> app: KEY_ bits pressed on the search screen (the app clears them) */
	u32 left;        /* game -> app: the search screen was left */
	u32 back;        /* app -> game: 1 back to the character screen, 2 to the Network menu (the game clears it) */
	u32 resume;      /* app -> game: search again after coming back to the menu */
	u32 role;        /* app -> game: ROLE_ */
	u32 enter;       /* app -> game: open the Battle Lobby in `group` (the game clears it) */
	u8 peer[8], group[8];
	u8 choice[4];    /* game -> app: side, character, costume */
	u8 turned;       /* app -> game: this screen shows the fight from the other side */
	u8 turned_fighters;  /* app -> game: bit 0 player 1's owner has a turned screen, bit 1 player 2's */
	u8 fighters[2];      /* app -> game: of player 1 and 2: the character, and 0x80 for the P2 outfit */
	u32 frames, invited, started;  /* game -> app: counters */
	/* app -> game: what the search screen shows */
	u32 allowed;     /* KEY_ bits that do something now */
	int number;      /* top right, -1 none */
	char title[24];
	u32 list;        /* game -> app: room for the texts in the window, 0 there is no window. Each one: its color (0 the
	                  * end), its place (x, y << 10, align << 18, font << 20, size << 24), the text, up to the next word */
	u16 width, height, free[2];  /* app -> game: of the window */
	u32 page;        /* game -> app: PAGE_ */
	char ok[12], cancel[12];
	char help[88];
	/* The player lobby (Core/Tekken6Lobby.cpp) */
	u32 lobby;       /* game -> app: 1 PLAYER LOBBY was chosen, 0 QUICK MATCH */
	u32 choose;      /* app -> game: 1 ask for side and character (the game clears it) */
	char extra[12], extra2[12];  /* what square (or START) and triangle do */
	/* A question in the game's YES / NO box, on NO at first; in a fight, too. */
	u32 ask;         /* app -> game: 1 show `question`, 2 take it away; 0 again when it is answered or gone */
	u32 answer;      /* game -> app: 1 yes, 2 no (the app clears it) */
	char question[96];
	char player[16]; /* game -> app: the player's own name in the game */
	char map_name[28];  /* app -> game: on the map select */
	u32 spectators;  /* app -> game: how many watch this fight */
	char hud[48];    /* app -> game: a spectator's text in the fight */
	char fighter_names[2][16];  /* app -> game: for a spectator */
	u32 watch_ready; /* app -> game: the start of the fight to watch is here */
	u32 watch_stop;  /* app -> game: the fight to watch is over */
	u32 watch_next;  /* app -> game: then wait in the room for the next one */
	u32 check_round;
	union {  /* the room is small: a spectator's game has read the second one before the fight fills the first one */
		struct { u32 key, sum; } checks[CHECKS];  /* game -> app: a sum of the fight's state for each frame */
		struct { u8 watch_block[0xF8], watch_own[0xF8]; };
	};
	u8 watch_room[0x12C];
	u32 hurry;       /* app -> game: on the pages for side and character: 1 take what is chosen now, 2 leave them */
	u32 map;         /* app -> game: of the first battle in the room; not a map: a random one */
	u32 maps[2];     /* game -> app: bit n: there is a map n, and it can be loaded online */
	u32 battles;     /* game -> app: how many have begun in this room */
	u32 series;      /* app -> game: 1 the players of a lobby choose what comes after this battle, 0 back to the lobby */
	u32 box;         /* app -> game: the game's own map select with `map_name`: 1 to look at, 2 to choose */
	u32 other;       /* app -> game: there the opponent's character, 0xFF not known yet */
	u8 rounds, time, unused[2];  /* app -> game: to win a battle, 1 to 5; seconds: 0 to 4 for 30, 40, 60, 80, 99 */
	u32 after;       /* game -> app: 0x100 when they have: this player's choice, and the opponent's << 4; 3 is the lobby */
	struct { u16 x, y, width, height; } boxes[3];  /* app -> game: more boxes beside the window, on the screen; width 0 none */
};
extern struct Mail qm_mail;

/* On the way from ACCEPT into the fight. The game goes through its lobby then, by itself; its
 * screens stay hidden behind "GET READY". 2: the opponent is not there yet. */
enum { READY_OFF, READY, READY_WAITING, READY_BACK };  /* READY_BACK: "Returning to..." */
extern u32 qm_ready;
/* Both want a rematch: nothing but the "Please wait..." window until the fight is there. */
enum { WAIT_OFF, WAIT_LOBBY, WAIT_LOADING };
extern u32 qm_wait;
void qm_ask(void);  /* every frame where a question can come */

#define WORD(a) (*(volatile u32 *)(a))
#define HALF(a) (*(volatile u16 *)(a))
#define HUB WORD(0x08BFDAF0u)
/* Game functions. All calls go over this bridge: the game passes arguments 5 to 8 in
 * registers (our compiler: on the stack) and keeps its stack on 16 bytes (ours: 8), which
 * its vector code needs. */
u32 qm_call(u32 at, u32 a, u32 b, u32 c, u32 d, u32 e, u32 f, u32 g);
/* The same with fewer arguments, the others 0. */
u32 qm_call1(u32 at, u32 a);
u32 qm_call2(u32 at, u32 a, u32 b);
u32 qm_call3(u32 at, u32 a, u32 b, u32 c);
#define CALL1 qm_call1
#define CALL2 qm_call2
#define CALL3 qm_call3
#define CALL4(at, a, b, c, d) qm_call(at, a, b, c, d, 0, 0, 0)

static inline u32 readable(u32 p, u32 n) { return !(p & 3) && p >= 0x08800000u && p <= 0x0A000000u - n; }

/* While set, every online message the game looks up has this text instead. The game loads its
 * own messages only for the lobby, so our window must not ask for one before that. */
extern const char *qm_message_text;
