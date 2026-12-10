/**
 *    Name:        projection.c
 *    Description: where the game's state is put back into the original's memory for the state's hash: the code addresses the C keeps as function numbers, and the variables kept in the host's memory
 *    Version:     0.1.0
 *    Created:     12-10-2026
 *    Modified:    24-11-2026
 *    Author:      Sebastian Toyos
 *
 *    OutRunners (arcade, Sega System Multi 32): the game's V70 program decompiled into C by
 *    tools/decompile.py, with the names of symbols.txt.
 */

#include "game.h"

/* the code calls through memory slots and interrupts can reach, by address */
const game_code_entry game_code[] =
{
	{ 0x0006B0u, call_second_task },
	{ 0x000EA4u, isdn_status_update },
	{ 0x0010EBu, bar_picture_bar_start },
	{ 0x001141u, bar_picture_bar_fly },
	{ 0x0011ABu, bar_picture_bar_draw },
	{ 0x001687u, car_presentation_update },
	{ 0x001894u, staff_credits_code_start },
	{ 0x0018A4u, staff_credits_code_watch },
	{ 0x0018E5u, staff_credits_code_show },
	{ 0x0018FEu, staff_credits_code_done },
	{ 0x001980u, car_name_start },
	{ 0x0019C0u, car_name_letter_update },
	{ 0x001EC2u, name_entry_update },
	{ 0x002204u, name_entry_letter_update },
	{ 0x0022F7u, name_entry_lcd_update },
	{ 0x002379u, name_entry_car_update },
	{ 0x0023C6u, name_entry_drivers_update },
	{ 0x002416u, name_entry_course_name_update },
	{ 0x00247Au, ranking_update },
	{ 0x00254Du, ranking_background_update },
	{ 0x002612u, ranking_title_left_update },
	{ 0x00265Fu, ranking_title_right_update },
	{ 0x0026ADu, ranking_course_banner_update },
	{ 0x00270Cu, ranking_record_start },
	{ 0x00278Eu, ranking_record_character_update },
	{ 0x002870u, ranking_record_car_update },
	{ 0x002933u, passing_traffic_start },
	{ 0x002952u, passing_traffic_update },
	{ 0x002998u, passing_car_update },
	{ 0x003520u, route_map_update },
	{ 0x003E1Bu, route_map_car_update },
	{ 0x003F27u, route_map_sign_update },
	{ 0x004056u, route_map_landmark_update },
	{ 0x004152u, stage_result_line_draw },
	{ 0x004240u, route_map_leg_show },
	{ 0x004421u, route_map_leg_car_show },
	{ 0x00457Du, route_map_checkpoint_show },
	{ 0x00463Cu, route_map_direction_sign_show },
	{ 0x0046BBu, route_map_wait_banner_show },
	{ 0x004771u, game_over_banner_show },
	{ 0x005030u, car_select_start },
	{ 0x00503Du, car_select_run },
	{ 0x005526u, car_attendant_run },
	{ 0x0056B4u, turntable_car_show },
	{ 0x005762u, turntable_scenery_show },
	{ 0x005862u, welcome_letter_start },
	{ 0x005883u, welcome_letter_show },
	{ 0x005908u, select_car_heading_show },
	{ 0x0059B8u, select_instruction_show },
	{ 0x005A1Du, transmission_choice_run },
	{ 0x005B45u, automatic_panel_show },
	{ 0x005BD6u, manual_panel_show },
	{ 0x005C71u, transmission_label_start_automatic },
	{ 0x005CA4u, transmission_label_start_manual },
	{ 0x005CE5u, transmission_label_follow },
	{ 0x005D14u, driver_couple_start },
	{ 0x005D5Cu, car_caption_show },
	{ 0x005E10u, car_gears_caption_show },
	{ 0x005EB4u, waiting_banner_show },
	{ 0x005F51u, car_select_entries_run },
	{ 0x006070u, choice_flag_start },
	{ 0x0060B1u, choice_flag_follow },
	{ 0x006105u, stacked_choice_flag_start },
	{ 0x00613Fu, stacked_choice_flag_follow },
	{ 0x006173u, choice_flag_number_start },
	{ 0x0061A2u, choice_flag_number_follow },
	{ 0x006356u, entry_countdown_start },
	{ 0x0063F9u, entry_countdown_count },
	{ 0x006463u, entry_countdown_done },
	{ 0x0064E2u, entry_banner_start },
	{ 0x006514u, entry_banner_blink },
	{ 0x00652Au, entry_car_ring_start },
	{ 0x006560u, entry_car_ring_draw },
	{ 0x00660Fu, entry_traffic_run },
	{ 0x00664Eu, entry_traffic_car_drive },
	{ 0x006EF0u, player_car_update },
	{ 0x007C36u, rival_warning_update },
	{ 0x007C9Eu, rival_alarm_update },
	{ 0x009590u, race_cars_start },
	{ 0x00974Cu, race_car_draw },
	{ 0x00AB24u, distance_offset_from_x },
	{ 0x00AB36u, distance_offset_from_z },
	{ 0x00BFC1u, rev_meter_update },
	{ 0x00C017u, speedometer_update },
	{ 0x00C0C6u, speed_unit_update },
	{ 0x00C10Du, gear_indicator_update },
	{ 0x00C231u, shift_up_hint_update },
	{ 0x00C2ACu, place_count_update },
	{ 0x00C342u, place_number_update },
	{ 0x00C43Eu, lap_timer_update },
	{ 0x00C553u, stage_indicator_start },
	{ 0x00C585u, stage_indicator_draw },
	{ 0x00C59Cu, start_message_update },
	{ 0x00C65Fu, time_left_display_update },
	{ 0x00C7ECu, extend_time_message_start },
	{ 0x00C857u, extend_time_message_blink },
	{ 0x00C873u, stage_entry_update },
	{ 0x00C8B6u, goal_update },
	{ 0x00C9EDu, race_result_start },
	{ 0x00CA44u, race_result_hold },
	{ 0x00CA50u, race_result_verdict_start },
	{ 0x00CAA8u, race_result_verdict_blink },
	{ 0x00CABCu, branch_arrow_update },
	{ 0x00CBC0u, checkpoint_board_update },
	{ 0x00EAE4u, call_draw_object },
	{ 0x0126FCu, road_object_stream_read },
	{ 0x0127EEu, crest_clip_update },
	{ 0x01287Cu, scenery_update },
	{ 0x012906u, flashing_scenery_update },
	{ 0x0129ABu, scenery_pair_update },
	{ 0x0129F4u, overhead_scenery_update },
	{ 0x012A20u, aurora_update },
	{ 0x012ACFu, fork_sign_update },
	{ 0x012AF4u, animated_scenery_update },
	{ 0x012B84u, animated_scenery_pair_update },
	{ 0x012BAEu, road_crosser_update },
	{ 0x012CAAu, kangaroo_update },
	{ 0x012DB7u, moving_scenery_update },
	{ 0x012EA2u, swooping_helicopter_update },
	{ 0x012FBCu, start_gate_update },
	{ 0x01307Eu, start_flagman_update },
	{ 0x013104u, flagman_update },
	{ 0x0131A5u, start_balloon_update },
	{ 0x01322Du, ambient_sound_update },
	{ 0x013288u, one_shot_sound_update },
	{ 0x013296u, west_east_panel_update },
	{ 0x01333Cu, santa_sleigh_update },
	{ 0x01344Fu, goal_parade_rightward_update },
	{ 0x01351Eu, sounding_scenery_update },
	{ 0x0135CCu, goal_parade_leftward_update },
	{ 0x01369Au, goal_parade_dragon_update },
	{ 0x01376Cu, traffic_spawner_update },
	{ 0x01389Eu, traffic_car_start_convoy },
	{ 0x0138EBu, traffic_car_update },
	{ 0x013AB7u, traffic_follower_update },
	{ 0x013AD8u, pulled_vehicle_update },
	{ 0x013AF9u, traffic_stopping_car_update },
	{ 0x013B56u, traffic_figure_start_team },
	{ 0x013BA3u, traffic_figure_update },
	{ 0x013D15u, traffic_hit_sound_wait },
	{ 0x013DC4u, fork_branch_start_right },
	{ 0x013DD5u, fork_branch_start_left },
	{ 0x013DE4u, fork_branch_draw },
	{ 0x014108u, race_car_occupant_update },
	{ 0x0141F4u, rider_gesture_update },
	{ 0x014470u, race_opening_update },
	{ 0x014514u, stage_end_sounds_update },
	{ 0x01458Du, fork_camera_update },
	{ 0x014694u, race_car_start_ending },
	{ 0x014735u, goal_actor_car_start },
	{ 0x014777u, goal_actor_driver_start },
	{ 0x014782u, goal_actor_passenger_start },
	{ 0x014838u, goal_actor_start },
	{ 0x014846u, goal_actor_run },
	{ 0x016B00u, road_surface_update },
	{ 0x0171CEu, road_tiles_change_update },
	{ 0x017524u, race_background_update },
	{ 0x0178C9u, race_background_lower_animation_wait },
	{ 0x0178D5u, race_background_lower_animation_cycle },
	{ 0x01794Cu, race_background_upper_animation_wait },
	{ 0x017958u, race_background_upper_animation_cycle },
	{ 0x017BFBu, palette_cycle_update },
	{ 0x017CAAu, sunset_fade_start },
	{ 0x017D1Fu, sunset_fade_wait },
	{ 0x017DB0u, backdrop_far_update },
	{ 0x017E1Bu, backdrop_near_start },
	{ 0x017E5Bu, backdrop_near_update },
	{ 0x017EF2u, backdrop_landmark_start },
	{ 0x017F3Du, backdrop_landmark_update },
	{ 0x018050u, backdrop_flashing_update },
	{ 0x0180CBu, backdrop_translucent_start },
	{ 0x018110u, backdrop_translucent_update },
	{ 0x01854Au, race_background_fade_watch_update },
	{ 0x0185D2u, palette_fade_prepare },
	{ 0x01864Au, palette_fade_step },
	{ 0x018BA0u, lcd_race_info_start },
	{ 0x018BB2u, lcd_race_info_update },
	{ 0x018E32u, lcd_race_info_finish },
	{ 0x018E98u, lcd_race_info_paused },
	{ 0x018F74u, car_radio_start },
	{ 0x018FD3u, car_radio_wait_start },
	{ 0x018FE0u, car_radio_read_buttons },
	{ 0x01900Au, car_radio_update },
	{ 0x019322u, song_title_show },
	{ 0x019CACu, title_screen_update },
	{ 0x019E6Bu, title_car_drive },
	{ 0x019F4Cu, title_car_driver_update },
	{ 0x019F60u, title_car_passenger_update },
	{ 0x01A0E2u, title_palm_tree_update },
	{ 0x01A18Cu, title_logo_update },
	{ 0x01A29Cu, title_logo_copy_update },
	{ 0x01A329u, title_logo_car_update },
	{ 0x01A3E9u, title_logo_stripe_update },
	{ 0x01A499u, title_board_palms_update },
	{ 0x01A536u, title_seagull_fly },
	{ 0x01A672u, title_picture_draw },
	{ 0x01A6CFu, coin_prompt_update },
	{ 0x01A7C5u, coin_prompt_car_drive },
	{ 0x01A834u, coin_prompt_message_update },
	{ 0x01A8E2u, ignition_key_prompt_update },
	{ 0x01AA01u, credit_display_update },
	{ 0x01ADE8u, demo_captions_run },
	{ 0x01AE8Du, demo_caption_update },
	{ 0x01C392u, test_mode_menu },
	{ 0x01C3E6u, test_mode_menu_run },
	{ 0x01C5BAu, test_mode_menu_toggle_continue },
	{ 0x01C5DBu, test_mode_memory_test },
	{ 0x01C928u, call_test_mode_memory_test_run },
	{ 0x01CDE0u, test_mode_volume_adjustment },
	{ 0x01CE15u, call_test_mode_volume_adjustment_select },
	{ 0x01CE97u, test_mode_volume_adjustment_adjust },
	{ 0x01D111u, test_mode_input_test },
	{ 0x01D126u, call_test_mode_input_test_run },
	{ 0x01D13Bu, test_mode_input_test_release },
	{ 0x01D3E4u, test_mode_output_test },
	{ 0x01D419u, test_mode_output_test_run },
	{ 0x01D620u, test_mode_sound_test },
	{ 0x01D661u, test_mode_sound_test_run },
	{ 0x01D840u, test_mode_crt_test },
	{ 0x01D868u, call_test_mode_crt_test_bars_run },
	{ 0x01D87Au, test_mode_crt_test_grid },
	{ 0x01D88Fu, call_test_mode_crt_test_grid_run },
	{ 0x01D9F3u, test_mode_game_assignments },
	{ 0x01DA28u, test_mode_game_assignments_run },
	{ 0x01DD1Eu, test_mode_coin_assignments },
	{ 0x01DD2Bu, test_mode_coin_assignments_show },
	{ 0x01DD58u, call_test_mode_coin_assignments_run },
	{ 0x01DEFDu, test_mode_coin_assignments_manual_run },
	{ 0x01E453u, test_mode_network_assignments_start },
	{ 0x01E4BAu, test_mode_network_assignments_run },
	{ 0x01E6EBu, test_mode_bookkeeping_start },
	{ 0x01E703u, call_test_mode_bookkeeping_wait },
	{ 0x01E715u, test_mode_bookkeeping_second_page_start },
	{ 0x01E72Du, call_test_mode_bookkeeping_second_page_wait },
	{ 0x01EDC4u, test_mode_backup_data_clear_start },
	{ 0x01EDF1u, test_mode_backup_data_clear_run },
	{ 0x01EE66u, test_mode_backup_data_clear_wait },
	{ 0x01EEC1u, test_mode_exit },
	{ 0x01EEEFu, test_mode_exit_caution_wait },
	{ 0x03F500u, int_vector_40 },
	{ 0x03F794u, int_vector_41 },
	{ 0x03F7A0u, int_vector_42 },
	{ 0x03F7ACu, int_vector_43 },
	{ 0x03F830u, int_vector_44 },
};

