/* message.cpp
 *
 * Micropolis, Unix Version.  This game was released for the Unix platform
 * in or about 1990 and has been modified for inclusion in the One Laptop
 * Per Child program.  Copyright (C) 1989 - 2007 Electronic Arts Inc.  If
 * you need assistance with this program, you may contact:
 *   http://wiki.laptop.org/go/Micropolis  or email  micropolis@laptop.org.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at
 * your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.  You should have received a
 * copy of the GNU General Public License along with this program.  If
 * not, see <http://www.gnu.org/licenses/>.
 *
 *             ADDITIONAL TERMS per GNU GPL Section 7
 *
 * No trademark or publicity rights are granted.  This license does NOT
 * give you any right, title or interest in the trademark SimCity or any
 * other Electronic Arts trademark.  You may not distribute any
 * modification of this program using the trademark SimCity or claim any
 * affliation or association with Electronic Arts Inc. or its employees.
 *
 * Any propagation or conveyance of this program must include this
 * copyright notice and these terms.
 *
 * If you convey this program (or any modifications of it) and assume
 * contractual liability for the program to recipients of it, you agree
 * to indemnify Electronic Arts for any liability that those contractual
 * assumptions impose on Electronic Arts.
 *
 * You may not misrepresent the origins of this program; modified
 * versions of the program must be marked as such and not identified as
 * the original program.
 *
 * This disclaimer supplements the one included in the General Public
 * License.  TO THE FULLEST EXTENT PERMISSIBLE UNDER APPLICABLE LAW, THIS
 * PROGRAM IS PROVIDED TO YOU "AS IS," WITH ALL FAULTS, WITHOUT WARRANTY
 * OF ANY KIND, AND YOUR USE IS AT YOUR SOLE RISK.  THE ENTIRE RISK OF
 * SATISFACTORY QUALITY AND PERFORMANCE RESIDES WITH YOU.  ELECTRONIC ARTS
 * DISCLAIMS ANY AND ALL EXPRESS, IMPLIED OR STATUTORY WARRANTIES,
 * INCLUDING IMPLIED WARRANTIES OF MERCHANTABILITY, SATISFACTORY QUALITY,
 * FITNESS FOR A PARTICULAR PURPOSE, NONINFRINGEMENT OF THIRD PARTY
 * RIGHTS, AND WARRANTIES (IF ANY) ARISING FROM A COURSE OF DEALING,
 * USAGE, OR TRADE PRACTICE.  ELECTRONIC ARTS DOES NOT WARRANT AGAINST
 * INTERFERENCE WITH YOUR ENJOYMENT OF THE PROGRAM; THAT THE PROGRAM WILL
 * MEET YOUR REQUIREMENTS; THAT OPERATION OF THE PROGRAM WILL BE
 * UNINTERRUPTED OR ERROR-FREE, OR THAT THE PROGRAM WILL BE COMPATIBLE
 * WITH THIRD PARTY SOFTWARE OR THAT ANY ERRORS IN THE PROGRAM WILL BE
 * CORRECTED.  NO ORAL OR WRITTEN ADVICE PROVIDED BY ELECTRONIC ARTS OR
 * ANY AUTHORIZED REPRESENTATIVE SHALL CREATE A WARRANTY.  SOME
 * JURISDICTIONS DO NOT ALLOW THE EXCLUSION OF OR LIMITATIONS ON IMPLIED
 * WARRANTIES OR THE LIMITATIONS ON THE APPLICABLE STATUTORY RIGHTS OF A
 * CONSUMER, SO SOME OR ALL OF THE ABOVE EXCLUSIONS AND LIMITATIONS MAY
 * NOT APPLY TO YOU.
 */

/** @file message.cpp */

////////////////////////////////////////////////////////////////////////


#include "stdafx.h"
#include "micropolis.h"
#include "text.h"


////////////////////////////////////////////////////////////////////////


