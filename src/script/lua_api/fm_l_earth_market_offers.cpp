// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "common/c_content.h"
#include "gamedef.h"
#include "inventory.h"

#include <cctype>
#include <cmath>
#include <optional>
#include <string>

namespace
{
bool valid_item_name(const std::string &name)
{
	const size_t colon = name.find(':');
	if (colon == std::string::npos || colon == 0 || colon + 1 == name.size() ||
			name.find(':', colon + 1) != std::string::npos)
		return false;
	for (unsigned char ch : name) {
		if (!std::isalnum(ch) && ch != '_' && ch != '-' && ch != ':')
			return false;
	}
	return true;
}
}

int ModApiFmMob::l_native_earth_market_offers(lua_State *L)
{
	luaL_checkstack(L, 40, "market offers stack");
	constexpr const char *sales[] = {
			"farming:bread 2", "default:apple 3", "default:glass 4", "default:torch 4"};
	constexpr const char *prices[] = {"default:gold_ingot 1", "default:steel_ingot 1",
			"default:copper_ingot 1", "default:tin_ingot 1"};
	constexpr int stock[] = {8, 6, 6, 6};
	auto *idef = getGameDef(L)->idef();
	lua_getglobal(L, "core");
	const int core = lua_gettop(L);
	lua_getfield(L, core, "settings");
	const int settings = lua_gettop(L);
	lua_getfield(L, core, "registered_items");
	const int registered = lua_gettop(L);
	lua_newtable(L);
	const int offers = lua_gettop(L);
	lua_newtable(L);
	const int rows = lua_gettop(L);
	auto get_setting = [&](const std::string &name) {
		lua_getfield(L, settings, "get");
		lua_pushvalue(L, settings);
		lua_pushlstring(L, name.data(), name.size());
		lua_call(L, 2, 1);
	};
	auto configured = [&](const std::string &name,
							  const char *fallback) -> std::optional<ItemStack> {
		get_setting(name);
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			lua_pushstring(L, fallback);
		}
		if (lua_type(L, -1) != LUA_TSTRING || lua_objlen(L, -1) == 0) {
			lua_pop(L, 1);
			return {};
		}
		ItemStack item = read_item(L, -1, idef);
		lua_pop(L, 1);
		if (item.empty() || !valid_item_name(item.name) || item.count > 99 ||
				item.count > item.getStackMax(idef) ||
				item.getItemString().size() > 512 || !lua_istable(L, registered))
			return {};
		lua_pushlstring(L, item.name.data(), item.name.size());
		lua_gettable(L, registered);
		const bool known = lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (!known)
			return {};
		return item;
	};
	int output = 0;
	for (int index = 1; index <= 4; ++index) {
		const std::string suffix = std::to_string(index);
		const auto sale =
				configured("fm_earth_mob_market_offer_" + suffix, sales[index - 1]);
		const auto price =
				configured("fm_earth_mob_market_price_" + suffix, prices[index - 1]);
		get_setting("fm_earth_mob_market_stock_" + suffix);
		const double quantity = lua_isnil(L, -1) ? stock[index - 1] : lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!sale || !price || !std::isfinite(quantity) ||
				std::floor(quantity) != quantity || quantity < 1 || quantity > 99)
			continue;
		const std::string sale_text = sale->getItemString(),
						  price_text = price->getItemString();
		lua_createtable(L, 0, 4);
		lua_pushinteger(L, index);
		lua_setfield(L, -2, "id");
		lua_pushlstring(L, sale_text.data(), sale_text.size());
		lua_setfield(L, -2, "sale");
		lua_pushlstring(L, price_text.data(), price_text.size());
		lua_setfield(L, -2, "price");
		lua_pushnumber(L, quantity);
		lua_setfield(L, -2, "initial_stock");
		lua_rawseti(L, offers, ++output);
		lua_createtable(L, 4, 0);
		lua_pushinteger(L, index);
		lua_rawseti(L, -2, 1);
		lua_pushlstring(L, sale_text.data(), sale_text.size());
		lua_rawseti(L, -2, 2);
		lua_pushlstring(L, price_text.data(), price_text.size());
		lua_rawseti(L, -2, 3);
		lua_pushnumber(L, quantity);
		lua_rawseti(L, -2, 4);
		lua_rawseti(L, rows, output);
	}
	lua_getfield(L, core, "serialize");
	lua_pushvalue(L, rows);
	if (lua_pcall(L, 1, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING ||
			lua_objlen(L, -1) > 4096) {
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushliteral(L, "market offer configuration could not be serialized");
		return 3;
	}
	lua_pushvalue(L, offers);
	lua_insert(L, -2);
	return 2;
}

int ModApiFmMob::l_native_earth_market_initial_counts(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_newtable(L);
	const int result = lua_gettop(L);
	for (int i = 1, count = lua_objlen(L, 1); i <= count; ++i) {
		lua_rawgeti(L, 1, i);
		lua_getfield(L, -1, "id");
		lua_getfield(L, -2, "initial_stock");
		lua_settable(L, result);
		lua_pop(L, 1);
	}
	return 1;
}
