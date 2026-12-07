/* SPDX-License-Identifier: Apache-2.0
 *
 * Tilt Maze — Game Rules (own thread, own core)
 */

#ifndef SRC_MAZE_GAME_H
#define SRC_MAZE_GAME_H

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#include "button.h"

/* Leaderboard limits. The table lives in RAM and is cleared on reset. */
#define MAZE_PLAYER_NAME_MAX 16
#define MAZE_LEADERBOARD_MAX 12

typedef struct {
	char name[MAZE_PLAYER_NAME_MAX + 1];
	uint32_t time_ms;
} maze_score_entry_t;

typedef enum {
	MAZE_STATE_START = 0,
	MAZE_STATE_PLAYING,
	MAZE_STATE_GAME_OVER,
	MAZE_STATE_VICTORY,
} maze_state_t;

void maze_game_init(void);

/** Start the game thread (pinned to MAZE_CORE_GAME). */
void maze_game_start(void);

/** Current game state; safe to call from any thread. */
maze_state_t maze_game_get_state(void);

/** Button event handler; safe to call from any thread. */
void maze_game_on_button(button_event_t event);

/** Current run elapsed time in milliseconds; safe to call from any thread. */
uint32_t maze_game_get_time_ms(void);

/** Best escape time in milliseconds (0 if none yet); safe to call from any thread. */
uint32_t maze_game_get_best_time_ms(void);

/** Whether the latest victory was a new best record. */
bool maze_game_is_new_best(void);

/** Copy the active player name (set from the shell) into @p buf. */
void maze_game_get_player_name(char *buf, size_t sz);

/**
 * Set the player name used for the next leaderboard entries.
 *
 * @return false if @p name is empty, longer than MAZE_PLAYER_NAME_MAX or
 *         contains non-printable characters.
 */
bool maze_game_set_player_name(const char *name);

/** Copy the leaderboard, fastest first, into @p entries and return the count. */
size_t maze_game_get_leaderboard(maze_score_entry_t *entries, size_t max_entries);

/** Revision counter that changes whenever a leaderboard entry is added. */
uint32_t maze_game_get_leaderboard_rev(void);

#endif /* SRC_MAZE_GAME_H */
