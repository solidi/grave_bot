//
// HPB bot - botman's High Ping Bastard bot
//
// (http://planethalflife.com/botman/)
//
// bot.cpp
//

#ifndef __linux__
#include <io.h>
#endif

#ifndef __linux__
#include <direct.h>
#define GetCurrentDir _getcwd
#endif

#include <fcntl.h>

#ifndef __linux__
#include <sys\stat.h>
#else
#include <string.h>
#include <sys/stat.h>
#endif

#ifndef METAMOD_BUILD
   #include "extdll.h"
   #include "enginecallback.h"
   #include "util.h"
   #include "cbase.h"
   #include "entity_state.h"
#else
   #include <extdll.h>
   #include <dllapi.h>
   #include <h_export.h>
   #include <meta_api.h>
#endif

#include "bot.h"
#include "bot_func.h"
#include "waypoint.h"
#include "bot_weapons.h"

#include <cctype>
//#include <sys/stat.h>


extern int mod_id;
extern WAYPOINT waypoints[MAX_WAYPOINTS];
extern int num_waypoints;  // number of waypoints currently in use
extern int default_bot_skill;
extern edict_t *pent_info_ctfdetect;
extern bool checked_teamplay;
extern int max_team_players[4];
extern int team_class_limits[4];
extern int min_bots;
extern int max_bots;
extern int max_teams;
extern bot_research_t g_Researched[2][NUM_RESEARCH_OPTIONS];
extern float is_team_play;
extern int is_gameplay;
extern edict_t *clients[32];
static FILE *fp;

double pi = 3.1415926535897932384626433832795;

#define PLAYER_SEARCH_RADIUS     40.0


bot_t bots[32];   // max of 32 bots in a game
extern bool b_observer_mode;
extern bool b_chat_debug;
extern bool b_botdontshoot;
extern bool b_botpause;
extern bool b_random_color;
extern bool b_botfinditem;
extern float f_botmaxspeed;  // debug: clamp for bot forward/strafe run speed (0 = off)

// Debug clamp: if f_botmaxspeed > 0, limit the signed run/strafe speed
// passed to pfnRunPlayerMove to +/- f_botmaxspeed Half-Life units.
static inline float BotClampDebugSpeed(float speed)
{
	if (f_botmaxspeed <= 0.0f)
		return speed;
	if (speed >  f_botmaxspeed) return  f_botmaxspeed;
	if (speed < -f_botmaxspeed) return -f_botmaxspeed;
	return speed;
}
extern bot_weapon_t weapon_defs[MAX_WEAPONS];
extern bot_weapon_select_t valve_weapon_select[];
extern edict_t *listenserver_edict;
extern void RoleCount();
extern void RoleDetermine();
extern char *RoleToString(int role);
extern char *SubroleToString(int subrole);

static int number_names = 0;

#define MAX_BOT_NAMES 64

#define VALVE_MAX_SKINS    10
#define ICE_MAX_SKINS      28
#define GEARBOX_MAX_SKINS  20

// indicate which models are currently used for random model allocation
bool valve_skin_used[VALVE_MAX_SKINS] = {
	FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE};
bool ice_skin_used[ICE_MAX_SKINS];  // zero-initialised: all FALSE
		
// store the names of the models...
char *valve_bot_skins[VALVE_MAX_SKINS] = {
	"barney", "gina", "gman", "gordon", "helmet",
	"hgrunt", "recon", "robo", "scientist", "zombie"};

char *ice_bot_skins[ICE_MAX_SKINS] = {
   "army", "assassin", "alpina", "baer", "barney", "commando", "frost", "gman", "hgrunt", "hhev", "gina", "gordon", "helmet", "hotfire",
   "ivan", "iceman", "jesus", "navy", "recon", "robo", "santa", "scientist", "skeleton", "snowman", "stormtrooper", "swat", "tmcm", "zombie"};
				
// store the player names for each of the models...
char *valve_bot_names[VALVE_MAX_SKINS] = {
	"Barney", "Gina", "G-Man", "Gordon", "Helmet",
	"H-Grunt", "Recon", "Robo", "Scientist", "Zombie"};

char *ice_bot_names[ICE_MAX_SKINS] = {
   "Army", "Assassin", "Alpina", "Baer", "Barney", "Commando", "Frost", "Gman", "Hgrunt", "HHev", "Gina", "Gordon", "Helmet", "HotFire",
   "Ivan", "Iceman", "Jesus", "Navy", "Recon", "Robo", "Santa", "Scientist", "Skeleton", "Snowman", "Stormtrooper", "Swat", "CoffeeMan", "Zombie"};
						
static char bot_names[MAX_BOT_NAMES][BOT_NAME_LEN+1];
						
// how often (out of 1000 times) the bot will pause, based on bot skill
float pause_frequency[5] = {4, 7, 10, 15, 20};
						
float pause_time[5][2] = {
{0.2, 0.5}, {0.5, 1.0}, {0.7, 1.3}, {1.0, 1.7}, {1.2, 2.0}};

int yaw_speed[5] = {786,640,384,256,192};
int pitch_speed[5] = {832,786,640,384,256};
float speed_mod[5] = {1.0, 1.0, 1.0, 1.0, 1.0};

float sound_sense[5] = {768, 512, 384, 256, 128};

// percentage to defend { team1, team2 }
float g_flDefend[2] = { 0.5, 0.5 };
int g_iDefendGoal[2] = { 0, 0 };
// percentage to attack { team1, team2 }
float g_flAttack[2] = { 0.5, 0.5 };
int g_iAttackGoal[2] = { 0, 0 };
// actual defending amount
int g_iDefendCount[2] = { 0, 0 };
// actual attack amount
int g_iAttackCount[2] = { 0, 0 };
// Science and Industry, current team scores
long g_lTeamScore[2] = {0, 0};
// Science and Industry, current sci count
int g_iSciCount[2] = {0, 0};

/*							
// TheFatal's method for calculating the msecval
extern int msecnum;
extern float msecdel;
extern float msecval;
*/
#define CREATE_FAKE_CLIENT (*g_engfuncs.pfnCreateFakeClient)



#ifndef METAMOD_BUILD
   #ifndef __linux__
   extern HINSTANCE h_Library;
   #else
   extern void *h_Library;
   #endif

   // this is the LINK_ENTITY_TO_CLASS function that creates a player (bot)
   void player( entvars_t *pev )
   {
	   static LINK_ENTITY_FUNC otherClassName = NULL;
	   if (otherClassName == NULL)
		   otherClassName = (LINK_ENTITY_FUNC)GetProcAddress(h_Library, "player");
	   if (otherClassName != NULL)
	   {
		   (*otherClassName)(pev);
	   }
   }
#endif


void BotSpawnInit( bot_t *pBot )
{
	int i;
//	ALERT(at_console, "BotSpawnInit\n");
	pBot->f_max_speed = CVAR_GET_FLOAT("sv_maxspeed");/* * speed_mod[pBot->bot_skill];*/
	pBot->v_curr_direction = g_vecZero;
	pBot->v_prev_origin = Vector(9999.0, 9999.0, 9999.0);
	pBot->prev_time = gpGlobals->time;

	// Unstick move on every spawn, for map change
	pBot->msecdel = gpGlobals->time;
	// ---
	
	pBot->pBotPickupItem = NULL;

	strcpy(pBot->debugchat, "\0");

	pBot->waypoint_origin = Vector(0, 0, 0);
	pBot->f_ignore_wpt_time = 0.0;
	pBot->f_waypoint_time = 0.0;
	pBot->curr_waypoint_index = -1;
	pBot->item_waypoint = -1;
	for (i = 0; i < 5; i++)
		pBot->prev_waypoint_index[i] = -1;
	
	pBot->f_random_waypoint_time = gpGlobals->time;
	pBot->waypoint_goal = -1;
	pBot->old_waypoint_goal = -1;
	pBot->f_waypoint_goal_time = 0.0;
	pBot->waypoint_near_flag = FALSE;
	pBot->waypoint_flag_origin = Vector(0, 0, 0);
	pBot->prev_waypoint_distance = 0.0;
	pBot->v_goal = g_vecZero;
	pBot->f_goal_proximity = 0.0;
	// how often we randomly turn
	pBot->f_random_turn_time = 0.0;

	pBot->f_check_drop_time = 0.0;
	pBot->f_avoid_drop_time = 0.0;

	for (i = 0; i < 6; i++)
		pBot->exclude_points[i] = -1;

	pBot->wpt_goal_type = WPT_GOAL_NONE;
	pBot->f_evaluate_goal_time = 0.0;

	pBot->b_engaging_enemy = FALSE;
	pBot->f_engage_enemy_check = 0.0;

	pBot->blinded_time = 0.0;
	
	pBot->prev_speed = 0.0;  // fake "paused" since bot is NOT stuck
	
	pBot->f_find_item = 0.0;
	
	pBot->ladder_dir = LADDER_UNKNOWN;
	pBot->f_start_use_ladder_time = 0.0;
	pBot->f_end_use_ladder_time = 0.0;
	
	pBot->f_wall_check_time = 0.0;
	pBot->f_wall_on_right = 0.0;
	pBot->f_wall_on_left = 0.0;
	pBot->f_dont_avoid_wall_time = 0.0;
	pBot->f_look_for_waypoint_time = 0.0;
	pBot->f_jump_time = 0.0;
	pBot->f_delay_duck_time = 0.0;
	pBot->f_do_duck_time = 0.0;
	pBot->f_delay_doublejump_time = 0.0;
	pBot->f_do_doublejump_time = 0.0;
	pBot->f_dont_check_stuck = 0.0;
	
	pBot->f_sound_sensitivity = sound_sense[pBot->bot_skill];

	// pick a wander direction (50% of the time to the left, 50% to the right)
	if (RANDOM_LONG(1, 100) <= 50)
		pBot->wander_dir = WANDER_LEFT;
	else
		pBot->wander_dir = WANDER_RIGHT;
	
	pBot->f_exit_water_time = 0.0;
	
	pBot->dmg_origin = g_vecZero;
	pBot->f_dmg_time = 0.0;

	pBot->pAvoid = NULL;
	pBot->f_avoid_time = 0.0;
	pBot->f_do_avoid_time = 0.0;
	pBot->avoid_dir = g_vecZero;

	pBot->b_last_engage = FALSE;
	pBot->pBotEnemy = NULL;
	pBot->f_bot_see_enemy_time = gpGlobals->time;
	pBot->f_bot_find_enemy_time = gpGlobals->time;
	pBot->f_aim_tracking_time = 0.0;
	pBot->f_aim_x_angle_delta = 0.0;
	pBot->f_aim_y_angle_delta = 0.0;
	pBot->f_aim_jitter_refresh_time = 0.0;
	pBot->f_aim_jitter_x = 0.0;
	pBot->f_aim_jitter_y = 0.0;
	pBot->f_combat_switch_cooldown = 0.0;
	pBot->f_next_melee_time = 0.0;
	pBot->f_last_enemy_los_time = 0.0;
	pBot->i_burst_count = 0;
	pBot->f_burst_pause_until = 0.0;
	pBot->i_burst_last_weapon = 0;
	pBot->f_assess_grenade_time = 0.0;
	pBot->f_reload_time = 0.0;
	pBot->f_combat_longjump = 0.0;
	pBot->f_longjump_time = 0.0;
	pBot->b_combat_longjump = FALSE;
	pBot->b_strafe_direction = RANDOM_LONG(0,1) ? true : false;
	pBot->f_strafe_chng_dir = 0.0;

	pBot->f_mindray_regen_time = 0.0;

	pBot->pBotUser = NULL;
	pBot->f_bot_use_time = 0.0;
	pBot->f_sniper_aim_time = 0.0;
	
	pBot->f_switch_weapon_time = gpGlobals->time;
	pBot->f_shoot_time = gpGlobals->time;
	pBot->f_primary_charging = -1.0;
	pBot->f_secondary_charging = -1.0;
	pBot->charging_weapon_id = 0;
	
	pBot->f_pause_time = 0.0;
	pBot->f_sound_update_time = 0.0;
	pBot->bot_has_flag = FALSE;
	
//	pBot->b_see_tripmine = FALSE;
//	pBot->b_shoot_tripmine = FALSE;
//	pBot->v_tripmine = Vector(0,0,0);
	
	pBot->b_use_health_station = FALSE;
	pBot->f_use_health_time = 0.0;
	pBot->b_use_HEV_station = FALSE;
	pBot->f_use_HEV_time = 0.0;
	
	pBot->b_use_button = FALSE;
	pBot->f_use_button_time = 0;
	pBot->b_lift_moving = FALSE;
	
	pBot->f_reaction_target_time = 0.0;

	pBot->b_longjump = FALSE;
	pBot->b_rune = FALSE;
	pBot->i_rune_type = 0;
	pBot->f_rune_drop_cooldown = 0.0f;
	// Clear per-life grappling-hook state.
	pBot->f_hook_cooldown_until       = 0.0f;
	pBot->f_hook_release_at           = 0.0f;
	pBot->f_hook_release_retry_until  = 0.0f;
	pBot->b_hook_active               = false;
	pBot->i_hook_intent               = HOOK_INTENT_NONE;
	pBot->pHookItem                   = NULL;
	pBot->v_hook_target_point         = g_vecZero;
	pBot->f_hook_velocity_check_time  = 0.0f;
	pBot->i_hook_low_velocity_samples = 0;
	// Clear per-life KTS possession state before recomputing it so stale
	// values cannot leak across spawn/life boundaries into this think step.
	pBot->b_kts_has_ball = false;
	pBot->f_kts_jump_time    = 0.0f;
	pBot->i_kts_jump_count   = 0;
	pBot->f_kts_kick_time    = 0.0f;
	pBot->b_kts_kick_pending = false;
	pBot->f_kts_stall_time   = 0.0f;
	pBot->f_kts_tackle_attempt_time = 0.0f;
	// Clear per-life CtC possession state.
	pBot->b_ctc_has_chumtoad     = false;
	pBot->f_ctc_escape_time      = 0.0f;
	pBot->f_ctc_drop_consider_time = 0.0f;
	pBot->f_ctc_next_juke_time   = 0.0f;
	pBot->f_ctc_next_move_time   = 0.0f;
	pBot->i_ctc_pending_jumps    = 0;
	pBot->f_ctc_next_jump_press  = 0.0f;
	pBot->f_ctc_jump_seq_until   = 0.0f;
	pBot->f_ctc_direct_chase_until = 0.0f;

	// Clear per-life CTF state.
	pBot->b_ctf_has_flag       = false;
	pBot->i_ctf_role           = CTF_ROLE_NONE;
	pBot->f_ctf_role_eval_time = 0.0f;

	// Clear per-life Loot state.
	pBot->b_loot_has_loot           = false;
	pBot->i_loot_role               = LOOT_ROLE_NONE;
	pBot->f_loot_role_eval_time     = 0.0f;
	pBot->f_loot_crate_target_time  = 0.0f;
	pBot->i_loot_crate_target_index = -1;
	pBot->f_loot_ontop_until        = 0.0f;
	pBot->i_loot_crate_ignore_index = -1;
	pBot->f_loot_crate_ignore_until = 0.0f;
	pBot->f_loot_carrier_stuck_since = 0.0f;
	pBot->f_loot_carrier_check_time  = 0.0f;
	pBot->f_loot_carrier_last_dist   = 0.0f;
	pBot->i_loot_weapon_target_index = 0;
	pBot->f_loot_weapon_eval_time    = 0.0f;
	pBot->f_loot_weapon_drop_cooldown = 0.0f;

	// Clear per-life Arena (1v1) state.
	pBot->i_arena_opponent             = 0;
	pBot->f_arena_vary_time            = 0.0f;
	pBot->f_arena_speed_factor         = 1.0f;

	// Clear multi-jump state.
	pBot->i_goal_jump_phase     = 0;
	pBot->f_goal_jump_time      = 0.0f;
	pBot->f_goal_jump_stall_time = 0.0f;

	// Clear per-life Cold Spot state.
	pBot->i_coldspot_role           = CSPOT_ROLE_NONE;
	pBot->f_coldspot_role_eval_time = 0.0f;
	pBot->f_coldspot_last_in_zone   = 0.0f;
	pBot->v_coldspot_last_origin    = g_vecZero;

	// Clear per-life LMS / Battle Royale state.
	pBot->i_lms_role             = LMS_ROLE_NONE;
	pBot->f_lms_role_eval_time   = 0.0f;
	pBot->f_lms_last_in_zone     = 0.0f;
	pBot->v_lms_last_origin      = g_vecZero;
	pBot->i_lms_last_body        = 0;
	pBot->f_lms_last_health      = 0.0f;

	// Clear per-life Horde state.
	pBot->i_horde_role            = HORDE_ROLE_NONE;
	pBot->f_horde_role_eval_time  = 0.0f;
	pBot->p_horde_target          = NULL;
	pBot->f_horde_target_time     = 0.0f;
	pBot->v_horde_last_target_org = g_vecZero;

	// Clear per-life Busters state.
	pBot->i_busters_role           = BUSTERS_ROLE_NONE;
	pBot->f_busters_role_eval_time = 0.0f;
	pBot->v_busters_last_seen      = g_vecZero;
	pBot->f_busters_last_seen_time = 0.0f;
	pBot->f_busters_juke_time      = 0.0f;
	pBot->f_busters_pace_time      = 0.0f;
	pBot->f_busters_pace_scale     = 1.0f;
	pBot->f_busters_stuck_check_time = 0.0f;
	pBot->f_busters_stuck_last_dist  = 0.0f;
	pBot->f_busters_stuck_since      = 0.0f;
	pBot->f_combat_stuck_check_time  = 0.0f;
	pBot->f_combat_stuck_last_dist   = 0.0f;
	pBot->f_combat_stuck_since       = 0.0f;

	// Clear per-life Shidden state.
	pBot->i_shidden_role           = SHIDDEN_ROLE_NONE;
	pBot->f_shidden_role_eval_time = 0.0f;
	pBot->p_shidden_target         = NULL;
	pBot->f_shidden_target_time    = 0.0f;
	pBot->f_shidden_fart_cooldown  = 0.0f;
	pBot->f_shidden_unseen_until   = 0.0f;

	pBot->respawn_time = 0;
	pBot->respawn_set = FALSE;
	pBot->b_hasgrenade = FALSE;
	pBot->f_lightsout_check = 0;
	pBot->f_flashlight = FALSE;

	if (mod_id == SI_DLL)
	{	// get longjump
		if (g_Researched[UTIL_GetTeam(pBot->pEdict)][RESEARCH_LEGS_2].researched ||
		g_Researched[UTIL_GetTeam(pBot->pEdict)][RESEARCH_LEGS_2].stolen)
			pBot->b_longjump = TRUE;

		// get our max armor
		if ((g_Researched[pBot->bot_team][RESEARCH_ARMOR_100].researched ||
			g_Researched[pBot->bot_team][RESEARCH_ARMOR_100].stolen) &&
			!g_Researched[pBot->bot_team][RESEARCH_ARMOR_100].disabled &&
			pBot->max_armor < 100)
			pBot->max_armor = 100;
		else if ((g_Researched[pBot->bot_team][RESEARCH_ARMOR_75].researched ||
			g_Researched[pBot->bot_team][RESEARCH_ARMOR_75].stolen) &&
			!g_Researched[pBot->bot_team][RESEARCH_ARMOR_75].disabled &&
			pBot->max_armor < 75)
			pBot->max_armor = 75;
		else if ((g_Researched[pBot->bot_team][RESEARCH_ARMOR_50].researched ||
			g_Researched[pBot->bot_team][RESEARCH_ARMOR_50].stolen) &&
			!g_Researched[pBot->bot_team][RESEARCH_ARMOR_50].disabled &&
			pBot->max_armor < 50)
			pBot->max_armor = 50;
		else if ((g_Researched[pBot->bot_team][RESEARCH_ARMOR_25].researched ||
			g_Researched[pBot->bot_team][RESEARCH_ARMOR_25].stolen) &&
			!g_Researched[pBot->bot_team][RESEARCH_ARMOR_25].disabled &&
			pBot->max_armor < 25)
			pBot->max_armor = 25;

		// get our max health
		if ((g_Researched[pBot->bot_team][RESEARCH_STRENGTH2].researched ||
			g_Researched[pBot->bot_team][RESEARCH_STRENGTH2].stolen) &&
			!g_Researched[pBot->bot_team][RESEARCH_STRENGTH2].disabled &&
			pBot->max_health < 150)
			pBot->max_health = 150;
		else if ((g_Researched[pBot->bot_team][RESEARCH_STRENGTH].researched ||
			g_Researched[pBot->bot_team][RESEARCH_STRENGTH].stolen) &&
			!g_Researched[pBot->bot_team][RESEARCH_STRENGTH].disabled &&
			pBot->max_health < 125)
			pBot->max_health = 125;
	}

	memset(&(pBot->current_weapon), 0, sizeof(pBot->current_weapon));
	memset(&(pBot->m_rgAmmo), 0, sizeof(pBot->m_rgAmmo));

	pBot->pGoalEnt = NULL;
	pBot->v_defend = g_vecZero;
	pBot->b_defend_patrol = false;
	pBot->defend_wpt = -1;

	// haven't gathered our equipment
	pBot->f_equip_time = gpGlobals->time;
	pBot->b_equipped = false;

	// Science and Industry specific
	pBot->i_carry_type = CARRY_NONE;
	strcpy(pBot->c_carry_name, "");

	pBot->f_role_check = 0.0;

	/*
	if (!pBot->b_role_locked)
	{
		pBot->role = ROLE_NONE;
		pBot->subrole = ROLE_SUB_NONE;
	}
	*/

	if (!pBot->not_started)
		BotCheckRole(pBot);
}