const size_t game_code_count = 244;

/* the number of the function at a V70 address (its row of game_code, which is in address order, + 1):
   what the C keeps for an address read out of the program ROM's tables; NO_FUNCTION for an address
   no code was found at, which call_function refuses */
uint32_t function_number(uint32_t address)
{
	/* (port: an address below the first function's, such as an unused object's 0, is none; the last answer
	   for each of 256 slots is kept, as the state's projection asks the same few hundred every frame) */
	static uint32_t cached_address[256] = { 1u }, cached_number[256];
	const uint32_t slot = (address ^ address >> 8) & 255u;
	if (address < game_code[0].address)
		return NO_FUNCTION;
	if (cached_address[slot] == address)
		return cached_number[slot];
	const uint32_t rows = FUNCTION_COUNT - 1;
	uint32_t low = 0, high = rows;
	while (low < high)
	{
		const uint32_t middle = (low + high) / 2;
		if (game_code[middle].address < address)
			low = middle + 1;
		else
			high = middle;
	}
	const uint32_t number = low < rows && game_code[low].address == address ? low + 1 : NO_FUNCTION;
	cached_address[slot] = address;
	cached_number[slot] = number;
	return number;
}

/* a function's number as the original's address, for the state's hash; anything else (NO_FUNCTION
   and what records not in use or other union members hold there) as it is */
