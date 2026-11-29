// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Bryan Lunduke
// See COPYING and NOTICE.

// Review2 nov28: the Metropolis scenarios judge the live population (#1),
// and a new or loaded city does not inherit the last city's cash flow,
// with older saves that carry it repaired on load (#2).

#include "city_session.hpp"
#include "micropolis.h"

#include <cstdio>
#include <cstdlib>
#include <string>

int hostile_review_session_probe(CitySession &session, int op);

namespace {

int fail(int code, const std::string &message)
{
    std::fprintf(stderr, "%s\n", message.c_str());
    return code;
}

const char *tmp_base()
{
    const char *dir = std::getenv("TMPDIR");
    return dir != nullptr && dir[0] != '\0' ? dir : "/tmp";
}

CitySession::NewCitySpec flat_spec(const char *name)
{
    CitySession::NewCitySpec spec;
    spec.name = name;
    spec.seed = 12;
    spec.seed_was_set = true;
    spec.difficulty = CitySession::kLevelEasy;
    spec.island = CitySession::kTerrainOff;
    spec.rivers = CitySession::kTerrainOff;
    spec.lakes = CitySession::kTerrainOff;
    spec.trees = CitySession::kTerrainOff;
    return spec;
}

// One simulator step, accepting the January budget the way the shell does.
void step(CitySession &city)
{
    city.tick();
    city.note_evaluation_month(city.game_month_index());
    if (city.take_budget_request()) {
        city.commit_pending_budget();
    }
}

// Run until `month` months after January 1900 (game_month_index counts from year 0).
bool run_to_month(CitySession &city, int month)
{
    month += 1900 * 12;
    for (int guard = 0; guard < 200000 && city.game_month_index() < month; ++guard) {
        step(city);
    }
    return city.game_month_index() == month;
}

std::int64_t sample(const CitySession &city, int index)
{
    return city.cash_flow_history(CitySession::HistoryScale::Short, index);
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

int check_new_and_loaded_city_flow()
{
    const std::string fresh_path = std::string(tmp_base()) + "/review2_nov28_fresh_" + std::to_string(std::rand()) + ".cty";
    {
        CitySession city;
        city.new_city(flat_spec("Before"));
        hostile_review_session_probe(city, 33); // the last city's $677
        city.new_city(flat_spec("Fresh"));
        city.set_speed(3);
        if (hostile_review_session_probe(city, 34) != 0) {
            return fail(10, "a new city kept the last city's cash flow");
        }
        if (!run_to_month(city, 3) || sample(city, 0) != 0 || sample(city, 2) != 0) {
            return fail(11, "an empty new city recorded a cash flow of " + std::to_string(sample(city, 0)));
        }
        if (!city.save_city_as(fresh_path)) {
            return fail(12, "could not save " + fresh_path);
        }
    }
    {
        CitySession city;
        city.new_city(flat_spec("Before"));
        hostile_review_session_probe(city, 33);
        if (!city.load_city(fresh_path)) {
            return fail(13, "could not load " + fresh_path);
        }
        if (hostile_review_session_probe(city, 34) != 0) {
            return fail(14, "a loaded city kept the last city's cash flow");
        }
        city.set_speed(3);
        if (!run_to_month(city, 5) || sample(city, 0) != 0) {
            return fail(15, "a loaded empty city recorded a cash flow of " + std::to_string(sample(city, 0)));
        }
    }
    std::remove(fresh_path.c_str());
    return 0;
}

int check_old_save_repair()
{
    // An older build: a new city that kept $677 from the city before.
    const std::string first_year = std::string(tmp_base()) + "/review2_nov28_old1_" + std::to_string(std::rand()) + ".cty";
    {
        CitySession city;
        city.new_city(flat_spec("Old First Year"));
        city.set_speed(3);
        hostile_review_session_probe(city, 33);
        if (!run_to_month(city, 4) || sample(city, 0) != 677) {
            return fail(20, "could not stage a stale first-year history");
        }
        city.save_city_as(first_year);
    }
    {
        CitySession city;
        if (!city.load_city(first_year)) {
            return fail(21, "could not load the stale first-year save");
        }
        for (int i = 0; i < 4; ++i) {
            if (sample(city, i) != 0) {
                return fail(22, "a first-year sample still reads " + std::to_string(sample(city, i)));
            }
        }
        if (hostile_review_session_probe(city, 34) != 0) {
            return fail(23, "the stale first-year flow came back after load");
        }
    }
    std::remove(first_year.c_str());

    // An older build: a city with its own 1901 flow ($500), loaded in
    // June 1901 after another city, that then kept $677 until saved.
    const std::string mid_year = std::string(tmp_base()) + "/review2_nov28_old2_" + std::to_string(std::rand()) + ".cty";
    {
        CitySession city;
        city.new_city(flat_spec("Old Mid Year"));
        city.set_speed(3);
        if (!run_to_month(city, 12)) {
            return fail(30, "could not reach January 1901");
        }
        // January's census and tax run a few steps after the month turns.
        for (int guard = 0; guard < 64 && hostile_review_session_probe(city, 36) == 48; ++guard) {
            step(city);
        }
        hostile_review_session_probe(city, 35); // January 1901's tax set $500
        if (!run_to_month(city, 17)) {          // June 1901
            return fail(31, "could not reach June 1901");
        }
        for (int guard = 0; guard < 64 && hostile_review_session_probe(city, 36) == 68; ++guard) {
            step(city); // June's census is in
        }
        hostile_review_session_probe(city, 33); // the load: $677 from before
        // The old build kept $677 until January 1902's tax set the city's
        // own $0. Save in March 1902, after its census.
        if (!run_to_month(city, 26)) {
            return fail(32, "could not reach March 1902");
        }
        for (int guard = 0; guard < 64 && hostile_review_session_probe(city, 36) == 104; ++guard) {
            step(city);
        }
        // Newest first: Mar, Feb 1902 = 0; Jan 1902 .. Jul 1901 = 677;
        // Jun .. Feb 1901 = 500; Jan 1901 = 0.
        if (sample(city, 0) != 0 || sample(city, 2) != 677 || sample(city, 8) != 677 || sample(city, 9) != 500 ||
            sample(city, 13) != 500 || sample(city, 14) != 0) {
            return fail(33, "could not stage a stale mid-year history");
        }
        city.save_city_as(mid_year);
    }
    {
        CitySession city;
        if (!city.load_city(mid_year)) {
            return fail(34, "could not load the stale mid-year save");
        }
        if (sample(city, 0) != 0 || sample(city, 1) != 0 || sample(city, 14) != 0) {
            return fail(35, "the repair changed a sample it should keep");
        }
        // February 1901 through January 1902 were the city's own $500.
        for (int i = 2; i <= 13; ++i) {
            if (sample(city, i) != 500) {
                return fail(36, "sample " + std::to_string(i) + " still reads " + std::to_string(sample(city, i)));
            }
        }
        if (city.cash_flow_history(CitySession::HistoryScale::Long, 0) != 500) {
            return fail(37, "the 120-year history kept January 1902's stale flow: " +
                                std::to_string(city.cash_flow_history(CitySession::HistoryScale::Long, 0)));
        }
        if (hostile_review_session_probe(city, 34) != 0) {
            return fail(38, "the loaded city's flow is not its own $0");
        }
    }
    std::remove(mid_year.c_str());
    return 0;
}

} // namespace

int main()
{
    if (const int code = check_live_population_goal()) {
        return code;
    }
    if (const int code = check_new_and_loaded_city_flow()) {
        return code;
    }
    if (const int code = check_old_save_repair()) {
        return code;
    }
    std::puts("review2_nov28 ok");
    return 0;
}
