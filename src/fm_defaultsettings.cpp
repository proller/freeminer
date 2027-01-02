// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "network/fm_connection_use.h"
#include "threading/thread.h"
#include "settings.h"
#include "porting.h"
#include "filesys.h"
#include "config.h"
#include "constants.h"
#include "porting.h"
#include "mapgen/mapgen.h" // Mapgen::setDefaultSettings
#include "util/string.h"
#include "server.h" // flagdesc_anticheat

#ifdef __ANDROID__
#include "porting_android.h"
#endif

#if USE_ENET
#include "external/enet/include/enet/enet.h" // ENET_IPV6
#endif
#if IS_CLIENT_BUILD
//#include "client/hud.h"
#endif

const bool debug =
#ifdef NDEBUG
		false
#else
		true
#endif
		;

const bool win32 =
#if defined(_WIN32) && !defined(_WIN64)
		true
#else
		false
#endif
		;

const bool win64 =
#if defined(_WIN64)
		true
#else
		false
#endif
		;

const bool win = win32 || win64;

const bool android =
#if defined(__ANDROID__)
		true
#else
		false
#endif
		;

const bool arm =
#if defined(__ARM_ARCH)
		true
#else
		false
#endif
		;

const bool threads =
#if ENABLE_THREADS
		true
#else
		false
#endif
		;
const bool emscripten =
#ifdef __EMSCRIPTEN__
		true
#else
		false
#endif
		;

const bool slow = debug || emscripten;
const bool medium = slow || android;

// fm:
void fm_set_mob_defaults(Settings *settings);
// ===