void BotNameInit()
{
//	ALERT(at_console, "BotNameInit\n");
	FILE *bot_name_fp;
	char bot_name_filename[256];
	int str_index;
	char name_buffer[80];
	int length, index;
	
	UTIL_BuildFileName(bot_name_filename, "grave_bot_names.txt", NULL);
	
	bot_name_fp = fopen(bot_name_filename, "r");
	
	if (bot_name_fp != NULL)
	{
		while ((number_names < MAX_BOT_NAMES) &&
			(fgets(name_buffer, 80, bot_name_fp) != NULL))
		{
			length = strlen(name_buffer);
			
			if (name_buffer[length-1] == '\n')
			{
				name_buffer[length-1] = 0;  // remove '\n'
				length--;
			}
			
			str_index = 0;
			while (str_index < length)
			{
				if ((name_buffer[str_index] < ' ') || (name_buffer[str_index] > '~') ||
					(name_buffer[str_index] == '"'))
					for (index=str_index; index < length; index++)
						name_buffer[index] = name_buffer[index+1];
					
					str_index++;
			}
			
			if (name_buffer[0] != 0)
			{
				strncpy(bot_names[number_names], name_buffer, BOT_NAME_LEN);
				bot_names[number_names][BOT_NAME_LEN] = 0;
				
				number_names++;
			}
		}
		
		fclose(bot_name_fp);
	}
	else
	{
		#ifndef __linux__
		char buff[FILENAME_MAX]; //create string buffer to hold path
		GetCurrentDir( buff, FILENAME_MAX );
		char err_msg[80];

		sprintf( err_msg, "directory?: %s", buff);
		SERVER_PRINT(err_msg);
		#endif
		SERVER_PRINT( "Grave Bot - Couldn't find grave_bot_names.txt!\n");
	}
}


void BotPickName( char *name_buffer )
{
//	ALERT(at_console, "BotPickName\n");
	int name_index, index;
	bool used;
	edict_t *pPlayer;
	int attempts = 0;
	
	name_index = RANDOM_LONG(1, number_names) - 1;  // zero based
	
	// check make sure this name isn't used
	used = TRUE;
	
	while (used)
	{
		used = FALSE;
		
		for (index = 1; index <= gpGlobals->maxClients; index++)
		{
			pPlayer = INDEXENT(index);
			
			if (pPlayer && !pPlayer->free && pPlayer->v.flags & FL_CLIENT)
			{
				if (strcmp(bot_names[name_index], STRING(pPlayer->v.netname)) == 0)
				{
					used = TRUE;
					break;
				}
			}
		}
		
		if (used)
		{
			name_index++;
			
			if (name_index == number_names)
				name_index = 0;
			
			attempts++;
			
			if (attempts == number_names)
				used = FALSE;  // break out of loop even if already used
		}
	}
	
	strncpy(name_buffer, bot_names[name_index], BOT_NAME_LEN);
	name_buffer[BOT_NAME_LEN] = 0;
}


void BotCreate( edict_t *pPlayer, const char *arg1, const char *arg2,
	const char *arg3, const char *arg4, const char *arg5)
{
//	ALERT(at_console, "BotCreate\n");
	edict_t *BotEnt;
	bot_t *pBot;
	char c_skin[BOT_SKIN_LEN+1];
	char c_name[BOT_NAME_LEN+1];
	int top_color, bottom_color;
	char c_topcolor[4], c_bottomcolor[4];
	int skill = 0;
	int index;
	int i, j, length;
	bool found = FALSE;
	
	top_color = -1;
	bottom_color = -1;
   
	int  max_skin_index;
	
	max_skin_index = ICE_MAX_SKINS;
	
	strcpy(c_skin, "");
	strcpy(c_name, "");

	/*SERVER_PRINT( "Calling BotCreate: %s %s %s %s %s\n", arg1 ? arg1 : "NULL", arg2 ? arg2 : "NULL",
		arg3 ? arg3 : "NULL", arg4 ? arg4 : "NULL", arg5 ? arg5 : "NULL");*/

	if (mod_id == CRABBED_DLL || mod_id == VALVE_DLL)
	{	
		if ((arg1 == NULL) || (*arg1 == 0) || (strcmp(arg1, "NULL") == 0))
		{
			bool *pSkinUsed;
			
			// pick a random skin
			index = RANDOM_LONG(0, ICE_MAX_SKINS-1);
			pSkinUsed = &ice_skin_used[0];
			
			// check if this skin has already been used...
			while (pSkinUsed[index] == TRUE)
			{
				index++;
				
				if (index == max_skin_index)
					index = 0;
			}
			
			pSkinUsed[index] = TRUE;
			
			// check if all skins are now used...
			for (i = 0; i < max_skin_index; i++)
			{
				if (pSkinUsed[i] == FALSE)
					break;
			}
			
			// if all skins are used, reset used to FALSE for next selection
			if (i == max_skin_index)
			{
				for (i = 0; i < max_skin_index; i++)
					pSkinUsed[i] = FALSE;
			}
			strcpy( c_skin, ice_bot_skins[index] );
		}
		else
		{
			strncpy( c_skin, arg1, BOT_SKIN_LEN-1 );
			c_skin[BOT_SKIN_LEN] = 0;  // make sure c_skin is null terminated
		}
		
		for (i = 0; c_skin[i] != 0; i++)
			c_skin[i] = tolower( c_skin[i] );  // convert to all lowercase
		
		index = 0;
		
		while ((!found) && (index < max_skin_index))
		{
			if (strcmp(c_skin, ice_bot_skins[index]) == 0)
				found = TRUE;
			else
				index++;
		}
		
		if (found == TRUE)
		{
			if ((arg2 != NULL) && (*arg2 != 0) && (strcmp(arg2, "NULL") != 0))
			{
				strncpy( c_name, arg2, BOT_SKIN_LEN-1 );
				c_name[BOT_SKIN_LEN] = 0;  // make sure c_name is null terminated
			}
			else
			{
				if (number_names > 0)
					BotPickName( c_name );
				else
					strcpy( c_name, ice_bot_names[index] );
			}
		}
		else
		{
			char dir_name[32];
			char filename[128];
			
			struct stat stat_str;
			
			GET_GAME_DIR(dir_name);
			
			sprintf(filename, "%s/models/player/%s", dir_name, c_skin);
			
			if (stat(filename, &stat_str) != 0)
			{
				sprintf(filename, "valve/models/player/%s", c_skin);
				
				if (stat(filename, &stat_str) != 0)
				{
					char err_msg[80];
					
					sprintf( err_msg, "model \"%s\" is unknown.\n", c_skin );
					SERVER_PRINT( err_msg );
					
					SERVER_PRINT("use barney, gina, gman, gordon, helmet, hgrunt,\n");
					SERVER_PRINT("    recon, robo, scientist, or zombie\n");
					return;
				}
			}
			
			if ((arg2 != NULL) && (*arg2 != 0) && (strcmp(arg2, "NULL") != 0))
			{
				strncpy( c_name, arg2, BOT_NAME_LEN-1 );
				c_name[BOT_NAME_LEN] = 0;  // make sure c_name is null terminated
			}
			else
			{
				if (number_names > 0)
					BotPickName( c_name );
				else
				{
					// copy the name of the model to the bot's name...
					strncpy( c_name, arg1, BOT_NAME_LEN-1 );
					c_name[BOT_NAME_LEN] = 0;  // make sure c_name is null terminated
				}
			}
		}
			
		skill = 0;
		
		if ((arg3 != NULL) && (*arg3 != 0))
			skill = atoi(arg3);
			
		if ((skill < 1) || (skill > 5))
			skill = default_bot_skill;

		if ((arg4 != NULL) && (*arg4 != 0))
			top_color = atoi(arg4);
			
		if ((top_color < 0) || (top_color > 255))
			top_color = -1;
		else
			sprintf(c_topcolor, "%d", top_color);
			
		if ((arg5 != NULL) && (*arg5 != 0))
			bottom_color = atoi(arg5);
			
		if ((bottom_color < 0) || (bottom_color > 255))
			bottom_color = -1;
		else
			sprintf(c_bottomcolor, "%d", bottom_color);
			
		if ((top_color == -1) && (bottom_color == -1) && (b_random_color))
		{
			top_color = RANDOM_LONG(0, 255);
			sprintf(c_topcolor, "%d", top_color);
				
			bottom_color = RANDOM_LONG(0, 255);
			sprintf(c_bottomcolor, "%d", bottom_color);
		}
	}
	else if (mod_id == SI_DLL)
	{
		if ((arg1 != NULL) && (*arg1 != 0) && (strcmp(arg1, "NULL") != 0))
		{
			strncpy( c_name, arg1, BOT_NAME_LEN-1 );
			c_name[BOT_NAME_LEN] = 0;  // make sure c_name is null terminated
		}
		else
		{
			if (number_names > 0)
				BotPickName( c_name );
			else
				strcpy(c_name, "Grave-Bot");
		}
		
		skill = 0;
		
		if ((arg2 != NULL) && (*arg2 != 0))
			skill = atoi(arg2);
		
		if ((skill < 1) || (skill > 5))
			skill = default_bot_skill;
	}
	
	length = strlen(c_name);
	
	// remove any illegal characters from name...
	for (i = 0; i < length; i++)
	{
		if ((c_name[i] <= ' ') || (c_name[i] > '~') ||
			(c_name[i] == '"'))
		{
			for (j = i; j < length; j++)  // shuffle chars left (and null)
				c_name[j] = c_name[j+1];
			length--;
		}			   
	}

	BotEnt = CREATE_FAKE_CLIENT( c_name );

	if (FNullEnt( BotEnt ))
	{
#ifdef _DEBUG
		SERVER_PRINT( "Max. Players reached.  Can't create bot!\n");
#endif
	}
	else
	{
		char ptr[128];  // allocate space for message from ClientConnect
		char *infobuffer;
		int clientIndex;
		int index;
		
		index = 0;
		while ((bots[index].is_used) && (index < 32))
			index++;
		
		if (index == 32)
		{
			SERVER_PRINT( "Can't create bot!\n");
			return;
		}

		pBot = &bots[index];
		pBot->pEdict = BotEnt;
		pBot->weapons2 = 0;

		// create the player entity by calling MOD's player function
		// (from LINK_ENTITY_TO_CLASS for player object)
      #ifndef METAMOD_BUILD
		   player( VARS(BotEnt) );
      #else
         CALL_GAME_ENTITY (PLID, "player", VARS(BotEnt));
      #endif

		infobuffer = GET_INFOKEYBUFFER( BotEnt );
		clientIndex = ENTINDEX( BotEnt );
		
		if (mod_id == CRABBED_DLL || mod_id == VALVE_DLL)
		{
			SET_CLIENT_KEYVALUE( clientIndex, infobuffer, "model", c_skin );
		
			if (top_color != -1)
				SET_CLIENT_KEYVALUE( clientIndex, infobuffer, "topcolor", c_topcolor );
			
			if (bottom_color != -1)
				SET_CLIENT_KEYVALUE( clientIndex, infobuffer, "bottomcolor", c_bottomcolor );
		}

      #ifndef METAMOD_BUILD
		ClientConnect( BotEnt, c_name, "127.0.0.1", ptr );
      #else
		MDLL_ClientConnect( BotEnt, c_name, "127.0.0.1", ptr );
      #endif

		// Pieter van Dijk - use instead of DispatchSpawn() - Hip Hip Hurray!
      #ifndef METAMOD_BUILD
		ClientPutInServer( BotEnt );
      #else
		// HPB_bot metamod fix - START

		// we have to do the ClientPutInServer() hook's job ourselves since calling the MDLL_
		// function calls directly the gamedll one, and not ours. You are allowed to call this
		// an "awful hack".

		while ((i < 32) && (clients[i] != NULL))
			i++;

		if (i < 32)
			clients[i] = BotEnt;  // store this clients edict in the clients array

		// HPB_bot metamod fix - END

		MDLL_ClientPutInServer( BotEnt );
      #endif


		BotEnt->v.flags |= FL_FAKECLIENT;

		// initialize all the variables for this bot...
		pBot->index = index;
		pBot->is_used = TRUE;
		pBot->respawn_state = RESPAWN_IDLE;
		pBot->f_create_time = gpGlobals->time;
		pBot->name[0] = 0;  // name not set by server yet
			
		strcpy(pBot->skin, c_skin);
		
		pBot->top_color = top_color;
		pBot->bottom_color = bottom_color;

		if (!checked_teamplay)  // check for team play...
			BotCheckTeamplay();

		pBot->not_started = 1;  // hasn't joined game yet
		
		if (mod_id == SI_DLL)
			pBot->start_action = MSG_SI_IDLE;
		else
			pBot->start_action = 0;// not needed for non-team MODs
		
		pBot->need_to_initialize = FALSE;  // don't need to initialize yet
		
		BotEnt->v.idealpitch = BotEnt->v.v_angle.x;
		BotEnt->v.ideal_yaw = BotEnt->v.v_angle.y;
		BotEnt->v.pitch_speed = pitch_speed[skill - 1];  // depends on skill
		BotEnt->v.yaw_speed = yaw_speed[skill - 1]; // depend on skill

		pBot->idle_angle = 0.0;
		pBot->idle_angle_time = 0.0;
		pBot->round_end = 0;
		
		pBot->bot_skill = skill - 1;  // 0 based for array indexes
		
		pBot->bot_team = -1;
		pBot->bot_class = -1;

		// TODO: give more control over this!
		pBot->i_engage_aggressiveness = RANDOM_LONG(50,100);
		// HLDM has VALVE_MAX_NORMAL BATTERY as default, health is 100
		if (mod_id == CRABBED_DLL || mod_id == VALVE_DLL)
		{
			pBot->max_armor = VALVE_MAX_NORMAL_BATTERY;
			pBot->max_health = 100;
		}
		// S&I depends on research, but starts at 0, health is 100
		else if (mod_id == SI_DLL)
		{
			pBot->max_armor = 0;
			pBot->max_health = 100;
		}

		if (mod_id == SI_DLL)
		{	// let creator assign a team
			if ((arg3 != NULL) && (*arg3 != 0) && (strcmp(arg3, "NULL") != 0))
				pBot->bot_team = atoi(arg3);
			// let creator assign a class (model for S&I)
			if ((arg4 != NULL) && (*arg4 != 0) && (strcmp(arg4, "NULL") != 0))
				pBot->bot_class = atoi(arg4);
		}

		// initially we're not locked into our role
		// a client may command us to be though
		// only set this on bot create
		pBot->b_role_locked = false;

		char message[80];
		sprintf(message, "Creating Grave Bot \"%s\" [name=%s, skill=%d]...\n", c_name, c_skin, skill);
		SERVER_PRINT(message);

		BotSpawnInit(pBot);
	}
}


