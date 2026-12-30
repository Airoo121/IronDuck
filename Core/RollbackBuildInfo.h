#pragma once

// Distribution identity of this rollback fork (shown in the PC window title;
// the Android label/versionName come from the build's Gradle properties).
#define ROLLBACK_APP_NAME "IronDuck"  // before v1.0.8: RollbackPSPTekken
#define ROLLBACK_APP_VERSION "v1.0.8"
// What's new in this version. Shown by Check for Updates when up to date.
#define ROLLBACK_RELEASE_NOTES \
	"New in v1.0.8:\n" \
	"- New name and logo: RollbackPSPTekken is now IronDuck. Your saves and settings stay.\n" \
	"- Quick Match: choose QUICK MATCH in the Network menu and the app finds an opponent with a good ping (both need v1.0.8).\n" \
	"- Choose your side, and your character on the original character select, before the search. Both players can have the same side, each on their own screen.\n" \
	"- A Quick Match is first to 3 rounds.\n" \
	"- After ACCEPT the game goes straight to \"Get ready for the next battle\", without the lobby and the character select.\n" \
	"- After a Quick Match both players choose: rematch on the same stage, on a random stage, or return to the menu. A rematch goes straight into the fight.\n" \
	"- When the connection is lost, Quick Match searches for an opponent again.\n" \
	"- Don't want it? Turn Quick Match off in Tekken 6 Enhanced Features.\n" \
	"- Player Lobby: make a lobby with your own name or join one, 2 to 10 players. Choose the battles (best of 1 to 10 or unlimited), rounds and time with left and right. Two fight, the others can watch. The winner stays, the loser goes to the end of the list, and the next player comes. A 4 digit passcode keeps others out.\n" \
	"- In a Player Lobby you choose side and character for every opponent, and who accepted last chooses the map. After a battle: rematch, rematch on a random map, select character or return to the lobby.\n" \
	"- Spectators see the fight some seconds late, so a short stop of the connection does not stop the picture.\n" \
	"- Fixed: the camera of throws and special moves when both players choose the same side.\n" \
	"- Fixed: a rematch could stop on \"Please wait...\" on one side and end the match.\n" \
	"- Fixed the names on the wrong side when both players chose the same side.\n" \
	"- Fixed a rare error that could end an online match during a rollback.\n" \
	"New in v1.0.7.1:\n" \
	"- Fixed choppy sound in online matches (each rollback cut a piece out of the sound).\n" \
	"- Fixed the 6 second freeze that sometimes came after a round (best when both players update).\n" \
	"New in v1.0.7:\n" \
	"- Lower online input lag, with smoother and lighter rollback on PC and phones.\n" \
	"- Shorter freezes when the connection drops for a moment.\n" \
	"- New delay table for Standard, and very high ping support with Prioritize Fluidity.\n" \
	"- Modded Tekken 6 ISOs keep their own features and get the lobby features and any missing maps that fit.\n" \
	"- New main screen look. Network statistics have opacity, size and a transparent background.\n" \
	"- Mishima Estate in Practice, and the Practice stage (Wall On / Wall Off) in multiplayer.\n" \
	"- The intro movies play smoothly, and the sound no longer breaks up when the connection stops.\n" \
	"- Report a Problem: a readable match summary, and more private data removed.\n" \
	"- UDP: connect to the ad hoc server by UDP, or try a direct UDP connection between players."
// Name shown on the main menu logo and the intro screen.
#define ROLLBACK_BRAND_NAME ROLLBACK_APP_NAME
// One-line description under the license line on the intro screen.
#define ROLLBACK_TAGLINE "Rollback netcode for Tekken 6"
