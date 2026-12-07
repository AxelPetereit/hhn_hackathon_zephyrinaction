/* SPDX-License-Identifier: Apache-2.0
 *
 * Tilt Maze — LVGL Presentation & Visual Widgets
 */

#include "maze_ui.h"
#include "maze_map.h"
#include "maze_physics.h"
#include "maze_game.h"
#include "maze_cores.h"
#include "img_gameover.h"
#include "img_victory.h"
#include "img_player.h"
#include "img_title_top.h"
#include "img_title_bot.h"
#include "img_logo_microchip.h"
#include "img_logo_zephyr.h"
#include <zephyr/kernel.h>
#include <lvgl.h>
#include <stdio.h>
#include <math.h>

#define UI_STACK      16384
#define UI_PRIO       5
#define UI_PERIOD_MS  16

/*
 * Screen layout on the 1280x720 output:
 *  - maze field on the left; the start screen covers exactly this area
 *  - timer HUD above the right edge of the field, shown only while playing
 *  - leaderboard in a fixed column on the right, always visible
 *  - Microchip and Zephyr logos side by side, centred along the bottom edge
 */
#define UI_FIELD_X        (MAZE_OFFSET_X + MAZE_PLATFORM_X - 210)
#define UI_FIELD_Y        (MAZE_OFFSET_Y + MAZE_PLATFORM_Y - 35)
#define UI_FIELD_W        MAZE_PLATFORM_W
#define UI_FIELD_H        MAZE_PLATFORM_H

#define UI_HUD_W          230
#define UI_HUD_H          64
#define UI_HUD_X          (UI_FIELD_X + UI_FIELD_W - UI_HUD_W)
#define UI_HUD_Y          6

#define UI_BOARD_W        280
#define UI_BOARD_H        520
#define UI_BOARD_MARGIN   10
#define UI_BOARD_Y        50
#define UI_BOARD_ROW_Y0   58
#define UI_BOARD_ROW_DY   36
#define UI_BOARD_RANK_W   34
#define UI_BOARD_NAME_W   150

/* Result card and banner for game over / victory, both kept inside the field. */
#define UI_CARD_W         (UI_FIELD_W - 40)
#define UI_CARD_H         140
#define UI_CARD_X         (UI_FIELD_X + 20)
#define UI_CARD_Y         (UI_FIELD_Y + UI_FIELD_H - UI_CARD_H - 12)
#define UI_BANNER_W       620
#define UI_BANNER_Y       (UI_FIELD_Y + 10)

#define UI_LOGO_GAP       20
#define UI_LOGO_BOTTOM    8

/* ── Quake-esque Castle & Industrial Palette ─────────────────────────────── */
#define C_VOID            0x0B0908  /* Soot dungeon background */
#define C_FLOOR_TOP       0x241D18  /* Worn castle flagstone */
#define C_FLOOR_BOT       0x14100E  /* Deep shadow stone floor */
#define C_FLOOR_RIM       0x544030  /* Riveted rusted iron border */
#define C_WALL_BASE       0x362C24  /* Dungeon fortress masonry */
#define C_WALL_BEVEL      0x78624C  /* Chiseled sandstone / bronze edge */
#define C_PIT_VOID        0x060504  /* Bottomless dark abyss */
#define C_PIT_RIM         0xC0392B  /* Blood iron / molten slag rim */
#define C_GATE_VOID       0x241A04  /* Slipgate portal void */
#define C_GATE_RIM        0xF39C12  /* Runic slipgate gold */
#define C_GATE_TEXT       0xF1C40F  /* Glowing portal text */
#define C_PLAYER_CORE     0xE65100  /* Molten lava core */
#define C_PLAYER_RIM      0xFFD54F  /* Incandescent gold highlight */
#define C_SPAWN_RIM       0x4A3B2C  /* Floor spawn rune */
#define C_PANEL_BG        0x14110E  /* Heavy iron armor plate */
#define C_PANEL_BORDER    0x8A6D3B  /* Quake hammered bronze */
#define C_TEXT_TITLE      0xF39C12  /* Quake amber-gold */
#define C_TEXT_SUB        0xC8B89E  /* Worn parchment stone silver */
#define C_TEXT_MUTED      0x8B7E72  /* Weathered stone gray */
#define C_BTN_RED_BG      0x7A1E12  /* Blood-iron button */
#define C_BTN_RED_RIM     0xD63031  /* Hazard red border */
#define C_BTN_RED_TXT     0xFFEAA7  /* Warm golden ivory */
#define C_BTN_GREEN_BG    0x1B4324  /* Slipgate green button */
#define C_BTN_GREEN_RIM   0x2ECC71  /* Toxic green border */
#define C_HUD_BG          0x14110E  /* Industrial gauge casing */
#define C_HUD_RIM         0x4D3D2E  /* Riveted bronze bezel */
#define C_HUD_TIME        0xF39C12  /* Digital amber readout */
#define C_HUD_BEST        0xD4AC0D  /* Hazard gold */