int BotInFieldOfView(bot_t *pBot, Vector dest)
{
	// find angles from source to destination...
	Vector entity_angles = UTIL_VecToAngles( dest );
	
	// make yaw angle 0 to 360 degrees if negative...
	if (entity_angles.y < 0)
		entity_angles.y += 360;
	
	// get bot's current view angle...
	float view_angle = pBot->pEdict->v.v_angle.y;
	
	// make view angle 0 to 360 degrees if negative...
	if (view_angle < 0)
		view_angle += 360;
	
	// return the absolute value of angle to destination entity
	// zero degrees means straight ahead,  45 degrees to the left or
	// 45 degrees to the right is the limit of the normal view angle
	
	// rsm - START angle bug fix
	int angle = std::fabs((int)view_angle - (int)entity_angles.y);
	
	if (angle > 180)
		angle = 360 - angle;
	
	return angle;
	// rsm - END
}


bool BotEntityIsVisible( bot_t *pBot, Vector dest )
{
	TraceResult tr;
	
	// trace a line from bot's eyes to destination...
	UTIL_TraceLine( pBot->pEdict->v.origin + pBot->pEdict->v.view_ofs,
		dest, ignore_monsters,
		pBot->pEdict->v.pContainingEntity, &tr );
	
	// check if line of sight to object is not blocked (i.e. visible)
	if (tr.flFraction >= 1.0)
		return TRUE;
	else
		return FALSE;
}

bool BotEntityIsVisible( bot_t *pBot, edict_t *pEntity )
{
	if (!pEntity)
		return FALSE;

	TraceResult tr;
	
	// trace a line from bot's eyes to destination...
	UTIL_TraceLine( pBot->pEdict->v.origin + pBot->pEdict->v.view_ofs,
		UTIL_GetOrigin(pEntity), ignore_monsters,
		pBot->pEdict->v.pContainingEntity, &tr );
	
	// check if line of sight to object is not blocked (i.e. visible)
	if (tr.flFraction >= 1.0 || tr.pHit == pEntity)
		return TRUE;
	else
		return FALSE;
}

// uses tracehull with head_hull to check for clip brushes and such
bool BotEntityIsNotBlocked( bot_t *pBot, Vector dest )
{
	TraceResult tr;
	
	// trace a line from bot's eyes to destination...
	UTIL_TraceHull( pBot->pEdict->v.origin + pBot->pEdict->v.view_ofs,
		dest, ignore_monsters, head_hull,
		pBot->pEdict->v.pContainingEntity, &tr );
	
	// check if line of sight to object is not blocked (i.e. visible)
	if (tr.flFraction >= 1.0)
		return TRUE;
	else
		return FALSE;
}

void BotFindItem( bot_t *pBot )
{
//	ALERT(at_console, "BotFindItem\n");
	edict_t *pent = NULL;
	edict_t *pPickupEntity = NULL;
	Vector pickup_origin;
	Vector entity_origin;
	float radius = 500;
	bool can_pickup;
	float min_distance;
	char item_name[40];
	int team = -1;
	int entteam = -1;
	TraceResult tr;
	Vector vecStart;
	Vector vecEnd;
	int angle_to_entity;
	edict_t *pEdict = pBot->pEdict;

	if (pBot == NULL || pEdict == NULL)
		return;

	// KTS: all navigation is handled by BotFindWaypointGoal and BotKtsThink.
	// BotFindItem's entity scanning interferes — it sets pBotPickupItem to
	// chargers/weapons which block BotKtsThink, and its LOS-based kts_snowball
	// pickup uses a 48u item_waypoint radius that is too small for a bouncing ball.
	if (is_gameplay == GAME_KTS)
	{
		pBot->pBotPickupItem = NULL;
		pBot->item_waypoint  = -1;
		return;
	}

	// Cold Skulls: navigation handled by BotColdskullThink + BotFindWaypointGoal.
	// BotFindItem's small search radius (256u) and low priority for skulls
	// makes it ineffective — skulls need global scanning and value weighting.
	if (is_gameplay == GAME_COLDSKULL)
	{
		pBot->pBotPickupItem = NULL;
		pBot->item_waypoint  = -1;
		return;
	}

	// CtC: navigation handled by BotCtcThink + BotFindWaypointGoal.
	// The chumtoad needs global scanning (holder or loose entity) and
	// objective-aware routing that BotFindItem cannot provide.
	if (is_gameplay == GAME_CTC)
	{
		pBot->pBotPickupItem = NULL;
		pBot->item_waypoint  = -1;
		return;
	}

	// Loot: navigation handled by BotLootThink + BotFindWaypointGoal.
	// The loot/crate/goal entities need global scanning (holder, loose
	// loot, crate list) and role-aware routing that BotFindItem cannot
	// provide.  Same pattern as CtC.
	if (is_gameplay == GAME_LOOT)
	{
		pBot->pBotPickupItem = NULL;
		pBot->item_waypoint  = -1;
		return;
	}

	// Arena: sole objective is the opponent — skip all item scanning.
	if (is_gameplay == GAME_ARENA)
	{
		pBot->pBotPickupItem = NULL;
		pBot->item_waypoint  = -1;
		return;
	}

	// Busters: the Buster (fuser4 > 0) cannot pick up anything other than
	// the egon (gamerules-enforced via CanHavePlayerItem).  Clearing the
	// pickup keeps BotBustersThink's hunt goal from being overridden.
	// Ghosts fall through to normal item scanning — they still need guns.
	if (is_gameplay == GAME_BUSTERS && pEdict->v.fuser4 > 0)
	{
		pBot->pBotPickupItem = NULL;
		pBot->item_waypoint  = -1;
		return;
	}

	// Shidden dealters spawn with fists + knife only and cannot use other
	// weapons (gamerules clears inventory each spawn).  Clearing pickup
	// keeps BotShiddenThink's hunt goal from being overridden by stray
	// world weapon scans.  Smelters fall through — they fight normally.
	if (is_gameplay == GAME_SHIDDEN && pEdict->v.fuser4 == 1)
	{
		pBot->pBotPickupItem = NULL;
		pBot->item_waypoint  = -1;
		return;
	}

	// forget about our item if it's been three seconds
	// forget about item if it we picked it up
	if (pBot->f_last_item_found > 0 && pBot->f_last_item_found < (gpGlobals->time - 5.0))
	{
		if (b_chat_debug && pBot && pBot->pBotPickupItem)
		{
			// ensure pickup ent still valid before deref
			if (!FNullEnt(pBot->pBotPickupItem) && !pBot->pBotPickupItem->free)
			{
				sprintf(pBot->debugchat, "I tried to get to %s for too long!\n",
					STRING(pBot->pBotPickupItem->v.classname));
				UTIL_HostSay(pBot->pEdict, 0, pBot->debugchat);
			}
		}
		pBot->f_find_item = gpGlobals->time + 2.0;
		pBot->f_last_item_found = -1;
		pBot->pBotPickupItem = NULL;
		pBot->item_waypoint = -1;
	}

	// validate existing pickup pointer (may have been freed by engine)
	if (pBot->pBotPickupItem && (FNullEnt(pBot->pBotPickupItem) || pBot->pBotPickupItem->free))
	{
		pBot->pBotPickupItem = NULL;
		pBot->item_waypoint = -1;
	}

	// halt the rest of the function
	if (pBot->f_find_item > gpGlobals->time || pBot->pBotPickupItem)
		return;

	bot_weapon_select_t *pSelect = NULL;
	pSelect = WeaponGetSelectPointer();

	if (pSelect == NULL)
		return;

	if (!checked_teamplay)  // check for team play...
		BotCheckTeamplay();
	
	// is team play enabled
	if (is_team_play)
		team = UTIL_GetTeam(pEdict);

	// use a smaller search radius when waypoints are available
	if ((num_waypoints > 0) && (pBot->curr_waypoint_index != -1))
		radius = 256.0;
	else
		radius = 512.0;
	
	min_distance = radius + 1.0;
	
	while ((pent = UTIL_FindEntityInSphere( pent, pEdict->v.origin, radius )) != NULL)
	{
		// skip invalid / freed entities
		if (FNullEnt(pent) || pent->free)
			continue;

		can_pickup = FALSE;  // assume can't use it until known otherwise
		entteam = UTIL_GetTeam(pent);

		// safe copy of classname into bounded buffer
		const char *pn = "";
		if (pent->v.classname)
			pn = STRING(pent->v.classname);
		strncpy(item_name, pn, sizeof(item_name)-1);
		item_name[sizeof(item_name)-1] = '\0';
		
		// see if this is a "func_" type of entity (func_button, etc.)...
		if (strncmp("func_", item_name, 5) == 0)
		{
			// BModels have 0,0,0 for origin so must use VecBModelOrigin...
			entity_origin = VecBModelOrigin(pent);
			
			vecStart = pEdict->v.origin + pEdict->v.view_ofs;
			vecEnd = entity_origin;
			
			angle_to_entity = BotInFieldOfView( pBot, vecEnd - vecStart );
			
			// check if entity is outside field of view (+/- 45 degrees)
			if (angle_to_entity > 45)
				continue;  // skip this item if bot can't "see" it
			
			// check if entity is a ladder (ladders are a special case)
			// DON'T search for ladders if there are waypoints in this level...
			if ((strcmp("func_ladder", item_name) == 0) && (num_waypoints == 0))
			{
				// force ladder origin to same z coordinate as bot since
				// the VecBModelOrigin is the center of the ladder.  For
				// LONG ladders, the center MAY be hundreds of units above
				// the bot.  Fake an origin at the same level as the bot...
				
				entity_origin.z = pEdict->v.origin.z;
				vecEnd = entity_origin;
				
				// trace a line from bot's eyes to func_ladder entity...
				UTIL_TraceLine( vecStart, vecEnd, dont_ignore_monsters,
					pEdict->v.pContainingEntity, &tr);
				
				// check if traced all the way up to the entity (didn't hit wall)
				if (tr.flFraction >= 1.0)
				{
					// find distance to item for later use...
					float distance = (vecEnd - vecStart).Length( );
					
					// use the ladder about 100% of the time, if haven't
					// used a ladder in at least 5 seconds...
					if ((RANDOM_LONG(1, 100) <= 100) &&
						((pBot->f_end_use_ladder_time + 5.0) < gpGlobals->time))
					{
						// if close to ladder...
						if (distance < 100)
						{
							// don't avoid walls for a while
							pBot->f_dont_avoid_wall_time = gpGlobals->time + 5.0;
						}
						
						can_pickup = TRUE;
					}
				}
			}
			else
			{
				// trace a line from bot's eyes to func_ entity...
				UTIL_TraceLine( vecStart, vecEnd, dont_ignore_monsters,
					pEdict->v.pContainingEntity, &tr);
				
				// check tr.pHit before deref
				if (tr.pHit != NULL && !tr.pHit->free && tr.pHit->v.classname &&
					strcmp(item_name, STRING(tr.pHit->v.classname)) == 0)
				{
					// find distance to item for later use...
					float distance = (vecEnd - vecStart).Length( );
					
					// check if entity is wall mounted health charger...
					if (strcmp("func_healthcharger", item_name) == 0)
					{
						if (mod_id == SI_DLL && entteam != team && entteam != -1)
							continue;
						// check if the bot can use this item and
						// check if the recharger is ready to use (has power left)...
						if ((pEdict->v.health < pBot->max_health) && (pent->v.frame == 0))
						{
							// check if flag not set...
							if (!pBot->b_use_health_station)
							{
								// check if close enough and facing it directly...
								if ((distance < PLAYER_SEARCH_RADIUS) &&
									(angle_to_entity <= 10))
								{
									pBot->b_use_health_station = TRUE;
									pBot->f_use_health_time = gpGlobals->time;
								}
								
								// if close to health station...
								if (distance < 100)
								{
									// don't avoid walls for a while
									pBot->f_dont_avoid_wall_time = gpGlobals->time + 5.0;
								}
								
								can_pickup = TRUE;
							}
						}
						else
						{
							// don't need or can't use this item...
							pBot->b_use_health_station = FALSE;
						}
					}
					
					// check if entity is wall mounted HEV charger...
					else if (strcmp("func_recharge", item_name) == 0)
					{
						if (mod_id == SI_DLL && entteam != team && entteam != -1)
							continue;

						// check if the bot can use this item and
						// check if the recharger is ready to use (has power left)...
						if ((pEdict->v.armorvalue < pBot->max_armor) &&
							(pent->v.frame == 0))
						{
							// check if flag not set and facing it...
							if (!pBot->b_use_HEV_station)
							{
								// check if close enough and facing it directly...
								if ((distance < PLAYER_SEARCH_RADIUS) &&
									(angle_to_entity <= 10))
								{
									pBot->b_use_HEV_station = TRUE;
									pBot->f_use_HEV_time = gpGlobals->time;
								}
								
								// if close to HEV recharger...
								if (distance < 100)
								{
									// don't avoid walls for a while
									pBot->f_dont_avoid_wall_time = gpGlobals->time + 5.0;
								}
								
								can_pickup = TRUE;
							}
						}
						else
						{
							// don't need or can't use this item...
							pBot->b_use_HEV_station = FALSE;
						}
					}
					// check if entity is a button...
					else if (strcmp("func_button", item_name) == 0)
					{
						// use the button about 100% of the time, if haven't
						// used a button in at least 5 seconds...
						if (RANDOM_LONG(1, 100) <= 100 &&
							((pBot->f_use_button_time + 5) < gpGlobals->time) &&
							(mod_id == SI_DLL && (entteam == team || entteam == -1) ||
							mod_id == CRABBED_DLL || mod_id == VALVE_DLL))
						{
							// check if flag not set and facing it...
							if (!pBot->b_use_button)
							{
								// check if close enough and facing it directly...
								if ((distance < (PLAYER_SEARCH_RADIUS + 60)) &&
									(angle_to_entity <= 70))
								{
									pBot->b_use_button = TRUE;
									pBot->b_lift_moving = FALSE;
									pBot->f_use_button_time = gpGlobals->time;
									pBot->pEdict->v.button |= IN_USE;
								}
								
								// if close to button...
								if (distance < 100)
								{
									// don't avoid walls for a while
									pBot->f_dont_avoid_wall_time = gpGlobals->time + 5.0;
								}
								
								can_pickup = TRUE;
							}
						}
						else
						{
							// don't need or can't use this item...
							pBot->b_use_button = FALSE;
						}
					}
				}
			}
		}
		else	// everything else...
		{
			entity_origin = pent->v.origin;
			
			vecStart = pEdict->v.origin + pEdict->v.view_ofs;
			vecEnd = entity_origin;
			
			// find angles from bot origin to entity...
			angle_to_entity = BotInFieldOfView( pBot, vecEnd - vecStart );
			
			// check if entity is outside field of view (+/- 45 degrees)
			if (angle_to_entity > 45)
				continue;  // skip this item if bot can't "see" it
			
			// check if line of sight to object is not blocked (i.e. visible)
			if (BotEntityIsVisible( pBot, vecEnd ))
			{
				// check if entity weapon or ammo...
				if ((strncmp("weapon_", item_name, 7) == 0) || (strncmp("ammo_", item_name, 5) == 0))
				{
					// check if the item is not visible (i.e. has not respawned)
					if (pent->v.effects & EF_NODRAW)
						continue;
					
					if (mod_id == SI_DLL && entteam != team && entteam != -1)
						continue;

					if (mod_id != SI_DLL)
					{
						int select_index = 0;
						int weapon_index = 0;
						int i = 0;
						float ammo = AMMO_MAX;
						while (pSelect[select_index].iId)
						{
							if (strcmp(pSelect[select_index].weapon_name, item_name) == 0)
							{	// check ammo for weapon if weapon stay is off
								if (CVAR_GET_FLOAT("mp_weaponstay") == 0)
									ammo = BotAssessPrimaryAmmo(pBot, pSelect[select_index].iId);
								weapon_index = select_index;
							}

							if (strcmp(pSelect[select_index].primary_ammo_names[i], item_name) == 0)
								ammo = BotAssessPrimaryAmmo(pBot, pSelect[select_index].iId);

							if (strcmp(pSelect[select_index].secondary_ammo_names[i], item_name) == 0)
								ammo = BotAssessSecondaryAmmo(pBot, pSelect[select_index].iId);

							select_index++;
						}
						// only pick it up if we need ammo or don't have the weapon
						if ((ammo < AMMO_MAX) || !UTIL_HasWeaponId(pEdict, pSelect[select_index].iId))
							can_pickup = TRUE;
					}
				}

				// check if entity is a golden chumtoad
				else if (strcmp("monster_ctctoad", item_name) == 0)
				{
					// check if the item is not visible (i.e. has not respawned)
					if (pent->v.effects & EF_NODRAW)
						continue;

					// check if the bot can use this item...
					if (!UTIL_HasWeaponId(pEdict, VALVE_WEAPON_CHUMTOAD))
					{
						can_pickup = TRUE;
					}
				}

				else if (strcmp("loot_entity", item_name) == 0)
				{
					// check if the item is not visible (i.e. has not respawned)
					if (pent->v.effects & EF_NODRAW)
						continue;

					can_pickup = TRUE;
				}

				else if (strcmp("loot_goal", item_name) == 0)
				{
					// check if the item is not visible (i.e. has not respawned)
					if (pent->v.effects & EF_NODRAW)
						continue;

					can_pickup = TRUE;
				}

				// check if entity is a flag
				else if (strcmp("flag", item_name) == 0)
				{
					// check if the item is not visible (i.e. has not respawned)
					if (pent->v.effects & EF_NODRAW)
						continue;

					// check if the bot can use this item...
					//if (!UTIL_HasWeaponId(pEdict, VALVE_WEAPON_CHUMTOAD))
					{
						can_pickup = TRUE;
					}
				}

				// check if entity is a base
				else if (strcmp("base", item_name) == 0)
				{
					// check if the item is not visible (i.e. has not respawned)
					if (pent->v.effects & EF_NODRAW)
						continue;

					// check if the bot can use this item...
					{
						can_pickup = TRUE;
					}
				}

				// check if entity is a battery...
				else if (strcmp("item_battery", item_name) == 0)
				{
					// check if the item is not visible (i.e. has not respawned)
					if (pent->v.effects & EF_NODRAW)
						continue;

					if (mod_id == SI_DLL && entteam != team && entteam != -1)
						continue;
					
					// check if the bot can use this item...
					if (pEdict->v.armorvalue < pBot->max_armor)
					{
						can_pickup = TRUE;
					}
				}
				
				// check if entity is a healthkit...
				else if (strcmp("item_healthkit", item_name) == 0)
				{
					// check if the item is not visible (i.e. has not respawned)
					if (pent->v.effects & EF_NODRAW)
						continue;
				
					if (mod_id == SI_DLL && entteam != team && entteam != -1)
						continue;
					
					// check if the bot can use this item...
					if (pEdict->v.health < pBot->max_health)
					{
						can_pickup = TRUE;
					}
				}
				
				// check if entity is a long jump...
				else if (strcmp("item_longjump", item_name) == 0)
				{
					// check if the item is not visible (i.e. has not respawned)
					if (pent->v.effects & EF_NODRAW)
						continue;
					
					if (mod_id == SI_DLL && entteam != team && entteam != -1)
						continue;

					// check if the bot can use this item...
					if (!pBot->b_longjump)
					{
						can_pickup = TRUE;
					}
				}

				else if (strncmp("rune_", item_name, 5) == 0)
				{
					// check if the item is not visible (i.e. has not respawned)
					if (pent->v.effects & EF_NODRAW)
						continue;

					// just dropped a rune — don't immediately re-acquire any rune
					if (gpGlobals->time < pBot->f_rune_drop_cooldown)
						continue;

					if (!pBot->b_rune)
					{
						// no rune held — grab anything
						can_pickup = TRUE;
					}
					else
					{
						// already have a rune — only swap when the candidate
						// scores strictly better than the held rune by a margin.
						// Margin keeps near-equal runes from causing thrash.
						const float RUNE_SWAP_MARGIN = 8.0f;
						int new_type = BotRuneClassToType(item_name);
						if (new_type != 0)
						{
							float new_score  = BotEvaluateRuneScore(pBot, new_type);
							float held_score = BotEvaluateRuneScore(pBot, pBot->i_rune_type);
							if (new_score > held_score + RUNE_SWAP_MARGIN)
								can_pickup = TRUE;
						}
					}
				}

				// check if entity is a packed up weapons box...
				else if (strcmp("weaponbox", item_name) == 0)
				{
					can_pickup = TRUE;
				}

				// check if entity is a skull
				else if (strcmp("skull", item_name) == 0)
				{
					can_pickup = TRUE;
				}

				// check if entity is the spot from RPG laser
				else if (strcmp("laser_spot", item_name) == 0)
				{
				}

				else if (strcmp("grenade", item_name) == 0 || strcmp("monster_satchel", item_name) == 0)
				{
					if (!pBot->b_hasgrenade)
					{
						can_pickup = TRUE;
					}
				}

				/** Runes? **/
				
			}	// end if object is visible
		}  // end else not "func_" entity
	  
		if (can_pickup) // if the bot found something it can pickup...
		{
			float distance = (entity_origin - pEdict->v.origin).Length( );
			
			// see if it's the closest item so far...
			if (distance < min_distance)
			{
				min_distance = distance;		  // update the minimum distance
				pPickupEntity = pent; 	   // remember this entity
				pickup_origin = entity_origin;  // remember location of entity
			}
		}
	}  // end while loop
	
	if (pPickupEntity != NULL && pPickupEntity != pBot->pBotPickupItem)
	{
		if (!pBot->pBotEnemy && pBot->f_dmg_time < gpGlobals->time && pBot->curr_waypoint_index == -1)
		{
			// let's head off toward that item...
			Vector v_item = pickup_origin - pEdict->v.origin;
			
			Vector bot_angles = UTIL_VecToAngles( v_item );
			
			pEdict->v.ideal_yaw = bot_angles.y;
			
			BotFixIdealYaw(pEdict);
		}
		int item_wpt = WaypointFindNearest(pickup_origin, pEdict, 48, team);
		if (item_wpt != pBot->curr_waypoint_index)
			pBot->item_waypoint = WaypointFindNearest(pickup_origin, pEdict, 48, team);
		if (b_chat_debug && pPickupEntity && pBot)
		{
			sprintf(pBot->debugchat, "I found a(n) %s at %i\n", STRING(pPickupEntity->v.classname),
				pBot->item_waypoint);
			UTIL_HostSay(pBot->pEdict, 0, pBot->debugchat);
		}
		pBot->pBotPickupItem = pPickupEntity;  // save the item bot is trying to get
		pBot->f_last_item_found = gpGlobals->time;

		// Grappling-hook item detour: if the chosen pickup is well above
		// the bot and we have line-of-sight to a ceiling/wall above it,
		// fire the hook to swing in instead of walking the long way.
		// BotConsiderHookForItem applies all gates (cvar, cooldown,
		// no-enemy, Z-delta, distance, LOS).
		BotConsiderHookForItem(pBot, pPickupEntity);
	}
}