static uint32_t function_address(uint32_t number)
{
	const uint32_t rows = FUNCTION_COUNT - 1;
	if (number != NO_FUNCTION && number <= rows)
		return game_code[number - 1].address;
	return number;
}

/* and back: the address of a function as its number, anything else as it is */
static uint32_t address_function(uint32_t address)
{
	const uint32_t number = function_number(address);
	return number != NO_FUNCTION ? number : address;
}

/* the game's variables the C keeps in the host's memory (struct world), the runtime's one world's */
static struct world first_world;
struct world *world = &first_world;

/* cleared with the work RAM */
void world_clear(void)
{
	memset(world, 0, sizeof *world);
}

/* into the work RAM at their places, where the state's hash and the code that reaches memory by its
   address read them */
void world_project(void)
{
	game->waiting_task_stack = world->waiting_task_stack;
	game->vblanks_since_start = world->vblanks_since_start;
	game->debug_timer_rounds = world->debug_timer_rounds;
	game->sprite_list_buffers = world->sprite_list_buffers;
	game->sprite_lists_set_up = world->sprite_lists_set_up;
	game->single_task = world->single_task;
	game->game_frame_count = world->game_frame_count;
	game->send_video_registers = world->send_video_registers;
	game->task_swapping = world->task_swapping;
	game->second_task_waiting = world->second_task_waiting;
	game->timer_interrupts_left = world->timer_interrupts_left;
	game->vblank_counter = world->vblank_counter;
	game->cleared_on_race_over = world->cleared_on_race_over;
	for (size_t index = 0; index < 0x8; index++)
		game->car_numbers[index] = world->car_numbers[index];
	game->link_wait_frames_start = world->link_wait_frames_start;
	game->total_time_count = world->total_time_count;
	game->player_count = world->player_count;
	game->link_off = world->link_off;
	game->link_failed = world->link_failed;
	game->link_wait_frames = world->link_wait_frames;
	game->network_check_blink_counter = world->network_check_blink_counter;
	game->isdn_players_this_side = world->isdn_players_this_side;
	game->isdn_players_other_side = world->isdn_players_other_side;
	game->link_wait_count = world->link_wait_count;
	game->chute_entry_offset = world->chute_entry_offset;
	game->seat1_coin_units = world->seat1_coin_units;
	game->seat2_coin_units = world->seat2_coin_units;
	for (size_t index = 0; index < 0x2; index++)
		game->wheel_motor[index] = world->wheel_motor[index];
	game->switches = world->switches;
	game->previous_switches = world->previous_switches;
	game->switches_pressed = world->switches_pressed;
	game->switches_released = world->switches_released;
	game->second_io_chip_port_f = world->second_io_chip_port_f;
	game->seat_1_player = world->seat_1_player;
	game->seat_1_wheel = world->seat_1_wheel;
	game->seat_1_gas = world->seat_1_gas;
	game->seat_1_brake = world->seat_1_brake;
	game->seat_2_player = world->seat_2_player;
	game->seat_2_wheel = world->seat_2_wheel;
	game->seat_2_gas = world->seat_2_gas;
	game->seat_2_brake = world->seat_2_brake;
	for (size_t index = 0; index < 0x10; index++)
		game->lcd_send_buffer_1[index] = world->lcd_send_buffer_1[index];
	for (size_t index = 0; index < 0x10; index++)
		game->lcd_send_buffer_2[index] = world->lcd_send_buffer_2[index];
	game->lcd_restart_frames = world->lcd_restart_frames;
	game->lcd_send_step = world->lcd_send_step;
	game->lcd_busy = world->lcd_busy;
	game->lcd_init_step = world->lcd_init_step;
	game->test_mode_on = world->test_mode_on;
	game->test_mode_flags = world->test_mode_flags;
	game->test_mode_cursor = world->test_mode_cursor;
	game->test_mode_page_cursor = world->test_mode_page_cursor;
	game->test_mode_routine = function_address(world->test_mode_routine);
	game->test_mode_buttons = world->test_mode_buttons;
	game->test_mode_buttons_previous = world->test_mode_buttons_previous;
	game->test_mode_buttons_pressed = world->test_mode_buttons_pressed;
	game->test_mode_buttons_released = world->test_mode_buttons_released;
	game->test_mode_blink_timer = world->test_mode_blink_timer;
	game->sound_test_number_a = world->sound_test_number_a;
	game->sound_test_number_b = world->sound_test_number_b;
	game->test_mode_sound_queue_write = world->test_mode_sound_queue_write;
	game->test_mode_sound_queue_read = world->test_mode_sound_queue_read;
	for (size_t index = 0; index < 0x10; index++)
		game->test_mode_sound_queue[index] = world->test_mode_sound_queue[index];
	game->test_mode_privilege_mode = world->test_mode_privilege_mode;
	game->object_area_1.spare_object.handler = function_address(game->object_area_1.spare_object.handler);
	for (size_t index = 0; index < 0x7C; index++)
		game->object_area_1.objects[index].handler = function_address(game->object_area_1.objects[index].handler);
	game->object_area_2.spare_object.handler = function_address(game->object_area_2.spare_object.handler);
	for (size_t index = 0; index < 0x7C; index++)
		game->object_area_2.objects[index].handler = function_address(game->object_area_2.objects[index].handler);
}

