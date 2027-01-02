// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "common/c_content.h"
#include "gamedef.h"
#include "inventory.h"
#include "porting.h"
#include "util/string.h"

#include <sstream>
#include <string>

int ModApiFmMob::l_native_earth_market_open(lua_State *L)
{
	luaL_checkstack(L, 64, "market session stack");
	luaL_checktype(L, 3, LUA_TTABLE);
	if (!lua_toboolean(L, 2)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, 2, "is_player");
	lua_pushvalue(L, 2);
	lua_call(L, 1, 1);
	const bool is_player = lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!is_player) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, 2, "get_player_name");
	lua_pushvalue(L, 2);
	lua_call(L, 1, 1);
	const int name = lua_gettop(L);
	if (lua_type(L, name) != LUA_TSTRING || lua_objlen(L, name) > 64) {
		lua_pushboolean(L, false);
		return 1;
	}
	auto chat = [&](int message) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "chat_send_player");
		lua_remove(L, -2);
		lua_pushvalue(L, name);
		lua_pushvalue(L, message);
		lua_call(L, 2, 0);
	};
	auto chat_text = [&](const char *message) {
		lua_pushstring(L, message);
		chat(lua_gettop(L));
		lua_pop(L, 1);
	};
	auto consumed = [&]() {
		lua_pushboolean(L, true);
		return 1;
	};
	lua_getfield(L, 3, "recover");
	lua_pushvalue(L, 2);
	lua_call(L, 1, 2);
	if (!lua_toboolean(L, -2)) {
		chat(lua_gettop(L));
		return consumed();
	}
	lua_pop(L, 2);
	lua_getfield(L, 3, "resolve_seller");
	lua_pushvalue(L, 1);
	lua_call(L, 1, 2);
	const int market = lua_gettop(L) - 1;
	if (!lua_toboolean(L, market) || !lua_toboolean(L, market + 1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushcfunction(L, l_native_earth_market_offers);
	lua_call(L, 0, 3);
	const int offers = lua_gettop(L) - 2, signature = offers + 1;
	if (!lua_toboolean(L, offers)) {
		chat(lua_gettop(L));
		return consumed();
	}
	const int offer_count = lua_objlen(L, offers);
	if (!offer_count) {
		chat_text("This marketplace has no configured goods today.");
		return consumed();
	}
	lua_getfield(L, 3, "read");
	lua_pushliteral(L, "earth_market_pending:");
	lua_pushvalue(L, market);
	lua_concat(L, 2);
	lua_call(L, 1, 1);
	if (lua_isnil(L, -1)) {
		chat_text("Marketplace transaction storage is unavailable.");
		return consumed();
	}
	if (lua_type(L, -1) != LUA_TSTRING || lua_objlen(L, -1) != 0) {
		chat_text("A previous purchase at this market needs recovery by its buyer.");
		return consumed();
	}
	lua_pop(L, 1);
	lua_getfield(L, 3, "load_stock");
	lua_pushvalue(L, market);
	lua_pushvalue(L, offers);
	lua_pushvalue(L, signature);
	lua_call(L, 3, 2);
	const int counts = lua_gettop(L) - 1;
	if (!lua_toboolean(L, counts)) {
		chat(lua_gettop(L));
		return consumed();
	}
	lua_getfield(L, 3, "sessions");
	const int sessions = lua_gettop(L);
	const double now = static_cast<double>(porting::getTimeUs()) / 1000000.0;
	int active = 0;
	lua_pushnil(L);
	while (lua_next(L, sessions)) {
		lua_getfield(L, -1, "expires");
		const bool expired = luaL_checknumber(L, -1) < now;
		lua_pop(L, 1);
		if (expired) {
			lua_pushvalue(L, -2);
			lua_pushnil(L);
			lua_settable(L, sessions);
		} else {
			++active;
		}
		lua_pop(L, 1);
	}
	lua_pushvalue(L, name);
	lua_gettable(L, sessions);
	const bool existing = lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!existing && active >= 64) {
		chat_text("Too many active marketplace conversations; try again shortly.");
		return consumed();
	}
	lua_getfield(L, 3, "sequence");
	const lua_Integer sequence = lua_tointeger(L, -1) + 1;
	lua_pop(L, 1);
	lua_pushinteger(L, sequence);
	lua_setfield(L, 3, "sequence");
	const std::string formname = "freeminer_earth_market:" + std::to_string(sequence);
	const double height = 2.2 + offer_count * 0.8;
	std::ostringstream form;
	form << "formspec_version[4]size[8," << height
		 << "]label[0.4,0.35;Marketplace goods]";
	lua_newtable(L);
	const int offer_ids = lua_gettop(L);
	auto *idef = getGameDef(L)->idef();
	for (int row = 1; row <= offer_count; ++row) {
		lua_rawgeti(L, offers, row);
		const int offer = lua_gettop(L);
		lua_getfield(L, offer, "sale");
		const ItemStack sale = read_item(L, -1, idef);
		lua_pop(L, 1);
		lua_getfield(L, offer, "price");
		const ItemStack price = read_item(L, -1, idef);
		lua_pop(L, 1);
		lua_getfield(L, offer, "id");
		const int id = luaL_checkinteger(L, -1);
		lua_pop(L, 1);
		lua_rawgeti(L, counts, id);
		const int available = luaL_checkinteger(L, -1);
		lua_pop(L, 1);
		std::string label = std::to_string(sale.count) + " " + sale.name + " for " +
							std::to_string(price.count) + " " + price.name + " (" +
							std::to_string(available) + " left)";
		str_formspec_escape(label);
		const double y = 0.9 + (row - 1) * 0.8;
		form << "label[0.4," << y << ";" << label << "]";
		if (available > 0)
			form << "button[6.1," << y << ";1.5,.65;buy_" << id << ";Buy]";
		else
			form << "label[6.1," << y << ";Sold out]";
		lua_pushboolean(L, true);
		lua_rawseti(L, offer_ids, id);
		lua_pop(L, 1);
	}
	form << "button[6.1," << (height - 0.9) << ";1.5,.65;quit;Close]";
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "show_formspec");
	lua_remove(L, -2);
	lua_pushvalue(L, name);
	lua_pushlstring(L, formname.data(), formname.size());
	const std::string form_text = form.str();
	lua_pushlstring(L, form_text.data(), form_text.size());
	lua_call(L, 3, 0);
	lua_createtable(L, 0, 7);
	const int session = lua_gettop(L);
	lua_pushlstring(L, formname.data(), formname.size());
	lua_setfield(L, session, "formname");
	lua_getfield(L, 1, "object");
	const int object = lua_gettop(L);
	lua_pushvalue(L, object);
	lua_setfield(L, session, "object");
	lua_getfield(L, object, "get_guid");
	lua_pushvalue(L, object);
	lua_call(L, 1, 1);
	lua_setfield(L, session, "guid");
	lua_pop(L, 1);
	lua_pushvalue(L, market);
	lua_setfield(L, session, "market_key");
	lua_pushvalue(L, signature);
	lua_setfield(L, session, "signature");
	lua_pushvalue(L, offers);
	lua_setfield(L, session, "offers");
	lua_pushvalue(L, offer_ids);
	lua_setfield(L, session, "offer_ids");
	lua_pushnumber(L, static_cast<double>(porting::getTimeUs()) / 1000000.0 + 30);
	lua_setfield(L, session, "expires");
	lua_pushvalue(L, name);
	lua_pushvalue(L, session);
	lua_settable(L, sessions);
	return consumed();
}