/** Check progress of the user, and send him messages about it. */
void Micropolis::sendMessages()
{
    short PowerPop;
    float TM;

    // Running a scenario, and waiting it to 'end' so we can give a score
    // Review nov24 #2: Learn to Play has no deadline. Its win is the
    // tutorial goal (CitySession), so its scoreWait must never run out and
    // end the city as "Time is up" a hundred years in.
    if (scenario > SC_NONE && scoreType > SC_NONE && scoreType != SC_LEARN_TO_PLAY && scoreWait > 0) {
        scoreWait--;
        if (scoreWait == 0) {
            doScenarioScore(scoreType);
        }
    }

    checkGrowth();

    totalZonePop = resZonePop + comZonePop + indZonePop;
    // Any plant counts here, micro plants included: a city powered only by
    // micro plants does not need the "build a power plant" nag.
    PowerPop = nuclearPowerPop + coalPowerPop + microNuclearPop;

    // Review nov19 #4: a fire that has caught on (several tiles burning
    // at once) gets its own notice that points at it: at once when it
    // catches on, then once a year while it keeps burning. Only the first
    // tile used to be reported.
    if ((cityTime & 7) == 0) {
        if (firePop >= FIRE_SPREADING_TILES && testBounds(fireSpotX, fireSpotY)) {
            if (!fireSpreading || cityTime - fireSpreadingNoticeTime >= 48) {
                sendMessage(MESSAGE_FIRE_SPREADING, fireSpotX, fireSpotY, false, true);
                fireSpreadingNoticeTime = cityTime;
            }
            fireSpreading = true;
        } else {
            fireSpreading = false;
        }
    }

    switch (cityTime & 63) {

    case 1:
        if (totalZonePop / 4 >= resZonePop) {
            sendMessage(MESSAGE_NEED_MORE_RESIDENTIAL);
        }
        break;

    case 5:
        // Review nov19 #15: only while shops are in demand. The zone ratio
        // alone asked for commercial every four months with C demand at
        // its minimum.
        if (totalZonePop / 8 >= comZonePop && comValve > 0) {
            sendMessage(MESSAGE_NEED_MORE_COMMERCIAL);
        }
        break;

    case 10:
        if (totalZonePop / 8 >= indZonePop) {
            sendMessage(MESSAGE_NEED_MORE_INDUSTRIAL);
        }
        break;

    case 14:
        if (totalZonePop > 10 && totalZonePop * 2 > roadTotal) {
            sendMessage(MESSAGE_NEED_MORE_ROADS);
        }
        break;

    case 18:
        if (totalZonePop > 50 && totalZonePop > railTotal) {
            sendMessage(MESSAGE_NEED_MORE_RAILS);
        }
        break;

    case 22:
        if (totalZonePop > 10 && PowerPop == 0) {
            sendMessage(MESSAGE_NEED_ELECTRICITY);
        }
        break;

    case 26:
        if (resPop > 500 && stadiumPop == 0) {
            sendMessage(MESSAGE_NEED_STADIUM);
            resCap = true;
        } else {
            resCap = false;
        }
        break;

    case 28:
        if (indPop > 70 && seaportPop == 0) {
            sendMessage(MESSAGE_NEED_SEAPORT);
            indCap = true;
        } else {
            indCap = false;
        }
        break;

    case 30:
        if (comPop > 100 && airportPop == 0) {
            sendMessage(MESSAGE_NEED_AIRPORT);
            comCap = true;
        } else {
            comCap = false;
        }
        break;

    case 32:
        TM = (float)(unpoweredZoneCount + poweredZoneCount); /* dec score for unpowered zones */
        // A blackout needs a grid. With no plant at all the zones (or a few
        // unpowered landmarks) are simply unpowered; case 22 asks for a
        // plant once there are people.
        if (TM > 0 && PowerPop > 0) {
            if (poweredZoneCount / TM < 0.7) {
                sendMessage(MESSAGE_BLACKOUTS_REPORTED);
            }
        }
        break;

    case 35:
        if (pollutionAverage > /* 80 */ 60) {
            sendMessage(MESSAGE_HIGH_POLLUTION, -1, -1, true);
        }
        break;

    case 42:
        if (crimeAverage > 100) {
            sendMessage(MESSAGE_HIGH_CRIME, -1, -1, true);
        }
        break;

    case 45:
        if (totalPop > 60 && fireStationPop == 0) {
            sendMessage(MESSAGE_NEED_FIRE_STATION);
        }
        break;

    case 48:
        if (totalPop > 60 && policeStationPop == 0) {
            sendMessage(MESSAGE_NEED_POLICE_STATION);
        }
        break;

    case 51:
        if (cityTax > 12) {
            sendMessage(MESSAGE_TAX_TOO_HIGH);
        }
        break;

    case 54:
        // If roadEffect < 5/8 of max effect
        if (roadEffect < (5 * MAX_ROAD_EFFECT / 8) && roadTotal > 30) {
            sendMessage(MESSAGE_ROAD_NEEDS_FUNDING);
        }
        break;

    case 57:
        // If fireEffect < 0.7 of max effect
        if (fireEffect < (7 * MAX_FIRE_STATION_EFFECT / 10) && totalPop > 20) {
            sendMessage(MESSAGE_FIRE_STATION_NEEDS_FUNDING);
        }
        break;

    case 60:
        // If policeEffect < 0.7 of max effect
        if (policeEffect < (7 * MAX_POLICE_STATION_EFFECT / 10)
                                                        && totalPop > 20) {
            sendMessage(MESSAGE_POLICE_NEEDS_FUNDING);
        }
        break;

    case 63:
        if (trafficAverage > 60) {
            sendMessage(MESSAGE_TRAFFIC_JAMS, -1, -1, true);
        }
        break;

    }
}


