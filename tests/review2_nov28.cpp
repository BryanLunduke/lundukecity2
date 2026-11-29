// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Bryan Lunduke
// See COPYING and NOTICE.

// Review2 nov28: the Metropolis scenarios judge the live population (#1).

#include "city_session.hpp"
#include "micropolis.h"

#include <cstdio>
#include <string>

int hostile_review_session_probe(CitySession &session, int op);

namespace {

int fail(int code, const std::string &message)
{
    std::fprintf(stderr, "%s\n", message.c_str());
    return code;
}

int check_live_population_goal()
{
    const int ids[3] = {SC_DULLSVILLE, SC_SAN_FRANCISCO, SC_HAMBURG};
    for (int id : ids) {
        const std::string name = "scenario " + std::to_string(id);
        CitySession city;
        if (!city.load_scenario(id)) {
            return fail(1, name + " did not load");
        }
        // A Metropolis last January, 88,840 people now: not met.
        if (hostile_review_session_probe(city, 30) != 88840) {
            return fail(2, name + ": the probe did not set 88,840 people");
        }
        if (city.scenario_goal_met_now() || city.scenario_meter_short().find("goal met") != std::string::npos) {
            return fail(3, name + ": the meter says goal met under 100,000 people: " + city.scenario_meter_short());
        }
        hostile_review_session_probe(city, 32);
        if (city.take_scenario_outcome() >= 0) {
            return fail(4, name + ": the deadline counted last January's Metropolis with 88,840 people");
        }

        // A Capital last January, 105,000 people now: met.
        CitySession grown;
        if (!grown.load_scenario(id)) {
            return fail(5, name + " did not load twice");
        }
        hostile_review_session_probe(grown, 31);
        if (!grown.scenario_goal_met_now() || grown.scenario_meter_short().find("goal met") == std::string::npos) {
            return fail(6, name + ": the meter missed 105,000 people: " + grown.scenario_meter_short());
        }
        hostile_review_session_probe(grown, 32);
        if (grown.take_scenario_outcome() <= 0) {
            return fail(7, name + ": the deadline judged 105,000 people by last January's Capital");
        }
    }
    return 0;
}

} // namespace

int main()
{
    if (const int code = check_live_population_goal()) {
        return code;
    }
    std::puts("review2_nov28 ok");
    return 0;
}