// NOTE
// This function only decides if a bot should be attacking or defending
// It does NOT handle subroles, BotEvaluateGoalSI does that
void BotCheckRole( bot_t *pBot)
{	// must be Science and Industry to do role checks
//	ALERT(at_console, "BotCheckRole\n");
	if (mod_id != SI_DLL)
		return;

	int newrole = pBot->role;
	int newsub = pBot->subrole;

	edict_t *pEdict = pBot->pEdict;
	int team = UTIL_GetTeam(pEdict);

	if (team < 0 || team > 1)
		return;

	int teamtotal = UTIL_PlayersOnTeam(team);

	// am I the only one on the team?
	if (teamtotal == 1)
	{
		if (((g_flDefend[team] <= g_flAttack[team]) && (newrole != ROLE_ATTACK)) ||
			((pBot->i_carry_type) && (newrole != ROLE_ATTACK)))
		{	// attack
			newrole = ROLE_ATTACK;
		}
		else if ((g_flDefend[team] > g_flAttack[team]) && (newrole != ROLE_DEFEND) &&
			(!pBot->i_carry_type))
		{	// defend 
			newrole = ROLE_DEFEND;
		}
	}
	else if (teamtotal > 1)
	{
		if (((g_iAttackCount[team] < g_iAttackGoal[team]) && (newrole != ROLE_ATTACK)) ||
			((pBot->i_carry_type) && (newrole != ROLE_ATTACK)))
		{	// tell this bot to attack!
			newrole = ROLE_ATTACK;
		}
		else if ((g_iDefendCount[team] < g_iDefendGoal[team]) && (newrole != ROLE_DEFEND) &&
			(!pBot->i_carry_type))
		{	// tell this bot to defend!
			newrole = ROLE_DEFEND;
		}
		/*
		SERVER_PRINT( "%s(%i) has %i/%i attacker(s) and %i/%i defender(s)...\n",
			team ? "AFD" : "MCL", teamtotal, g_iAttackCount[team], g_iAttackGoal[team],
			g_iDefendCount[team], g_iDefendGoal[team]);
		*/
	}

	// change role
	if (newrole != pBot->role)
	{
		if (b_chat_debug)
		{
			sprintf(pBot->debugchat, "I changed role to %s...\n", RoleToString(newrole));
			UTIL_HostSay(pBot->pEdict, 0, pBot->debugchat);
		}
		pBot->role = newrole;
		pBot->subrole = ROLE_SUB_NONE;
		// forget about what we're defending
		pBot->pGoalEnt = NULL;
		pBot->v_defend = g_vecZero;
		pBot->defend_wpt = -1;
		// recalc count and determiner
		RoleCount();
		RoleDetermine();
		// reeval goal
		BotEvaluateGoal(pBot);
	}
}