/* ---- (port, PROF16) the work RAM places world_project writes and world_unproject reads back, as offsets
   in the work RAM, merged into spans: code that reaches memory by its address needs the world in the
   work RAM only when it reaches one of them (world_projection_touches). Made from world_project's own
   list: a field added there must be added here. ---- */
#define PROJECTED_SPANS 512    /* (some 320 places: 2 x 0x7D handlers and the variables) */
static uint32_t projected_from[PROJECTED_SPANS], projected_to[PROJECTED_SPANS];
static int projected_count = -1;

static void note_place(const void *place, size_t size)
{
	const uint32_t from = (uint32_t)((const uint8_t *)place - (const uint8_t *)game);
	if (projected_count < PROJECTED_SPANS)
	{
		projected_from[projected_count] = from;
		projected_to[projected_count] = from + (uint32_t)size;
	}
	projected_count++;
}

static void make_projected_spans(void)
{
	projected_count = 0;
	note_place(&game->waiting_task_stack, sizeof game->waiting_task_stack);
	note_place(&game->vblanks_since_start, sizeof game->vblanks_since_start);
	note_place(&game->debug_timer_rounds, sizeof game->debug_timer_rounds);
	note_place(&game->sprite_list_buffers, sizeof game->sprite_list_buffers);
	note_place(&game->sprite_lists_set_up, sizeof game->sprite_lists_set_up);
	note_place(&game->single_task, sizeof game->single_task);
	note_place(&game->game_frame_count, sizeof game->game_frame_count);
	note_place(&game->send_video_registers, sizeof game->send_video_registers);
	note_place(&game->task_swapping, sizeof game->task_swapping);
	note_place(&game->second_task_waiting, sizeof game->second_task_waiting);
	note_place(&game->timer_interrupts_left, sizeof game->timer_interrupts_left);
	note_place(&game->vblank_counter, sizeof game->vblank_counter);
	note_place(&game->cleared_on_race_over, sizeof game->cleared_on_race_over);
	note_place(&game->car_numbers, sizeof game->car_numbers);
	note_place(&game->link_wait_frames_start, sizeof game->link_wait_frames_start);
	note_place(&game->total_time_count, sizeof game->total_time_count);
	note_place(&game->player_count, sizeof game->player_count);
	note_place(&game->link_off, sizeof game->link_off);
	note_place(&game->link_failed, sizeof game->link_failed);
	note_place(&game->link_wait_frames, sizeof game->link_wait_frames);
	note_place(&game->network_check_blink_counter, sizeof game->network_check_blink_counter);
	note_place(&game->isdn_players_this_side, sizeof game->isdn_players_this_side);
	note_place(&game->isdn_players_other_side, sizeof game->isdn_players_other_side);
	note_place(&game->link_wait_count, sizeof game->link_wait_count);
	note_place(&game->chute_entry_offset, sizeof game->chute_entry_offset);
	note_place(&game->seat1_coin_units, sizeof game->seat1_coin_units);
	note_place(&game->seat2_coin_units, sizeof game->seat2_coin_units);
	note_place(&game->wheel_motor, sizeof game->wheel_motor);
	note_place(&game->switches, sizeof game->switches);
	note_place(&game->previous_switches, sizeof game->previous_switches);
	note_place(&game->switches_pressed, sizeof game->switches_pressed);
	note_place(&game->switches_released, sizeof game->switches_released);
	note_place(&game->second_io_chip_port_f, sizeof game->second_io_chip_port_f);
	note_place(&game->seat_1_player, sizeof game->seat_1_player);
	note_place(&game->seat_1_wheel, sizeof game->seat_1_wheel);
	note_place(&game->seat_1_gas, sizeof game->seat_1_gas);
	note_place(&game->seat_1_brake, sizeof game->seat_1_brake);
	note_place(&game->seat_2_player, sizeof game->seat_2_player);
	note_place(&game->seat_2_wheel, sizeof game->seat_2_wheel);
	note_place(&game->seat_2_gas, sizeof game->seat_2_gas);
	note_place(&game->seat_2_brake, sizeof game->seat_2_brake);
	note_place(&game->lcd_send_buffer_1, sizeof game->lcd_send_buffer_1);
	note_place(&game->lcd_send_buffer_2, sizeof game->lcd_send_buffer_2);
	note_place(&game->lcd_restart_frames, sizeof game->lcd_restart_frames);
	note_place(&game->lcd_send_step, sizeof game->lcd_send_step);
	note_place(&game->lcd_busy, sizeof game->lcd_busy);
	note_place(&game->lcd_init_step, sizeof game->lcd_init_step);
	note_place(&game->test_mode_on, sizeof game->test_mode_on);
	note_place(&game->test_mode_flags, sizeof game->test_mode_flags);
	note_place(&game->test_mode_cursor, sizeof game->test_mode_cursor);
	note_place(&game->test_mode_page_cursor, sizeof game->test_mode_page_cursor);
	note_place(&game->test_mode_routine, sizeof game->test_mode_routine);
	note_place(&game->test_mode_buttons, sizeof game->test_mode_buttons);
	note_place(&game->test_mode_buttons_previous, sizeof game->test_mode_buttons_previous);
	note_place(&game->test_mode_buttons_pressed, sizeof game->test_mode_buttons_pressed);
	note_place(&game->test_mode_buttons_released, sizeof game->test_mode_buttons_released);
	note_place(&game->test_mode_blink_timer, sizeof game->test_mode_blink_timer);
	note_place(&game->sound_test_number_a, sizeof game->sound_test_number_a);
	note_place(&game->sound_test_number_b, sizeof game->sound_test_number_b);
	note_place(&game->test_mode_sound_queue_write, sizeof game->test_mode_sound_queue_write);
	note_place(&game->test_mode_sound_queue_read, sizeof game->test_mode_sound_queue_read);
	note_place(&game->test_mode_sound_queue, sizeof game->test_mode_sound_queue);
	note_place(&game->test_mode_privilege_mode, sizeof game->test_mode_privilege_mode);
	note_place(&game->object_area_1.spare_object.handler, sizeof game->object_area_1.spare_object.handler);
	for (size_t index = 0; index < 0x7C; index++)
		note_place(&game->object_area_1.objects[index].handler, sizeof game->object_area_1.objects[index].handler);
	note_place(&game->object_area_2.spare_object.handler, sizeof game->object_area_2.spare_object.handler);
	for (size_t index = 0; index < 0x7C; index++)
		note_place(&game->object_area_2.objects[index].handler, sizeof game->object_area_2.objects[index].handler);
	if (projected_count > PROJECTED_SPANS)
	{
		projected_count = 1;    /* (too many to keep: the whole work RAM, as before) */
		projected_from[0] = 0;
		projected_to[0] = 0x20000;
		return;
	}
	/* sorted by start (insertion: a few hundred, once), then the touching ones merged */
	for (int i = 1; i < projected_count; i++)
		for (int j = i; j > 0 && projected_from[j - 1] > projected_from[j]; j--)
		{
			const uint32_t from = projected_from[j], to = projected_to[j];
			projected_from[j] = projected_from[j - 1];
			projected_to[j] = projected_to[j - 1];
			projected_from[j - 1] = from;
			projected_to[j - 1] = to;
		}
	int merged = 0;
	for (int i = 1; i < projected_count; i++)
		if (projected_from[i] <= projected_to[merged])
		{
			if (projected_to[i] > projected_to[merged]) projected_to[merged] = projected_to[i];
		}
		else
		{
			merged++;
			projected_from[merged] = projected_from[i];
			projected_to[merged] = projected_to[i];
		}
	projected_count = merged + 1;
}