/**
 * Detect a change in city class, and produce a message if the player has
 * reached the next class.
 * @todo This code is very closely related to Micropolis::doPopNum().
 *       Maybe merge both in some way?
 *       (This function gets called much more often however then doPopNum().
 *        Also, at the first call, the difference between thisCityPop and
 *        cityPop is huge.)
 */
void Micropolis::checkGrowth()
{
    if ((cityTime & 3) == 0) {
        short category = 0;
        Quad thisCityPop = getPopulation();

        if (cityPopLast > 0) {

            CityClass lastClass = getCityClass(cityPopLast);
            CityClass newClass = getCityClass(thisCityPop);

            // Review nov19 #14: only growth is news. A shrinking city used
            // to hear "The population has reached 2,000." on its way down.
            if (newClass > lastClass) {

                // Switched class, find appropiate message.
                switch (newClass) {

                    case CC_VILLAGE:
		        // Don't mention it.
                        break;

                    case CC_TOWN:
                        category = MESSAGE_REACHED_TOWN;
                        break;

                    case CC_CITY:
                        category = MESSAGE_REACHED_CITY;
                        break;

                    case CC_CAPITAL:
                        category = MESSAGE_REACHED_CAPITAL;
                        break;

                    case CC_METROPOLIS:
                        category = MESSAGE_REACHED_METROPOLIS;
                        break;

                    case CC_MEGALOPOLIS:
                        category = MESSAGE_REACHED_MEGALOPOLIS;
                        break;

                    default:
                        NOT_REACHED();
                        break;

                }
            }
        }

        if (category > 0 && category != categoryLast) {
            sendMessage(category, NOWHERE, NOWHERE, true);
            categoryLast = category;
        }

        cityPopLast = thisCityPop;
    }
}



/**
 * Compute score for each scenario
 * @param type Scenario used
 * @note Parameter \a type may not be \c SC_NONE
 */
/**
 * Whether a scenario's goal holds right now: the same test the deadline
 * runs (doScenarioScore). Release nov24 #15 uses it for a "goal met, hold
 * until the deadline" note; the scenario is still judged only at the
 * deadline.
 *
 * Lunduke City 2 (review2 nov28 #1): the population goals read the live
 * census (the last finished scan, the number the status line and the
 * meter show), not cityClass. cityClass is only recomputed at the yearly
 * evaluation, so the meter used to say "goal met" under 100,000 people
 * and the deadline judged the city by last January's size.
 * @param type  Scenario.
 * @param known Set false for a type with no goal.
 */
