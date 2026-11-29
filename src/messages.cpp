// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Bryan Lunduke
// See COPYING and NOTICE.

#include "messages.hpp"

namespace {

const char *kMessages[] = {
    nullptr,
    "More residential zones needed.",
    "More commercial zones needed.",
    "More industrial zones needed.",
    "More roads needed.",
    "More rail needed.",
    "Build a power plant.",
    "Residents demand a stadium.",
    "Industry needs a seaport.",
    "Commerce needs an airport.",
    "Pollution is very high.",
    "Crime is very high.",
    "Traffic jams reported.",
    "Citizens demand a fire department.",
    "Citizens demand a police department.",
    "Blackouts reported. Check power.",
    "The tax rate is too high.",
    "Roads are deteriorating from lack of funds.",
    "Fire departments need funding.",
    "Police departments need funding.",
    "Fire reported.",
    "A monster has been sighted.",
    "Tornado reported.",
    "Earthquake reported.",
    "A plane has crashed.",
    "A ship has wrecked.",
    "A train has crashed.",
    "A helicopter has crashed.",
    "Unemployment is high.",
    "The city has run out of funds.",
    "Firebombing reported.",
    "More parks needed.",
    "An explosion has been detected.",
    "Not enough funds to build that.",
    "Bulldoze that area first.",
    "The population has reached 2,000.",
    "The population has reached 10,000.",
    "The population has reached 50,000.",
    "The population has reached 100,000.",
    "The population has reached 500,000.",
    "Brownouts. Build another power plant.",
    "Heavy traffic reported.",
    "Flooding reported.",
    "A nuclear meltdown has occurred.",
    "Riots reported.",
    "Started a new city.",
    "Loaded a saved city.",
    "Scenario won.",
    "Scenario lost.",
    "About this simulation.",
    "Dullsville scenario.",
    "San Francisco scenario.",
    "Hamburg scenario.",
    "Bern scenario.",
    "Tokyo scenario.",
    "Detroit scenario.",
    "Boston scenario.",
    "Rio scenario.",
    "Cannot build here.",
    "That would be off the map.",
    "No place to anchor a bridge.",
    "Bridge: $50",
    "Rail bridge: $100",
    "Underwater power line: $25",
    "No place to land a power line.",
    "Fire spreading. Send help.",
    "Funds recovered. Auto budget is back on and services are fully funded.",
    "Nothing can be built or bulldozed inside the Autonomous Zone.",
};

const char *kCategories[] = {
    "Clear",
    "Water",
    "Trees",
    "Rubble",
    "Flood",
    "Radioactive waste",
    "Fire",
    "Road",
    "Power",
    "Rail",
    "Residential",
    "Commercial",
    "Industrial",
    "Seaport",
    "Airport",
    "Coal Plant",
    "Fire Station",
    "Police Station",
    "Stadium",
    "Nuclear Plant",
    "Bridge",
    "Radar",
    "Fountain",
    "Industrial",
    "Stadium",
    "Bridge",
    "Open land",
    "Open land",
};

// doZoneStatus() passes stri.202 category ids plus one, not one shared
// 1–20 scale. Each field occupies four adjacent ids:
//   population 1–4, land value 5–8, crime 9–12,
//   pollution 13–16, growth 17–20.
const char *band(int value, int origin, const char *low, const char *mid, const char *high,
                 const char *very_high)
{
    int index = value - origin;
    if (index < 0) {
        index = 0;
    }
    if (index > 3) {
        index = 3;
    }
    const char *words[] = {low, mid, high, very_high};
    return words[index];
}

} // namespace