void BotThink( bot_t *pBot )
{
//	ALERT(at_console, "BotThink\n");
	int index = 0;
	Vector v_diff;			   // vector from previous to current location
	float pitch_degrees;
	float yaw_degrees;
	float moved_distance;	   // length of v_diff vector (distance bot moved)
	TraceResult tr;
	bool found_waypoint;
	bool is_idle;
	bool bCrouchJump;

	edict_t *pEdict = pBot->pEdict;
	
	pEdict->v.flags |= FL_FAKECLIENT;
	
	if (pBot->name[0] == 0)  // name filled in yet?
		strcpy(pBot->name, STRING(pBot->pEdict->v.netname));
	// make sure our team is correct
	pBot->bot_team = UTIL_GetTeam(pEdict);
	// our max speed depends on our skill
//	pBot->f_max_speed = CVAR_GET_FLOAT("sv_maxspeed") * speed_mod[pBot->bot_skill];
	
	// TheFatal - START from Advanced Bot Framework (Thanks Rich!)
	
	// adjust the millisecond delay based on the frame rate interval...
	if (pBot->msecdel <= gpGlobals->time)
	{
		pBot->msecdel = gpGlobals->time + 0.5;
		if (pBot->msecnum > 0)
			pBot->msecval = 450.0/pBot->msecnum;
		pBot->msecnum = 0;
	}
	else
		pBot->msecnum++;
	
	if (pBot->msecval < 1)    // don't allow msec to be less than 1...
		pBot->msecval = 1;
	
	if (pBot->msecval > 100)  // ...or greater than 100
		pBot->msecval = 100;
	
	// TheFatal - END
	
	pBot->f_frame_time = pBot->msecval / 1000;  // calculate frame time

	pEdict->v.button = 0;
	pBot->f_move_speed = 0.0;
	pBot->f_strafe_speed = 0.0;

	// if the bot hasn't selected stuff to start the game yet, go do that...
	if (pBot->not_started)
	{
		BotStartGame( pBot );
		
		BotFixIdealPitch (pEdict);
		BotFixIdealYaw (pEdict);
		BotFixBodyAngles (pEdict);
		BotFixViewAngles (pEdict);

		g_engfuncs.pfnRunPlayerMove( pEdict, pEdict->v.v_angle,
			BotClampDebugSpeed(pBot->f_move_speed * speed_mod[pBot->bot_skill]),
			BotClampDebugSpeed(pBot->f_strafe_speed * speed_mod[pBot->bot_skill]), 0,
			pEdict->v.button, 0, pBot->msecval);
		
		return;
	}

	// if the bot is dead, randomly press fire to respawn...
	if ((pEdict->v.health < 1) || (pEdict->v.deadflag != DEAD_NO))
	{
		// Arena: immediately drop enemy/goal state so the bot doesn't
		// keep tracking the opponent during its death animation.
		if (is_gameplay == GAME_ARENA)
		{
			pBot->pBotEnemy = NULL;
			pBot->b_engaging_enemy = FALSE;
			pBot->v_goal = g_vecZero;
			pBot->i_arena_opponent = -1;
		}

		if (pBot->need_to_initialize)
		{
			pBot->weapons2 = 0;
			BotSpawnInit(pBot);

			pBot->need_to_initialize = FALSE;
		}

		if (!pBot->respawn_set) {
#ifdef _DEBUG
			ALERT(at_console, "Set respawn.\n");
#endif
			pBot->respawn_time = gpGlobals->time + RANDOM_FLOAT(1,5);
			pBot->respawn_set = TRUE;
		}

#ifdef _DEBUG
		//ALERT(at_console, "%d? %.1f <= %.1f\n", pBot->respawn_time <= gpGlobals->time, pBot->respawn_time,gpGlobals->time );
#endif

		// Something went wrong. Reset.
		if ( pBot->respawn_time >= gpGlobals->time + 6 ) {
			pBot->respawn_time = 0;
			pBot->respawn_set = FALSE;
		}

		if (pBot->respawn_set && pBot->respawn_time <= gpGlobals->time) {
			if ((RANDOM_LONG(1, 100) > 50) && (mod_id != SI_DLL)) {
#ifdef _DEBUG
				ALERT(at_console, "Firing button...\n");
#endif
				pEdict->v.button = IN_ATTACK;
				pBot->respawn_set = FALSE;
			}
		}

		BotFixIdealPitch (pEdict);
		BotFixIdealYaw (pEdict);
		BotFixBodyAngles (pEdict);
		BotFixViewAngles (pEdict);
		
		g_engfuncs.pfnRunPlayerMove( pEdict, pEdict->v.v_angle,
			BotClampDebugSpeed(pBot->f_move_speed * speed_mod[pBot->bot_skill]),
			BotClampDebugSpeed(pBot->f_strafe_speed * speed_mod[pBot->bot_skill]), 0, pEdict->v.button, 0, pBot->msecval);
		
		return;
	}
	
	// set this for the next time the bot dies so it will initialize stuff
	if (pBot->need_to_initialize == FALSE)
	{
		pBot->need_to_initialize = TRUE;
		pBot->f_bot_spawn_time = gpGlobals->time;
	}

	is_idle = FALSE;
	
	if (pBot->blinded_time > gpGlobals->time)
	{
		is_idle = TRUE;  // don't do anything while blinded
	}

	// lights out
	if (pBot->f_lightsout_check <= gpGlobals->time)
	{
		BOOL lightsout = UTIL_MutatorEnabled(MUTATOR_LIGHTSOUT);

		if (lightsout && !pBot->f_flashlight)
		{
			pEdict->v.impulse = 100;
			pBot->f_flashlight = TRUE;
		}

		if (!lightsout && pBot->f_flashlight)
		{
			pEdict->v.impulse = 100;
			pBot->f_flashlight = FALSE;
		}

		pBot->f_lightsout_check = gpGlobals->time + 2.5;
	}
	
	if (is_idle)
	{
		if (pBot->idle_angle_time <= gpGlobals->time)
		{
			pBot->idle_angle_time = gpGlobals->time + RANDOM_FLOAT(0.5, 2.0);
			
			pEdict->v.ideal_yaw = pBot->idle_angle + RANDOM_FLOAT(0.0, 40.0) - 20.0;
			
			BotFixIdealYaw(pEdict);
		}
		
		// turn towards ideal_yaw by yaw_speed degrees (slower than normal)
		BotChangeYaw( pBot, pEdict->v.yaw_speed / 2 );
		
		BotFixIdealPitch (pEdict);
		BotFixIdealYaw (pEdict);
		BotFixBodyAngles (pEdict);
		BotFixViewAngles (pEdict);
		
		g_engfuncs.pfnRunPlayerMove( pEdict, pEdict->v.v_angle,
			BotClampDebugSpeed(pBot->f_move_speed * speed_mod[pBot->bot_skill]),
			BotClampDebugSpeed(pBot->f_strafe_speed * speed_mod[pBot->bot_skill]), 0, pEdict->v.button, 0, pBot->msecval);
		
		return;
	}
	else
	{
		pBot->idle_angle = pEdict->v.v_angle.y;
	}

	if (pBot->pBotEnemy == NULL && pBot->f_sound_update_time <= gpGlobals->time)
	{
		pBot->f_sound_update_time = gpGlobals->time + 0.5;
		BotListenForFakeSound(pBot);
	}

	pBot->f_move_speed = pBot->f_max_speed;  // set to max speed
	
	if (pBot->prev_time <= gpGlobals->time)
	{
		// see how far bot has moved since the previous position...
		v_diff = pBot->v_prev_origin - pEdict->v.origin;
		moved_distance = v_diff.Length();
		
		// save current position as previous
		pBot->v_prev_origin = pEdict->v.origin;
		pBot->prev_time = gpGlobals->time + 0.2;
	}
	else
	{
		moved_distance = 2.0;
	}

	// if the bot is not underwater AND not in the air (or on ladder),
	// check if the bot is about to fall off high ledge or into water...
	if (pEdict->v.waterlevel != 3 && pEdict->v.flags & FL_ONGROUND &&
		pEdict->v.movetype != MOVETYPE_FLY && pBot->f_check_drop_time < gpGlobals->time &&
		(pBot->curr_waypoint_index == -1 || (pBot->curr_waypoint_index > -1 &&
		!(waypoints[pBot->curr_waypoint_index].flags & W_FL_LADDER))))
	{
		pBot->f_check_drop_time = gpGlobals->time + 0.05;

		if (BotLookForDrop( pBot ))
			pBot->f_avoid_drop_time = gpGlobals->time + 1.0;
	}

	// turn towards ideal_pitch by pitch_speed degrees
	pitch_degrees = BotChangePitch( pBot, pEdict->v.pitch_speed );
	
	// turn towards ideal_yaw by yaw_speed degrees
	yaw_degrees = BotChangeYaw( pBot, pEdict->v.yaw_speed );

				
	found_waypoint = FALSE;

	// CTF / Arena: set v_goal early so BotFindWaypointGoal (inside
	// BotHeadTowardWaypoint) already has a valid target on the
	// first frame after spawn.  Without this, v_goal is still
	// g_vecZero and the goal finder returns -1 with a 0.5 s
	// cooldown, causing the bot to wander aimlessly.
	if (is_gameplay == GAME_CTF)
		BotCtfPreUpdate(pBot);
	else if (is_gameplay == GAME_ARENA)
		BotArenaPreUpdate(pBot);
	else if (is_gameplay == GAME_COLDSPOT)
		BotColdSpotPreUpdate(pBot);
	else if (is_gameplay == GAME_LMS)
		BotLmsPreUpdate(pBot);
	else if (is_gameplay == GAME_HORDE)
		BotHordePreUpdate(pBot);
	else if (is_gameplay == GAME_LOOT)
		BotLootPreUpdate(pBot);
	else if (is_gameplay == GAME_PROPHUNT)
		BotProphuntPreUpdate(pBot);
	else if (is_gameplay == GAME_SHIDDEN)
		BotShiddenPreUpdate(pBot);

	// it is time to look for a waypoint AND
	// there are waypoints in this level...
				
	if ((pBot->f_look_for_waypoint_time <= gpGlobals->time) &&
		(num_waypoints != 0))
	{
		found_waypoint = BotHeadTowardWaypoint(pBot);
	}
/*	
	if ((pitch_degrees >= 45) || (yaw_degrees >= 45))
	{
		pBot->f_move_speed = 0.0;  // don't move while turning a lot
	}
	else if ((pitch_degrees >= 30) || (yaw_degrees >= 30))
	{
		pBot->f_move_speed = pBot->f_move_speed / 4;  // slow down while turning
	}
	else if ((pitch_degrees >= 20) || (yaw_degrees >= 20))
	{
		pBot->f_move_speed = pBot->f_move_speed / 3;  // slow down while turning
	}
	
	
	// if the bot is under water, adjust pitch by pitch_speed degrees
	if ((pEdict->v.waterlevel == 2) ||
		(pEdict->v.waterlevel == 3))
	{
		// turn towards ideal_pitch by pitch_speed degrees
		pitch_degrees = BotChangePitch( pBot, pEdict->v.pitch_speed );
	}
	else
		pitch_degrees = 0.0;
	
	// turn towards ideal_yaw by yaw_speed degrees
	yaw_degrees = BotChangeYaw( pBot, pEdict->v.yaw_speed );
	
	if ((pitch_degrees >= pEdict->v.pitch_speed) ||
		(yaw_degrees >= pEdict->v.yaw_speed))
	{
		pBot->f_move_speed = 0.0;  // don't move while turning a lot
	}
	else if ((pitch_degrees >= 10) || 
		(yaw_degrees >= 10))  // turning more than 10 degrees?
	{
		pBot->f_move_speed = pBot->f_move_speed / 4;  // slow down while turning
	}
	else  // else handle movement related actions...
*/	{

		if (is_gameplay == GAME_PROPHUNT)
		{
			// Forget defeated-prop targets immediately — fuser4 is cleared by the
			// server when a prop is converted, so the bot must not keep aiming at
			// the now-hunter teammate.  Only interpret fuser4 this way for
			// player entities; BotFindEnemy can also return non-player targets.
			if (pBot->pBotEnemy
				&& (pBot->pBotEnemy->v.flags & (FL_CLIENT | FL_FAKECLIENT))
				&& pBot->pBotEnemy->v.fuser4 == 0
				&& pEdict->v.fuser4 == 0) // I'm a hunter
				pBot->pBotEnemy = NULL;

			// Prop side: handled in full by BotProphuntPreUpdate/Think which
			// already ran above (sets pause/morph buttons + v_goal).  Just honour
			// the legacy unstick signal (server pokes fuser3 = 1).
			if (pEdict->v.fuser3 == 1)
			{
				pBot->f_pause_time = 0;
				pEdict->v.fuser3 = 0;
				pBot->pBotEnemy = NULL;
			}
		}

		// KTS: update b_kts_has_ball BEFORE BotFindEnemy so the early-return
		// inside BotFindEnemy can read the correct value.  Without this the
		// flag is only updated inside BotKtsThink (which lives in the no-enemy
		// else-branch), creating a deadlock: enemy found → BotKtsThink skipped
		// → flag stays false → enemy found again on the next tick forever.
		if (is_gameplay == GAME_KTS)
		{
			edict_t *pBallKts = UTIL_FindEntityByClassname((edict_t *)NULL, "kts_snowball");
			pBot->b_kts_has_ball = !FNullEnt(pBallKts)
				&& pBallKts->v.movetype == MOVETYPE_NOCLIP
				&& pBallKts->v.euser1 == pEdict;

			// Also pre-set v_goal toward the enemy goal so the movement block
			// has a target even on ticks where BotKtsThink is bypassed.
			if (pBot->b_kts_has_ball)
			{
				int botTeam       = UTIL_GetTeam(pEdict);
				int enemyGoalBody = (botTeam == 1) ? 1 : 0;
				edict_t *pGoalEnt = NULL;
				bool goalFound = false;
				while ((pGoalEnt = UTIL_FindEntityByClassname(pGoalEnt, "kts_goal")) != NULL)
				{
					if (pGoalEnt->v.body == enemyGoalBody)
					{
						pBot->v_goal           = pGoalEnt->v.origin;
						pBot->f_goal_proximity = 0.0f; // run all the way through the trigger
						goalFound = true;
						if (b_chat_debug && pBot->f_find_item < gpGlobals->time - 1.0f)
						{
							sprintf(pBot->debugchat, "KTS goal body=%d at (%.0f,%.0f,%.0f) team=%d",
								pGoalEnt->v.body,
								pGoalEnt->v.origin.x, pGoalEnt->v.origin.y, pGoalEnt->v.origin.z,
								botTeam);
							UTIL_HostSay(pBot->pEdict, 0, pBot->debugchat);
						}
						break;
					}
				}
				if (b_chat_debug && !goalFound && pBot->f_find_item < gpGlobals->time - 1.0f)
				{
					sprintf(pBot->debugchat, "KTS: NO goal found! want body=%d team=%d", enemyGoalBody, botTeam);
					UTIL_HostSay(pBot->pEdict, 0, pBot->debugchat);
				}
				// Also clear any stale pBotPickupItem so it can't block BotKtsThink
				pBot->pBotPickupItem = NULL;
				pBot->item_waypoint  = -1;
			}
			else if (!pBot->b_kts_has_ball)
			{
				pBot->v_goal = g_vecZero;
			}
		}

		// Cold Skulls: pre-set v_goal toward the best skull BEFORE
		// BotFindEnemy so the movement block always has a target, even
		// on ticks where the enemy branch runs instead of BotColdskullThink.
		if (is_gameplay == GAME_COLDSKULL && pEdict->v.health > 25)
		{
			edict_t *pBestSkull = BotFindBestSkull(pEdict, NULL);
			if (pBestSkull)
			{
				pBot->v_goal           = pBestSkull->v.origin;
				pBot->f_goal_proximity = 0.0f;
			}
			else
			{
				pBot->v_goal = g_vecZero;
			}
		}

		// CtC: detect carrier status BEFORE BotFindEnemy so the enemy
		// filtering can read b_ctc_has_chumtoad.  Pre-set v_goal toward
		// the holder or loose chumtoad so the movement block always has
		// a target, even on ticks where the enemy branch runs.
		if (is_gameplay == GAME_CTC)
		{
			pBot->b_ctc_has_chumtoad = (pEdict->v.fuser4 > 0);

			if (pBot->b_ctc_has_chumtoad)
			{
				// Carrier: don't chase items — we can only hold the chumtoad weapon
				pBot->pBotPickupItem = NULL;
				pBot->item_waypoint  = -1;
				pBot->v_goal         = g_vecZero; // BotCtcThink will set escape direction
			}
			else
			{
				// Chaser: find the holder or the loose chumtoad
				edict_t *pHolder = NULL;
				for (int i = 1; i <= gpGlobals->maxClients; i++)
				{
					edict_t *pPlayer = INDEXENT(i);
					if (!FNullEnt(pPlayer) && pPlayer != pEdict
						&& pPlayer->v.fuser4 > 0 && IsAlive(pPlayer))
					{
						pHolder = pPlayer;
						break;
					}
				}
				if (pHolder)
				{
					pBot->v_goal           = pHolder->v.origin;
					pBot->f_goal_proximity = 0.0f;
				}
				else
				{
					// No holder — find the loose chumtoad entity
					edict_t *pToad = UTIL_FindEntityByClassname(
						(edict_t *)NULL, "monster_ctctoad");
					if (!FNullEnt(pToad) && !(pToad->v.effects & EF_NODRAW))
					{
						pBot->v_goal           = pToad->v.origin;
						pBot->f_goal_proximity = 20.0f;
					}
					else
					{
						pBot->v_goal = g_vecZero;
					}
				}
			}
		}

		// CTF: detect carrier status and pre-set v_goal BEFORE BotFindEnemy
		// so that the movement block always has a target, even on ticks where
		// the enemy branch runs instead of BotCtfThink.
		if (is_gameplay == GAME_CTF)
		{
			BotCtfPreUpdate(pBot);
		}

		// Arena (1v1): find the sole opponent and pre-set v_goal toward them
		// BEFORE BotFindEnemy so the movement block always has a target.
		if (is_gameplay == GAME_ARENA)
		{
			BotArenaPreUpdate(pBot);
		}

		// Cold Spot: refresh entity cache, evaluate role, and pre-set v_goal
		// toward the scoring zone BEFORE BotFindEnemy so the movement block
		// always has a target, and so enemies in the zone are prioritized.
		if (is_gameplay == GAME_COLDSPOT)
		{
			BotColdSpotPreUpdate(pBot);
		}

		// LMS / Battle Royale: same pattern — evaluate survival role
		// (SURVIVOR / HOLDER / HUNTER / RETREATER), invalidate routing on
		// shrink or relocation, and pre-set v_goal toward the safe zone.
		if (is_gameplay == GAME_LMS)
		{
			BotLmsPreUpdate(pBot);
		}

		// Busters: evaluate role (Buster / Ghost Grabber / Ghost Hunter) and
		// pre-set v_goal toward the egon weaponbox or Buster so the movement
		// block always has a target, even on ticks where the enemy branch
		// runs instead of BotBustersThink.
		if (is_gameplay == GAME_BUSTERS)
		{
			BotBustersPreUpdate(pBot);
		}

		// Horde: pick the highest-threat monster and pre-set v_goal so the
		// movement block has a target on every tick — the bot streams toward
		// the target even before BotFindEnemy resolves to it.
		if (is_gameplay == GAME_HORDE)
		{
			BotHordePreUpdate(pBot);
		}

		// Loot: detect carrier status (b_loot_has_loot) and pre-set v_goal
		// based on current loot role so the movement block always has a
		// target on ticks where the enemy branch runs instead of BotLootThink.
		if (is_gameplay == GAME_LOOT)
		{
			BotLootPreUpdate(pBot);
		}

		// Prop Hunt: refresh role, hide-spot, and morph state BEFORE BotFindEnemy
		// so the enemy filter sees the correct prop/hunter context and v_goal is
		// pre-set toward the chosen hide spot or search cluster.
		if (is_gameplay == GAME_PROPHUNT)
		{
			BotProphuntPreUpdate(pBot);
		}

		// Shidden: refresh dealter/smelter caches, evaluate role, and pre-set
		// v_goal toward prey / flock centroid / frozen teammate so the movement
		// block always has a target on ticks where the enemy branch runs.
		if (is_gameplay == GAME_SHIDDEN)
		{
			BotShiddenPreUpdate(pBot);
		}

		if (b_botdontshoot == 0)
		{
			pBot->pBotEnemy = BotFindEnemy( pBot );
		}
		else
			pBot->pBotEnemy = NULL;  // clear enemy pointer (no ememy for you!)

		// Prop Hunt POST-filter: BotFindEnemy can re-acquire a hunter that
		// PP_PreUpdate just cleared (PreUpdate runs BEFORE BotFindEnemy).
		// Re-apply the frozen-hunter and self-frozen guards HERE so props
		// never throw grenades / swing / shoot at hunters during the round
		// freeze window or while a hunter is individually frozen
		// (FL_FROZEN, set by EnableControl(FALSE) in prophunt_gamerules).
		if (is_gameplay == GAME_PROPHUNT && pEdict->v.fuser4 >= 1)
		{
			const bool bSelfFrozen = (pEdict->v.fuser3 > 1.0f
				&& pEdict->v.fuser3 > gpGlobals->time);
			edict_t *pE = pBot->pBotEnemy;
			const bool bEnemyFrozenHunter = pE && !FNullEnt(pE)
				&& pE->v.fuser4 == 0
				&& (pE->v.flags & FL_FROZEN) != 0;

			if (bSelfFrozen || bEnemyFrozenHunter)
			{
				pBot->pBotEnemy        = NULL;
				pBot->f_pp_panic_until = 0;
				pEdict->v.button      &= ~(IN_ATTACK | IN_ATTACK2 | IN_RELOAD);
			}
		}

		// Prop Hunt POST-filter (hunter side): hunters are frozen via
		// EnableControl(FALSE) -> FL_FROZEN.  BotFindEnemy can still
		// acquire a nearby prop and BotShootAtEnemy will then fire / jump
		// / strafe the FROZEN hunter (the engine pain-pushes a frozen
		// player when it presses IN_JUMP through the move code).  Drop the
		// enemy and strip ALL action buttons whenever this hunter holds
		// FL_FROZEN, regardless of round timing.
		if (is_gameplay == GAME_PROPHUNT && pEdict->v.fuser4 == 0
			&& (pEdict->v.flags & FL_FROZEN) != 0)
		{
			pBot->pBotEnemy   = NULL;
			pBot->f_move_speed = 0.0f;
			pBot->v_goal       = g_vecZero;
			pBot->f_pause_time = gpGlobals->time + 0.25f;
			pEdict->v.button  &= ~(IN_ATTACK | IN_ATTACK2 | IN_RELOAD
			                       | IN_JUMP | IN_DUCK | IN_FORWARD | IN_BACK
			                       | IN_MOVELEFT | IN_MOVERIGHT);
		}

		// Loot BREAKER: when no real enemy was found, target the cached
		// loot_crate as a synthetic enemy so the engagement block below
		// fires the same frame.  Without this hook the bot walks up to
		// the crate (v_goal-driven) and just stands there because
		// BotLootThink — which would set pBotEnemy = pCrate — only runs
		// in the no-enemy else-branch *after* the shoot block.  Re-setting
		// every frame is fine; players still take priority because
		// BotFindEnemy ran first and returned non-NULL when one is in LoS.
		//
		// LoS-priority swap: if BotFindEnemy DID return a player enemy,
		// but that player isn't currently visible AND a cached crate IS
		// visible within firing range, swap to the crate so the bot does
		// useful work instead of pointlessly tracking an occluded enemy.
		//
		// Walk-by engagement: scan ALL live crates for the closest visible
		// one within 1024u (covers elevated crates the cached "nearest"
		// pick may not include).  This makes BREAKER bots fire on visible
		// crates as they pass, including ones above them on platforms.
		//
		// All-role opportunistic crate fire: non-BREAKER roles
		// (RECOVERER chasing a hidden carrier, ESCORT trailing,
		// GRABBER en route to loose loot) should also shoot at
		// crates they pass when they have no other enemy — the user
		// expects bots without a current target to actively destroy
		// crates.  Only the BREAKER branch's player-occluded swap is
		// gated to BREAKER (other roles have stronger reasons to
		// keep the player target).
		if (is_gameplay == GAME_LOOT && !pBot->b_loot_has_loot)
		{
			edict_t *pVisCrate = BotLootFindBestVisibleCrate(pBot, 1024.0f);

			if (pVisCrate && pBot->pBotEnemy == NULL)
			{
				pBot->pBotEnemy = pVisCrate;
			}
			else if (pBot->i_loot_role == LOOT_ROLE_BREAKER
				&& pVisCrate && pBot->pBotEnemy
				&& (pBot->pBotEnemy->v.flags & FL_CLIENT)
				&& !FVisible(pBot->pBotEnemy->v.origin, pEdict))
			{
				// Player enemy occluded -- prefer the visible crate so the
				// bot makes objective progress instead of aim-tracking a
				// wall.  Player retakes priority next frame they're visible.
				pBot->pBotEnemy = pVisCrate;
			}

			// Crate engagement detour: if we just bound a crate as our
			// enemy (no live player target), commit to breaking it.
			// Override waypoint travel so the bot actually stops and
			// shoots instead of sprinting past with a token shot.
			// Applies to every loot role except CARRIER (early-outed
			// by !b_loot_has_loot above).  Released the moment the
			// crate dies / becomes invisible -- next frame BotFindEnemy
			// falls through and waypointing resumes naturally.
			if (pVisCrate && pBot->pBotEnemy == pVisCrate)
			{
				float crateDist = (pVisCrate->v.origin - pEdict->v.origin).Length();

				pBot->pBotPickupItem    = NULL;
				pBot->item_waypoint     = -1;
				pBot->v_goal            = pVisCrate->v.origin;
				pBot->f_goal_proximity  = 80.0f;
				pBot->f_ignore_wpt_time = gpGlobals->time + 0.5f;

				// Inside fire range and we can see it: plant and shoot.
				// Outside fire range: close the gap at full sprint.
				if (crateDist < 600.0f)
					pBot->f_move_speed = 0.0f;
				else
					pBot->f_move_speed = pBot->f_max_speed;
			}
		}

		// Loot on-top-of-crate dismount: if standing on top of ANY
		// crate, immediately jump-strafe off and invalidate the pick.
		// Runs for ALL loot roles — non-BREAKER bots (RECOVERER /
		// ESCORT / GRABBER) traveling waypoints frequently bump onto
		// crates parked in chokepoints and would otherwise idle on
		// top.  Attacking from on top is unreliable because a
		// downward eye-trace clips the crate brush itself and
		// FVisible fails — so we re-approach from the side.
		if (is_gameplay == GAME_LOOT)
			BotLootHandleOnTopOfCrate(pBot);

		// does an enemy exist and we're not on a ladder
		if (pBot->pBotEnemy != NULL && pEdict->v.movetype != MOVETYPE_FLY &&
			pBot->f_bot_spawn_time + 1.0 < gpGlobals->time)
		{
			// Grappling-hook ESCAPE: low HP + active enemy.  Considered
			// before BotShootAtEnemy so the hook fires the same tick the
			// engagement begins.  Gated internally on sv_bots_hook,
			// mp_grapplinghook, cooldown, !b_hook_active, anchor LOS.
			BotConsiderHookForEscape(pBot);
			BotShootAtEnemy( pBot );  // shoot at the enemy

			pBot->f_pause_time = 0;  // dont't pause if enemy exists
		}

		else if (b_botpause || pBot->f_pause_time > gpGlobals->time)	// is bot "paused"?
		{
			// you could make the bot look left then right, or look up
			// and down, to make it appear that the bot is hunting for
			// something (don't do anything right now)
		}
		
		// is bot being "used" and can still follow "user"?
		else if ((pBot->pBotUser != NULL) && BotFollowUser( pBot ))
		{
			// do nothing here!
		}
		
		else
		{
			// no enemy, let's just wander around...
			if (pBot->b_engaging_enemy)
			{
//				SERVER_PRINT( "%s gave up engaging...\n", STRING(pEdict->v.netname));
				pBot->b_engaging_enemy = FALSE;
				// In KTS there is no valid 'old goal' to return to — the ball is
				// always the objective.  Restoring old_waypoint_goal here would
				// redirect the bot to wherever it was heading before the tackle,
				// away from the dislodged ball.  Reset to -1 so BotFindWaypointGoal
				// picks up the ball position on the very next 0.5s cycle.
				if (is_gameplay == GAME_KTS)
				{
					pBot->waypoint_goal     = -1;
					pBot->old_waypoint_goal = -1;
					pBot->f_waypoint_goal_time = 0.0f; // force immediate BotFindWaypointGoal update
				}
				// Cold Skulls: same reset — after a kill the bot should target
				// skulls, not return to a stale weapon/ammo waypoint.
				else if (is_gameplay == GAME_COLDSKULL)
				{
					pBot->waypoint_goal     = -1;
					pBot->old_waypoint_goal = -1;
					pBot->f_waypoint_goal_time = 0.0f;
				}
				// CtC: same reset — after combat the bot should pursue the
				// chumtoad objective, not return to a stale waypoint.
				else if (is_gameplay == GAME_CTC)
				{
					pBot->waypoint_goal     = -1;
					pBot->old_waypoint_goal = -1;
					pBot->f_waypoint_goal_time = 0.0f;
				}
				// CTF: same reset — after combat the bot should resume
				// flag/base objective, not return to a stale waypoint.
				else if (is_gameplay == GAME_CTF)
				{
					pBot->waypoint_goal     = -1;
					pBot->old_waypoint_goal = -1;
					pBot->f_waypoint_goal_time = 0.0f;
				}
				// Arena: same reset — after combat the bot should seek
				// the opponent, not return to a stale waypoint.
				else if (is_gameplay == GAME_ARENA)
				{
					pBot->waypoint_goal     = -1;
					pBot->old_waypoint_goal = -1;
					pBot->f_waypoint_goal_time = 0.0f;
				}
				// Loot: same reset — after combat the bot should pursue
				// the loot/crate/goal objective, not return to a stale
				// waypoint left over from a frag chase.
				else if (is_gameplay == GAME_LOOT)
				{
					pBot->waypoint_goal     = -1;
					pBot->old_waypoint_goal = -1;
					pBot->f_waypoint_goal_time = 0.0f;
				}
				else if (pBot->old_waypoint_goal != -1)
				{
					pBot->waypoint_goal = pBot->old_waypoint_goal;
					pBot->old_waypoint_goal = -1;
				}
			}
			
			if ((pEdict->v.waterlevel != 2) &&	// is bot NOT under water?
				(pEdict->v.waterlevel != 3) && pEdict->v.movetype != MOVETYPE_FLY)
			{
				// reset pitch to 0 (level horizontally)
				pEdict->v.idealpitch = 0;
				pEdict->v.v_angle.x = 0;
			}
			
			pEdict->v.v_angle.z = 0;  // reset roll to 0 (straight up and down)
			
			pEdict->v.angles.x = 0;
			pEdict->v.angles.y = pEdict->v.v_angle.y;
			pEdict->v.angles.z = 0;	

			// KTS: always clear pBotPickupItem in KTS mode.
			// Navigation is handled by BotFindWaypointGoal (waypoint_goal) and
			// BotKtsThink (v_goal).  A non-NULL pBotPickupItem would block
			// BotKtsThink in the if/else-if chain below and prevent v_goal
			// from being refreshed.
			if (is_gameplay == GAME_KTS && pBot->pBotPickupItem)
			{
				pBot->pBotPickupItem = NULL;
				pBot->item_waypoint  = -1;
			}

			// Cold Skulls: same clearing pattern as KTS.
			if (is_gameplay == GAME_COLDSKULL && pBot->pBotPickupItem)
			{
				pBot->pBotPickupItem = NULL;
				pBot->item_waypoint  = -1;
			}

			// CtC: same clearing pattern — navigation handled by BotCtcThink.
			if (is_gameplay == GAME_CTC && pBot->pBotPickupItem)
			{
				pBot->pBotPickupItem = NULL;
				pBot->item_waypoint  = -1;
			}

			// CTF: same clearing pattern — navigation handled by BotCtfThink.
			if (is_gameplay == GAME_CTF && pBot->pBotPickupItem)
			{
				pBot->pBotPickupItem = NULL;
				pBot->item_waypoint  = -1;
			}

			// Arena: same clearing pattern — navigation handled by BotArenaThink.
			if (is_gameplay == GAME_ARENA && pBot->pBotPickupItem)
			{
				pBot->pBotPickupItem = NULL;
				pBot->item_waypoint  = -1;
			}

			// Cold Spot: same clearing pattern — navigation handled by BotColdSpotThink.
			if (is_gameplay == GAME_COLDSPOT && pBot->pBotPickupItem)
			{
				pBot->pBotPickupItem = NULL;
				pBot->item_waypoint  = -1;
			}

			// LMS: same clearing pattern — leaving the safe zone for a pickup
			// is usually fatal.  Navigation handled by BotLmsThink.
			if (is_gameplay == GAME_LMS && pBot->pBotPickupItem)
			{
				pBot->pBotPickupItem = NULL;
				pBot->item_waypoint  = -1;
			}

			// Loot: same clearing pattern — navigation handled by BotLootThink.
			if (is_gameplay == GAME_LOOT && pBot->pBotPickupItem)
			{
				pBot->pBotPickupItem = NULL;
				pBot->item_waypoint  = -1;
			}

			// Busters: only clear pickup when the bot is the Buster — ghosts
			// still need to grab guns that BotFindItem surfaces.
			if (is_gameplay == GAME_BUSTERS && pEdict->v.fuser4 > 0 && pBot->pBotPickupItem)
			{
				pBot->pBotPickupItem = NULL;
				pBot->item_waypoint  = -1;
			}

			// LADDER PRIORITY GUARD — must run BEFORE the gamemode Think
			// chain below.  Every BotXxxThink (KTS / Cold Spot / LMS /
			// CTF / Loot / Arena / Horde / Prophunt / Shidden / etc.)
			// unconditionally returns true via its default: case,
			// which short-circuits the if/else-if chain and prevents
			// the original BotOnLadder call (deeper down in the same
			// else) from ever running.  Symptom: in custom gamemodes
			// the bot reaches the ladder, MOVETYPE_FLY engages on
			// brush touch, but BotOnLadder is never reached — so
			// v_angle.x is never set to the climb pitch, the bot
			// looks sideways and hangs on the ladder forever.  FFA /
			// Gungame escape this because no gamemode Think matches,
			// the chain falls through to the trailing else, and
			// BotOnLadder runs as designed.
			// PreUpdate (called every frame above) already refreshes
			// v_goal / f_goal_proximity / role state for these
			// gamemodes, so skipping the Think on the ladder costs
			// nothing — the synthesis block at L3437 picks up v_goal
			// the moment the bot exits the ladder waypoint.
			// If we just got off a ladder, reset direction so the next ladder touch can re-square.
			if (pEdict->v.movetype != MOVETYPE_FLY &&
				(pBot->f_end_use_ladder_time + 1.0) > gpGlobals->time)
			{
				pBot->ladder_dir = LADDER_UNKNOWN;
			}

			if (pEdict->v.movetype == MOVETYPE_FLY)
			{
				if ((pBot->f_end_use_ladder_time + 1.0) < gpGlobals->time)
					pBot->f_start_use_ladder_time = gpGlobals->time;

				BotOnLadder( pBot, moved_distance );

				pBot->f_dont_avoid_wall_time = gpGlobals->time + 2.0;
				pBot->f_end_use_ladder_time = gpGlobals->time;
			}
			else if (is_gameplay == GAME_KTS && BotKtsThink(pBot))
			{
				// BotKtsThink sets v_goal + f_move_speed for all KTS cases.
			}
			else if (is_gameplay == GAME_COLDSKULL && BotColdskullThink(pBot))
			{
				// BotColdskullThink sets v_goal + f_move_speed when skulls found.
			}
			else if (is_gameplay == GAME_CTC && BotCtcThink(pBot))
			{
				// BotCtcThink sets v_goal + f_move_speed for all CtC cases.
			}
			else if (is_gameplay == GAME_CTF && BotCtfThink(pBot))
			{
				// BotCtfThink sets v_goal + f_move_speed for all CTF cases.
			}
			else if (is_gameplay == GAME_ARENA && BotArenaThink(pBot))
			{
				// BotArenaThink sets v_goal + f_goal_proximity for arena opponent seeking.
			}
			else if (is_gameplay == GAME_COLDSPOT && BotColdSpotThink(pBot))
			{
				// BotColdSpotThink sets v_goal + f_move_speed for all Cold Spot cases.
			}
			else if (is_gameplay == GAME_LMS && BotLmsThink(pBot))
			{
				// BotLmsThink sets v_goal + f_move_speed for all LMS cases.
			}
			else if (is_gameplay == GAME_BUSTERS && BotBustersThink(pBot))
			{
				// BotBustersThink sets v_goal + f_move_speed based on Buster vs Ghost role.
			}
			else if (is_gameplay == GAME_HORDE && BotHordeThink(pBot))
			{
				// BotHordeThink sets v_goal + f_move_speed for hunting / resupply / retreat.
			}
			else if (is_gameplay == GAME_LOOT && BotLootThink(pBot))
			{
				// BotLootThink sets v_goal + f_move_speed for all Loot roles.
			}
			else if (is_gameplay == GAME_PROPHUNT && BotProphuntThink(pBot))
			{
				// BotProphuntThink sets v_goal + f_move_speed for both prop and hunter roles.
			}
			else if (is_gameplay == GAME_SHIDDEN && BotShiddenThink(pBot))
			{
				// BotShiddenThink sets v_goal + f_move_speed for dealter HUNTER/FINISHER and smelter FLOCK/DEFENDER/SCOUT roles.
			}
			else if (pBot->pBotPickupItem)
			{
				if (FStrEq(STRING(pBot->pBotPickupItem->v.classname), "func_healthcharger"))
				{	// check if we can use the charger
					int angle_to_entity = BotInFieldOfView(pBot, UTIL_GetOrigin(pBot->pBotPickupItem));
					float distance = (UTIL_GetOrigin(pBot->pBotPickupItem) - UTIL_GetOrigin(pEdict)).Length();
					if (pEdict->v.health < pBot->max_health && distance <= 64 && angle_to_entity <= 20 &&
						pBot->pBotPickupItem->v.frame == 0)
					{
						pBot->f_pause_time = gpGlobals->time + 0.1;
						pEdict->v.button |= IN_USE;
					}

					Vector v_direction = UTIL_GetOrigin(pBot->pBotPickupItem) - UTIL_GetOrigin(pEdict);
					Vector v_angles = UTIL_VecToAngles(v_direction);

					// if the bot is NOT on a ladder, change the yaw...
					if (pEdict->v.movetype != MOVETYPE_FLY)
					{
						pEdict->v.ideal_yaw = v_angles.y;
						BotFixIdealYaw(pEdict);
					}
					// is this charger still active? Do we have full health?
					if (pBot->pBotPickupItem->v.frame != 0 || pEdict->v.health >= pBot->max_health)
						pBot->pBotPickupItem = NULL;
				}
				else if (FStrEq(STRING(pBot->pBotPickupItem->v.classname), "func_recharge"))
				{	// check if we can use the charger
					int angle_to_entity = BotInFieldOfView(pBot, UTIL_GetOrigin(pBot->pBotPickupItem));
					float distance = (UTIL_GetOrigin(pBot->pBotPickupItem) - UTIL_GetOrigin(pEdict)).Length();
					if (pEdict->v.armorvalue < pBot->max_armor && distance <= 64 && angle_to_entity <= 20 &&
						pBot->pBotPickupItem->v.frame == 0)
					{
						pBot->f_pause_time = gpGlobals->time + 0.1;
						pEdict->v.button |= IN_USE;
					}

					Vector v_direction = UTIL_GetOrigin(pBot->pBotPickupItem) - UTIL_GetOrigin(pEdict);
					Vector v_angles = UTIL_VecToAngles(v_direction);

					// if the bot is NOT on a ladder, change the yaw...
					if (pEdict->v.movetype != MOVETYPE_FLY)
					{
						pEdict->v.ideal_yaw = v_angles.y;
						BotFixIdealYaw(pEdict);
					}
					// is this charger still active? Do we have full armor?
					if (pBot->pBotPickupItem->v.frame != 0 || pEdict->v.armorvalue >= pBot->max_armor)
						pBot->pBotPickupItem = NULL;
				}
				else if (FStrEq(STRING(pBot->pBotPickupItem->v.classname), "grenade") ||
						 FStrEq(STRING(pBot->pBotPickupItem->v.classname), "monster_satchel"))
				{	
					if (!pBot->b_hasgrenade) {
						// check if we can use the grenade
						int angle_to_entity = BotInFieldOfView(pBot, UTIL_GetOrigin(pBot->pBotPickupItem));
						float distance = (UTIL_GetOrigin(pBot->pBotPickupItem) - UTIL_GetOrigin(pEdict)).Length();
						if (distance <= 64 && angle_to_entity <= 20)
						{
							pBot->f_pause_time = gpGlobals->time + 0.25;
							pEdict->v.button |= IN_USE;
							pBot->b_hasgrenade = TRUE;
						}

						Vector v_direction = UTIL_GetOrigin(pBot->pBotPickupItem) - UTIL_GetOrigin(pEdict);
						Vector v_angles = UTIL_VecToAngles(v_direction);

						// if the bot is NOT on a ladder, change the yaw...
						if (pEdict->v.movetype != MOVETYPE_FLY)
						{
							pEdict->v.ideal_yaw = v_angles.y;
							BotFixIdealYaw(pEdict);
						}

						pBot->pBotPickupItem = NULL;
					}
				}
			}
			/*
			// check if should use wall mounted health station...
			if (pBot->b_use_health_station)
			{
				if ((pBot->f_use_health_time + 10.0) > gpGlobals->time)
				{
					pBot->f_move_speed = 0;  // don't move while using health station
					
					pEdict->v.button = IN_USE;
				}
				else
				{
					// bot is stuck trying to "use" a health station...
					
					pBot->b_use_health_station = FALSE;
					
					// don't look for items for a while since the bot
					// could be stuck trying to get to an item
					pBot->f_find_item = gpGlobals->time + 0.5;
				}
			}
			
			// check if should use wall mounted HEV station...
			else if (pBot->b_use_HEV_station)
			{
				if ((pBot->f_use_HEV_time + 10.0) > gpGlobals->time)
				{
					pBot->f_move_speed = 0;  // don't move while using HEV station
					
					pEdict->v.button = IN_USE;
				}
				else
				{
					// bot is stuck trying to "use" a HEV station...
					
					pBot->b_use_HEV_station = FALSE;
					
					// don't look for items for a while since the bot
					// could be stuck trying to get to an item
					pBot->f_find_item = gpGlobals->time + 0.5;
				}
			}
			*/
			
			else if (pBot->b_use_button)
			{
				pBot->f_move_speed = 0;  // don't move while using elevator
				
				BotUseLift( pBot, moved_distance );
			}
			
			else
			{
				if (pEdict->v.waterlevel == 3)	// check if the bot is underwater...
				{
					BotUnderWater( pBot );
				}
				
				// TODO:
				// Will probably redo this ladder handling code, it's not that great
				// check if the bot is on a ladder...
				if (pEdict->v.movetype == MOVETYPE_FLY)
				{
					// check if bot JUST got on the ladder...
					if ((pBot->f_end_use_ladder_time + 1.0) < gpGlobals->time)
						pBot->f_start_use_ladder_time = gpGlobals->time;
					
					// go handle the ladder movement
					BotOnLadder( pBot, moved_distance );
					
					pBot->f_dont_avoid_wall_time = gpGlobals->time + 2.0;
					pBot->f_end_use_ladder_time = gpGlobals->time;
				}
				else
				{
					// check if the bot JUST got off the ladder...
					if ((pBot->f_end_use_ladder_time + 1.0) > gpGlobals->time)
					{
						pBot->ladder_dir = LADDER_UNKNOWN;
					}
				}
				
				// if the bot isn't headed toward a waypoint...
				if (found_waypoint == FALSE)
				{
					TraceResult tr;
					
					// check if we should be avoiding walls
					if (pBot->f_dont_avoid_wall_time <= gpGlobals->time)
					{
						// let's just randomly wander around
						if (BotStuckInCorner( pBot ))
						{
							pEdict->v.ideal_yaw += 180;  // turn 180 degrees
							
							BotFixIdealYaw(pEdict);
							
							pBot->f_move_speed = 0;  // don't move while turning
							pBot->f_dont_avoid_wall_time = gpGlobals->time + 1.0;
							
							moved_distance = 2.0;  // dont use bot stuck code
						}
						else
						{
							// check if there is a wall on the left...
							if (!BotCheckWallOnLeft( pBot ))
							{
								// if there was a wall on the left over 1/2 a second ago then
								// 20% of the time randomly turn between 45 and 60 degrees
								
								if ((pBot->f_wall_on_left != 0) &&
									(pBot->f_wall_on_left <= gpGlobals->time - 0.5) &&
									(RANDOM_LONG(1, 100) <= 20))
								{
									pEdict->v.ideal_yaw += RANDOM_LONG(45, 60);
									
									BotFixIdealYaw(pEdict);
									
									pBot->f_move_speed = 0;  // don't move while turning
									pBot->f_dont_avoid_wall_time = gpGlobals->time + 1.0;
								}
								
								pBot->f_wall_on_left = 0;  // reset wall detect time
							}
							else if (!BotCheckWallOnRight( pBot ))
							{
								// if there was a wall on the right over 1/2 a second ago then
								// 20% of the time randomly turn between 45 and 60 degrees
								
								if ((pBot->f_wall_on_right != 0) &&
									(pBot->f_wall_on_right <= gpGlobals->time - 0.5) &&
									(RANDOM_LONG(1, 100) <= 20))
								{
									pEdict->v.ideal_yaw -= RANDOM_LONG(45, 60);
									
									BotFixIdealYaw(pEdict);
									
									pBot->f_move_speed = 0;  // don't move while turning
									pBot->f_dont_avoid_wall_time = gpGlobals->time + 1.0;
								}
								
								pBot->f_wall_on_right = 0;	// reset wall detect time
							}
						}
					}
					
					// check if bot is about to hit a wall.  TraceResult gets returned
					if ((pBot->f_dont_avoid_wall_time <= gpGlobals->time) &&
						BotCantMoveForward( pBot, &tr ))
					{
						// ADD LATER
						// need to check if bot can jump up or duck under here...
						// ADD LATER
						
						BotTurnAtWall( pBot, &tr );
					}
				}
				
				// check if bot is on a ladder and has been on a ladder for
				// more than 5 seconds...
				if ((pEdict->v.movetype == MOVETYPE_FLY) &&
					(pBot->f_start_use_ladder_time > 0.0) &&
					((pBot->f_start_use_ladder_time + 5.0) <= gpGlobals->time))
				{
					// bot is stuck on a ladder...
					
					BotRandomTurn(pBot);
					
					// don't look for items for 2 seconds
					pBot->f_find_item = gpGlobals->time + 2.0;
					
					pBot->f_start_use_ladder_time = 0.0;  // reset start ladder time
				}
				
				// check if the bot hasn't moved much since the last location
				// (and NOT on a ladder since ladder stuck handled elsewhere)
				// (don't check for stuck if f_dont_check_stuck in the future)
				if ((moved_distance <= 1.0) && (pBot->prev_speed >= 1.0) &&
					(pEdict->v.movetype != MOVETYPE_FLY) &&
					(pBot->f_dont_check_stuck < gpGlobals->time))
				{
					// the bot must be stuck!
					
					pBot->f_dont_avoid_wall_time = gpGlobals->time + 1.0;
					pBot->f_look_for_waypoint_time = gpGlobals->time + 1.0;
					
					if (BotCanJumpUp( pBot, &bCrouchJump ))  // can the bot jump onto something?
					{
						if ((pBot->f_jump_time + 2.0) <= gpGlobals->time)
						{
							pBot->f_jump_time = gpGlobals->time;
							pEdict->v.button |= IN_JUMP;  // jump up and move forward

							if (bCrouchJump)
							{
								pBot->f_delay_duck_time = gpGlobals->time + 0.1;
								pBot->f_do_duck_time = pBot->f_delay_duck_time + 0.4;
							}
						}
						else
						{
							// bot already tried jumping less than two seconds ago, just turn
							BotRandomTurn(pBot);
						}
					}
					else if (BotCanDuckUnder( pBot ))  // can the bot duck under something?
					{
						pEdict->v.button |= IN_DUCK;  // duck down and move forward
					}
					else
					{
						BotRandomTurn(pBot);
						
						// is the bot trying to get to an item?...
						if (pBot->pBotPickupItem != NULL)
						{
							// don't look for items for a while since the bot
							// could be stuck trying to get to an item
							pBot->f_find_item = gpGlobals->time + 0.5;
						}
					}
				}
				/* don't pause at all!
				// should the bot pause for a while here?
				// (don't pause on ladders or while being "used"...
				if ((RANDOM_LONG(1, 1000) <= pause_frequency[pBot->bot_skill]) &&
					(pEdict->v.movetype != MOVETYPE_FLY) &&
					(pBot->pBotUser == NULL))
				{
					// set the time that the bot will stop "pausing"
					pBot->f_pause_time = gpGlobals->time +
						RANDOM_FLOAT(pause_time[pBot->bot_skill][0],
						pause_time[pBot->bot_skill][1]);
				}
				*/
			}
		}
	}

	// duck for duration of duck time
	if (pBot->f_do_duck_time > gpGlobals->time && pBot->f_delay_duck_time < gpGlobals->time)
		pEdict->v.button |= IN_DUCK;

	// duck for duration of duck time
	if (pBot->f_do_doublejump_time > gpGlobals->time && pBot->f_delay_doublejump_time < gpGlobals->time)
		pEdict->v.button |= IN_JUMP;

	if (pBot->pBotEnemy == NULL && pBot->f_switch_weapon_time < gpGlobals->time)
	{	// try to select our best weapon
		pBot->f_switch_weapon_time = gpGlobals->time + 1.0;
		MAKE_VECTORS( pEdict->v.v_angle );
		BotFireWeapon((pEdict->v.origin + gpGlobals->v_forward * 256) - pEdict->v.origin, pBot, 0, true);
		//SERVER_PRINT( "Weapon switched!");
	}

	// check if bot should look for items now or not...
	if (b_botfinditem && pBot->f_find_item < gpGlobals->time)
	{
		BotFindItem( pBot );  // see if there are any visible items
		if (pBot->f_find_item < gpGlobals->time)
			pBot->f_find_item = gpGlobals->time + 1.0;  // wait at least 1 second before looking again
	}

	// If BotFindItem queued a strictly-better rune as our pickup target,
	// drop our current rune just before contact so we can swap on touch.
	BotMaybeDropRuneForSwap( pBot );

	// Per-frame grappling-hook safety (timeout / target-invalid / anti-stuck).
	BotMaybeReleaseHook( pBot );

	if ((pBot->f_role_check < gpGlobals->time) && (!pBot->b_role_locked))
	{	// redo our role every 5 seconds
		pBot->f_role_check = gpGlobals->time + 5.0;
		BotCheckRole(pBot);
	}

	// look for dangers
	if (pBot->f_assess_grenade_time < gpGlobals->time)
	{
		pBot->f_assess_grenade_time = gpGlobals->time + 0.2;
		BotAssessGrenades(pBot);
	}

	// Per-frame napalm-pool steering. Runs every tick (not throttled) because
	// the 0.2s BotAssessGrenades cadence + the old 0.3s f_ignore_wpt_time in
	// BotEvadeBioThreat was too short to keep a bot from walking straight
	// through a pool the moment waypoint navigation resumed. This helper
	// installs a tangent avoid_dir via the existing pAvoid mechanism.
	BotAvoidNapalmPools(pBot);

	// should we be going after this goal?
	if (pBot->f_evaluate_goal_time <= gpGlobals->time)
	{
		pBot->f_evaluate_goal_time = gpGlobals->time + 2.0;
		BotEvaluateGoal(pBot);
	}

	if (pBot->curr_waypoint_index != -1)  // does the bot have a waypoint?
	{
		// check if the next waypoint is a door waypoint...
		if (waypoints[pBot->curr_waypoint_index].flags & W_FL_DOOR)
		{
			pBot->f_move_speed = pBot->f_max_speed / 3;	// slow down for doors
		}

		if (waypoints[pBot->curr_waypoint_index].flags & W_FL_LIFT)
		{
			//pBot->f_move_speed = pBot->f_max_speed / 3;
			pEdict->v.button |= IN_USE;
		}
		
		// check if the next waypoint is a ladder waypoint...
		if (waypoints[pBot->curr_waypoint_index].flags & W_FL_LADDER)
		{
			if (waypoints[pBot->curr_waypoint_index].origin.z > pEdict->v.origin.z)
			{
				pBot->ladder_dir = LADDER_UP;
				pBot->f_dont_check_stuck = gpGlobals->time + 1.0;
			}
			else if (waypoints[pBot->curr_waypoint_index].origin.z < pEdict->v.origin.z)
			{
				pBot->ladder_dir = LADDER_DOWN;
				pBot->f_dont_check_stuck = gpGlobals->time + 1.0;
			}
			else
			{
				pBot->ladder_dir = LADDER_UNKNOWN;
				pBot->f_dont_check_stuck = gpGlobals->time + 1.0;
			}
		}
		
		// check if the next waypoint is a crouch waypoint...
		if (waypoints[pBot->curr_waypoint_index].flags & W_FL_CROUCH &&
			!(waypoints[pBot->curr_waypoint_index].flags & W_FL_DUCKJUMP))
			pEdict->v.button |= IN_DUCK;  // duck down while moving forward
		
		// check if the waypoint is a sniper waypoint AND
		// bot isn't currently aiming at an ememy...
		if ((waypoints[pBot->waypoint_goal].flags & W_FL_SNIPER) &&
			(waypoints[pBot->curr_waypoint_index].flags & W_FL_SNIPER) &&
			(pBot->pBotEnemy == NULL))
		{
			{
				// check if it's time to adjust aim yet...
				if (pBot->f_sniper_aim_time <= gpGlobals->time)
				{
					int aim_index;
					
					aim_index = WaypointFindNearestAiming(waypoints[pBot->curr_waypoint_index].origin);
					
					if (aim_index != -1)
					{
						Vector v_aim = waypoints[aim_index].origin - waypoints[pBot->curr_waypoint_index].origin;
						
						Vector aim_angles = UTIL_VecToAngles( v_aim );
						
						aim_angles.y += RANDOM_LONG(0, 30) - 15;
						
						pEdict->v.ideal_yaw = aim_angles.y;
						
						BotFixIdealYaw(pEdict);
					}
					
					// don't adjust aim again until after a few seconds...
					pBot->f_sniper_aim_time = gpGlobals->time + RANDOM_FLOAT(3.0, 5.0);
				}
			}
		}
	}
	// someone shot at us, take a look over there (sound also uses this code)
	if ((pBot->pBotEnemy == NULL) && (pBot->f_dmg_time >= gpGlobals->time))
	{
		Vector v_direction = pBot->dmg_origin - pEdict->v.origin;
		Vector v_angles = UTIL_VecToAngles(v_direction);
	
		// if the bot is NOT on a ladder, change the yaw...
		if (pEdict->v.movetype != MOVETYPE_FLY)
		{
			pEdict->v.idealpitch = -v_angles.x;
			BotFixIdealPitch(pEdict);
			
			pEdict->v.ideal_yaw = v_angles.y;
			BotFixIdealYaw(pEdict);
		}
	}

	// always forget goal
	// Cold Skulls / KTS / CtC / CTF / Arena / Cold Spot / Busters / Horde / Loot:
	// v_goal is refreshed every tick by the pre-scan and the mode's Think
	// function — don't wipe it here or the movement block will never see the
	// target and the bot follows waypoints instead.
	if (is_gameplay != GAME_COLDSKULL && is_gameplay != GAME_KTS && is_gameplay != GAME_CTC && is_gameplay != GAME_CTF && is_gameplay != GAME_ARENA && is_gameplay != GAME_COLDSPOT && is_gameplay != GAME_BUSTERS && is_gameplay != GAME_HORDE && is_gameplay != GAME_LOOT && is_gameplay != GAME_PROPHUNT && is_gameplay != GAME_LMS)
		pBot->v_goal = g_vecZero;
	// is our goal ent still around?
	if (pBot->pGoalEnt != NULL)
	{
		if (FStrEq(STRING(pBot->pGoalEnt->v.classname), "monster_scientist") && !IsAlive(pBot->pGoalEnt))
			pBot->pGoalEnt = NULL;
		if (pBot->pGoalEnt && pBot->pGoalEnt->v.effects & EF_NODRAW)
			pBot->pGoalEnt = NULL;

		if (pBot->pGoalEnt == NULL)
		{	// reset our goal point and current waypoint index
			pBot->f_waypoint_goal_time = gpGlobals->time;
			pBot->waypoint_goal = pBot->curr_waypoint_index = -1;
		}
	}
	// our goal vector is who/where we're defending
	if ((pBot->role == ROLE_DEFEND && !pBot->b_defend_patrol) ||
		(pBot->role == ROLE_ATTACK))
	{	// defend entity?
		if (pBot->pGoalEnt != NULL)
		{
			pBot->v_goal = UTIL_GetOrigin(pBot->pGoalEnt);
			// if we're defending an ally or defending a dropped sci/rsrc, our goal proximity
			// should be 128
			if ((pBot->role == ROLE_ATTACK && pBot->subrole == ROLE_SUB_DEF_ALLY) ||
				(pBot->role == ROLE_DEFEND && (pBot->subrole == ROLE_SUB_DEF_SCIS ||
				pBot->subrole == ROLE_SUB_DEF_RSRC) && IsCarryEnt(pBot->pGoalEnt)))
				pBot->f_goal_proximity = 128.0;
			else
				pBot->f_goal_proximity = 0.0;

			if (!pBot->pBotEnemy)
			{
				// get our distance to the goal ent (if we have one)
				Vector vecOrigin;
				float flGoalDist = 9999;
				
				vecOrigin = UTIL_GetOrigin(pBot->pGoalEnt);
				
				flGoalDist = (vecOrigin - pEdict->v.origin).Length();			
				// do a random turn if we're defending an ally or carry sci/rsrc and are close enough and
				// not climbing a ladder
				if (pBot->f_random_turn_time <= gpGlobals->time && flGoalDist <= pBot->f_goal_proximity &&
					pEdict->v.movetype != MOVETYPE_FLY && ((pBot->role == ROLE_ATTACK &&
					pBot->subrole == ROLE_SUB_DEF_ALLY) || (pBot->role == ROLE_DEFEND &&
					(pBot->subrole == ROLE_SUB_DEF_RSRC || pBot->subrole == ROLE_SUB_DEF_SCIS) &&
					!pBot->pGoalEnt->v.aiment && IsCarryEnt(pBot->pGoalEnt))))
				{
					pBot->f_random_turn_time = gpGlobals->time + RANDOM_FLOAT(1.0, 3.0);
					pBot->pEdict->v.ideal_yaw = RANDOM_LONG(-180, 180);
					BotFixIdealYaw(pEdict);
				}
				// look at our goal ent if we're supposed to be defending a carry sci/rsrc that's being carried
				// so the bot sees the enemy carrying it
				else if (pBot->role == ROLE_DEFEND && pBot->pGoalEnt->v.aiment &&
					(pBot->subrole == ROLE_SUB_DEF_RSRC || pBot->subrole == ROLE_SUB_DEF_SCIS) &&
					IsCarryEnt(pBot->pGoalEnt))
				{
					Vector v_direction = vecOrigin - pEdict->v.origin;
					Vector v_angles = UTIL_VecToAngles(v_direction);
				
					// if the bot is NOT on a ladder, change the yaw...
					if (pEdict->v.movetype != MOVETYPE_FLY)
					{
						pEdict->v.idealpitch = -v_angles.x;
						BotFixIdealPitch(pEdict);
						
						pEdict->v.ideal_yaw = v_angles.y;
						BotFixIdealYaw(pEdict);
					}					
				}

				// are we defending another player?
				if (pBot->role == ROLE_ATTACK && pBot->subrole == ROLE_SUB_DEF_ALLY)
				{	// if they're attacking, look toward that position
					if (pBot->pGoalEnt->v.button & IN_ATTACK || pBot->pGoalEnt->v.button & IN_ATTACK2)
					{
						TraceResult tr;
						MAKE_VECTORS( pBot->pGoalEnt->v.v_angle );

						vecOrigin = pBot->pGoalEnt->v.origin + pBot->pGoalEnt->v.view_ofs;
						UTIL_TraceLine( vecOrigin, vecOrigin + gpGlobals->v_forward * 8192,
							dont_ignore_monsters, pBot->pGoalEnt, &tr);

						pBot->dmg_origin = tr.vecEndPos;
						pBot->f_dmg_time = gpGlobals->time + 1.0;
					}
				}
			}
		}
		
		// defend vector?
		if (pBot->v_defend != g_vecZero)
		{
			pBot->v_goal = pBot->v_defend;
			/*if (pBot->role == ROLE_ATTACK && pBot->subrole == ROLE_SUB_DEF_ALLY)
				pBot->f_goal_proximity = 32.0;
			else
				pBot->f_goal_proximity = 0.0;*/
		}
		
	}

	if (pBot->f_avoid_time <= gpGlobals->time && !pBot->pAvoid)
	{
		pBot->f_avoid_time = gpGlobals->time + 0.1;
		// avoid contact
//		if (mod_id != SI_DLL)
			BotAvoidContact(pBot);
	}
	// dodge crabs
	// we do this check every frame because
	// crabs are so fast, and dodging them is a top priority
	if (mod_id == CRABBED_DLL)
		BotDodgeCrabs(pBot);

	// only try to avoid for so long
	if (pBot->pAvoid && pBot->f_do_avoid_time <= gpGlobals->time)
	{
		pBot->avoid_dir = g_vecZero;
		pBot->pAvoid = NULL;
	}
/*
	// head toward a waypoint if they're in the level, we have one, and aren't trying to get an item
	if(pBot->f_look_for_waypoint_time <= gpGlobals->time && !found_waypoint)
	{
		found_waypoint = BotHeadTowardWaypoint(pBot);
	}
*/
	if (((pBot->curr_waypoint_index != -1) || (pBot->avoid_dir != g_vecZero) || (pBot->v_goal != g_vecZero))
		&& (pBot->f_ignore_wpt_time < gpGlobals->time) && (pEdict->v.movetype != MOVETYPE_FLY))
	{
		bool bGoGoal = false;
		if (pBot->v_goal != g_vecZero)
		{
			float goalDist = (pBot->v_goal - pEdict->v.origin).Length();
			// KTS dribbling: direct-steer toward the enemy goal.
			// For close range (< 300u) skip FVisible — the kts_goal trigger
			// volume origin can sit at floor level causing the eye-to-ground
			// trace to clip geometry, which would leave bGoGoal false and
			// make the bot follow waypoints instead of running into the goal.
			// For far goals, still require FVisible to avoid wall-walking.
			bool ktsDirectSteer = (is_gameplay == GAME_KTS && pBot->b_kts_has_ball
				&& ((pBot->v_goal - pEdict->v.origin).Length() < 300.0f
					|| FVisible(pBot->v_goal, pEdict)));
			// KTS ball-chasing: when the ball is loose, direct-steer toward it.
			// For close balls (< 300u) skip FVisible — the ball sits at floor
			// level causing the eye-to-ground trace to clip geometry, which
			// would leave bGoGoal false and create a yaw/direction mismatch
			// (bot faces ball but direction points at waypoint → cos(dgrad) ≈ 0
			// → zero forward speed → bot stalls).
			// For far balls, still require FVisible to avoid wall-walking.
			bool ktsBallChase = (is_gameplay == GAME_KTS && !pBot->b_kts_has_ball
				&& pBot->v_goal != g_vecZero
				&& ((pBot->v_goal - pEdict->v.origin).Length() < 300.0f
					|| FVisible(pBot->v_goal, pEdict)));
			// Cold Skulls: direct-steer toward the target skull.
			// For close skulls (< 300u) skip FVisible — the skull is
			// magnetising toward the bot and its origin can sit at floor
			// level causing the eye-to-ground trace to clip geometry.
			// For far skulls, still require FVisible to avoid wall-walking.
			bool skullChase = (is_gameplay == GAME_COLDSKULL
				&& pBot->v_goal != g_vecZero
				&& ((pBot->v_goal - pEdict->v.origin).Length() < 300.0f
					|| FVisible(pBot->v_goal, pEdict)));
			// CtC: direct-steer toward the chumtoad objective only when
			// locally actionable.  Otherwise keep waypoint routing.
			// This avoids rapid waypoint/direct-steer toggling when chasing
			// unseen holders/toads through walls and corridors.
			bool ctcChase = false;
			if (is_gameplay == GAME_CTC && pBot->v_goal != g_vecZero)
			{
				float ctcDist = (pBot->v_goal - pEdict->v.origin).Length();

				if (pBot->b_ctc_has_chumtoad)
				{
					// Carrier escape vectors are synthetic and should be followed directly.
					ctcChase = true;
					pBot->f_ctc_direct_chase_until = gpGlobals->time + 0.25f;
				}
				else
				{
					bool ctcClose = (ctcDist < 128.0f);
					bool ctcVisible = ctcClose ? true : FVisible(pBot->v_goal, pEdict);
					bool ctcOrganic = (ctcDist < 450.0f && ctcVisible);

					if (ctcClose || ctcOrganic)
					{
						ctcChase = true;
						pBot->f_ctc_direct_chase_until = gpGlobals->time + 0.40f;
					}
					else if (pBot->f_ctc_direct_chase_until > gpGlobals->time
						&& ctcDist < 224.0f)
					{
						// Brief hysteresis near the objective smooths LOS jitter.
						ctcChase = true;
					}
				}
			}
			// CTF: direct-steer toward the flag/base objective.
			// Two tiers: visible within 500u (safe approach), or
			// very close (< 128u) regardless of visibility so the
			// bot doesn't stall at the last waypoint.
			bool ctfChase = false;
			if (is_gameplay == GAME_CTF && pBot->v_goal != g_vecZero)
			{
				float ctfDist = (pBot->v_goal - pEdict->v.origin).Length();
				if (ctfDist < 128.0f)
					ctfChase = true;
				else if (ctfDist < 500.0f && FVisible(pBot->v_goal, pEdict))
					ctfChase = true;
			}
			// Arena: direct-steer toward the opponent only at close range.
			// At longer distances, rely on waypoint routing — FVisible
			// can pass through windows/gaps the bot can't walk through.
			bool arenaChase = false;
			if (is_gameplay == GAME_ARENA && pBot->v_goal != g_vecZero)
			{
				float arenaDist = (pBot->v_goal - pEdict->v.origin).Length();
				if (arenaDist < 300.0f)
					arenaChase = true;
				else if (arenaDist < 500.0f && FVisible(pBot->v_goal, pEdict))
					arenaChase = true;
			}
			// Cold Spot: direct-steer toward the scoring zone on final
			// approach.  Two tiers mirror CTF: very close regardless of
			// visibility (< 128u) so bots don't stall at the last waypoint
			// inside the zone, and visible approach up to 500u.
			bool coldspotChase = false;
			if (is_gameplay == GAME_COLDSPOT && pBot->v_goal != g_vecZero)
			{
				float csDist = (pBot->v_goal - pEdict->v.origin).Length();
				if (csDist < 128.0f)
					coldspotChase = true;
				else if (csDist < 500.0f && FVisible(pBot->v_goal, pEdict))
					coldspotChase = true;
			}
			// LMS: direct-steer toward the per-role safe-zone target on final
			// approach.  Same two-tier gating as Cold Spot, slightly larger
			// visible-range tier (LMS_DIRECT_STEER = 400u) for the open
			// shrinking-zone geometry.
			bool lmsChase = false;
			if (is_gameplay == GAME_LMS && pBot->v_goal != g_vecZero)
			{
				float lmsDist = (pBot->v_goal - pEdict->v.origin).Length();
				if (lmsDist < 128.0f)
					lmsChase = true;
				else if (lmsDist < 400.0f && FVisible(pBot->v_goal, pEdict))
					lmsChase = true;
			}
			// Busters: direct-steer toward egon weaponbox or Buster at close range.
			bool bustersChase = (is_gameplay == GAME_BUSTERS
				&& pBot->v_goal != g_vecZero
				&& ((pBot->v_goal - pEdict->v.origin).Length() < 300.0f
					|| FVisible(pBot->v_goal, pEdict)));
			// Horde: direct-steer toward picked monster on final approach so
			// bots commit to the target instead of stalling at the last
			// waypoint.  Mirrors CTF/ColdSpot two-tier gating.
			bool hordeChase = false;
			if (is_gameplay == GAME_HORDE && pBot->v_goal != g_vecZero)
			{
				float hDist = (pBot->v_goal - pEdict->v.origin).Length();
				if (hDist < 128.0f)
					hordeChase = true;
				else if (hDist < 500.0f && FVisible(pBot->v_goal, pEdict))
					hordeChase = true;
			}
			// Loot: direct-steer toward the role-driven target (loot_goal,
			// loot_entity, holder, or nearest loot_crate).  Two-tier gating
			// matches CTF/ColdSpot — close-range commits regardless of LoS,
			// mid-range needs FVisible to avoid wall-walking.
			bool lootChase = false;
			if (is_gameplay == GAME_LOOT && pBot->v_goal != g_vecZero)
			{
				float lDist = (pBot->v_goal - pEdict->v.origin).Length();
				if (lDist < 128.0f)
					lootChase = true;
				else if (lDist < 500.0f && FVisible(pBot->v_goal, pEdict))
					lootChase = true;
			}
			if (ktsDirectSteer || ktsBallChase || skullChase || ctcChase || ctfChase || arenaChase || coldspotChase || lmsChase || bustersChase || hordeChase || lootChase)
				bGoGoal = true;
			else if (goalDist < 256 && FVisible(pBot->v_goal, pEdict))
				bGoGoal = true;
		}

		Vector direction;

		if (num_waypoints != 0 && pBot->curr_waypoint_index != -1 && (pBot->pBotPickupItem == NULL || 
			(pBot->pBotPickupItem && pBot->item_waypoint > -1)) &&
			pBot->avoid_dir == g_vecZero && !bGoGoal)
		{	
			direction = waypoints[pBot->curr_waypoint_index].origin - pEdict->v.origin;
		}
		else if (pBot->pBotPickupItem != NULL && pBot->avoid_dir == g_vecZero && !bGoGoal &&
			pBot->item_waypoint == -1)
		{	// head toward item instead
			direction = UTIL_GetOrigin(pBot->pBotPickupItem) - pEdict->v.origin;
		}
		else if (pBot->v_goal != g_vecZero && bGoGoal && pBot->avoid_dir == g_vecZero)
		{	// go toward our goal
			direction = pBot->v_goal - pEdict->v.origin;
		}
		else if (pBot->avoid_dir != g_vecZero)
		{	// go toward our avoidance direction
			direction = (pEdict->v.origin + pBot->avoid_dir * 64) - pEdict->v.origin;
		}
		// update the direction we're currently traveling
		pBot->v_curr_direction = direction;
		// little bit of triangle math here
		double dgrad;
		Vector v;
			
		v = UTIL_VecToAngles(direction);
		v.y = v.y + 180;
		if (v.y > 180)
			v.y -= 360;
		if (v.y < -180)
			v.y += 360;
		// get the difference between our goal and current angles
		dgrad = (double)(v.y);
		dgrad = dgrad - (double)(pEdict->v.v_angle.y);
		dgrad = dgrad + 180;
		// wrap fix
		if (dgrad > 180)
			dgrad -= 360;
		if (dgrad < -180)
			dgrad += 360;
		// radians
		dgrad = dgrad * pi;
		dgrad = dgrad / 180;
		// send our movement toward our goal
		pBot->f_move_speed = (pBot->f_max_speed) * (cos(dgrad));
		pBot->f_strafe_speed = -(pBot->f_max_speed) * (sin(dgrad));
	}

	// Arena: apply movement variation AFTER synthesis (runs in both combat and seek phases)
	if (is_gameplay == GAME_ARENA)
	{
		if (pBot->f_arena_vary_time < gpGlobals->time)
		{
			int speedRoll = RANDOM_LONG(1, 100);
			if (speedRoll <= 40)
				pBot->f_arena_speed_factor = 1.0f;
			else if (speedRoll <= 65)
				pBot->f_arena_speed_factor = 0.8f;
			else if (speedRoll <= 85)
				pBot->f_arena_speed_factor = 0.6f;
			else
			{
				pBot->f_arena_speed_factor = 1.0f;
				pEdict->v.button |= IN_JUMP; // speed burst with jump
			}
			// Tactical jump chance (~12%)
			if (RANDOM_LONG(1, 100) <= 12)
				pEdict->v.button |= IN_JUMP;
			// Next variation in 0.5-2 seconds
			pBot->f_arena_vary_time = gpGlobals->time + RANDOM_FLOAT(0.5f, 2.0f);
		}
		pBot->f_move_speed *= pBot->f_arena_speed_factor;
		pBot->f_strafe_speed *= pBot->f_arena_speed_factor;
	}

	// stop moving if we're close to our goal
	if (pBot->v_goal != g_vecZero && (pBot->v_goal - pEdict->v.origin).Length() < pBot->f_goal_proximity)
		pBot->f_move_speed = pBot->f_strafe_speed = 0;

	// are we trying to avoid a drop?
	if (pBot->f_avoid_drop_time > gpGlobals->time)
	{	// reverse direction
		pBot->f_move_speed *= -1;
		pBot->f_strafe_speed *= -1;
	}
	// is the bot "paused"? or longjumping?
	if (b_botpause || pBot->f_pause_time > gpGlobals->time || pBot->f_longjump_time > gpGlobals->time)
		pBot->f_move_speed = pBot->f_strafe_speed = 0;	// don't move while pausing
	
	// set the body angles the same way the bot is looking/aiming
	pEdict->v.angles.x = -pEdict->v.v_angle.x / 3;
	pEdict->v.angles.y = pEdict->v.v_angle.y;
	pEdict->v.angles.z = pEdict->v.v_angle.z;
	
	// save the previous speed (for checking if stuck)
	pBot->prev_speed = pBot->f_move_speed;

#ifdef _DEBUG	// must be in debug mode
	// only show lines if we're a listen server
	static float drawtime[32];
	if ((drawtime[pBot->index] < gpGlobals->time) && !(IS_DEDICATED_SERVER()))
	{
		drawtime[pBot->index-1] = gpGlobals->time + 0.2;
		if (pBot->curr_waypoint_index != -1)
			UTIL_DrawBeam(listenserver_edict, pEdict->v.origin, waypoints[pBot->curr_waypoint_index].origin, 
				1, 20, 0, 0, 255, 0, 200, 10);
		if (pBot->waypoint_goal != -1)
			UTIL_DrawBeam(listenserver_edict, pEdict->v.origin, waypoints[pBot->waypoint_goal].origin, 
				1, 20, 0, 255, 0, 0, 200, 10);
		if (pBot->pBotPickupItem)
			UTIL_DrawBeam(listenserver_edict, pEdict->v.origin, UTIL_GetOrigin(pBot->pBotPickupItem), 
				1, 20, 0, 255, 0, 255, 200, 10);
	}
#endif

	if (UTIL_MutatorEnabled(MUTATOR_TOPSYTURVY))
		pEdict->v.v_angle[2] = 180;

	// Shidden dealters must never throw their knife (IN_ATTACK2 on the
	// knife = throw, which destroys the weapon and breaks the
	// fart-then-finish loop).  Also strip IN_RELOAD: knife Reload()
	// toggles a sniper-style zoom that disrupts close-quarters aim.
	if (is_gameplay == GAME_SHIDDEN && pEdict->v.fuser4 == 1 /*SHIDDEN_DEALTER*/)
	{
		pEdict->v.button &= ~(IN_ATTACK2 | IN_RELOAD);

		// While closing in with the knife on a frozen smelter, suppress
		// off-hand melee impulses (kick 206, punch 207, slide 208, flips
		// 210-213, hurricane kick 214, force-grab 215, throw-weapon 216,
		// throw-grenade 209, swap-dual 205).  StartKick / StartPunch
		// fire DMG_KICK / DMG_PUNCH on contact which races the knife's
		// primary stab — gamerules' isOffhand check then rejects the
		// frag, so the bot bounces off the frozen target instead of
		// finishing it.  Knife is held only during the finish window
		// (PreUpdate forces fists when no smelter is frozen and after
		// the frag), so keying off the active weapon naturally re-enables
		// melee the moment we drop back to fists.
		if (pBot->current_weapon.iId == VALVE_WEAPON_KNIFE
			&& (int)pEdict->v.impulse >= 205
			&& (int)pEdict->v.impulse <= 216)
		{
			pEdict->v.impulse = 0;
		}
	}

	g_engfuncs.pfnRunPlayerMove( pEdict, pEdict->v.v_angle,
		BotClampDebugSpeed(pBot->f_move_speed * speed_mod[pBot->bot_skill]),
		BotClampDebugSpeed(pBot->f_strafe_speed * speed_mod[pBot->bot_skill]), 0, pEdict->v.button, 0, pBot->msecval);
	
	return;
}