static K_THREAD_STACK_DEFINE(ui_stack, UI_STACK);
static struct k_thread ui_thread;

#define N_MAX_WALLS 16
static lv_point_precise_t maze_line_pts[N_MAX_WALLS][MAZE_MAX_WALL_PTS];

static lv_obj_t *platform_obj;
static lv_obj_t *ball_obj;
static lv_obj_t *status_panel;
static lv_obj_t *status_img;
static lv_obj_t *title_top_img;
static lv_obj_t *title_bot_img;
static lv_obj_t *status_lbl;
static lv_obj_t *sub_lbl;
static lv_obj_t *prompt_btn;
static lv_obj_t *prompt_lbl;
static lv_obj_t *microchip_logo;
static lv_obj_t *zephyr_logo;
static lv_obj_t *leaderboard_panel;
static lv_obj_t *leaderboard_name_lbl[MAZE_LEADERBOARD_MAX];
static lv_obj_t *leaderboard_time_lbl[MAZE_LEADERBOARD_MAX];
static lv_obj_t *hud_panel;
static lv_obj_t *hud_time_lbl;
static lv_obj_t *hud_best_lbl;

static void update_leaderboard_panel(void);

static lv_obj_t *board_label(const char *text, const lv_font_t *font, uint32_t color)
{
	lv_obj_t *lbl = lv_label_create(leaderboard_panel);

	lv_label_set_text(lbl, text);
	lv_obj_set_style_text_font(lbl, font, 0);
	lv_obj_set_style_text_color(lbl, lv_color_hex(color), 0);
	return lbl;
}