void fm_set_default_settings(Settings *settings)
{
	settings->setDefault("timelapse", "0");

	// Paths
	settings->setDefault("screenshot_path", "screenshots"); // "."
	settings->setDefault(
			"serverlist_file", "favoriteservers.json"); // "favoriteservers.txt"
	settings->setDefault("serverlist_cache", porting::path_user + DIR_DELIM + "client" +
													 DIR_DELIM + "servers_public.json");
	settings->setDefault("serverlist_lan", "1");

	// Main menu
	settings->setDefault("main_menu_tab", "multiplayer");
	settings->setDefault("public_serverlist", "1");
	settings->setDefault("password_save", "1");
	settings->setDefault("enable_split_login_register", "false");

	// Debugging stuff
	settings->setDefault("show_debug", debug ? "true" : "false"); // "true"
	settings->setDefault(
			"deprecated_lua_api_handling", debug ? "log" : "legacy");	 // "log"
	settings->setDefault("profiler_print_interval", debug ? "10" : "0"); // "0"
	settings->setDefault("time_taker_enabled", debug ? "5" : "0");

	// Keymaps
	settings->setDefault("keymap_zoom", "KEY_KEY_Z");
	settings->setDefault("keymap_msg", "@");
	settings->setDefault("keymap_toggle_update_camera", debug ? "KEY_F4" : "");
	settings->setDefault("keymap_toggle_block_boundaries", "KEY_F4");
	settings->setDefault("keymap_playerlist", "KEY_TAB");
	settings->setDefault("keymap_console", "`");

	if (debug) {
		settings->setDefault("keymap_toggle_block_bounds", "KEY_F9");
	}

	// Fonts
	settings->setDefault("freetype", "true"); // "false"
	settings->setDefault("font_path",
			porting::getDataPath(
					"fonts" DIR_DELIM
					"liberationsans.ttf")); // porting::getDataPath("fonts" DIR_DELIM "lucida_sans")
	settings->setDefault("mono_font_path",
			porting::getDataPath(
					"fonts" DIR_DELIM
					"liberationmono.ttf")); // porting::getDataPath("fonts" DIR_DELIM "mono_dejavu_sans")

	settings->setDefault("reconnects", win ? "1" : "10"); // TODO: wix windows

	// Map generation
	//settings->setDefault("mg_name", "v6_1"); // "v6"
	//settings->setDefault("mg_flags", "trees, caves, dungeons"); // "dungeons"
	//settings->setDefault("mgv6_spflags", "jungles, biome_blend, snowbiomes"); // "jungles, snowbiomes"
	settings->setDefault("mg_math", "");   // configuration in json struct
	settings->setDefault("mg_params", ""); // configuration in json struct
	settings->setDefault("static_spawnpoint_find", "0");

	// Filters
	settings->setDefault("anisotropic_filter", "true"); // "false"

	// Waving
	settings->setDefault("enable_waving_leaves", "true"); // "false"
	settings->setDefault("enable_waving_plants", "true"); // "false"
	settings->setDefault("enable_waving_water", "true");  // "false"

	// Shaders
	//settings->setDefault("enable_bumpmapping", "true"); // "false"
	settings->setDefault("enable_parallax_occlusion", "true"); // "false"
	settings->setDefault("disable_wieldlight", "false");
	settings->setDefault("mip_map", "true"); // "false"
	// Clouds, water, glass, leaves, fog
	settings->setDefault("cloud_height", "500"); // "120"
	settings->setDefault("enable_zoom_cinematic", "true");
	settings->setDefault("wanted_fps", slow ? "25" : "30");
	settings->setDefault("lodmesh", slow ? "3" : "5");
	const auto farmesh = slow	  ? "2000"
						 : medium ? "5000"
								  : "100000"
			// std::to_string(FARMESH_LIMIT / 2)
			;
	settings->setDefault("farmesh", farmesh);
	const auto mesh_chunk_and_farmesh_quality = "2"; //slow ? "2" : "4";
	settings->setDefault("client_mesh_chunk", mesh_chunk_and_farmesh_quality);
	settings->setDefault("farmesh_quality",
			mesh_chunk_and_farmesh_quality); //depends on client_mesh_chunk
	settings->setDefault("farmesh_zoom_levels", "7");
	settings->setDefault("farmesh_stable", "20");
	settings->setDefault("farmesh_server", "1");
	settings->setDefault("farmesh_all_changed", slow	 ? "1000"
												: medium ? "2000"
														 : "10000");
	settings->setDefault("farmesh_surface_depth", "-1");
	settings->setDefault("farmesh_fast_faces", medium ? "true" : "true");
	settings->setDefault("farmesh_directional_light", "0.3");
	settings->setDefault("volumetric_fog", slow ? "500" : medium ? "1500" : "3000");
	settings->setDefault("volumetric_fog_quality", "1");
	settings->setDefault("volumetric_fog_half_resolution", "true");
	settings->setDefault("farlights", farmesh);

	settings->setDefault("headless_optimize", "false");
	//settings->setDefault("node_highlighting", "halo");
	//settings->setDefault("enable_vbo", win ? "false" : "true");
	settings->setDefault("light_ambient", "false");
	if (!slow) {
		for (const auto &name : {
					 "enable_auto_exposure",
					 "enable_bloom",
					 "enable_dynamic_shadows",
					 "enable_node_specular",
					 "enable_translucent_foliage",
					 "enable_post_processing",
					 "enable_volumetric_lighting",
					 "enable_water_reflections",
					 "shadow_map_color",
					 "soft_clouds",
			 }) {
			settings->setDefault(name, "true");
		}
	}

	if (slow || android) {
		settings->setDefault("translucent_liquids", "false");
	}

	// Liquid
	settings->setDefault("liquid_real", "true");
	settings->setDefault("liquid_step", "100");
	settings->setDefault("liquid_send", android ? "3.0" : "1.0");
	settings->setDefault("liquid_relax", android ? "1" : "2");
	settings->setDefault("liquid_fast_flood", "-200");
	settings->setDefault("liquid_pressure", "1");

	// Weather
	settings->setDefault("weather", threads ? "true" : "false");
	settings->setDefault("weather_biome", "false");
	settings->setDefault("weather_heat_season", "20");
	settings->setDefault("weather_heat_daily", "8");
	settings->setDefault("weather_heat_width", "3000");
	settings->setDefault("weather_hot_core", "1000");
	settings->setDefault("weather_heat_deep_min", "-40");
	settings->setDefault("weather_hot_core_heat", "6000");
	settings->setDefault("weather_heat_height", "-333");
	settings->setDefault("year_days", "30");
	settings->setDefault("weather_humidity_season", "30");
	settings->setDefault("weather_humidity_daily", "-12");
	settings->setDefault("weather_humidity_width", "300");
	settings->setDefault("weather_humidity_height", "-250");
	settings->setDefault("weather_humidity_morning", "22");
	settings->setDefault("weather_humidity_morning_height", "180");
	settings->setDefault("weather_humidity_days", "2");

	settings->setDefault("respawn_auto", "false");
	settings->setDefault("autojump", 1 || android || emscripten ? "1" : "0");
	settings->setDefault("hotbar_cycling", "false");

// TODO: refactor and resolve client/server dependencies
#if IS_CLIENT_BUILD
	settings->setDefault("minimap_default_mode", itos(MINIMAP_TYPE_SURFACE));
#endif

#if !MINETEST_PROTO || !MINETEST_TRANSPORT
	settings->setDefault("serverlist_url", "servers.freeminer.org");
#endif
	settings->setDefault("serverlist_url_freeminer", "servers.freeminer.org");
	settings->setDefault("server_proto", server_proto);
	settings->setDefault("remote_proto", "");
	settings->setDefault("timeout_mul", android ? "5" : "1");

	settings->setDefault("sctp_peer_timeout", "30");
	// Optional browser/reverse-proxy endpoint for SCTP over WebSocket.
	settings->setDefault("ws_sctp_url", "");

	settings->setDefault("default_game", "default"); // "minetest"
	settings->setDefault("max_users", "100");		 // "15"
	settings->setDefault("enable_any_name",
			"0"); // WARNING! SETTING TO "1" COULD CAUSE SECURITY RISKS WITH MODULES WITH PLAYER DATA IN FILES CONTAINS PLAYER NAME IN FILENAME
	settings->setDefault("default_privs_creative", "interact, shout, fly, fast");
	settings->setDefault("vertical_spawn_range", "50"); // "16"
	settings->setDefault("cache_block_before_spawn", "true");
	settings->setDefault("abm_random", (android || win) ? "false" : "true");
	settings->setDefault("abm_max_catch_up_runs", "10");
	settings->setDefault("active_block_range", android ? "1" : threads ? "4" : "2");
	settings->setDefault(
			"abm_neighbors_range_max", (threads && !win32 && !android) ? "16" : "1");
	settings->setDefault("enable_force_load", "true");
#if !MINETEST_PROTO
	settings->setDefault("max_simultaneous_block_sends_per_client", "50"); // "10"
#endif
	settings->setDefault("max_block_send_distance", "40");			 // "9"
	settings->setDefault("server_unload_unused_data_timeout", "65"); // "29"
	settings->setDefault("max_objects_per_block", "100");			 // "49"
	settings->setDefault("server_occlusion", "true");
	settings->setDefault("ignore_world_load_errors", "true"); // "false"
	settings->setDefault(
			"emergequeue_limit_diskonly", ""); // autodetect from number of cpus
	settings->setDefault(
			"emergequeue_limit_generate", "");			 // autodetect from number of cpus
	settings->setDefault("emergequeue_limit_total", ""); // autodetect from number of cpus
	settings->setDefault("server_map_save_interval", "300"); // "5.3"
	settings->setDefault("sqlite_synchronous", "1");		 // "2"
	settings->setDefault("save_generated_block", "true");
	settings->setDefault("save_changed_block", "true");
	settings->setDefault("block_delete_time", debug || slow ? "60"
											  : threads		? "30"
															: "10");
	settings->setDefault("fix_not_generated", "false");

#if !USE_IPV4_DEFAULT && (ENET_IPV6 || MINETEST_TRANSPORT || USE_SCTP)
	settings->setDefault("ipv6_server",
			"true"); // problems on all windows versions (unable to play in local game)
#else
	//settings->setDefault("ipv6_server", "false");
#endif

#if !MINETEST_PROTO
	settings->setDefault("send_pre_v25_init", "1");
#endif

	settings->setDefault("movement_fov", "true");
	settings->setDefault("movement_acceleration_default", "4"); // "3"
	settings->setDefault("movement_acceleration_air", "4");		// "2"
	settings->setDefault("movement_speed_walk", "6");			// "4"
	settings->setDefault("movement_speed_crouch", "2");			// "1.35"
	settings->setDefault("movement_speed_fast", "20.5");		// "20"
	//settings->setDefault("movement_fall_aerodynamics", "110");

	settings->setDefault("gravity_background", "9.81");

	/*
	settings->setDefault("animation_default_start", "0");
	settings->setDefault("animation_default_stop", "79");
	settings->setDefault("animation_walk_start", "168");
	settings->setDefault("animation_walk_stop", "187");
	settings->setDefault("animation_dig_start", "189");
	settings->setDefault("animation_dig_stop", "198");
	settings->setDefault("animation_wd_start", "200");
	settings->setDefault("animation_wd_stop", "219");
*/
	settings->setDefault("more_threads", "true");
	settings->setDefault("server_async_threads", "2");

	settings->setDefault("server_lua_async_threads", "0");
	settings->setDefault("server_worker_thread_limit", "0");
	settings->setDefault("server_worker_reserved_threads", "2");

	settings->setDefault("emerge_smart_in_flight", "4");
	settings->setDefault("emerge_smart_task_timeout", "600");
	settings->setDefault("emerge_smart_max_cancel_retries", "60");
	settings->setDefault("console_enabled", debug ? "true" : "false");

	if (win32) {
		settings->setDefault("client_unload_unused_data_timeout", "30");
		settings->setDefault("server_unload_unused_data_timeout", "45");
	}

	settings->setDefault("minimap_shape_round", "false");
	settings->setDefault("mainmenu_last_selected_world", "1");

	settings->setDefault("enable_mcp", "false");
	settings->setDefault("mcp_port", "3001");

	// fm:
	fm_set_mob_defaults(settings);
	// ===

#ifdef __ANDROID__
	settings->setDefault("TMPFolder", porting::path_user + "/tmp/");

	//check for device with small screen
	// fmtodo
	//float x_inches = porting::getDisplaySize().X / porting::get_dpi();

	settings->setDefault("smooth_lighting", "false");
	//settings->setDefault("enable_3d_clouds", "false");

	settings->setDefault("fps_max", "30");
	settings->setDefault("mouse_sensitivity", "0.1");

	settings->setDefault("sound_volume", "1");
	settings->setDefault("doubletap_jump", "1");

	/*
	settings->setDefault("max_simultaneous_block_sends_per_client", "3");
	settings->setDefault("emergequeue_limit_diskonly", "8");
	settings->setDefault("emergequeue_limit_generate", "8");
	*/
	//settings->setDefault("viewing_range", "25");
	// settings->setDefault("num_emerge_threads", "1"); // too unstable when > 1
	settings->setDefault("inventory_image_hack", "false");
	/* fmtodo
	if (x_inches  < 7) {
		settings->setDefault("enable_minimap", "false");
	}
	if (x_inches  < 3.5) {
		settings->setDefault("hud_scaling", "0.6");
	} else if (x_inches < 4.5) {
		settings->setDefault("hud_scaling", "0.7");
	} else if (x_inches < 7) {
		settings->setDefault("hud_scaling", "0.8");
	}
*/

	settings->setDefault("curl_verify_cert", "false");

	settings->setDefault("chunksize", "3");
	settings->setDefault("server_map_save_interval", "60");
	settings->setDefault("server_unload_unused_data_timeout", "65");
	settings->setDefault("client_unload_unused_data_timeout", "60");
	//settings->setDefault("max_objects_per_block", "20");

	settings->setDefault("leaves_style", "opaque");
	//settings->setDefault("mg_name", "v7");

#if 0
// fmtodo merge
	char lang[3] = {};
	AConfiguration_getLanguage(porting::app_global->config, lang);
	settings->setDefault("language", lang);
#endif

	settings->setDefault("android_keyboard", "0");
	settings->setDefault("texture_min_size", "16");
	settings->setDefault("cloud_radius", "6");

	{
		std::stringstream fontsize;
		auto density = porting::getDisplayDensity();
		if (density > 1.6 && porting::getDisplaySize().X > 1024)
			density = 1.6;
		float font_size = 10 * density;

		fontsize << (int)font_size;

		settings->setDefault("font_size", fontsize.str());
		settings->setDefault("mono_font_size", fontsize.str());
		settings->setDefault("fallback_font_size", fontsize.str());

		actionstream << "Autoconfig: "
						" displayX="
					 << porting::getDisplaySize().X << " density="
					 << porting::getDisplayDensity()
					 //<< " dpi=" << porting::get_dpi()
					 //<< " densityDpi=" << porting::get_densityDpi()
					 //<< " x_inches=" << x_inches
					 << " font="
					 << font_size
					 //<< " lang=" << lang <<
					 << "\n";
	}

#endif

#ifdef HAVE_TOUCHSCREENGUI
	settings->setDefault("touchscreen", android ? "true" : "false");
	settings->setDefault("touchtarget", "true");
#endif

#ifdef __EMSCRIPTEN__
	settings->setDefault("viewing_range", "100");
	settings->setDefault("client_mapblock_limit", "3000");
#endif
}
