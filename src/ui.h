#ifndef TANK_BATTLE_UI_H
#define TANK_BATTLE_UI_H

#include <stddef.h>

#include "game.h"

typedef void (*UiIdleCallback)(void *context);

int ui_init(int requested);
int ui_is_active(void);
void ui_log(const char *format, ...);
void ui_render_game(const GameState *game, int local_id, const char *transport);
int ui_prompt(int player_id, char *input, size_t cap,
              UiIdleCallback idle_callback, void *idle_context);
int ui_poll_quit(void);
void ui_wait_for_exit(void);
void ui_shutdown(void);

#endif