static void maze_ui_init(void)
{
	lv_obj_t *scr = lv_screen_active();
	if (!scr) {
		scr = lv_obj_create(NULL);
		lv_screen_load(scr);
	}

	lv_obj_set_style_bg_color(scr, lv_color_hex(C_VOID), 0);
	lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

	/* Platform Container */
	platform_obj = lv_obj_create(scr);
	lv_obj_set_pos(platform_obj, UI_FIELD_X, UI_FIELD_Y);
	lv_obj_set_size(platform_obj, UI_FIELD_W, UI_FIELD_H);

	/* Quake Castle Flagstone Floor */
	lv_obj_set_style_bg_color(platform_obj, lv_color_hex(C_FLOOR_TOP), 0);
	lv_obj_set_style_bg_grad_color(platform_obj, lv_color_hex(C_FLOOR_BOT), 0);
	lv_obj_set_style_bg_grad_dir(platform_obj, LV_GRAD_DIR_VER, 0);
	lv_obj_set_style_border_color(platform_obj, lv_color_hex(C_FLOOR_RIM), 0);
	lv_obj_set_style_border_width(platform_obj, 4, 0);
	lv_obj_set_style_radius(platform_obj, 6, 0);
	lv_obj_set_style_pad_all(platform_obj, 0, 0);
	lv_obj_set_scrollbar_mode(platform_obj, LV_SCROLLBAR_MODE_OFF);

	/* 0. Start Spawn Marker on floor */
	lv_obj_t *spawn_obj = lv_obj_create(platform_obj);
	int32_t sp_r = (int32_t)MAZE_BALL_RADIUS + 6;
	lv_obj_set_pos(spawn_obj, (int32_t)(MAZE_START_X - sp_r - MAZE_PLATFORM_X),
				   (int32_t)(MAZE_START_Y - sp_r - MAZE_PLATFORM_Y));
	lv_obj_set_size(spawn_obj, sp_r * 2, sp_r * 2);
	lv_obj_set_style_radius(spawn_obj, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(spawn_obj, lv_color_hex(0x1A1511), 0);
	lv_obj_set_style_bg_opa(spawn_obj, LV_OPA_COVER, 0);
	lv_obj_set_style_border_color(spawn_obj, lv_color_hex(C_SPAWN_RIM), 0);
	lv_obj_set_style_border_width(spawn_obj, 2, 0);
	lv_obj_set_style_pad_all(spawn_obj, 0, 0);
	lv_obj_set_scrollbar_mode(spawn_obj, LV_SCROLLBAR_MODE_OFF);

	/* 1. Perimeter Fortified Walls */
	size_t n_perim = 0;
	const maze_rect_t *perim = maze_map_get_perimeter(&n_perim);
	for (size_t i = 0; i < n_perim; i++) {
		lv_obj_t *w = lv_obj_create(platform_obj);
		lv_obj_set_pos(w, (int32_t)(perim[i].x - MAZE_PLATFORM_X),
				  (int32_t)(perim[i].y - MAZE_PLATFORM_Y));
		lv_obj_set_size(w, (int32_t)perim[i].w, (int32_t)perim[i].h);
		lv_obj_set_style_bg_color(w, lv_color_hex(C_WALL_BASE), 0);
		lv_obj_set_style_border_color(w, lv_color_hex(C_WALL_BEVEL), 0);
		lv_obj_set_style_border_width(w, 2, 0);
		lv_obj_set_style_radius(w, 2, 0);
		lv_obj_set_style_pad_all(w, 0, 0);
		lv_obj_set_scrollbar_mode(w, LV_SCROLLBAR_MODE_OFF);
	}

	/* 2. Interior Maze Walls with 3D bronze highlight bevel */
	size_t n_walls = 0;
	const maze_wall_path_t *walls = maze_map_get_walls(&n_walls);
	for (size_t i = 0; i < n_walls && i < N_MAX_WALLS; i++) {
		for (int j = 0; j < walls[i].n; j++) {
			maze_line_pts[i][j].x = (lv_value_precise_t)(walls[i].pts[j].x - MAZE_PLATFORM_X);
			maze_line_pts[i][j].y = (lv_value_precise_t)(walls[i].pts[j].y - MAZE_PLATFORM_Y);
		}

		/* Main Wall Line (dark dungeon masonry) */
		lv_obj_t *line = lv_line_create(platform_obj);
		lv_line_set_points(line, maze_line_pts[i], walls[i].n);
		lv_obj_set_style_line_width(line, (int32_t)(walls[i].half_w * 2), 0);
		lv_obj_set_style_line_color(line, lv_color_hex(C_WALL_BASE), 0);
		lv_obj_set_style_line_rounded(line, true, 0);

		/* 3D Highlight Bevel Line (chiseled bronze ridge) */
		lv_obj_t *hi = lv_line_create(platform_obj);
		lv_line_set_points(hi, maze_line_pts[i], walls[i].n);
		lv_obj_set_style_line_width(hi, (int32_t)((walls[i].half_w - 3.0f) * 2), 0);
		lv_obj_set_style_line_color(hi, lv_color_hex(C_WALL_BEVEL), 0);
		lv_obj_set_style_line_rounded(hi, true, 0);
	}

	/* 3. Bottomless Trap Pits */
	size_t n_pits = 0;
	const maze_hole_t *pits = maze_map_get_pits(&n_pits);
	for (size_t i = 0; i < n_pits; i++) {
		lv_obj_t *pit = lv_obj_create(platform_obj);
		int32_t r_outer = (int32_t)pits[i].r + 3;
		lv_obj_set_pos(pit, (int32_t)(pits[i].x - r_outer - MAZE_PLATFORM_X),
				    (int32_t)(pits[i].y - r_outer - MAZE_PLATFORM_Y));
		lv_obj_set_size(pit, r_outer * 2, r_outer * 2);
		lv_obj_set_style_radius(pit, LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_bg_color(pit, lv_color_hex(C_PIT_VOID), 0);
		lv_obj_set_style_border_color(pit, lv_color_hex(C_PIT_RIM), 0);
		lv_obj_set_style_border_width(pit, 3, 0);
		lv_obj_set_style_pad_all(pit, 0, 0);
		lv_obj_set_scrollbar_mode(pit, LV_SCROLLBAR_MODE_OFF);
	}

	/* 4. Slipgate Extraction Portal (Exit Gate) */
	const maze_hole_t *goal = maze_map_get_goal();
	lv_obj_t *goal_obj = lv_obj_create(platform_obj);
	int32_t g_outer = (int32_t)goal->r + 6;
	lv_obj_set_pos(goal_obj, (int32_t)(goal->x - g_outer - MAZE_PLATFORM_X),
				 (int32_t)(goal->y - g_outer - MAZE_PLATFORM_Y));
	lv_obj_set_size(goal_obj, g_outer * 2, g_outer * 2);
	lv_obj_set_style_radius(goal_obj, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(goal_obj, lv_color_hex(C_GATE_VOID), 0);
	lv_obj_set_style_border_color(goal_obj, lv_color_hex(C_GATE_RIM), 0);
	lv_obj_set_style_border_width(goal_obj, 3, 0);
	lv_obj_set_style_pad_all(goal_obj, 0, 0);
	lv_obj_set_scrollbar_mode(goal_obj, LV_SCROLLBAR_MODE_OFF);

	lv_obj_t *star_lbl = lv_label_create(goal_obj);
	lv_label_set_text(star_lbl, "EXIT");
	lv_obj_set_style_text_font(star_lbl, &lv_font_montserrat_14, 0);
	lv_obj_set_style_text_color(star_lbl, lv_color_hex(C_GATE_TEXT), 0);
	lv_obj_align(star_lbl, LV_ALIGN_CENTER, 0, 0);

	/* 5. Player Character: PIC8 Microchip Sprite */
	ball_obj = lv_image_create(platform_obj);
	lv_image_set_src(ball_obj, &img_player);
	lv_image_set_antialias(ball_obj, false);
	lv_obj_set_scrollbar_mode(ball_obj, LV_SCROLLBAR_MODE_OFF);

	/* 6. Victory/Defeat banner (drawn over the maze field) */
	status_img = lv_image_create(scr);
	lv_image_set_antialias(status_img, false);
	lv_obj_add_flag(status_img, LV_OBJ_FLAG_HIDDEN);
	lv_obj_set_scrollbar_mode(status_img, LV_SCROLLBAR_MODE_OFF);

	/* 7. Status Card Box (Quake iron plate for start screen and victory/defeat bottom card) */
	status_panel = lv_obj_create(scr);
	lv_obj_set_size(status_panel, UI_FIELD_W, UI_FIELD_H);
	lv_obj_set_pos(status_panel, UI_FIELD_X, UI_FIELD_Y);
	lv_obj_set_style_bg_color(status_panel, lv_color_hex(C_PANEL_BG), 0);
	lv_obj_set_style_bg_opa(status_panel, LV_OPA_90, 0);
	lv_obj_set_style_border_color(status_panel, lv_color_hex(C_PANEL_BORDER), 0);
	lv_obj_set_style_border_width(status_panel, 3, 0);
	lv_obj_set_style_radius(status_panel, 8, 0);
	lv_obj_set_style_pad_all(status_panel, 0, 0);
	lv_obj_set_scrollbar_mode(status_panel, LV_SCROLLBAR_MODE_OFF);

	/* Layered title logotypes for start screen */
	title_top_img = lv_image_create(status_panel);
	lv_image_set_src(title_top_img, &img_title_top);
	lv_image_set_antialias(title_top_img, false);
	lv_obj_set_scrollbar_mode(title_top_img, LV_SCROLLBAR_MODE_OFF);

	title_bot_img = lv_image_create(status_panel);
	lv_image_set_src(title_bot_img, &img_title_bot);
	lv_image_set_antialias(title_bot_img, false);
	lv_obj_set_scrollbar_mode(title_bot_img, LV_SCROLLBAR_MODE_OFF);

	status_lbl = lv_label_create(status_panel);
	lv_label_set_text(status_lbl, "");
	lv_obj_set_style_text_font(status_lbl, &lv_font_montserrat_32, 0);
	lv_obj_set_style_text_color(status_lbl, lv_color_hex(C_TEXT_TITLE), 0);
	lv_obj_add_flag(status_lbl, LV_OBJ_FLAG_HIDDEN);

	sub_lbl = lv_label_create(status_panel);
	lv_label_set_text(sub_lbl, "");
	lv_obj_set_style_text_font(sub_lbl, &lv_font_montserrat_20, 0);
	lv_obj_set_style_text_color(sub_lbl, lv_color_hex(C_TEXT_SUB), 0);
	lv_obj_align(sub_lbl, LV_ALIGN_CENTER, 0, 6);

	prompt_btn = lv_obj_create(status_panel);
	lv_obj_set_size(prompt_btn, 480, 48);
	lv_obj_align(prompt_btn, LV_ALIGN_CENTER, 0, 72);
	lv_obj_set_style_bg_color(prompt_btn, lv_color_hex(C_BTN_RED_BG), 0);
	lv_obj_set_style_bg_opa(prompt_btn, LV_OPA_COVER, 0);
	lv_obj_set_style_border_color(prompt_btn, lv_color_hex(C_BTN_RED_RIM), 0);
	lv_obj_set_style_border_width(prompt_btn, 2, 0);
	lv_obj_set_style_radius(prompt_btn, 6, 0);
	lv_obj_set_scrollbar_mode(prompt_btn, LV_SCROLLBAR_MODE_OFF);

	prompt_lbl = lv_label_create(prompt_btn);
	lv_label_set_text(prompt_lbl, "");
	lv_obj_set_style_text_font(prompt_lbl, &lv_font_montserrat_20, 0);
	lv_obj_set_style_text_color(prompt_lbl, lv_color_hex(C_BTN_RED_TXT), 0);
	lv_obj_align(prompt_lbl, LV_ALIGN_CENTER, 0, 0);

	/* 8. Logos, side by side and centred along the bottom edge */
	microchip_logo = lv_image_create(scr);
	lv_image_set_src(microchip_logo, &img_logo_microchip);
	lv_obj_align(microchip_logo, LV_ALIGN_BOTTOM_MID,
		     -(int32_t)(img_logo_microchip.header.w + UI_LOGO_GAP) / 2, -UI_LOGO_BOTTOM);

	zephyr_logo = lv_image_create(scr);
	lv_image_set_src(zephyr_logo, &img_logo_zephyr);
	lv_obj_align(zephyr_logo, LV_ALIGN_BOTTOM_MID,
		     (int32_t)(img_logo_zephyr.header.w + UI_LOGO_GAP) / 2, -UI_LOGO_BOTTOM);

	/* 9. Leaderboard column: rank, name and best time per row */
	leaderboard_panel = lv_obj_create(scr);
	lv_obj_set_size(leaderboard_panel, UI_BOARD_W, UI_BOARD_H);
	lv_obj_align(leaderboard_panel, LV_ALIGN_TOP_RIGHT, -UI_BOARD_MARGIN, UI_BOARD_Y);
	lv_obj_remove_flag(leaderboard_panel, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_set_style_bg_color(leaderboard_panel, lv_color_hex(C_PANEL_BG), 0);
	lv_obj_set_style_bg_opa(leaderboard_panel, LV_OPA_90, 0);
	lv_obj_set_style_border_color(leaderboard_panel, lv_color_hex(C_PANEL_BORDER), 0);
	lv_obj_set_style_border_width(leaderboard_panel, 2, 0);
	lv_obj_set_style_radius(leaderboard_panel, 8, 0);
	lv_obj_set_style_pad_all(leaderboard_panel, 10, 0);
	lv_obj_set_scrollbar_mode(leaderboard_panel, LV_SCROLLBAR_MODE_OFF);

	lv_obj_t *title = board_label("LEADERBOARD", &lv_font_montserrat_20, C_TEXT_TITLE);
	lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 0);

	lv_obj_t *head = board_label("#", &lv_font_montserrat_14, C_TEXT_MUTED);
	lv_obj_set_pos(head, 0, 32);
	head = board_label("NAME", &lv_font_montserrat_14, C_TEXT_MUTED);
	lv_obj_set_pos(head, UI_BOARD_RANK_W, 32);
	head = board_label("BEST", &lv_font_montserrat_14, C_TEXT_MUTED);
	lv_obj_align(head, LV_ALIGN_TOP_RIGHT, 0, 32);

	for (size_t i = 0; i < MAZE_LEADERBOARD_MAX; i++) {
		int32_t y = UI_BOARD_ROW_Y0 + (int32_t)i * UI_BOARD_ROW_DY;
		char rank[8];

		snprintf(rank, sizeof(rank), "%u.", (unsigned)(i + 1));
		lv_obj_t *rank_lbl = board_label(rank, &lv_font_montserrat_14, C_TEXT_MUTED);
		lv_obj_set_pos(rank_lbl, 0, y);

		leaderboard_name_lbl[i] = board_label("---", &lv_font_montserrat_14, C_TEXT_SUB);
		lv_obj_set_width(leaderboard_name_lbl[i], UI_BOARD_NAME_W);
		lv_label_set_long_mode(leaderboard_name_lbl[i], LV_LABEL_LONG_MODE_DOTS);
		lv_obj_set_pos(leaderboard_name_lbl[i], UI_BOARD_RANK_W, y);

		leaderboard_time_lbl[i] = board_label("--:--.-", &lv_font_montserrat_14, C_TEXT_SUB);
		lv_obj_align(leaderboard_time_lbl[i], LV_ALIGN_TOP_RIGHT, 0, y);
	}
	update_leaderboard_panel();

	/* 10. Timer HUD above the right edge of the field, visible only while playing */
	hud_panel = lv_obj_create(scr);
	lv_obj_set_size(hud_panel, UI_HUD_W, UI_HUD_H);
	lv_obj_set_pos(hud_panel, UI_HUD_X, UI_HUD_Y);
	lv_obj_set_style_bg_color(hud_panel, lv_color_hex(C_HUD_BG), 0);
	lv_obj_set_style_bg_opa(hud_panel, LV_OPA_90, 0);
	lv_obj_set_style_border_color(hud_panel, lv_color_hex(C_HUD_RIM), 0);
	lv_obj_set_style_border_width(hud_panel, 2, 0);
	lv_obj_set_style_radius(hud_panel, 6, 0);
	lv_obj_set_style_pad_hor(hud_panel, 14, 0);
	lv_obj_set_style_pad_ver(hud_panel, 6, 0);
	lv_obj_set_scrollbar_mode(hud_panel, LV_SCROLLBAR_MODE_OFF);

	hud_time_lbl = lv_label_create(hud_panel);
	lv_label_set_text(hud_time_lbl, "TIME: 00:00.0");
	lv_obj_set_style_text_font(hud_time_lbl, &lv_font_montserrat_20, 0);
	lv_obj_set_style_text_color(hud_time_lbl, lv_color_hex(C_HUD_TIME), 0);
	lv_obj_align(hud_time_lbl, LV_ALIGN_TOP_LEFT, 0, 0);

	hud_best_lbl = lv_label_create(hud_panel);
	lv_label_set_text(hud_best_lbl, "BEST: --:--.-");
	lv_obj_set_style_text_font(hud_best_lbl, &lv_font_montserrat_14, 0);
	lv_obj_set_style_text_color(hud_best_lbl, lv_color_hex(C_HUD_BEST), 0);
	lv_obj_align(hud_best_lbl, LV_ALIGN_BOTTOM_LEFT, 0, 0);
	lv_obj_add_flag(hud_panel, LV_OBJ_FLAG_HIDDEN);
}

static void format_time(char *buf, size_t sz, uint32_t ms)
{
	if (ms == 0) {
		snprintf(buf, sz, "--:--.-");
		return;
	}
	uint32_t mins = ms / 60000;
	uint32_t secs = (ms % 60000) / 1000;
	uint32_t tenths = (ms % 1000) / 100;
	snprintf(buf, sz, "%02u:%02u.%u", mins, secs, tenths);
}

static void maze_ui_set_ball_pos(float x, float y)
{
	if (ball_obj) {
		lv_obj_set_pos(ball_obj,
			       (int32_t)(x - (img_player.header.w / 2.0f) - MAZE_PLATFORM_X),
			       (int32_t)(y - (img_player.header.h / 2.0f) - MAZE_PLATFORM_Y));
	}
}

static void style_prompt_button(int32_t w, int32_t h, int32_t y)
{
	lv_obj_set_size(prompt_btn, w, h);
	lv_obj_align(prompt_btn, LV_ALIGN_TOP_MID, 0, y);
	lv_obj_set_style_bg_color(prompt_btn, lv_color_hex(C_BTN_RED_BG), 0);
	lv_obj_set_style_bg_opa(prompt_btn, LV_OPA_COVER, 0);
	lv_obj_set_style_border_color(prompt_btn, lv_color_hex(C_BTN_RED_RIM), 0);
	lv_obj_set_style_border_width(prompt_btn, 2, 0);
	lv_obj_set_style_radius(prompt_btn, 6, 0);
	lv_obj_set_style_text_color(prompt_lbl, lv_color_hex(C_BTN_RED_TXT), 0);
	lv_obj_align(prompt_lbl, LV_ALIGN_CENTER, 0, 0);
}

static void style_status_panel(int32_t x, int32_t y, int32_t w, int32_t h)
{
	lv_obj_set_size(status_panel, w, h);
	lv_obj_set_pos(status_panel, x, y);
	lv_obj_set_style_bg_color(status_panel, lv_color_hex(C_PANEL_BG), 0);
	lv_obj_set_style_bg_opa(status_panel, LV_OPA_90, 0);
	lv_obj_set_style_border_color(status_panel, lv_color_hex(C_PANEL_BORDER), 0);
	lv_obj_set_style_border_width(status_panel, 3, 0);
	lv_obj_set_style_radius(status_panel, 8, 0);
}

/* Game over and victory share one layout: banner on top, result card at the bottom of the field. */
static void show_result(const lv_image_dsc_t *banner, const char *msg, uint32_t msg_color,
			const char *prompt)
{
	lv_obj_add_flag(title_top_img, LV_OBJ_FLAG_HIDDEN);
	lv_obj_add_flag(title_bot_img, LV_OBJ_FLAG_HIDDEN);
	lv_image_set_rotation(title_top_img, 0);
	lv_image_set_rotation(title_bot_img, 0);
	lv_obj_add_flag(status_lbl, LV_OBJ_FLAG_HIDDEN);
	lv_obj_add_flag(hud_panel, LV_OBJ_FLAG_HIDDEN);

	/* Scale the banner to UI_BANNER_W around its top centre, centred over the field. */
	lv_image_set_src(status_img, banner);
	lv_image_set_pivot(status_img, banner->header.w / 2, 0);
	lv_image_set_scale(status_img, (UI_BANNER_W * LV_SCALE_NONE) / banner->header.w);
	lv_obj_set_pos(status_img, UI_FIELD_X + (UI_FIELD_W - (int32_t)banner->header.w) / 2,
		       UI_BANNER_Y);
	lv_obj_clear_flag(status_img, LV_OBJ_FLAG_HIDDEN);

	style_status_panel(UI_CARD_X, UI_CARD_Y, UI_CARD_W, UI_CARD_H);

	lv_label_set_text(sub_lbl, msg);
	lv_obj_set_style_text_color(sub_lbl, lv_color_hex(msg_color), 0);
	lv_obj_align(sub_lbl, LV_ALIGN_TOP_MID, 0, 18);
	lv_obj_clear_flag(sub_lbl, LV_OBJ_FLAG_HIDDEN);

	style_prompt_button(480, 48, 70);
	lv_label_set_text(prompt_lbl, prompt);

	lv_obj_clear_flag(status_panel, LV_OBJ_FLAG_HIDDEN);
}

static void maze_ui_update_screen(maze_state_t state)
{
	char tstr[16], bstr[16], msg[96];

	switch (state) {
	case MAZE_STATE_START:
		/* The start screen covers exactly the maze field. */
		lv_obj_add_flag(status_img, LV_OBJ_FLAG_HIDDEN);
		lv_obj_add_flag(hud_panel, LV_OBJ_FLAG_HIDDEN);
		lv_obj_add_flag(status_lbl, LV_OBJ_FLAG_HIDDEN);
		style_status_panel(UI_FIELD_X, UI_FIELD_Y, UI_FIELD_W, UI_FIELD_H);

		lv_obj_clear_flag(title_top_img, LV_OBJ_FLAG_HIDDEN);
		lv_obj_clear_flag(title_bot_img, LV_OBJ_FLAG_HIDDEN);
		lv_image_set_scale(title_top_img, 512);
		lv_image_set_scale(title_bot_img, 512);
		lv_image_set_pivot(title_top_img, img_title_top.header.w / 2, img_title_top.header.h / 2);
		lv_image_set_pivot(title_bot_img, img_title_bot.header.w / 2, img_title_bot.header.h / 2);
		lv_image_set_rotation(title_top_img, 0);
		lv_image_set_rotation(title_bot_img, 0);
		lv_obj_align(title_top_img, LV_ALIGN_TOP_MID, 0, 50);
		lv_obj_align(title_bot_img, LV_ALIGN_TOP_MID, 0, 184);

		lv_label_set_text(sub_lbl, "TILT THE CONTROLLER TO ROLL");
		lv_obj_set_style_text_color(sub_lbl, lv_color_hex(C_TEXT_MUTED), 0);
		lv_obj_align(sub_lbl, LV_ALIGN_TOP_MID, 0, 390);
		lv_obj_clear_flag(sub_lbl, LV_OBJ_FLAG_HIDDEN);

		style_prompt_button(520, 50, 440);
		lv_label_set_text(prompt_lbl, "PRESS THE RED BUTTON TO START");

		lv_obj_clear_flag(status_panel, LV_OBJ_FLAG_HIDDEN);
		break;

	case MAZE_STATE_PLAYING:
		lv_obj_add_flag(status_panel, LV_OBJ_FLAG_HIDDEN);
		lv_obj_add_flag(status_img, LV_OBJ_FLAG_HIDDEN);
		lv_obj_clear_flag(hud_panel, LV_OBJ_FLAG_HIDDEN);
		lv_image_set_rotation(title_top_img, 0);
		lv_image_set_rotation(title_bot_img, 0);
		break;

	case MAZE_STATE_GAME_OVER:
		format_time(tstr, sizeof(tstr), maze_game_get_time_ms());
		snprintf(msg, sizeof(msg), "SURVIVED: %s", tstr);
		show_result(&img_gameover, msg, C_TEXT_TITLE, "PRESS BUTTON TO RETRY");
		break;

	case MAZE_STATE_VICTORY:
		format_time(tstr, sizeof(tstr), maze_game_get_time_ms());
		format_time(bstr, sizeof(bstr), maze_game_get_best_time_ms());
		if (maze_game_is_new_best()) {
			snprintf(msg, sizeof(msg), "NEW RECORD!  TIME: %s  |  BEST: %s", tstr, bstr);
			show_result(&img_victory, msg, C_GATE_TEXT, "PRESS BUTTON TO RETURN TO TITLE");
		} else {
			snprintf(msg, sizeof(msg), "ESCAPE TIME: %s  |  BEST: %s", tstr, bstr);
			show_result(&img_victory, msg, C_TEXT_TITLE, "PRESS BUTTON TO RETURN TO TITLE");
		}
		break;
	}
}

static void update_leaderboard_panel(void)
{
	maze_score_entry_t entries[MAZE_LEADERBOARD_MAX];
	size_t count = maze_game_get_leaderboard(entries, MAZE_LEADERBOARD_MAX);

	for (size_t i = 0; i < MAZE_LEADERBOARD_MAX; i++) {
		char timebuf[16];

		if (i < count) {
			format_time(timebuf, sizeof(timebuf), entries[i].time_ms);
			lv_label_set_text(leaderboard_name_lbl[i], entries[i].name);
			lv_label_set_text(leaderboard_time_lbl[i], timebuf);
		} else {
			lv_label_set_text(leaderboard_name_lbl[i], "---");
			lv_label_set_text(leaderboard_time_lbl[i], "--:--.-");
		}
	}
}

/* Pull the latest ball position, timer and game state from the physics/game threads. */
static void maze_ui_sync_cb(lv_timer_t *timer)
{
	static maze_state_t shown_state = (maze_state_t)-1;
	static uint32_t last_sync_tenths = (uint32_t)-1;
	static uint32_t shown_board_rev;

	ARG_UNUSED(timer);

	float x, y;

	maze_physics_get_ball_pos(&x, &y);
	maze_ui_set_ball_pos(x, y);

	maze_state_t wanted_state = maze_game_get_state();

	/* Rotational weave and bob animation for the layered title logotypes */
	static uint32_t title_anim_tick = 0;
	if (wanted_state == MAZE_STATE_START) {
		title_anim_tick++;
		float theta = title_anim_tick * 0.04f;
		/* LVGL rotation angles are in 0.1 degree units (10 = 1.0 deg).
		 * Counter-phase rotational oscillation: max 0.5 degree (+/-5 units). */
		int32_t rot_top = (int32_t)roundf(5.0f * sinf(theta));
		int32_t rot_bot = -(int32_t)roundf(5.0f * sinf(theta));

		lv_image_set_rotation(title_top_img, rot_top);
		lv_image_set_rotation(title_bot_img, rot_bot);
	}

	if (wanted_state != shown_state) {
		shown_state = wanted_state;
		maze_ui_update_screen(wanted_state);
	}

	/* Update the timer HUD */
	uint32_t cur_ms = maze_game_get_time_ms();
	uint32_t cur_tenths = cur_ms / 100;

	if (cur_tenths != last_sync_tenths || wanted_state != shown_state) {
		last_sync_tenths = cur_tenths;

		char tbuf[32], bbuf[32], bstr[16];
		uint32_t best_ms = maze_game_get_best_time_ms();

		if (wanted_state == MAZE_STATE_START && cur_ms == 0) {
			snprintf(tbuf, sizeof(tbuf), "TIME: 00:00.0");
		} else {
			uint32_t m = cur_ms / 60000;
			uint32_t s = (cur_ms % 60000) / 1000;
			uint32_t t = (cur_ms % 1000) / 100;
			snprintf(tbuf, sizeof(tbuf), "TIME: %02u:%02u.%u", m, s, t);
		}
		lv_label_set_text(hud_time_lbl, tbuf);

		format_time(bstr, sizeof(bstr), best_ms);
		snprintf(bbuf, sizeof(bbuf), "BEST: %s", bstr);
		lv_label_set_text(hud_best_lbl, bbuf);
	}

	/* Redraw the leaderboard only when the game thread added an entry. */
	uint32_t board_rev = maze_game_get_leaderboard_rev();

	if (board_rev != shown_board_rev) {
		shown_board_rev = board_rev;
		update_leaderboard_panel();
	}
}

/* The only thread that ever touches LVGL. */
static void ui_fn(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1); ARG_UNUSED(p2); ARG_UNUSED(p3);

	maze_ui_init();
	lv_timer_create(maze_ui_sync_cb, UI_PERIOD_MS, NULL);

	while (true) {
		uint32_t sleep_ms = lv_timer_handler();

		if (sleep_ms > UI_PERIOD_MS) {
			sleep_ms = UI_PERIOD_MS;
		} else if (sleep_ms == 0) {
			sleep_ms = 1;
		}
		k_msleep(sleep_ms);
	}
}

void maze_ui_start(void)
{
	maze_thread_spawn(&ui_thread, ui_stack, K_THREAD_STACK_SIZEOF(ui_stack),
			  ui_fn, UI_PRIO, MAZE_CORE_UI, "ui");
}