// checks to see if any players are attacking or walking
void BotListenForFakeSound( bot_t *pBot )
{
//	ALERT(at_console, "BotListenForFakeSound\n");
	float fVolume = 1.0;
	edict_t *pEdict = pBot->pEdict;
	float distance = 10000;
	float nearest = 9999;
	bool bHearingSound = FALSE;
	bool bUsingStation = false;

	if (!pEdict || FNullEnt(pEdict))
		return;

	if (pBot->pBotPickupItem && FNullEnt(pBot->pBotPickupItem))
		pBot->pBotPickupItem = NULL;

	if (pBot->pBotPickupItem)
	{
		const char *pickupClass = STRING(pBot->pBotPickupItem->v.classname);
		bUsingStation = (FStrEq(pickupClass, "func_healthcharger") ||
			FStrEq(pickupClass, "func_recharge"));
	}

	for (int i = 1; i <= gpGlobals->maxClients; i++)
	{
		edict_t *pPlayer = INDEXENT(i);
					
		// skip invalid players and skip self
		if ((pPlayer) && (!pPlayer->free) && (pPlayer != pEdict) && (pPlayer->v.flags & FL_CLIENT))
		{	// skip humans if observer mode is on
			if (b_observer_mode && !(pPlayer->v.flags & FL_FAKECLIENT))
				continue;

			// Skip corpses.  A freshly killed player keeps FL_CLIENT until
			// respawn; their pev->button may still hold IN_ATTACK from the
			// death frame and the corpse glides with leftover velocity, so
			// without this gate the killer bot latches dmg_origin to the
			// dead body (every 0.5s refresh) and pegs its pitch to the
			// corpse for ~3s — the visible "oscillating pitch then resume".
			if (!IsAlive(pPlayer))
				continue;

			// is the player attacking?
			distance = (pPlayer->v.origin - pEdict->v.origin).Length();

			if ((pPlayer->v.button & IN_ATTACK) && (distance < nearest))
			{
				bHearingSound = TRUE;
				nearest = distance;
			}
			// is the player moving and in water or on ground?
			if (((pPlayer->v.velocity).Length2D() > 220.0) &&
				(pPlayer->v.waterlevel > 0 || pPlayer->v.flags & FL_ONGROUND) &&
				(distance < nearest))
			{
				bHearingSound = TRUE;
				nearest = distance;	
			}

			// we're looking at something else right now
			if (pBot->f_dmg_time >= gpGlobals->time)
			{
				float dmg_distance = (pBot->dmg_origin - pEdict->v.origin).Length();
				if (dmg_distance < distance) // forget this sound if we're interested in something closer
					distance = 9999;
			}
			// are we close enough to hear this sound?
			if (distance < (pBot->f_sound_sensitivity * fVolume) && bHearingSound)
			{
				bHearingSound = FALSE;
				if (pBot->pBotEnemy == NULL && pPlayer != pEdict && pPlayer->v.owner != pEdict &&
					UTIL_GetTeam(pEdict) != UTIL_GetTeam(pPlayer) && !bUsingStation)
				{
					if (b_chat_debug && pPlayer)
					{
						sprintf(pBot->debugchat, "I can hear %s!\n", STRING(pPlayer->v.netname));
						UTIL_HostSay(pBot->pEdict, 0, pBot->debugchat);
					}
					// just use dmg time, does the same thing
					pBot->dmg_origin = pPlayer->v.origin;
					pBot->f_dmg_time = gpGlobals->time + 1.0;
				}
			}
		}
	}	
}

