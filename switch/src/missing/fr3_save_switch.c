/* Native Switch Dual-Save Manager for Ford Racing 3 (FR3-SWITCH).
 * Compiled in fr3_missing_objs with exact -fshort-wchar + LP64 flags matching fr3_game.
 *
 * Isolates Personal Save (sdmc:/switch/fr3/savedata/) from 100% Full Unlock Save
 * (sdmc:/switch/fr3/savedata_full/), enabling instant hot-switching from the L+R+Minus
 * submenu with zero risk of overwriting personal progress!
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <gd_funcs.h>
#include <save.h>
#include <ui_inter.h>
#include <unlock.h>
#include "fr3_switch_cfg.h"

extern int game_data_initialised;
extern int save_game_exists(int port, int file_type, int number);
extern int get_number_of_unlocked_rewards(int type);
extern int get_number_of_rewards(int type);
extern int get_driver_rating_percentage(void);
extern void func_527b90(void);
extern void restore_completed_goals(int driver_profile_index);
extern void play_application_2d_sound_effect(int sound);
extern int func_49c650(void);
extern int get_gameflow_current_ui_module_type(void);
extern int get_game_flow_ui_module_state(void);
extern void stop_ui_module(int ui_module_type);
extern void deinitialise_cheat_system(void *ev);
extern void fr3_switch_log(const char *fmt, ...);

static void unlock_everything_for_profile(int profile_index)
{
	int type;

	if (profile_index < 0 || profile_index >= NUM_DRIVER_PROFILES)
		profile_index = 0;

	set_current_driver_profile_index(profile_index);

	/* Unlock ALL 12 reward types:
	 * 1=CAR, 2=CHALLENGE, 3=COMPETITION, 4=CUP, 5=GAME_MODE, 6=LIVERY,
	 * 7=MOVIE, 8=PICTURE_PACK, 9=SHIELD, 10=TOKEN, 11=TRACK, 12=TROPHY.
	 */
	for (type = 1; type <= 12; type++)
		unlock_all_rewards(type, profile_index);

	/* Keep cheat_flag=0 so stats, records, and autosave remain fully enabled */
	set_driver_profile_cheat_flag(profile_index, 0);
	restore_completed_goals(profile_index);
}

static int is_reloadable_ui_module(int ui_mod)
{
	switch (ui_mod)
	{
		case UI_MODULE_CAR_SELECT:
		case UI_MODULE_CHALLENGE_SELECT:
		case UI_MODULE_COLLECTION_MODE:
		case UI_MODULE_COLLECTION_STATUS:
		case UI_MODULE_COMPETITION_CAR_SELECT:
		case UI_MODULE_COMPETITION_SELECT:
		case UI_MODULE_DRIVER_DETAILS:
		case UI_MODULE_DRIVER_RECORDS:
		case UI_MODULE_DRIVER_SELECT:
		case UI_MODULE_DRIVER_STATS:
		case UI_MODULE_GAME_FLOW:
		case UI_MODULE_SINGLEPLAYER_MODE:
		case UI_MODULE_TRACK_SELECT:
		case UI_MODULE_TROPHY_COLLECTION:
		case UI_MODULE_VIEW_CAR:
			return 1;
		default:
			return 0;
	}
}

static void log_save_summary(const char *tag)
{
	int p = get_current_driver_profile_index();
	if (p < 0 || p >= NUM_DRIVER_PROFILES)
	{
		fr3_switch_log("[SAVE-SW] %s mode=%s profile=%d",
			tag, g_fr3_cfg.save_slot_mode ? "FULL_100" : "PERSONAL", p);
		return;
	}
	fr3_switch_log(
		"[SAVE-SW] %s mode=%s profile=%d rating=%d%% cars=%d/%d tracks=%d/%d chal=%d/%d comp=%d/%d cups=%d/%d trophies=%d/%d",
		tag,
		g_fr3_cfg.save_slot_mode ? "FULL_100" : "PERSONAL",
		p,
		get_driver_rating_percentage(),
		get_number_of_unlocked_rewards(1), get_number_of_rewards(1),
		get_number_of_unlocked_rewards(11), get_number_of_rewards(11),
		get_number_of_unlocked_rewards(2), get_number_of_rewards(2),
		get_number_of_unlocked_rewards(3), get_number_of_rewards(3),
		get_number_of_unlocked_rewards(4), get_number_of_rewards(4),
		get_number_of_unlocked_rewards(12), get_number_of_rewards(12));
}