namespace {

bool listed(const std::string &text, const char *const *rows, int count)
{
    for (int i = 0; i < count; ++i) {
        if (text == rows[i]) {
            return true;
        }
    }
    return false;
}

const char *kDisasters[] = {
    "Fire reported.",
    "Fire spreading. Send help.",
    "A monster has been sighted.",
    // Review nov28 #17: the same "<what> reported." form as Fire and
    // Flooding. The old wording stays listed for notices in older saves.
    "Tornado reported.",
    "Earthquake reported.",
    "A tornado has been reported.",
    "An earthquake has been reported.",
    "A plane has crashed.",
    "A ship has wrecked.",
    "A train has crashed.",
    "A helicopter has crashed.",
    "Firebombing reported.",
    "An explosion has been detected.",
    "Flooding reported.",
    "A nuclear meltdown has occurred.",
    "Riots reported.",
    "Riots reported. \"Fiery, but mostly peaceful.\"",
    "An Autonomous Zone has formed!",
    "The Autonomous Zone has grown. Police coverage there is too low.",
    "A lion has escaped from the zoo!",
    "The lion is eating residents! Send the police.",
    "Prison break! Escaped inmates are setting fires.",
};

} // namespace

bool notice_is_disaster(const std::string &text)
{
    return listed(text, kDisasters, static_cast<int>(sizeof(kDisasters) / sizeof(kDisasters[0])));
}

bool notice_shakes(const std::string &text)
{
    return text == "Earthquake reported." || text == "An earthquake has been reported." ||
           text == "An explosion has been detected.";
}

int notice_mark(const std::string &text)
{
    if (notice_is_disaster(text)) {
        return 1;
    }
    if (text.find("fund") != std::string::npos || text.find("tax") != std::string::npos ||
        text.find("Tax") != std::string::npos || text.find("$") != std::string::npos) {
        return 2;
    }
    if (text.find("opulation") != std::string::npos) {
        return 3;
    }
    if (text.find("ower") != std::string::npos || text.find("lackout") != std::string::npos) {
        return 4;
    }
    if (text.find("road") != std::string::npos || text.find("Rail") != std::string::npos ||
        text.find("raffic") != std::string::npos) {
        return 5;
    }
    return 0;
}

int news_staleness(int age_months)
{
    if (age_months >= kNewsOldMonths) {
        return 2;
    }
    return age_months >= kNewsStaleMonths ? 1 : 0;
}

std::string message_for_number(int number)
{
    const int count = static_cast<int>(sizeof(kMessages) / sizeof(kMessages[0]));
    if (number <= 0 || number >= count || kMessages[number] == nullptr) {
        return "Notice.";
    }
    return kMessages[number];
}

std::string zone_status_text(int tile_category, int population, int land_value,
                             int crime, int pollution, int growth)
{
    const int cat_count = static_cast<int>(sizeof(kCategories) / sizeof(kCategories[0]));
    const char *kind = "Land";
    if (tile_category == 29 || tile_category == 1) {
        kind = "Clear";
    } else if (tile_category >= 1 && tile_category <= cat_count) {
        kind = kCategories[tile_category - 1];
    }

    const char *pop = band(population, 1, "Sparse", "Settled", "Busy", "Packed");
    const char *land = band(land_value, 5, "Low", "Modest", "High", "Prime");
    const char *crm = band(crime, 9, "Safe", "Light", "Moderate", "Dangerous");
    const char *pol = band(pollution, 13, "Clean", "Light", "Moderate", "Heavy");
    const char *gro = band(growth, 17, "Declining", "Stable", "Growing", "Booming");

    return std::string(kind) + " — Population: " + pop + ", Land value: " + land + ", Crime: " + crm +
           ", Pollution: " + pol + ", Growth: " + gro;
}

bool notice_is_tool_feedback(const std::string &text)
{
    static const char *kTool[] = {
        "Not enough funds to build that.", "Bulldoze that area first.",    "Cannot build here.",
        "That would be off the map.",      "No place to anchor a bridge.", "Bridge: $50",
        "Rail bridge: $100",               "Underwater power line: $25",   "No place to land a power line.",
        "Nothing can be built or bulldozed inside the Autonomous Zone.",
    };
    for (const char *line : kTool) {
        if (text == line) {
            return true;
        }
    }
    return false;
}