/* Whether the 'length' bytes from 'address' reach a place world_project writes: anything not in the work
   RAM does not; a run that leaves its 1 MB area, or is a work RAM's size or more, is taken to */
int world_projection_touches(uint32_t address, uint32_t length)
{
	if (projected_count < 0)
		make_projected_spans();
	address &= 0xffffff;
	if (length == 0)
		return 0;
	if (length >= 0x20000u || ((address ^ (address + length - 1u)) & 0xf00000u))
		return 1;
	if ((address & 0xf00000u) != 0x200000u)
		return 0;
	const uint32_t from = address & 0x1ffffu, to = from + length;
	if (to > 0x20000u)
		return 1;    /* (wraps round the work RAM's mirror) */
	for (int i = 0; i < projected_count && projected_from[i] < to; i++)
		if (projected_to[i] > from)
			return 1;
	return 0;
}

/* back from the work RAM, after code that reaches memory by its address */
void world_unproject(void)
{
	game->object_area_1.spare_object.handler = address_function(game->object_area_1.spare_object.handler);
	for (size_t index = 0; index < 0x7C; index++)
		game->object_area_1.objects[index].handler = address_function(game->object_area_1.objects[index].handler);
	game->object_area_2.spare_object.handler = address_function(game->object_area_2.spare_object.handler);
	for (size_t index = 0; index < 0x7C; index++)
		game->object_area_2.objects[index].handler = address_function(game->object_area_2.objects[index].handler);
	world->waiting_task_stack = game->waiting_task_stack;
	world->vblanks_since_start = game->vblanks_since_start;
	world->debug_timer_rounds = game->debug_timer_rounds;
	world->sprite_list_buffers = game->sprite_list_buffers;
	world->sprite_lists_set_up = game->sprite_lists_set_up;
	world->single_task = game->single_task;
	world->game_frame_count = game->game_frame_count;
	world->send_video_registers = game->send_video_registers;
	world->task_swapping = game->task_swapping;
	world->second_task_waiting = game->second_task_waiting;
	world->timer_interrupts_left = game->timer_interrupts_left;
	world->vblank_counter = game->vblank_counter;
	world->cleared_on_race_over = game->cleared_on_race_over;
	for (size_t index = 0; index < 0x8; index++)
		world->car_numbers[index] = game->car_numbers[index];
	world->link_wait_frames_start = game->link_wait_frames_start;
	world->total_time_count = game->total_time_count;
	world->player_count = game->player_count;
	world->link_off = game->link_off;
	world->link_failed = game->link_failed;
	world->link_wait_frames = game->link_wait_frames;
	world->network_check_blink_counter = game->network_check_blink_counter;
	world->isdn_players_this_side = game->isdn_players_this_side;
	world->isdn_players_other_side = game->isdn_players_other_side;
	world->link_wait_count = game->link_wait_count;
	world->chute_entry_offset = game->chute_entry_offset;
	world->seat1_coin_units = game->seat1_coin_units;
	world->seat2_coin_units = game->seat2_coin_units;
	for (size_t index = 0; index < 0x2; index++)
		world->wheel_motor[index] = game->wheel_motor[index];
	world->switches = game->switches;
	world->previous_switches = game->previous_switches;
	world->switches_pressed = game->switches_pressed;
	world->switches_released = game->switches_released;
	world->second_io_chip_port_f = game->second_io_chip_port_f;
	world->seat_1_player = game->seat_1_player;
	world->seat_1_wheel = game->seat_1_wheel;
	world->seat_1_gas = game->seat_1_gas;
	world->seat_1_brake = game->seat_1_brake;
	world->seat_2_player = game->seat_2_player;
	world->seat_2_wheel = game->seat_2_wheel;
	world->seat_2_gas = game->seat_2_gas;
	world->seat_2_brake = game->seat_2_brake;
	for (size_t index = 0; index < 0x10; index++)
		world->lcd_send_buffer_1[index] = game->lcd_send_buffer_1[index];
	for (size_t index = 0; index < 0x10; index++)
		world->lcd_send_buffer_2[index] = game->lcd_send_buffer_2[index];
	world->lcd_restart_frames = game->lcd_restart_frames;
	world->lcd_send_step = game->lcd_send_step;
	world->lcd_busy = game->lcd_busy;
	world->lcd_init_step = game->lcd_init_step;
	world->test_mode_on = game->test_mode_on;
	world->test_mode_flags = game->test_mode_flags;
	world->test_mode_cursor = game->test_mode_cursor;
	world->test_mode_page_cursor = game->test_mode_page_cursor;
	world->test_mode_routine = address_function(game->test_mode_routine);
	world->test_mode_buttons = game->test_mode_buttons;
	world->test_mode_buttons_previous = game->test_mode_buttons_previous;
	world->test_mode_buttons_pressed = game->test_mode_buttons_pressed;
	world->test_mode_buttons_released = game->test_mode_buttons_released;
	world->test_mode_blink_timer = game->test_mode_blink_timer;
	world->sound_test_number_a = game->sound_test_number_a;
	world->sound_test_number_b = game->sound_test_number_b;
	world->test_mode_sound_queue_write = game->test_mode_sound_queue_write;
	world->test_mode_sound_queue_read = game->test_mode_sound_queue_read;
	for (size_t index = 0; index < 0x10; index++)
		world->test_mode_sound_queue[index] = game->test_mode_sound_queue[index];
	world->test_mode_privilege_mode = game->test_mode_privilege_mode;
}