/* Called at bootup from ui_file.c if booting in Full Save mode and savedata_full/ does not exist yet */
int fr3_ensure_full_save_boot(void)
{
	if (!game_data_initialised)
		return 0;

	set_game_data_to_default_values();
	set_driver_profile_name(0, L"FR3 100%");
	unlock_everything_for_profile(0);
	func_527b90();
	save_game_data(1, 1, 0, 0);
	log_save_summary("boot_init_full");
	return 1;
}

/* Called safely on the game thread at frame end (func_412890) when user toggles Save Mode in L+R+Minus submenu */
void fr3_apply_save_switch_live(int target_mode)
{
	int old_mode = g_fr3_cfg.save_slot_mode ? 1 : 0;
	int new_mode = target_mode ? 1 : 0;
	int cur_stage;
	int cur_ui_mod;
	int past_driver_select;
	int loaded = 0;
	int p;

	if (!game_data_initialised)
	{
		g_fr3_cfg.save_slot_mode = new_mode;
		fr3_cfg_save();
		return;
	}

	if (old_mode == new_mode)
		return;

	cur_stage = func_49c650();
	cur_ui_mod = get_gameflow_current_ui_module_type();
	past_driver_select = (cur_ui_mod != 0 && cur_ui_mod != 62 && cur_ui_mod != 17 && cur_ui_mod != 12);

	/* 1. Flush current active slot to its own isolated directory BEFORE flipping mode! */
	if (get_current_driver_profile_index() >= 0 || get_driver_profile_used_flag(0))
	{
		int save_rc = save_game_data(1, 1, 0, 0);
		fr3_switch_log("[SAVE-SW] Saved outgoing %s slot (rc=%d)",
			old_mode ? "FULL_100" : "PERSONAL", save_rc);
	}

	/* 2. Flip active save slot mode & persist cfg (ResolveVfsPath now targets the new directory) */
	g_fr3_cfg.save_slot_mode = new_mode;
	fr3_cfg_save();

	/* 3. Load target slot from its isolated directory, or initialize cleanly */
	if (save_game_exists(1, 1, 0) == 1)
	{
		if (load_game_data(1, 1, 0, 0) >= 1)
			loaded = 1;
	}

	if (new_mode == 1)
	{
		/* 100% Full Unlock Save */
		if (!loaded)
		{
			set_game_data_to_default_values();
			set_driver_profile_name(0, L"FR3 100%");
		}
		p = get_current_driver_profile_index();
		if (p < 0 || p >= NUM_DRIVER_PROFILES)
		{
			p = 0;
			set_current_driver_profile_index(0);
		}
		if (!get_driver_profile_used_flag(p))
			set_driver_profile_name(p, L"FR3 100%");

		unlock_everything_for_profile(p);
		func_527b90();
		save_game_data(1, 1, 0, 0);
	}
	else
	{
		/* Personal Save (My Save) */
		if (!loaded)
		{
			set_game_data_to_default_values();
			if (past_driver_select)
			{
				set_driver_profile_name(0, L"PLAYER 1");
				set_current_driver_profile_index(0);
			}
			else
			{
				set_current_driver_profile_index(-1);
			}
		}
		else
		{
			p = get_current_driver_profile_index();
			if ((p < 0 || p >= NUM_DRIVER_PROFILES) && past_driver_select)
			{
				int i;
				int found = -1;
				for (i = 0; i < NUM_DRIVER_PROFILES; i++)
				{
					if (get_driver_profile_used_flag(i))
					{
						found = i;
						break;
					}
				}
				if (found < 0)
				{
					set_driver_profile_name(0, L"PLAYER 1");
					found = 0;
				}
				set_current_driver_profile_index(found);
			}
		}
		func_527b90();
		p = get_current_driver_profile_index();
		if (p >= 0 && p < NUM_DRIVER_PROFILES)
			restore_completed_goals(p);
	}

	log_save_summary(loaded ? "live_switch_loaded" : "live_switch_created");
	play_application_2d_sound_effect(1);

	/* 4. Live-refresh the current UI menu screen so unlocked/locked states update immediately! */
	if (cur_stage == 24 && get_game_flow_ui_module_state() == UI_MODULE_STATE_RUNNING && is_reloadable_ui_module(cur_ui_mod))
	{
		if (cur_ui_mod == UI_MODULE_GAME_FLOW)
			deinitialise_cheat_system(NULL);
		stop_ui_module(cur_ui_mod);
		fr3_switch_log("[SAVE-SW] Live-refreshed UI module %d", cur_ui_mod);
	}
}
