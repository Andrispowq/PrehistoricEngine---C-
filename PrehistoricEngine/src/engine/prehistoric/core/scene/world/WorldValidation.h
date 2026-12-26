#pragma once

#include <json.hpp>
#include <map>
#include <set>

namespace Prehistoric
{
    struct WorldLayout
    {
        std::set<std::string> names;
        std::map<std::string, std::string> parents;
    };

    std::string ReserveObjectName(std::set<std::string>& names, const std::string& base);
    WorldLayout ValidateWorldJSON(const nlohmann::json& world);
}