bool Micropolis::scenarioGoalMet(Scenario type, bool &known)
{
    bool met = false;
    known = true;
    const Quad livePeople = censusSnapshotValid
        ? static_cast<Quad>(cityPopulationOf(snapResPop, snapComPop, snapIndPop, snapDataCenterPop))
        : getPopulation();
    // The same line as getCityClass(): a Metropolis has more than 100,000.
    const bool metropolis = livePeople > METROPOLIS_POPULATION_GOAL;

    switch (type) {

    case SC_DULLSVILLE:
        if (metropolis) {
            met = true;
        }
        break;

    case SC_SAN_FRANCISCO:
        if (metropolis) {
            met = true;
        }
        break;

    case SC_HAMBURG:
        if (metropolis) {
            met = true;
        }
        break;

    case SC_BERN: {
        // Lunduke City 2: the classic "traffic below 80" was met on the
        // first day (Bern loads near 14 and an idle city peaks near 60),
        // so the scenario was won by waiting. The city must now keep
        // 90,000 people (it starts near 95,000 and an idle city falls to
        // about 55,000) and bring traffic below 40.
        const Quad people = censusSnapshotValid
            ? static_cast<Quad>(cityPopulationOf(snapResPop, snapComPop, snapIndPop, snapDataCenterPop))
            : getPopulation();
        if (trafficAverage < BERN_TRAFFIC_GOAL && people >= BERN_POPULATION_GOAL) {
            met = true;
        }
        break;
    }

    case SC_TOKYO:
        if (cityScore > 500) {
            met = true;
        }
        break;

    case SC_DETROIT:
        if (crimeAverage < 60) {
            met = true;
        }
        break;

    case SC_BOSTON:
        if (cityScore > 500) {
            met = true;
        }
        break;

    case SC_RIO:
        if (cityScore > 500) {
            met = true;
        }
        break;

    case SC_SEATTLE:
        // Lunduke City 2: the Autonomous Zone must be gone and crime down.
        if (cityEvents.zoneCount <= 0 && crimeAverage < SEATTLE_CRIME_GOAL) {
            met = true;
        }
        break;

    case SC_SAN_DIEGO: {
        // Lunduke City 2: the police caught the lion within four months,
        // and the city kept its people.
        const Quad people = censusSnapshotValid
            ? static_cast<Quad>(cityPopulationOf(snapResPop, snapComPop, snapIndPop, snapDataCenterPop))
            : getPopulation();
        const bool police_caught = cityEvents.lionActive == 0 && cityEvents.lionSteps > 0 &&
                                   cityEvents.lionSteps <= SANDIEGO_LION_CATCH_STEPS;
        if (police_caught && people >= SANDIEGO_POPULATION_GOAL) {
            met = true;
        }
        break;
    }

    case SC_PORTLAND:
        // Lunduke City 2: the riot over, every riot fire out, crime down.
        // Ordinary random fires do not count.
        if (cityEvents.riotSteps <= 0 && riotFiresBurning() == 0 && crimeAverage < PORTLAND_CRIME_GOAL) {
            met = true;
        }
        break;

    case SC_SAN_FRANCISCO_1962:
        // Lunduke City 2: the escapees rounded up and crime down.
        if (cityEvents.prisonSteps <= 0 && crimeAverage < SF1962_CRIME_GOAL) {
            met = true;
        }
        break;

    case SC_LEARN_TO_PLAY: {
        // Lunduke City 2: the last teaching step is a small population.
        // CitySession also awards a win as soon as every step is done.
        const Quad people = censusSnapshotValid
            ? static_cast<Quad>(cityPopulationOf(snapResPop, snapComPop, snapIndPop, snapDataCenterPop))
            : getPopulation();
        if (people >= LEARN_TO_PLAY_POPULATION_GOAL) {
            met = true;
        }
        break;
    }

    default:
        known = false;
        break;

    }

    return met;
}


void Micropolis::doScenarioScore(Scenario type)
{
    bool known = true;
    const bool met = scenarioGoalMet(type, known);
    if (!known) {
        NOT_REACHED();
        scoreType = SC_NONE;
        scoreWait = 0;
        return;
    }
    const short z = met ? MESSAGE_SCENARIO_WON : MESSAGE_SCENARIO_LOST;

    sendMessage(z, NOWHERE, NOWHERE, true, true);

    if (z == MESSAGE_SCENARIO_LOST) {
        doLoseGame();
    } else if (z == MESSAGE_SCENARIO_WON) {
        doWinGame();
    }
}


