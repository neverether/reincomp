// The view over the running game: the Bunker pane, the game's pages, and the
// socket the game library drives them through (NOTES: "In-game view protocol").
#pragma once
#include "view.h"

// DATA holds the web views' folders. ATTACHED is called when the game's window is found.
gboolean game_start(const char *data, const char *state, const char *home, const char *socket_path, void (*attached)(void));
void game_player(unsigned long pid);
// The window over the game while it shows, for a dialog to belong to.
GtkWindow *game_window(void);