// Whenever a sound is made, loop through all bots and see who can hear it
void BotListenForSound(edict_t *pEntity, const char *pszSample, float fVolume)
{
//	ALERT(at_console, "BotListenForSound\n");
	edict_t *pEdict;
	bot_t *pBot;
	int bot_index = 0;

	if (!pEntity || FNullEnt(pEntity))
		return;

	// Ignore sound "emitted" by a corpse — the killed player's edict
	// stays around with leftover velocity and (sometimes) IN_ATTACK
	// from the death frame, which would otherwise refresh dmg_origin
	// on every nearby bot and lock their pitch to the corpse.
	if ((pEntity->v.flags & FL_CLIENT) && !IsAlive(pEntity))
		return;

	float distance;

	for (bot_index = 0; bot_index < 32; bot_index++)
	{	// validate bot
		pBot = &bots[bot_index];
		if (pBot && pBot->is_used)
		{
			pEdict = pBot->pEdict;
			if (!pEdict || FNullEnt(pEdict))
				continue;

			if (pBot->pBotPickupItem && FNullEnt(pBot->pBotPickupItem))
				pBot->pBotPickupItem = NULL;

			bool bUsingStation = false;
			if (pBot->pBotPickupItem)
			{
				const char *pickupClass = STRING(pBot->pBotPickupItem->v.classname);
				bUsingStation = (FStrEq(pickupClass, "func_healthcharger") ||
					FStrEq(pickupClass, "func_recharge"));
			}

			// get our distance
			distance = (pEntity->v.origin - pEdict->v.origin).Length();
			// we're looking at something else right now
			if (pBot->f_dmg_time >= gpGlobals->time)
			{
				float dmg_distance = (pBot->dmg_origin - pEdict->v.origin).Length();
				if (dmg_distance < distance) // forget this sound if we're interested in something closer
					distance = 9999;
			}
			// are we close enough to hear this sound?
			if (distance < (pBot->f_sound_sensitivity * fVolume) && !bUsingStation)
			{
				int botTeam = UTIL_GetTeam(pEdict);
				bool shouldReactToSource = TRUE;
				// Only apply team filtering to client emitters. Non-client/world
				// emitters should still be heard.
				if (pEntity->v.flags & FL_CLIENT)
					shouldReactToSource = (botTeam != UTIL_GetTeam(pEntity));

				if (pBot->pBotEnemy == NULL && pEntity != pEdict && pEntity->v.owner != pEdict &&
					shouldReactToSource)
				{
					// just use dmg time, does the same thing
					pBot->dmg_origin = pEntity->v.origin;
					pBot->f_dmg_time = gpGlobals->time + 1.0;

					if (b_chat_debug && pBot)
					{
						sprintf(pBot->debugchat, "I heard %s\n", pBot->name);
						UTIL_HostSay(pBot->pEdict, 0, pBot->debugchat);
					}
				}
			}
		}
	}
}