/**
 * Send the user a message of an event that happens at a particular position
 * in the city.
 * @param mesgNum Message number of the message to display.
 * @param x          X coordinate of the position of the event.
 * @param y          Y coordinate of the position of the event.
 * @param picture    Flag that is true if a picture should be shown.
 * @param important  Flag that is true if the message is important.
 */
static bool message_moves_view(short mesgNum)
{
    switch (mesgNum) {
        case MESSAGE_FIRE_REPORTED:
        case MESSAGE_FIRE_SPREADING:
        case MESSAGE_MONSTER_SIGHTED:
        case MESSAGE_TORNADO_SIGHTED:
        case MESSAGE_EARTHQUAKE:
        case MESSAGE_PLANE_CRASHED:
        case MESSAGE_SHIP_CRASHED:
        case MESSAGE_TRAIN_CRASHED:
        case MESSAGE_HELICOPTER_CRASHED:
        case MESSAGE_FIREBOMBING:
        case MESSAGE_EXPLOSION_REPORTED:
            return true;
        default:
            return false;
    }
}

void Micropolis::sendMessage(short mesgNum, short x, short y, bool picture, bool important)
{
    // Pan before the message callback so a front end that refreshes
    // from the message already has the destination.
    if (autoGoto && message_moves_view(mesgNum) && testBounds(x, y)) {
        doAutoGoto(x, y, NULL);
    }

    // Siren, monster, honk, and meltdown clips are chosen from the message
    // number. Play them before the front end is told, so the callback can
    // already see the sound on its queue.
    if (mesgNum >= 0) {
        doMakeSound(mesgNum, x, y);
    }

    callback("update", "sdddbb", "message",
        (int)mesgNum,
        (int)x,
        (int)y,
        picture ? 1 : 0,
        important ? 1 : 0);
}


/**
 * Make a sound for message \a mesgNum if appropriate.
 * @param mesgNum Message number displayed.
 * @param x       Horizontal coordinate in the city of the sound.
 * @param y       Vertical coordinate in the city of the sound.
 */
void Micropolis::doMakeSound(int mesgNum, int x, int y)
{
    assert(mesgNum >= 0);

    switch (mesgNum) {

        case MESSAGE_TRAFFIC_JAMS:
            if (getRandom(5) == 1) {
                makeSound("city", "HonkHonkMed", x, y);
            } else if (getRandom(5) == 1) {
                makeSound("city", "HonkHonkLow", x, y);
            } else if (getRandom(5) == 1) {
                makeSound("city", "HonkHonkHigh", x, y);
            }
            break;

        case MESSAGE_HIGH_CRIME:
        case MESSAGE_FIRE_REPORTED:
        case MESSAGE_FIRE_SPREADING:
        case MESSAGE_TORNADO_SIGHTED:
        case MESSAGE_EARTHQUAKE:
        case MESSAGE_PLANE_CRASHED:
        case MESSAGE_SHIP_CRASHED:
        case MESSAGE_TRAIN_CRASHED:
        case MESSAGE_HELICOPTER_CRASHED:
            makeSound("city", "Siren", x, y);
            break;

        case  MESSAGE_MONSTER_SIGHTED:
            makeSound("city", "Monster", x, y);
            break;

        case MESSAGE_FIREBOMBING:
            makeSound("city", "ExplosionLow", x, y);
            makeSound("city", "Siren", x, y);
            break;

        case MESSAGE_NUCLEAR_MELTDOWN:
            makeSound("city", "ExplosionHigh", x, y);
            makeSound("city", "ExplosionLow", x, y);
            makeSound("city", "Siren", x, y);
            break;

        case MESSAGE_RIOTS_REPORTED:
            makeSound("city", "Siren", x, y);
            break;

    }
}

/**
 * Tell the front-end that it should perform an auto-goto
 * @param x   X position at the map
 * @param y   Y position at the map
 * @param msg Message
 * @todo \a msg parameter is not used!
 */
void Micropolis::doAutoGoto(short x, short y, char *msg)
{
    callback("autoGoto", "dd", (int)x, (int)y);
}


/** Tell the front-end that the player has lost the game */
void Micropolis::doLoseGame()
{
    callback("loseGame", "");
}


/** Tell the front-end that the player has won the game */
void Micropolis::doWinGame()
{
    callback("winGame", "");
}


////////////////////////////////////////////////////////////////////////