/* (port, PROF16) what world_project and then world_unproject leave changed, without the work in between
   reaching memory: the variables the same both ways (each put in the work RAM and read back), and each
   object's handler as the two give it back: a function's number the same number, and a function's address
   left there its number. For code that reaches no place world_project writes (world_projection_touches). */
static uint32_t small_round[FUNCTION_COUNT];    /* (a number's way back, 0 until first asked) */

static uint32_t handler_round_trip(uint32_t handler)
{
	if (handler != NO_FUNCTION && handler < FUNCTION_COUNT)
	{
		if (!small_round[handler])
			small_round[handler] = address_function(function_address(handler)) + 1u;
		return small_round[handler] - 1u;
	}
	return address_function(function_address(handler));
}

void world_round_trip(void)
{
	game->waiting_task_stack = world->waiting_task_stack;
	game->vblanks_since_start = world->vblanks_since_start;
	game->debug_timer_rounds = world->debug_timer_rounds;
	game->sprite_list_buffers = world->sprite_list_buffers;
	game->sprite_lists_set_up = world->sprite_lists_set_up;
	game->single_task = world->single_task;
	game->game_frame_count = world->game_frame_count;
	game->send_video_registers = world->send_video_registers;
	game->task_swapping = world->task_swapping;
	game->second_task_waiting = world->second_task_waiting;
	game->timer_interrupts_left = world->timer_interrupts_left;
	game->vblank_counter = world->vblank_counter;
	game->cleared_on_race_over = world->cleared_on_race_over;
	for (size_t index = 0; index < 0x8; index++)
		game->car_numbers[index] = world->car_numbers[index];
	game->link_wait_frames_start = world->link_wait_frames_start;
	game->total_time_count = world->total_time_count;
	game->player_count = world->player_count;
	game->link_off = world->link_off;
	game->link_failed = world->link_failed;
	game->link_wait_frames = world->link_wait_frames;
	game->network_check_blink_counter = world->network_check_blink_counter;
	game->isdn_players_this_side = world->isdn_players_this_side;
	game->isdn_players_other_side = world->isdn_players_other_side;
	game->link_wait_count = world->link_wait_count;
	game->chute_entry_offset = world->chute_entry_offset;
	game->seat1_coin_units = world->seat1_coin_units;
	game->seat2_coin_units = world->seat2_coin_units;
	for (size_t index = 0; index < 0x2; index++)
		game->wheel_motor[index] = world->wheel_motor[index];
	game->switches = world->switches;
	game->previous_switches = world->previous_switches;
	game->switches_pressed = world->switches_pressed;
	game->switches_released = world->switches_released;
	game->second_io_chip_port_f = world->second_io_chip_port_f;
	game->seat_1_player = world->seat_1_player;
	game->seat_1_wheel = world->seat_1_wheel;
	game->seat_1_gas = world->seat_1_gas;
	game->seat_1_brake = world->seat_1_brake;
	game->seat_2_player = world->seat_2_player;
	game->seat_2_wheel = world->seat_2_wheel;
	game->seat_2_gas = world->seat_2_gas;
	game->seat_2_brake = world->seat_2_brake;
	for (size_t index = 0; index < 0x10; index++)
		game->lcd_send_buffer_1[index] = world->lcd_send_buffer_1[index];
	for (size_t index = 0; index < 0x10; index++)
		game->lcd_send_buffer_2[index] = world->lcd_send_buffer_2[index];
	game->lcd_restart_frames = world->lcd_restart_frames;
	game->lcd_send_step = world->lcd_send_step;
	game->lcd_busy = world->lcd_busy;
	game->lcd_init_step = world->lcd_init_step;
	game->test_mode_on = world->test_mode_on;
	game->test_mode_flags = world->test_mode_flags;
	game->test_mode_cursor = world->test_mode_cursor;
	game->test_mode_page_cursor = world->test_mode_page_cursor;
	game->test_mode_routine = function_address(world->test_mode_routine);
	game->test_mode_buttons = world->test_mode_buttons;
	game->test_mode_buttons_previous = world->test_mode_buttons_previous;
	game->test_mode_buttons_pressed = world->test_mode_buttons_pressed;
	game->test_mode_buttons_released = world->test_mode_buttons_released;
	game->test_mode_blink_timer = world->test_mode_blink_timer;
	game->sound_test_number_a = world->sound_test_number_a;
	game->sound_test_number_b = world->sound_test_number_b;
	game->test_mode_sound_queue_write = world->test_mode_sound_queue_write;
	game->test_mode_sound_queue_read = world->test_mode_sound_queue_read;
	for (size_t index = 0; index < 0x10; index++)
		game->test_mode_sound_queue[index] = world->test_mode_sound_queue[index];
	game->test_mode_privilege_mode = world->test_mode_privilege_mode;
	/* (the way back gives the world what it had: each of these has one type in both, so only the routine,
	   through its address, can come back other than it went) */
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->car_numbers), __typeof__(world->car_numbers)), "car_numbers");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->chute_entry_offset), __typeof__(world->chute_entry_offset)), "chute_entry_offset");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->cleared_on_race_over), __typeof__(world->cleared_on_race_over)), "cleared_on_race_over");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->debug_timer_rounds), __typeof__(world->debug_timer_rounds)), "debug_timer_rounds");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->game_frame_count), __typeof__(world->game_frame_count)), "game_frame_count");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->isdn_players_other_side), __typeof__(world->isdn_players_other_side)), "isdn_players_other_side");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->isdn_players_this_side), __typeof__(world->isdn_players_this_side)), "isdn_players_this_side");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->lcd_busy), __typeof__(world->lcd_busy)), "lcd_busy");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->lcd_init_step), __typeof__(world->lcd_init_step)), "lcd_init_step");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->lcd_restart_frames), __typeof__(world->lcd_restart_frames)), "lcd_restart_frames");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->lcd_send_buffer_1), __typeof__(world->lcd_send_buffer_1)), "lcd_send_buffer_1");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->lcd_send_buffer_2), __typeof__(world->lcd_send_buffer_2)), "lcd_send_buffer_2");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->lcd_send_step), __typeof__(world->lcd_send_step)), "lcd_send_step");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->link_failed), __typeof__(world->link_failed)), "link_failed");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->link_off), __typeof__(world->link_off)), "link_off");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->link_wait_count), __typeof__(world->link_wait_count)), "link_wait_count");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->link_wait_frames), __typeof__(world->link_wait_frames)), "link_wait_frames");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->link_wait_frames_start), __typeof__(world->link_wait_frames_start)), "link_wait_frames_start");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->network_check_blink_counter), __typeof__(world->network_check_blink_counter)), "network_check_blink_counter");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->player_count), __typeof__(world->player_count)), "player_count");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->previous_switches), __typeof__(world->previous_switches)), "previous_switches");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->seat1_coin_units), __typeof__(world->seat1_coin_units)), "seat1_coin_units");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->seat2_coin_units), __typeof__(world->seat2_coin_units)), "seat2_coin_units");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->seat_1_brake), __typeof__(world->seat_1_brake)), "seat_1_brake");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->seat_1_gas), __typeof__(world->seat_1_gas)), "seat_1_gas");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->seat_1_player), __typeof__(world->seat_1_player)), "seat_1_player");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->seat_1_wheel), __typeof__(world->seat_1_wheel)), "seat_1_wheel");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->seat_2_brake), __typeof__(world->seat_2_brake)), "seat_2_brake");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->seat_2_gas), __typeof__(world->seat_2_gas)), "seat_2_gas");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->seat_2_player), __typeof__(world->seat_2_player)), "seat_2_player");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->seat_2_wheel), __typeof__(world->seat_2_wheel)), "seat_2_wheel");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->second_io_chip_port_f), __typeof__(world->second_io_chip_port_f)), "second_io_chip_port_f");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->second_task_waiting), __typeof__(world->second_task_waiting)), "second_task_waiting");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->send_video_registers), __typeof__(world->send_video_registers)), "send_video_registers");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->single_task), __typeof__(world->single_task)), "single_task");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->sound_test_number_a), __typeof__(world->sound_test_number_a)), "sound_test_number_a");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->sound_test_number_b), __typeof__(world->sound_test_number_b)), "sound_test_number_b");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->sprite_list_buffers), __typeof__(world->sprite_list_buffers)), "sprite_list_buffers");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->sprite_lists_set_up), __typeof__(world->sprite_lists_set_up)), "sprite_lists_set_up");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->switches), __typeof__(world->switches)), "switches");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->switches_pressed), __typeof__(world->switches_pressed)), "switches_pressed");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->switches_released), __typeof__(world->switches_released)), "switches_released");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->task_swapping), __typeof__(world->task_swapping)), "task_swapping");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->test_mode_blink_timer), __typeof__(world->test_mode_blink_timer)), "test_mode_blink_timer");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->test_mode_buttons), __typeof__(world->test_mode_buttons)), "test_mode_buttons");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->test_mode_buttons_pressed), __typeof__(world->test_mode_buttons_pressed)), "test_mode_buttons_pressed");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->test_mode_buttons_previous), __typeof__(world->test_mode_buttons_previous)), "test_mode_buttons_previous");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->test_mode_buttons_released), __typeof__(world->test_mode_buttons_released)), "test_mode_buttons_released");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->test_mode_cursor), __typeof__(world->test_mode_cursor)), "test_mode_cursor");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->test_mode_flags), __typeof__(world->test_mode_flags)), "test_mode_flags");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->test_mode_on), __typeof__(world->test_mode_on)), "test_mode_on");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->test_mode_page_cursor), __typeof__(world->test_mode_page_cursor)), "test_mode_page_cursor");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->test_mode_privilege_mode), __typeof__(world->test_mode_privilege_mode)), "test_mode_privilege_mode");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->test_mode_sound_queue), __typeof__(world->test_mode_sound_queue)), "test_mode_sound_queue");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->test_mode_sound_queue_read), __typeof__(world->test_mode_sound_queue_read)), "test_mode_sound_queue_read");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->test_mode_sound_queue_write), __typeof__(world->test_mode_sound_queue_write)), "test_mode_sound_queue_write");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->timer_interrupts_left), __typeof__(world->timer_interrupts_left)), "timer_interrupts_left");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->total_time_count), __typeof__(world->total_time_count)), "total_time_count");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->vblank_counter), __typeof__(world->vblank_counter)), "vblank_counter");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->vblanks_since_start), __typeof__(world->vblanks_since_start)), "vblanks_since_start");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->waiting_task_stack), __typeof__(world->waiting_task_stack)), "waiting_task_stack");
	_Static_assert(__builtin_types_compatible_p(__typeof__(game->wheel_motor), __typeof__(world->wheel_motor)), "wheel_motor");
	world->test_mode_routine = address_function(game->test_mode_routine);
	/* (the trip gives back what it gave last time for what it gave: a handler still as the last trip left
	   it is left so) */
	static uint32_t settled[2][0x7D];
	struct object_area *const areas[2] = { &game->object_area_1, &game->object_area_2 };
	for (int area = 0; area < 2; area++)
	{
		uint32_t *const last = settled[area];
		if (areas[area]->spare_object.handler != last[0x7C])
			last[0x7C] = areas[area]->spare_object.handler = handler_round_trip(areas[area]->spare_object.handler);
		for (size_t index = 0; index < 0x7C; index++)
			if (areas[area]->objects[index].handler != last[index])
				last[index] = areas[area]->objects[index].handler = handler_round_trip(areas[area]->objects[index].handler);
	}
}
